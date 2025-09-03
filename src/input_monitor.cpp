#include "input_monitor.h"
#include <iostream>
#include <sstream>

InputMonitor* InputMonitor::instance = nullptr;

InputMonitor::InputMonitor(TimestampSync* sync) : timer(sync) {
    instance = this;
}

InputMonitor::~InputMonitor() {
    Stop();
    instance = nullptr;
}

bool InputMonitor::Start() {
    if (running) {
        return true;
    }
   
    mouse_hook = SetWindowsHookEx(
        WH_MOUSE_LL,
        LowLevelMouseProc,
        GetModuleHandle(nullptr),
        0
    );
   
    if (!mouse_hook) {
        std::cerr << "Failed to install mouse hook. Error: "
                  << GetLastError() << "\n";
        return false;
    }
   
    keyboard_hook = SetWindowsHookEx(
        WH_KEYBOARD_LL,
        LowLevelKeyboardProc,
        GetModuleHandle(nullptr),
        0
    );
   
    if (!keyboard_hook) {
        std::cerr << "Failed to install keyboard hook. Error: "
                  << GetLastError() << "\n";
        UnhookWindowsHookEx(mouse_hook);
        mouse_hook = nullptr;
        return false;
    }
   
    running = true;
    std::cout << "Input monitoring started\n";
    return true;
}

void InputMonitor::Stop() {
    if (!running) {
        return;
    }
   
    running = false;
   
    if (mouse_hook) {
        UnhookWindowsHookEx(mouse_hook);
        mouse_hook = nullptr;
    }
   
    if (keyboard_hook) {
        UnhookWindowsHookEx(keyboard_hook);
        keyboard_hook = nullptr;
    }
   
    std::cout << "Input monitoring stopped\n";
}

LRESULT CALLBACK InputMonitor::LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0 && instance && instance->running) {
        auto* info = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
        instance->ProcessMouseEvent(wParam, info);
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK InputMonitor::LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0 && instance && instance->running) {
        auto* info = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
        instance->ProcessKeyboardEvent(wParam, info);
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

void InputMonitor::ProcessMouseEvent(WPARAM wParam, MSLLHOOKSTRUCT* info) {
    // use video time not wall clock time for proper sync with recording
    double timestamp_ms = timer->GetVideoMilliseconds();
    uint64_t frame_number = timer->GetVideoFrameNumber();
   
    InputEvent event;
    event.timestamp_ms = timestamp_ms;
    event.frame_number = frame_number;
   
    nlohmann::json data;
    data["x"] = info->pt.x;
    data["y"] = info->pt.y;
   
    switch (wParam) {
        case WM_MOUSEMOVE:
            data["type"] = "mouse_move";
            break;
           
        case WM_LBUTTONDOWN:
            data["type"] = "mouse_down";
            data["button"] = "left";
            break;
           
        case WM_LBUTTONUP:
            data["type"] = "mouse_up";
            data["button"] = "left";
            break;
           
        case WM_RBUTTONDOWN:
            data["type"] = "mouse_down";
            data["button"] = "right";
            break;
           
        case WM_RBUTTONUP:
            data["type"] = "mouse_up";
            data["button"] = "right";
            break;
           
        case WM_MBUTTONDOWN:
            data["type"] = "mouse_down";
            data["button"] = "middle";
            break;
           
        case WM_MBUTTONUP:
            data["type"] = "mouse_up";
            data["button"] = "middle";
            break;
           
        case WM_MOUSEWHEEL:
            data["type"] = "mouse_wheel";
            data["delta"] = static_cast<short>(HIWORD(info->mouseData));
            break;
           
        case WM_MOUSEHWHEEL:
            data["type"] = "mouse_hwheel";
            data["delta"] = static_cast<short>(HIWORD(info->mouseData));
            break;
           
        case WM_XBUTTONDOWN:
            data["type"] = "mouse_down";
            data["button"] = (HIWORD(info->mouseData) == XBUTTON1) ? "x1" : "x2";
            break;
           
        case WM_XBUTTONUP:
            data["type"] = "mouse_up";
            data["button"] = (HIWORD(info->mouseData) == XBUTTON1) ? "x1" : "x2";
            break;
           
        default:
            std::cerr << "Unhandled mouse event: " << wParam << "\n";
            return;
    }
   
    // clicks get modifier state, moves don't need it
    if (data["type"] != "mouse_move") {
        data["modifiers"] = GetModifierState();
    }
   
    event.data = data;
   
    {
        std::lock_guard<std::mutex> lock(queue_mutex);
       
        // drop events if queue gets too big (prevent memory explosion)
        if (event_queue.size() >= 10000) {
            return;
        }
       
        event_queue.push(event);
    }
}

void InputMonitor::ProcessKeyboardEvent(WPARAM wParam, KBDLLHOOKSTRUCT* info) {
    double timestamp_ms = timer->GetVideoMilliseconds();
    uint64_t frame_number = timer->GetVideoFrameNumber();
   
    InputEvent event;
    event.timestamp_ms = timestamp_ms;
    event.frame_number = frame_number;
   
    nlohmann::json data;
    data["vk_code"] = info->vkCode;
    data["scan_code"] = info->scanCode;
    data["key"] = GetKeyName(info->vkCode);
   
    bool is_key_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    data["type"] = is_key_down ? "key_down" : "key_up";
    
    // try to get the actual character typed (handles shift, caps lock, etc)
    if (is_key_down) {
        bool shiftPressed = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        bool capsLock = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
        std::string typedChar = GetTypedCharacter(info->vkCode, info->scanCode, shiftPressed, capsLock);
        if (!typedChar.empty()) {
            data["char"] = typedChar;
        }
    }
   
    {
        std::lock_guard<std::mutex> lock(state_mutex);
        if (is_key_down) {
            pressed_keys.insert(info->vkCode);
        } else {
            pressed_keys.erase(info->vkCode);
        }
    }   
    data["extended"] = (info->flags & LLKHF_EXTENDED) != 0;
    data["injected"] = (info->flags & LLKHF_INJECTED) != 0;
    data["modifiers"] = GetModifierState();
   
    event.data = data;
    
    {
        std::lock_guard<std::mutex> lock(queue_mutex);
       
        if (event_queue.size() >= 10000) {
            return;
        }
       
        event_queue.push(event);
    }
}

std::string InputMonitor::GetKeyName(DWORD vkCode) {
    switch (vkCode) {
        case VK_BACK: return "Backspace";
        case VK_TAB: return "Tab";
        case VK_RETURN: return "Enter";
        case VK_SHIFT: return "Shift";
        case VK_CONTROL: return "Ctrl";
        case VK_MENU: return "Alt";
        case VK_PAUSE: return "Pause";
        case VK_CAPITAL: return "CapsLock";
        case VK_ESCAPE: return "Escape";
        case VK_SPACE: return "Space";
        case VK_PRIOR: return "PageUp";
        case VK_NEXT: return "PageDown";
        case VK_END: return "End";
        case VK_HOME: return "Home";
        case VK_LEFT: return "ArrowLeft";
        case VK_UP: return "ArrowUp";
        case VK_RIGHT: return "ArrowRight";
        case VK_DOWN: return "ArrowDown";
        case VK_INSERT: return "Insert";
        case VK_DELETE: return "Delete";
        case VK_LWIN: return "LWin";
        case VK_RWIN: return "RWin";
        case VK_LSHIFT: return "LShift";
        case VK_RSHIFT: return "RShift";
        case VK_LCONTROL: return "LCtrl";
        case VK_RCONTROL: return "RCtrl";
        case VK_LMENU: return "LAlt";
        case VK_RMENU: return "RAlt";
        case VK_OEM_1: return ";";
        case VK_OEM_PLUS: return "=";
        case VK_OEM_COMMA: return ",";
        case VK_OEM_MINUS: return "-";
        case VK_OEM_PERIOD: return ".";
        case VK_OEM_2: return "/";
        case VK_OEM_3: return "`";
        case VK_OEM_4: return "[";
        case VK_OEM_5: return "\\";
        case VK_OEM_6: return "]";
        case VK_OEM_7: return "'";
        case VK_NUMPAD0: return "Numpad0";
        case VK_NUMPAD1: return "Numpad1";
        case VK_NUMPAD2: return "Numpad2";
        case VK_NUMPAD3: return "Numpad3";
        case VK_NUMPAD4: return "Numpad4";
        case VK_NUMPAD5: return "Numpad5";
        case VK_NUMPAD6: return "Numpad6";
        case VK_NUMPAD7: return "Numpad7";
        case VK_NUMPAD8: return "Numpad8";
        case VK_NUMPAD9: return "Numpad9";
        case VK_MULTIPLY: return "NumpadMultiply";
        case VK_ADD: return "NumpadAdd";
        case VK_SEPARATOR: return "NumpadSeparator";
        case VK_SUBTRACT: return "NumpadSubtract";
        case VK_DECIMAL: return "NumpadDecimal";
        case VK_DIVIDE: return "NumpadDivide";
        default: {
            if (vkCode >= 0x30 && vkCode <= 0x39) {
                // numbers 0-9
                return std::string(1, static_cast<char>(vkCode));
            } else if (vkCode >= 0x41 && vkCode <= 0x5A) {
                // letters A-Z
                return std::string(1, static_cast<char>(vkCode));
            } else if (vkCode >= VK_F1 && vkCode <= VK_F24) {
                // function keys
                return "F" + std::to_string(vkCode - VK_F1 + 1);
            }
            
            // ask windows for the key name
            UINT scanCode = MapVirtualKey(vkCode, MAPVK_VK_TO_VSC);
            char keyName[64];
            if (GetKeyNameTextA(scanCode << 16, keyName, sizeof(keyName)) > 0) {
                return std::string(keyName);
            }
            
            // fallback to raw code
            return "VK_" + std::to_string(vkCode);
        }
    }
}

std::string InputMonitor::GetTypedCharacter(DWORD vkCode, DWORD scanCode, bool shiftPressed, bool capsLock) {
    BYTE keyboardState[256];
    GetKeyboardState(keyboardState);
    
    keyboardState[VK_SHIFT] = shiftPressed ? 0x80 : 0;
    keyboardState[VK_CAPITAL] = capsLock ? 0x01 : 0;
    
    WCHAR buffer[5] = {0};
    int result = ToUnicode(vkCode, scanCode, keyboardState, buffer, 4, 0);
    
    if (result > 0) {
        // convert utf-16 to utf-8
        char mbBuffer[10] = {0};
        int mbResult = WideCharToMultiByte(CP_UTF8, 0, buffer, result, mbBuffer, sizeof(mbBuffer), NULL, NULL);
        if (mbResult > 0) {
            return std::string(mbBuffer, mbResult);
        }
    }
    
    return "";
}

 nlohmann::json InputMonitor::GetModifierState() {
    nlohmann::json modifiers = nlohmann::json::array();
   
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) {
        modifiers.push_back("Shift");
    }
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) {
        modifiers.push_back("Ctrl");
    }
    if (GetAsyncKeyState(VK_MENU) & 0x8000) {
        modifiers.push_back("Alt");
    }
    if (GetAsyncKeyState(VK_LWIN) & 0x8000 || GetAsyncKeyState(VK_RWIN) & 0x8000) {
        modifiers.push_back("Win");
    }
   
    return modifiers;
}

bool InputMonitor::GetNextEvent(InputEvent& event) {
    std::lock_guard<std::mutex> lock(queue_mutex);
   
    if (event_queue.empty()) {
        return false;
    }
   
    event = event_queue.front();
    event_queue.pop();
    return true;
}

size_t InputMonitor::GetQueueSize() const {
    std::lock_guard<std::mutex> lock(queue_mutex);
    return event_queue.size();
}
