#include "pch.h"

#include "core/config/hotkey.h"

namespace core
{
    namespace
    {

        std::mutex g_mutex;
        std::vector<HotkeyField*> g_fields;
        HotkeyField* g_capture = nullptr;

        bool isDown(int vk)
        {
            return (GetKeyState(vk) & 0x8000) != 0;
        }

        bool isModifier(int vk)
        {
            switch (vk)
            {
            case VK_CONTROL:
            case VK_LCONTROL:
            case VK_RCONTROL:
            case VK_SHIFT:
            case VK_LSHIFT:
            case VK_RSHIFT:
            case VK_MENU:
            case VK_LMENU:
            case VK_RMENU:
            case VK_LWIN:
            case VK_RWIN:
                return true;
            default:
                return false;
            }
        }

        // These share scan codes with the numpad; MapVirtualKey does not report their E0 prefix,
        // so without the extended flag Insert would be named "Num 0".
        bool isExtendedKey(int vk)
        {
            switch (vk)
            {
            case VK_INSERT:
            case VK_DELETE:
            case VK_HOME:
            case VK_END:
            case VK_PRIOR:
            case VK_NEXT:
            case VK_LEFT:
            case VK_RIGHT:
            case VK_UP:
            case VK_DOWN:
            case VK_DIVIDE:
            case VK_NUMLOCK:
            case VK_RCONTROL:
            case VK_RMENU:
            case VK_SNAPSHOT:
                return true;
            default:
                return false;
            }
        }

        std::string keyName(int vk)
        {
            switch (vk)
            {
            case VK_MBUTTON:
                return "鼠标 3";
            case VK_XBUTTON1:
                return "鼠标 4";
            case VK_XBUTTON2:
                return "鼠标 5";
            default:
                break;
            }

            const UINT scanCode = MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC_EX);
            LONG lParam = static_cast<LONG>((scanCode & 0xFF) << 16);
            if ((scanCode & 0xFF00) == 0xE000 || isExtendedKey(vk)) lParam |= 1 << 24;

            wchar_t name[64]{};
            const int length = GetKeyNameTextW(lParam, name, static_cast<int>(std::size(name)));
            if (length <= 0) return std::format("0x{:02X}", vk);

            char utf8[192]{};
            WideCharToMultiByte(CP_UTF8,
                                0,
                                name,
                                length,
                                utf8,
                                static_cast<int>(sizeof(utf8)) - 1,
                                nullptr,
                                nullptr);
            return utf8;
        }

    } // namespace

    std::string Hotkey::toString() const
    {
        if (empty()) return "无";
        std::string result;
        if (ctrl) result += "Ctrl+";
        if (shift) result += "Shift+";
        if (alt) result += "Alt+";
        return result + keyName(vk);
    }

    HotkeyField::HotkeyField(std::string path, Hotkey defaultKey, std::function<void()> onPressed)
        : m_key(std::move(path), defaultKey)
        , m_onPressed(std::move(onPressed))
    {
        std::scoped_lock lock(g_mutex);
        g_fields.push_back(this);
    }

    HotkeyField::~HotkeyField()
    {
        std::scoped_lock lock(g_mutex);
        std::erase(g_fields, this);
        if (g_capture == this) g_capture = nullptr;
    }

    bool dispatchKeyDown(int vk)
    {
        const Hotkey pressed{vk, isDown(VK_CONTROL), isDown(VK_SHIFT), isDown(VK_MENU)};
        std::vector<std::function<void()>> callbacks;
        {
            std::scoped_lock lock(g_mutex);
            if (g_capture)
            {
                if (isModifier(vk)) return true;
                if (vk == VK_BACK || vk == VK_DELETE)
                    g_capture->m_key.set({});
                else if (vk != VK_ESCAPE)
                    g_capture->m_key.set(pressed);
                g_capture = nullptr;
                return true;
            }

            for (HotkeyField* field : g_fields)
            {
                if (field->m_onPressed && !pressed.empty() && field->m_key.get() == pressed)
                    callbacks.push_back(field->m_onPressed);
            }
        }

        for (const auto& callback : callbacks)
            callback();
        return false;
    }

    void beginHotkeyCapture(HotkeyField& field)
    {
        std::scoped_lock lock(g_mutex);
        g_capture = &field;
    }

    void cancelHotkeyCapture()
    {
        std::scoped_lock lock(g_mutex);
        g_capture = nullptr;
    }

    bool isCapturingHotkey(const HotkeyField& field)
    {
        std::scoped_lock lock(g_mutex);
        return g_capture == &field;
    }

} // namespace core
