#pragma once
#include <string>
#include <queue>
#include <mutex>
#include <thread>
#include <atomic>
#include <condition_variable>
#include "screen_capture.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

class VideoEncoder {
public:
    struct EncoderConfig {
        std::string output_path;
        int fps = 60;
        int bitrate = 8000000;  // 8 mbps
        int gop_size = 60;      // keyframe interval
        std::string preset = "fast";  // ultrafast, superfast, veryfast, faster, fast, medium, slow
        int crf = 23;           // quality (0-51, lower is better)
        bool use_hardware = false;
        std::string hw_device = "";  // e.g., "cuda", "qsv", "amf"
    };
   
private:
    EncoderConfig config;
   
    AVFormatContext* format_ctx = nullptr;
    AVCodecContext* codec_ctx = nullptr;
    const AVCodec* codec = nullptr;
    AVStream* stream = nullptr;
    AVFrame* av_frame = nullptr;
    AVPacket* packet = nullptr;
    SwsContext* sws_ctx = nullptr;
   
    std::queue<ScreenCapture::Frame> frame_queue;
    std::mutex queue_mutex;
    std::condition_variable queue_cv;
    std::thread encoding_thread;
    std::atomic<bool> encoding{true};
    std::atomic<bool> initialized{false};
   
    bool InitializeFFmpeg(int width, int height);
    void EncodingThreadFunc();
    bool ProcessFrame(const ScreenCapture::Frame& frame);
    bool EncodeAVFrame(AVFrame* frame);
    void FlushEncoder();
   
public:
    VideoEncoder(const EncoderConfig& cfg);
    ~VideoEncoder();
   
    bool Initialize(int width, int height);
    void QueueFrame(const ScreenCapture::Frame& frame);
    void Finish();
   
};
