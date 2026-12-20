#include "pch.h"

#include "core/config/config.h"

#include "core/log.h"
#include "core/ui/notify.h"

#include <fstream>

namespace core::config
{
    namespace
    {

        using Clock = std::chrono::steady_clock;
        constexpr auto saveDelay = std::chrono::seconds(1);
        constexpr std::string_view defaultProfile = "default";

        std::mutex g_mutex;
        std::vector<FieldBase*> g_fields;
        nlohmann::json g_document = nlohmann::json::object();
        std::filesystem::path g_directory;
        std::string g_profile{defaultProfile};
        bool g_initialized = false;
        bool g_exists = false;
        std::atomic<bool> g_changed{false};
        Clock::time_point g_nextCheck{};
        std::filesystem::file_time_type g_stamp{};

        std::atomic<bool> g_dirty{false};
        std::atomic<Clock::rep> g_dirtySince{0};

        bool isValidProfileName(std::string_view name)
        {
            return !name.empty() && name.size() <= 32 &&
                   std::ranges::all_of(name,
                                       [](char c)
                                       {
                                           return (c >= 'a' && c <= 'z') ||
                                                  (c >= 'A' && c <= 'Z') ||
                                                  (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                                                  c == ' ';
                                       });
        }

        std::filesystem::path profilePath(std::string_view name)
        {
            return g_directory / (std::string(name) + ".json");
        }

        using Json = nlohmann::json;

        Json readJson(const std::filesystem::path& path)
        {
            std::ifstream in(path);
            if (!in) return nullptr;
            return Json::parse(in, nullptr, false);
        }

        bool validField(const Json& doc, const FieldBase& field)
        {
            const Json::json_pointer pointer(field.path());
            auto parent = pointer.parent_pointer();
            while (!parent.empty())
            {
                if (doc.contains(parent) && !doc.at(parent).is_object()) return false;
                parent = parent.parent_pointer();
            }
            return !doc.contains(pointer) || field.accepts(doc.at(pointer));
        }

        bool valid(const Json& doc)
        {
            if (!doc.is_object()) return false;
            return std::ranges::all_of(
                g_fields, [&](const FieldBase* field) { return validField(doc, *field); });
        }

        void rememberFile(bool exists)
        {
            g_exists = exists;
            std::error_code ec;
            g_stamp = std::filesystem::last_write_time(profilePath(g_profile), ec);
            g_changed = false;
        }

        bool checkDisk(bool beforeWrite)
        {
            const auto path = profilePath(g_profile);
            std::error_code ec;
            const auto stamp = std::filesystem::last_write_time(path, ec);
            if (!beforeWrite && stamp == g_stamp) return !g_changed;
            g_stamp = stamp;
            const bool missing = ec == std::errc::no_such_file_or_directory;
            if ((missing && !g_exists) || (!ec && g_exists && readJson(path) == g_document &&
                                           (!g_changed || valid(g_document))))
            {
                g_changed = false;
                return true;
            }
            if (!g_changed.exchange(true))
                ui::notify::push(
                    ui::notify::Type::warning,
                    "磁盘上的方案已更改。自动保存已暂停。请重新加载或另存为新方案。");
            return false;
        }

        bool writeText(const std::filesystem::path& path, std::string_view text)
        {
            const auto temp = std::filesystem::path(path).concat(".tmp");
            {
                std::ofstream out(temp, std::ios::trunc);
                out << text;
                out.close();
                if (!out) return false;
            }
            std::error_code error;
            std::filesystem::rename(temp, path, error);
            if (error) LOG_ERROR("Failed to write {}: {}", path.string(), error.message());
            return !error;
        }

        void applyField(FieldBase& field)
        {
            const nlohmann::json::json_pointer pointer(field.path());
            if (g_document.contains(pointer))
                field.load(g_document.at(pointer));
            else
                field.reset();
        }

        bool saveLocked()
        {
            if (!checkDisk(true)) return false;
            Json next = g_document;
            for (const FieldBase* field : g_fields)
                next[Json::json_pointer(field->path())] = field->save();
            if (!writeText(profilePath(g_profile), next.dump(4))) return false;
            g_document = std::move(next);
            rememberFile(true);
            return true;
        }

        bool activate(std::string name, Json doc)
        {
            if (!valid(doc) || !writeText(g_directory / ".active", name)) return false;
            g_profile = std::move(name);
            g_document = std::move(doc);
            rememberFile(true);
            for (FieldBase* field : g_fields)
                applyField(*field);
            g_dirty = false;
            return true;
        }

    } // namespace

    void initialize(const std::filesystem::path& directory)
    {
        std::scoped_lock lock(g_mutex);
        g_directory = directory;
        std::filesystem::create_directories(g_directory);

        std::ifstream active(g_directory / ".active");
        std::string name;
        if (std::getline(active, name) && isValidProfileName(name)) g_profile = name;

        const auto path = profilePath(g_profile);
        std::error_code ec;
        rememberFile(std::filesystem::exists(path, ec));
        g_document = g_exists ? readJson(path) : Json::object();
        if (!valid(g_document))
        {
            g_document = Json::object();
            g_changed = true;
            LOG_WARNING("Invalid profile, autosave paused: {}", path.string());
        }
        for (FieldBase* field : g_fields)
            applyField(*field);
        g_initialized = true;
        LOG_INFO("Config profile '{}' loaded from {}", g_profile, g_directory.string());
    }

    void markDirty()
    {
        g_dirtySince = Clock::now().time_since_epoch().count();
        g_dirty = true;
    }

    void tick()
    {
        const auto now = Clock::now();
        if (now >= g_nextCheck)
        {
            g_nextCheck = now + saveDelay;
            std::scoped_lock lock(g_mutex);
            if (g_initialized) checkDisk(false);
        }
        if (g_changed || !g_dirty ||
            Clock::now() - Clock::time_point(Clock::duration(g_dirtySince.load())) < saveDelay)
            return;
        flush();
    }

    void flush()
    {
        std::scoped_lock lock(g_mutex);
        if (!g_initialized || !g_dirty.exchange(false)) return;
        if (!saveLocked()) markDirty();
    }

    std::vector<std::string> profiles()
    {
        std::scoped_lock lock(g_mutex);
        std::vector<std::string> result;
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(g_directory, error))
        {
            if (entry.path().extension() == ".json") result.push_back(entry.path().stem().string());
        }
        std::ranges::sort(result);
        return result;
    }

    std::string activeProfile()
    {
        std::scoped_lock lock(g_mutex);
        return g_profile;
    }

    bool changedOnDisk()
    {
        return g_changed;
    }

    bool reloadProfile()
    {
        std::scoped_lock lock(g_mutex);
        return activate(g_profile, readJson(profilePath(g_profile)));
    }

    bool loadProfile(std::string_view name)
    {
        if (!isValidProfileName(name)) return false;
        std::scoped_lock lock(g_mutex);
        if (g_dirty && !saveLocked()) return false;
        return activate(std::string(name), readJson(profilePath(name)));
    }

    bool saveProfileAs(std::string_view name)
    {
        if (!isValidProfileName(name)) return false;
        std::scoped_lock lock(g_mutex);
        Json next = valid(g_document) ? g_document : Json::object();
        for (const FieldBase* field : g_fields)
            next[Json::json_pointer(field->path())] = field->save();
        std::error_code error;
        const auto path = profilePath(name);
        if (g_changed && std::filesystem::exists(path, error)) return false;
        if (error || !valid(next) || !writeText(path, next.dump(4))) return false;
        return activate(std::string(name), std::move(next));
    }

    void FieldBase::attach()
    {
        std::scoped_lock lock(g_mutex);
        g_fields.push_back(this);
        if (g_initialized)
        {
            if (validField(g_document, *this))
                applyField(*this);
            else
                g_changed = true;
        }
    }

    void FieldBase::detach()
    {
        std::scoped_lock lock(g_mutex);
        std::erase(g_fields, this);
    }

} // namespace core::config
