#pragma once
#include <windows.h>
#include <chrono>
#include <string>
#include <mutex>
#include <atomic>

class TimestampSync {
private:
    LARGE_INTEGER frequency;
    LARGE_INTEGER start_counter;
    std::chrono::system_clock::time_point start_wall_time;
    double fps;
    mutable std::mutex mutex;
    
    std::atomic<uint64_t> video_frame_count{0};
    std::atomic<double> last_video_timestamp_ms{0.0};
   
public:
    TimestampSync(double target_fps = 60.0);
   
    double GetMilliseconds() const;  // wall clock time
    double GetVideoMilliseconds() const;  // based on captured frames
    
    void OnFrameCaptured();
    uint64_t GetVideoFrameNumber() const;
   
    uint64_t GetFrameNumber(double ms) const;
    uint64_t GetCurrentFrameNumber() const;
   
    std::string GetSessionStartTime() const;
    int64_t GetPerformanceFrequency() const;
};
