#include "pch.h"

#include "core/core.h"

#include "core/config/config.h"
#include "core/feature/feature_manager.h"
#include "core/input.h"
#include "core/log.h"
#include "core/memory/hook.h"
#include "core/render/renderer.h"
#include "core/settings.h"
#include "core/ui/menu.h"
#include "core/ui/notify.h"
#include "core/ui/overlay.h"

#include <thread>

namespace core
{
    namespace
    {

        using namespace std::chrono_literals;

        std::atomic<bool> g_unloadRequested{false};
        std::atomic<bool> g_gameTick{false};

        void drawFrame()
        {
            for (const auto& feature : features::all())
            {
                if (feature->isEnabled()) feature->drawOverlay();
            }
            ui::menu::draw();
            ui::overlay::draw();

            config::tick();
            // One tick per rendered frame, run by the game thread's message pump.
            if (g_gameTick) input::postToWindowThread(&features::tick);
        }

    } // namespace

    HWND waitForWindow(const wchar_t* className)
    {
        const DWORD processId = GetCurrentProcessId();
        while (true)
        {
            for (HWND window = FindWindowExW(nullptr, nullptr, className, nullptr); window;
                 window = FindWindowExW(nullptr, window, className, nullptr))
            {
                DWORD owner = 0;
                GetWindowThreadProcessId(window, &owner);
                if (owner == processId && IsWindowVisible(window)) return window;
            }
            std::this_thread::sleep_for(250ms);
        }
    }

    bool initialize(const Options& options)
    {
        const auto configDirectory = options.directory / "configs";
        config::initialize(configDirectory);

        if (options.registerFeatures) options.registerFeatures();
        settings::registerFeatures();

        if (!hook::initialize() ||
            !render::initialize(options.window, configDirectory / "imgui.ini", &drawFrame) ||
            !input::initialize(options.window, &settings::blockInput))
            return false;

        ui::notify::push(
            ui::notify::Type::success,
            std::format("已加载。按 {} 打开或关闭菜单。", settings::menuKey().toString()));
        ui::menu::setOpen(true);
        LOG_INFO("Core initialized");
        return true;
    }

    void startGameTick()
    {
        g_gameTick = true;
    }

    void requestUnload()
    {
        g_unloadRequested = true;
        g_unloadRequested.notify_all();
    }

    void waitForUnloadRequest()
    {
        g_unloadRequested.wait(false);
    }

    bool shutdown()
    {
        LOG_INFO("Unloading");
        ui::menu::setOpen(false);
        if (!features::stop(2s))
            LOG_WARNING("Game thread did not acknowledge stop; feature state may not be restored");

        const bool windowRestored = input::shutdown();
        hook::disableAll();
        if (!hook::InFlight::waitIdle(3s) || !windowRestored)
        {
            LOG_ERROR("Our code may still be called, staying loaded with hooks disabled");
            return false;
        }
        // Covers a thread that already passed the trampoline but has not yet entered its InFlight
        // guard.
        std::this_thread::sleep_for(100ms);

        render::shutdown();
        config::flush();
        features::clear();
        hook::uninitialize();
        LOG_INFO("Unloaded");
        return true;
    }

} // namespace core
