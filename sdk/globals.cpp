#include "pch.h"

#include "sdk/globals.h"

#include "core/log.h"
#include "sdk/memory.h"

namespace sdk::globals
{
    namespace
    {

        constexpr DWORD writableProtection =
            PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        constexpr DWORD executableProtection =
            PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

        constexpr std::int32_t maxObjectElements = 0x8000000;
        constexpr std::int32_t indexProbes = 64;
        constexpr std::uint32_t nameBlockBytes = 0x20000;
        constexpr std::size_t maxVTableEntries = 0x200;
        constexpr std::size_t nativeTestWindow = 0x400;
        constexpr std::size_t outParmsTestWindow = 0x1000;

        struct Region
        {
            std::uintptr_t begin;
            std::uintptr_t end;
            DWORD protection;
        };

        const TUObjectArray* g_objects = nullptr;
        const FNameEntryAllocator* g_names = nullptr;
        std::size_t g_processEventIndex = 0;
        void* g_processEvent = nullptr;
        bool g_processEventDiagnosticsShown = false;

        std::uintptr_t rva(const void* address)
        {
            return reinterpret_cast<std::uintptr_t>(address) - imageBase();
        }

        // The protector gives every section the same name, so sections are told apart by page
        // protection.
        std::vector<Region> imageRegions()
        {
            const std::uintptr_t base = imageBase();
            std::vector<Region> regions;
            MEMORY_BASIC_INFORMATION info{};
            for (std::uintptr_t address = base;
                 VirtualQuery(reinterpret_cast<void*>(address), &info, sizeof(info)) ==
                     sizeof(info) &&
                 reinterpret_cast<std::uintptr_t>(info.AllocationBase) == base;
                 address += info.RegionSize)
            {
                if (info.State == MEM_COMMIT && !(info.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
                    regions.push_back({address, address + info.RegionSize, info.Protect});
            }
            return regions;
        }

        const Region* regionOf(const std::vector<Region>& regions, std::uintptr_t address)
        {
            const auto it =
                std::ranges::find_if(regions,
                                     [&](const Region& region)
                                     { return address >= region.begin && address < region.end; });
            return it == regions.end() ? nullptr : &*it;
        }

        template <class Match>
        std::uintptr_t scanWritable(Match&& match)
        {
            for (const Region& region : imageRegions())
            {
                if (!(region.protection & writableProtection)) continue;
                for (std::uintptr_t slot = region.begin; slot < region.end; slot += sizeof(void*))
                {
                    if (match(slot, region)) return slot;
                }
            }
            return 0;
        }

        constexpr std::int32_t chunksFor(std::int32_t elements)
        {
            return (elements + elementsPerChunk - 1) / elementsPerChunk;
        }

        // FChunkedFixedUObjectArray::PreAllocate reserves MaxElements / chunk + 1 chunks.
        bool hasObjectArrayShape(const TUObjectArray& array)
        {
            return array.Objects && array.MaxElements >= elementsPerChunk &&
                   array.MaxElements <= maxObjectElements && array.NumElements > indexProbes &&
                   array.NumElements <= array.MaxElements &&
                   array.MaxChunks >= chunksFor(array.MaxElements) &&
                   array.MaxChunks <= array.MaxElements / elementsPerChunk + 1 &&
                   array.NumChunks >= chunksFor(array.NumElements) &&
                   array.NumChunks <= array.MaxChunks;
        }

        // A live object stores its own GObjects index, which unrelated data does not repeat.
        bool indexesReadBack(const TUObjectArray& array)
        {
            const auto chunk =
                memory::read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(array.Objects));
            std::array<FUObjectItem, indexProbes> items{};
            if (!chunk || !memory::copy(*chunk, items.data(), sizeof(items))) return false;

            std::int32_t matched = 0;
            for (std::int32_t index = 0; index < indexProbes; ++index)
            {
                const auto object = reinterpret_cast<std::uintptr_t>(items[index].Object);
                if (!object) continue;
                if (memory::read<std::int32_t>(object + offsetof(UObject, InternalIndex)) != index)
                    return false;
                ++matched;
            }
            return matched > indexProbes / 2;
        }

        bool isAnsiEntry(const std::uint8_t* entry, std::string_view text)
        {
            FNameEntryHeader header{};
            std::memcpy(&header, entry, sizeof(header));
            return !header.isWide() && header.length() == text.size() &&
                   std::memcmp(entry + sizeof(header), text.data(), text.size()) == 0;
        }

        // The pool is seeded with the EName table, which starts "None", "ByteProperty".
        bool startsWithENames(const std::uint8_t* block)
        {
            constexpr std::string_view first = "None";
            constexpr std::size_t secondEntry = sizeof(FNameEntryHeader) + first.size();
            std::array<std::uint8_t, 0x20> bytes{};
            return memory::copy(
                       reinterpret_cast<std::uintptr_t>(block), bytes.data(), bytes.size()) &&
                   isAnsiEntry(bytes.data(), first) &&
                   isAnsiEntry(bytes.data() + secondEntry, "ByteProperty");
        }

        const FNameEntryAllocator* nameAllocatorAt(std::uintptr_t blocks, const Region& region)
        {
            constexpr std::size_t header = offsetof(FNameEntryAllocator, Blocks);
            if (blocks < region.begin + header) return nullptr;
            const auto* allocator = reinterpret_cast<const FNameEntryAllocator*>(blocks - header);
            const std::uint32_t current = allocator->CurrentBlock;
            if (current + 1 >= std::size(allocator->Blocks) ||
                allocator->CurrentByteCursor > nameBlockBytes ||
                blocks + (current + 2) * sizeof(void*) > region.end)
                return nullptr;

            // Blocks are allocated in order, so exactly the first CurrentBlock + 1 are set.
            for (std::uint32_t i = 0; i <= current; ++i)
            {
                if (!allocator->Blocks[i]) return nullptr;
            }
            if (allocator->Blocks[current + 1]) return nullptr;
            return startsWithENames(allocator->Blocks[0]) ? allocator : nullptr;
        }

        template <class T>
        T readCode(const std::uint8_t* code)
        {
            T value{};
            std::memcpy(&value, code, sizeof(value));
            return value;
        }

        // Matches "test [reg+FunctionFlags], flag" both as F7 /0 disp32 imm32 and as the
        // F6 /0 disp32 imm8 form compilers emit when the flag fits one byte of the field.
        bool testsFunctionFlag(const std::uint8_t* code, std::size_t size, std::uint32_t flag)
        {
            constexpr std::size_t longestForm = 10;
            const auto flagsOffset = static_cast<std::uint32_t>(offsetof(UFunction, FunctionFlags));
            std::uint32_t flagByte = 0;
            while (!((flag >> (flagByte * 8)) & 0xFF))
                ++flagByte;
            const auto flagByteValue = static_cast<std::uint8_t>(flag >> (flagByte * 8));

            for (std::size_t i = 0; i + longestForm <= size; ++i)
            {
                const std::uint8_t opcode = code[i];
                const std::uint8_t modrm = code[i + 1];
                const bool disp32Operand = (modrm & 0xF8) == 0x80 && (modrm & 0x7) != 0x4;
                if ((opcode != 0xF7 && opcode != 0xF6) || !disp32Operand) continue;

                const auto displacement = readCode<std::uint32_t>(code + i + 2);
                const bool matches =
                    opcode == 0xF7
                        ? displacement == flagsOffset &&
                              readCode<std::uint32_t>(code + i + 6) == flag
                        : displacement == flagsOffset + flagByte && code[i + 6] == flagByteValue;
                if (matches) return true;
            }
            return false;
        }

        // UObject::ProcessEvent branches on FUNC_Native first and later on FUNC_HasOutParms.
        bool isProcessEvent(std::uintptr_t function, std::size_t available)
        {
            std::vector<std::uint8_t> code(std::min(available, outParmsTestWindow));
            return memory::copy(function, code.data(), code.size()) &&
                   testsFunctionFlag(
                       code.data(), std::min(code.size(), nativeTestWindow), FUNC_Native) &&
                   testsFunctionFlag(code.data(), code.size(), FUNC_HasOutParms);
        }

        // Explains why a vtable slot did not match: whether its code is readable and which flag
        // test is missing.
        std::string describeProcessEventCandidate(std::uintptr_t function, std::size_t available)
        {
            const std::size_t size = std::min(available, outParmsTestWindow);
            std::vector<std::uint8_t> code(size);
            if (!memory::copy(function, code.data(), code.size())) return "unreadable";
            return std::format("native={} outParms={}",
                               testsFunctionFlag(
                                   code.data(), std::min(size, nativeTestWindow), FUNC_Native),
                               testsFunctionFlag(code.data(), size, FUNC_HasOutParms));
        }

    } // namespace

    bool locateObjects()
    {
        const std::uintptr_t address = scanWritable(
            [](std::uintptr_t slot, const Region& region)
            {
                if (slot + sizeof(TUObjectArray) > region.end) return false;
                const auto& array = *reinterpret_cast<const TUObjectArray*>(slot);
                return hasObjectArrayShape(array) && indexesReadBack(array);
            });
        g_objects = reinterpret_cast<const TUObjectArray*>(address);
        if (g_objects)
            LOG_INFO("GObjects at +0x{:X}, {} objects", rva(g_objects), g_objects->NumElements);
        return g_objects != nullptr;
    }

    bool locateNames()
    {
        scanWritable(
            [](std::uintptr_t slot, const Region& region)
            {
                g_names = nameAllocatorAt(slot, region);
                return g_names != nullptr;
            });
        if (g_names)
            LOG_INFO("FNamePool blocks at +0x{:X}, {} blocks",
                     rva(g_names->Blocks),
                     g_names->CurrentBlock + 1);
        return g_names != nullptr;
    }

    bool locateProcessEvent()
    {
        // GObjects[0] is a UPackage, which keeps UObject's ProcessEvent; AActor overrides it.
        const UObject* object = objectAt(0);
        if (!object)
        {
            LOG_ERROR("ProcessEvent: GObjects[0] is null");
            return false;
        }

        const std::vector<Region> regions = imageRegions();
        const auto vtable = reinterpret_cast<std::uintptr_t>(object->VTable);
        std::size_t scanned = 0;
        for (std::size_t index = 0; index < maxVTableEntries; ++index)
        {
            const std::uintptr_t function =
                memory::read<std::uintptr_t>(vtable + index * sizeof(void*)).value_or(0);
            const Region* region = regionOf(regions, function);
            if (!region || !(region->protection & executableProtection)) break;
            ++scanned;
            if (isProcessEvent(function, region->end - function))
            {
                g_processEventIndex = index;
                g_processEvent = reinterpret_cast<void*>(function);
                LOG_INFO(
                    "ProcessEvent at +0x{:X}, vtable index 0x{:X}", rva(g_processEvent), index);
                return true;
            }
        }

        // Diagnostics: a failed scan is usually a vtable layout or code-pattern mismatch, so
        // report the object and every slot examined before the loop stopped. The check is
        // retried while the engine loads, so only report the first failed scan.
        if (!g_processEventDiagnosticsShown)
        {
            g_processEventDiagnosticsShown = true;
            LOG_ERROR("ProcessEvent scan failed: GObjects[0] '{}' at {:p}, vtable {:p} (+0x{:X}), "
                      "{} executable slots scanned",
                      object->getName(),
                      static_cast<const void*>(object),
                      static_cast<const void*>(object->VTable),
                      rva(object->VTable),
                      scanned);
            for (std::size_t index = 0; index < scanned && index < 64; ++index)
            {
                const std::uintptr_t function =
                    memory::read<std::uintptr_t>(vtable + index * sizeof(void*)).value_or(0);
                const Region* region = regionOf(regions, function);
                LOG_ERROR("  vt[{}] +0x{:X} {}",
                          index,
                          rva(reinterpret_cast<const void*>(function)),
                          describeProcessEventCandidate(function, region->end - function));
            }
            if (scanned < maxVTableEntries)
            {
                const std::uintptr_t function =
                    memory::read<std::uintptr_t>(vtable + scanned * sizeof(void*)).value_or(0);
                LOG_ERROR("  vt[{}] +0x{:X} is not an executable image address (scan stop)",
                          scanned,
                          rva(reinterpret_cast<const void*>(function)));
            }
        }
        return false;
    }

    const TUObjectArray* objectArray()
    {
        return g_objects;
    }

    const FNameEntryAllocator* names()
    {
        return g_names;
    }

    void* processEvent()
    {
        return g_processEvent;
    }

    std::size_t processEventIndex()
    {
        if (!g_processEvent) throw std::logic_error("UObject::ProcessEvent was not located");
        return g_processEventIndex;
    }

} // namespace sdk::globals
