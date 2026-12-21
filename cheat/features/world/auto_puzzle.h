#pragma once

#include "cheat/features/lua_modules.h"
#include "cheat/features/visual/esp_names.h"

namespace cheat::features
{
    class AutoPuzzle final : public core::Feature
    {
        public:
        AutoPuzzle();
        void drawMenu() override;
        void drawOverlay() override;
        void onTick(float) override;
        void onDisable() override;
        void onIdle() override;

        private:
        void request();
        void attempt(bool manual);
        void finishLookup();
        void turnLock();
        bool holdTurn(bool pressed);
        std::uintptr_t stateFlowMap();
        std::uintptr_t livePuzzle(std::int64_t uid);
        std::string solveRules(SDK::USPPuzzleSystem& puzzles,
                               const SDK::USPPuzzleInstance& instance, bool manual);

        std::int64_t m_pendingSafe = 0;
        std::chrono::steady_clock::time_point m_deadline{};

        core::Field<float> m_radius{configPath("radius"), 5.0f};
        core::HotkeyField m_tryKey{configPath("try_key"), {}, [this] { request(); }};
        std::shared_ptr<esp::NameLoader> m_names = esp::NameLoader::shared();
        std::shared_ptr<LuaState> m_lua = LuaState::shared();
        core::Field<bool> m_safes{configPath("safes"), true};
        core::Field<int> m_safeTextSize{configPath("safe_text_size"), 36};
        core::Field<bool> m_locks{configPath("locks"), true};
        core::Field<bool> m_mazes{configPath("mazes"), true};
        core::Field<bool> m_rules{configPath("rules"), true};
        std::atomic<int> m_code{-1};
        sdk::WeakObject<SDK::AInteractingActor> m_ball;
        std::int64_t m_loggedId = 0;
        std::chrono::steady_clock::time_point m_scan{};

        sdk::WeakObject<SDK::ASPLockpickingActor> m_lock;
        sdk::WeakObject<SDK::USPGameMVVMViewModel> m_lockModel;
        sdk::WeakObject<SDK::UUserWidget> m_lockPanel;
        std::int32_t m_lockController = 0;
        bool m_turning = false;
        double m_turnStart = 0;
        std::chrono::steady_clock::time_point m_pressed{};
        std::chrono::steady_clock::time_point m_nextPress{};

        lua_modules::System m_manager;
        lua_modules::System m_stateFlows;
        std::int64_t m_rulePuzzle = 0;
        int m_ruleTries = 0;
        std::chrono::steady_clock::time_point m_nextRules{};
    };
} // namespace cheat::features
