#include <iostream>
#include <memory>
#include <thread>
#include <atomic>
#include <csignal>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <filesystem>

#include "timestamp_sync.h"
#include "screen_capture.h"
#include "input_monitor.h"
#include "video_encoder.h"
#include "event_logger.h"

// ctrl+c sets this to false to stop recording
std::atomic<bool> g_recording{true};

void SignalHandler(int signal) {
    if (signal == SIGINT) {
        std::cout << "\nReceived interrupt signal. Stopping recording...\n";
        g_recording = false;
    }
}

std::string GenerateFilename(const std::string& prefix, const std::string& extension) {
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    std::stringstream ss;
    ss << prefix << "_";
    ss << std::put_time(std::localtime(&time_t), "%Y%m%d_%H%M%S");
    ss << extension;
    return ss.str();
}

void CaptureLoop(ScreenCapture* capture, VideoEncoder* encoder) {
    ScreenCapture::Frame frame;

    while (g_recording) {
        if (capture->CaptureFrame(frame)) {
            encoder->QueueFrame(frame);
        }
        // tiny sleep so we don't burn cpu waiting for frames
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

int main(int argc, char* argv[]) {
    std::cout << "==============================================\n";
    std::cout << "  Screen recorder and mouse/keyboard tracker\n";
    std::cout << "==============================================\n\n";
   
    std::signal(SIGINT, SignalHandler);
   
    std::filesystem::create_directories("../output");
   
    std::string video_filename = GenerateFilename("../output/recording", ".mp4");
    std::string events_filename = GenerateFilename("../output/events", ".json");
   
    const int TARGET_FPS = 60;
   
    try {
        std::cout << "Initializing timestamp synchronization...\n";
        TimestampSync timer(TARGET_FPS);

        std::cout << "Initializing screen capture...\n";
        ScreenCapture capture(&timer);
        if (!capture.Initialize()) {
            std::cerr << "ERROR: Failed to initialize screen capture\n";
            return 1;
        }

        std::cout << "Initializing input monitoring...\n";
        InputMonitor monitor(&timer);
        if (!monitor.Start()) {
            std::cerr << "ERROR: Failed to start input monitoring\n";
            return 1;
        }


        EventLogger::LoggerConfig logger_config;
        logger_config.output_path = events_filename;
        EventLogger event_logger(logger_config, &monitor, &timer);
        if (!event_logger.Start(capture.GetWidth(), capture.GetHeight(), TARGET_FPS)) {
            std::cerr << "ERROR: Failed to start event logger\n";
            return 1;
        }

        std::cout << "Initializing video encoder...\n";
        VideoEncoder::EncoderConfig encoder_config;
        encoder_config.output_path = video_filename;
        encoder_config.fps = TARGET_FPS;
        encoder_config.bitrate = 8000000;  // 8 mbps - good balance of quality/size
        encoder_config.preset = "fast";
        VideoEncoder encoder(encoder_config);
        if (!encoder.Initialize(capture.GetWidth(), capture.GetHeight())) {
            std::cerr << "ERROR: Failed to initialize video encoder\n";
            return 1;
        }

        std::thread capture_thread(CaptureLoop, &capture, &encoder);

        /*
         * pump windows messages for the hooks to work properly
         * this loop runs until ctrl+c is pressed
         */
        MSG msg;
        while (g_recording) {
            while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        monitor.Stop();
        event_logger.Stop();
        encoder.Finish();
        capture_thread.join();

        std::cout << "\nRecording completed successfully!\n";

    } catch (const std::exception& e) {
        std::cerr << "ERROR: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
