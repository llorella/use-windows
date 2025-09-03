#include "timestamp_sync.h"
#include <iomanip>
#include <sstream>

TimestampSync::TimestampSync(double target_fps) : fps(target_fps) {
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start_counter);
    start_wall_time = std::chrono::system_clock::now();
}

double TimestampSync::GetMilliseconds() const {
    LARGE_INTEGER current;
    QueryPerformanceCounter(&current);
    return ((current.QuadPart - start_counter.QuadPart) * 1000.0) / frequency.QuadPart;
}

uint64_t TimestampSync::GetFrameNumber(double ms) const {
    return static_cast<uint64_t>(ms * fps / 1000.0);
}

uint64_t TimestampSync::GetCurrentFrameNumber() const {
    return GetFrameNumber(GetMilliseconds());
}

std::string TimestampSync::GetSessionStartTime() const {
    auto time_t = std::chrono::system_clock::to_time_t(start_wall_time);
    std::stringstream ss;
    ss << std::put_time(std::gmtime(&time_t), "%Y-%m-%dT%H:%M:%S");
   
    // iso8601 needs milliseconds
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        start_wall_time.time_since_epoch()) % 1000;
    ss << "." << std::setfill('0') << std::setw(3) << ms.count() << "Z";
   
    return ss.str();
}

int64_t TimestampSync::GetPerformanceFrequency() const {
    return frequency.QuadPart;
}

double TimestampSync::GetVideoMilliseconds() const {
    return last_video_timestamp_ms.load();
}

void TimestampSync::OnFrameCaptured() {
    uint64_t frame_count = video_frame_count.fetch_add(1) + 1;
    double video_ms = (frame_count * 1000.0) / fps;
    last_video_timestamp_ms.store(video_ms);
}

uint64_t TimestampSync::GetVideoFrameNumber() const {
    return video_frame_count.load();
}
