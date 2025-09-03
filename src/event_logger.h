#pragma once
#include <string>
#include <fstream>
#include <thread>
#include <atomic>
#include <queue>
#include <mutex>
#include <condition_variable>
#include "input_monitor.h"
#include "timestamp_sync.h"

#include <nlohmann/json.hpp>

class EventLogger {
public:
    struct LoggerConfig {
        std::string output_path;
        bool pretty_print = true;
        int indent = 2;
        size_t buffer_size = 1000;  // events to buffer before writing
        bool include_mouse_moves = true;  // can exclude to reduce file size
    };
   
private:
    LoggerConfig config;
    InputMonitor* input_monitor;
    TimestampSync* timer;
   
    std::ofstream output_file;
   
    nlohmann::json event_buffer;
    std::mutex buffer_mutex;
   
    std::thread logging_thread;
    std::atomic<bool> logging{true};
    std::condition_variable buffer_cv;
   
    nlohmann::json session_metadata;
   
    void LoggingThreadFunc();
    void WriteBuffer();
    void InitializeSessionMetadata();
   
public:
    EventLogger(const LoggerConfig& cfg, InputMonitor* monitor, TimestampSync* sync);
    ~EventLogger();
   
    bool Start(int screen_width, int screen_height, int fps);
    void Stop();
    void Flush();
};
