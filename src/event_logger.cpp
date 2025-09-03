#include "event_logger.h"
#include <iostream>
#include <iomanip>
#include <chrono>

EventLogger::EventLogger(const LoggerConfig& cfg, InputMonitor* monitor,
                        TimestampSync* sync)
    : config(cfg), input_monitor(monitor), timer(sync) {
    event_buffer = nlohmann::json::array();
}

EventLogger::~EventLogger() {
    Stop();
}

bool EventLogger::Start(int screen_width, int screen_height, int fps) {
    output_file.open(config.output_path, std::ios::out | std::ios::trunc);
    if (!output_file.is_open()) {
        std::cerr << "Failed to open event log file: " << config.output_path << "\n";
        return false;
    }
   
    InitializeSessionMetadata();
    session_metadata["screen_width"] = screen_width;
    session_metadata["screen_height"] = screen_height;
    session_metadata["fps"] = fps;
   
    // json structure: { session: {...}, events: [...] }
    output_file << "{\n";
    output_file << "  \"session\": "
                << session_metadata.dump(config.indent) << ",\n";
    output_file << "  \"events\": [\n";
    output_file.flush();
   
    logging_thread = std::thread(&EventLogger::LoggingThreadFunc, this);
   
    std::cout << "Event logger started: " << config.output_path << "\n";
    return true;
}

void EventLogger::InitializeSessionMetadata() {
    session_metadata = nlohmann::json::object();
   
    session_metadata["start_time"] = timer->GetSessionStartTime();
    session_metadata["performance_frequency"] = timer->GetPerformanceFrequency();
   
    SYSTEM_INFO sys_info;
    GetSystemInfo(&sys_info);
    session_metadata["processor_count"] = sys_info.dwNumberOfProcessors;
   
    OSVERSIONINFOEX os_info;
    ZeroMemory(&os_info, sizeof(OSVERSIONINFOEX));
    os_info.dwOSVersionInfoSize = sizeof(OSVERSIONINFOEX);
    if (GetVersionEx((OSVERSIONINFO*)&os_info)) {
        session_metadata["os_version"] = {
            {"major", os_info.dwMajorVersion},
            {"build", os_info.dwBuildNumber}
        };
    }
   
    session_metadata["config"] = {
        {"include_mouse_moves", config.include_mouse_moves},
        {"buffer_size", config.buffer_size}
    };
}

void EventLogger::LoggingThreadFunc() {
    while (logging) {
        InputMonitor::InputEvent event;
        bool has_event = false;
       
        while (input_monitor->GetNextEvent(event)) {
            // skip mouse moves if user doesn't want them logged
            if (!config.include_mouse_moves && event.data.contains("type") && event.data["type"] == "mouse_move") {
                continue;
            }
            
            nlohmann::json log_event = event.data;
            log_event["timestamp_ms"] = event.timestamp_ms;
            log_event["frame_number"] = event.frame_number;
            
            {
                std::lock_guard<std::mutex> lock(buffer_mutex);
                event_buffer.push_back(log_event);
                has_event = true;
            }
        }
       
        bool should_write = false;
        {
            std::lock_guard<std::mutex> lock(buffer_mutex);
            should_write = event_buffer.size() >= config.buffer_size;
        }
       
        if (should_write || (!logging && has_event)) {
            WriteBuffer();
        }
       
        if (logging) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
   
    // make sure we write any remaining events
    WriteBuffer();
}

void EventLogger::WriteBuffer() {
    nlohmann::json events_to_write;
   
    {
        std::lock_guard<std::mutex> lock(buffer_mutex);
        if (event_buffer.empty()) {
            return;
        }
        events_to_write = std::move(event_buffer);
        event_buffer = nlohmann::json::array();
    }
   
    // json array formatting - comma before all but first event
    static bool first_write = true;
    for (size_t i = 0; i < events_to_write.size(); ++i) {
        if (!first_write) {
            output_file << ",\n";
        }
        if (config.pretty_print) {
            output_file << "    " << events_to_write[i].dump(config.indent);
        } else {
            output_file << events_to_write[i].dump();
        }
        first_write = false;
    }
    output_file.flush();
}

void EventLogger::Stop() {
    if (!logging) {
        return;
    }
   
    logging = false;
   
    if (logging_thread.joinable()) {
        logging_thread.join();
    }
   
    if (output_file.is_open()) {
        output_file << "\n  ]\n}\n";
        output_file.close();
    }
   
    std::cout << "Event logger stopped\n";
}

void EventLogger::Flush() {
    WriteBuffer();
    if (output_file.is_open()) {
        output_file.flush();
    }
}
