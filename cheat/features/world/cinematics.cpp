#include "pch.h"
#include "cheat/features/world/cinematics.h"
#include "cheat/features/register.h"

#include <cppsdk/SDK/LevelSequence_classes.hpp>
#include <bit>

namespace cheat::features
{
    Cinematics::Cinematics()
        : Feature({.id = "cinematics",
                   .name = "快速过场",
                   .section = sections::world,
                   .description = "跳到视频结尾并加速脚本场景。"})
    {
    }

    void Cinematics::drawMenu()
    {
        core::ui::toggle("跳过剧情视频", m_video);
        core::ui::sliderFloat("场景速度", m_speed, 1.0f, 12.0f, "%.1fx");
    }

    void Cinematics::restore()
    {
        auto* sequence = m_sequence.get();
        auto* manager = sdk::getSystem<SDK::USPSequenceManager>();
        const auto* actor = sequence ? sequence->SequencePlayerActor : nullptr;
        if (manager && actor && actor->SequencePlayer && sequence->SequenceID == m_sequenceId &&
            actor->SequencePlayer->PlaybackSettings.PlayRate == m_written)
            manager->SetSPSequencePlayRate(m_sequenceId, m_original);
        m_sequence = {};
        m_sequenceId = -1;
        m_written = 0.0f;
    }

    void Cinematics::onDisable()
    {
        restore();
        m_media = {};
        m_videoId = -1;
    }

    void Cinematics::onTick(float)
    {
        auto* scenarios = sdk::getSystem<SDK::UScenarioPlayerManager>();
        bool hasVideo = false;
        bool hasScene = false;
        if (scenarios)
        {
            for (const auto& entry : scenarios->PlayersMap)
            {
                auto* player = entry.Value();
                if (!player || !player->bIsPlaying) continue;
                if (auto* scene = sdk::cast<SDK::UBScenarioPlayer>(player))
                    hasScene |= scene->bSequencedLoaded;
                auto* video = sdk::cast<SDK::UAScenarioPlayer>(player);
                if (!video || !m_video || video->bVideoEnded || !video->bFirstFrameReady) continue;
                auto* media = video->MediaPlayerHandle;
                if (!media) continue;
                hasVideo = true;
                if ((m_media == media && m_videoId == video->InstanceID) || !media->IsPlaying() ||
                    media->IsSeeking() || media->HasLoopSegments())
                    continue;
                // UE FTimespan uses 100 ns ticks. Let the normal end callback run.
                constexpr std::int64_t tail = 5'000'000;
                const auto end = std::bit_cast<std::int64_t>(media->GetDuration());
                if (end <= tail || std::bit_cast<std::int64_t>(media->GetTime()) >= end - tail)
                    continue;
                m_media = media;
                m_videoId = video->InstanceID;
                const bool accepted = media->Seek(std::bit_cast<SDK::FTimespan>(end - tail));
                LOG_INFO("Cinematics: video {} seek accepted {}", m_videoId, accepted);
                return;
            }
        }
        if (!hasVideo) m_media = {};
        auto* manager = hasScene ? sdk::getSystem<SDK::USPSequenceManager>() : nullptr;
        SDK::USPBScenarioSequenceTemplateControl* current = nullptr;
        if (manager)
        {
            for (const auto& entry : manager->ParallelSequenceTemplateControlMap)
            {
                auto* control = sdk::cast<SDK::USPBScenarioSequenceTemplateControl>(entry.Value());
                auto* actor = control ? control->SequencePlayerActor : nullptr;
                if (!actor || !actor->SequencePlayer || control->bIsLooping ||
                    control->QTELoopHandle > 0 ||
                    actor->SequencePlayer->Status != SDK::EMovieScenePlayerStatus::Playing)
                    continue;
                current = control;
                break;
            }
        }
        if (!(m_sequence == current) || (current && m_sequenceId != current->SequenceID)) restore();
        if (!current) return;
        const auto rate = current->SequencePlayerActor->SequencePlayer->PlaybackSettings.PlayRate;
        if (!m_sequence)
        {
            if (!(rate > 0.0f)) return;
            m_sequence = current;
            m_sequenceId = current->SequenceID;
            m_original = rate;
            LOG_INFO("Cinematics: B scene sequence {}, original rate {}", m_sequenceId, rate);
        }
        const float desired = std::clamp(m_speed.get(), 1.0f, 12.0f) * m_original;
        if (m_written == desired && rate == desired) return;
        m_written = desired;
        manager->SetSPSequencePlayRate(m_sequenceId, desired);
    }
} // namespace cheat::features
