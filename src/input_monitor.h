#pragma once
#include <windows.h>
#include <queue>
#include <mutex>
#include <atomic>
#include <string>
#include <unordered_set>
#include "timestamp_sync.h"

#include <nlohmann/json.hpp>

class InputMonitor {
public:
    struct InputEvent {
        double timestamp_ms;
        uint64_t frame_number;
        nlohmann::json data;
    };
   
private:
    static InputMonitor* instance;  
    TimestampSync* timer;
   
    HHOOK mouse_hook = nullptr;
    HHOOK keyboard_hook = nullptr;
   
    std::queue<InputEvent> event_queue;
    mutable std::mutex queue_mutex;
    std::atomic<bool> running{false};
   
    std::unordered_set<int> pressed_keys;
    std::mutex state_mutex;
   
    static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    
    void ProcessMouseEvent(WPARAM wParam, MSLLHOOKSTRUCT* info);
    void ProcessKeyboardEvent(WPARAM wParam, KBDLLHOOKSTRUCT* info);
   
    std::string GetKeyName(DWORD vkCode);
    std::string GetTypedCharacter(DWORD vkCode, DWORD scanCode, bool shiftPressed, bool capsLock);
    nlohmann::json GetModifierState();
   
public:
    InputMonitor(TimestampSync* sync);
    ~InputMonitor();
   
    bool Start();
    void Stop();
   
    bool GetNextEvent(InputEvent& event);
    size_t GetQueueSize() const;
};
