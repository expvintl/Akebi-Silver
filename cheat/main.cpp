#include "pch.h"

#include "cheat/main.h"

#include "cheat/features/register.h"
#include "core/core.h"
#include "core/crash.h"
#include "core/ui/notify.h"
#include "sdk/globals.h"
#include "sdk/object.h"

#include <thread>

namespace cheat
{
    namespace
    {

        std::filesystem::path moduleDirectory(HMODULE module)
        {
            std::wstring path(MAX_PATH, L'\0');
            path.resize(GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size())));
            return std::filesystem::path(path).parent_path();
        }

    } // namespace

    DWORD WINAPI run(LPVOID parameter)
    {
        const auto module = static_cast<HMODULE>(parameter);
        std::filesystem::path directory = moduleDirectory(module);
        const bool mapped = directory.empty();
        if (mapped) directory = moduleDirectory(nullptr);

        core::log::initialize(directory / "akebi-silver.log");
        core::log::setConsoleVisible(true);
        core::crash::install();
        LOG_INFO("Injected, files in {}", directory.string());
        if (mapped)
            LOG_WARNING(
                "Module is not in the loader list (manually mapped?); unload cannot free it");

        const HWND window = core::waitForWindow(L"UnrealWindow");

        // The game window exists long before the engine finishes loading its class layout: at
        // that point GObjects is still growing and Engine.Actor has no properties yet. Wait for
        // the object count to settle as a ready signal (capped at 30 seconds), then let the
        // self-check below retry until the layout matches this build.
        const auto waitDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!sdk::globals::locateObjects() && std::chrono::steady_clock::now() < waitDeadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        std::int32_t settledCount = sdk::objectCount();
        while (settledCount > 0 && std::chrono::steady_clock::now() < waitDeadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            const std::int32_t count = sdk::objectCount();
            if (count == settledCount) break;
            settledCount = count;
        }
        LOG_INFO("Engine object count settled at {}; starting the SDK self-check", settledCount);

        bool sdkReady = false;
        for (int attempt = 1; attempt <= 120 && !(sdkReady = sdk::initialize()); ++attempt)
        {
            if (attempt == 1 || attempt % 10 == 0)
                LOG_INFO("SDK not ready yet (attempt {}/120); retrying in 1s", attempt);
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }

        if (core::initialize(
                {.window = window, .directory = directory, .registerFeatures = &registerFeatures}))
        {
            if (sdkReady)
                core::startGameTick();
            else
                core::ui::notify::push(
                    core::ui::notify::Type::error,
                    "SDK offsets do not match this game build; game features will not run.");
            core::waitForUnloadRequest();
        }

        const bool canUnload = core::shutdown();
        core::crash::uninstall();
        core::log::shutdown();
        if (canUnload) FreeLibraryAndExitThread(module, 0);
        return 0;
    }

} // namespace cheat
