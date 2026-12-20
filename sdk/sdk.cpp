#include "pch.h"

#include "sdk/sdk.h"

#include "core/log.h"
#include "sdk/globals.h"

namespace sdk
{
    namespace
    {

        constexpr std::int32_t primaryActorTickOffset = 0x28;

        bool g_layoutDiagnosticsShown = false;

        bool fail(std::string_view reason)
        {
            LOG_ERROR("SDK check failed: {}", reason);
            return false;
        }

        bool validateLayout()
        {
            try
            {
                const UObject* package = objectAt(0);
                if (!package) return fail("GObjects[0] is null");
                if (const std::string name = package->getName(); name != "CoreUObject")
                    return fail(std::format("GObjects[0] is named '{}' (name index {}), expected "
                                            "CoreUObject (FNamePool entry layout)",
                                            name,
                                            package->NamePrivate.ComparisonIndex));

                UObject* objectClass = objectAt(1);
                if (!objectClass || objectClass->getPath() != "CoreUObject.Object")
                    return fail("GObjects[1] is not CoreUObject.Object (UObject layout)");

                const UClass* actor = findClass("Engine.Actor");
                if (!actor) return fail("Engine.Actor not found");
                if (actor->SuperStruct != objectClass)
                    return fail("Actor super is not Object (UStruct::SuperStruct)");

                const FProperty* primaryActorTick = actor->findProperty("PrimaryActorTick");
                if (!primaryActorTick || primaryActorTick->Offset != primaryActorTickOffset)
                {
                    // Diagnostics for a layout mismatch: show what the class really holds so the
                    // dump can be checked against the running build. The check is retried while
                    // the engine loads, so only report the first mismatch.
                    if (!g_layoutDiagnosticsShown)
                    {
                        g_layoutDiagnosticsShown = true;
                        LOG_ERROR("Engine.Actor at {:p}: SuperStruct {:p}, Children {:p}, "
                                  "ChildProperties {:p}, PropertiesSize {:#x}",
                                  static_cast<const void*>(actor),
                                  static_cast<const void*>(actor->SuperStruct),
                                  static_cast<const void*>(actor->Children),
                                  static_cast<const void*>(actor->ChildProperties),
                                  actor->PropertiesSize);
                        int shown = 0;
                        for (const FField* field = actor->ChildProperties;
                             field && shown < 64;
                             field = field->Next, ++shown)
                        {
                            const auto* property = static_cast<const FProperty*>(field);
                            LOG_ERROR("  field[{}] '{}' class '{}' offset {:#x} (ptr {:p})",
                                      shown,
                                      field->getName(),
                                      field->getClassName(),
                                      property->Offset,
                                      static_cast<const void*>(field));
                        }
                        if (primaryActorTick)
                            LOG_ERROR("PrimaryActorTick found with Offset {:#x} (expected {:#x})",
                                      primaryActorTick->Offset,
                                      primaryActorTickOffset);
                        else
                            LOG_ERROR("PrimaryActorTick not found in the Engine.Actor "
                                      "ChildProperties chain ({} fields shown)",
                                      shown);
                    }
                    return fail("Actor.PrimaryActorTick mismatch (UStruct::ChildProperties / "
                                "FProperty::Offset)");
                }

                const UFunction* getLocation = actor->findFunction("K2_GetActorLocation");
                if (!getLocation)
                    return fail("Actor.K2_GetActorLocation not found (UStruct::Children)");
                if (!(getLocation->FunctionFlags & FUNC_Native))
                    return fail("K2_GetActorLocation is not native (UFunction::FunctionFlags)");

                return true;
            }
            catch (const std::exception& e)
            {
                return fail(e.what());
            }
        }

        bool locateAndValidate()
        {
            try
            {
                LOG_INFO("Image base 0x{:X}", imageBase());
                if (!globals::locateObjects()) return fail("GObjects not found");
                if (!globals::locateNames()) return fail("FNamePool not found");
                if (!validateLayout()) return false;
                if (!globals::locateProcessEvent())
                    return fail("ProcessEvent not found in the UObject vtable");
                if (!globals::bindGeneratedSdk())
                    return fail("the generated SDK in cppsdk does not read GObjects");
                const SDK::UEngine* engine = SDK::UEngine::GetEngine();
                if (!engine) return fail("no Engine instance");
                LOG_INFO("Engine is {}", engine->GetFullName());
                LOG_INFO("SDK ready ({} objects)", objectCount());
                return true;
            }
            catch (const std::exception& e)
            {
                return fail(e.what());
            }
        }

        bool runGuarded(bool (*check)())
        {
            __try
            {
                return check();
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

    } // namespace

    bool initialize()
    {
        if (runGuarded(&locateAndValidate)) return true;
        LOG_ERROR("SDK disabled: engine globals or layouts do not match this game build");
        return false;
    }

} // namespace sdk
