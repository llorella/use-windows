#include "video_encoder.h"
#include <iostream>
#include <chrono>

VideoEncoder::VideoEncoder(const EncoderConfig& cfg) : config(cfg) {
    // ffmpeg init is global, only do it once
    static bool ffmpeg_initialized = false;
    if (!ffmpeg_initialized) {
        av_log_set_level(AV_LOG_WARNING);
        ffmpeg_initialized = true;
    }
}

VideoEncoder::~VideoEncoder() {
    if (initialized) {
        Finish();
    }
}

bool VideoEncoder::Initialize(int width, int height) {
    if (initialized) {
        return true;
    }
   
    if (!InitializeFFmpeg(width, height)) {
        std::cerr << "Failed to initialize FFmpeg\n";
        return false;
    }
   
    encoding_thread = std::thread(&VideoEncoder::EncodingThreadFunc, this);
   
    initialized = true;
    std::cout << "Video encoder initialized: " << width << "x" << height
              << " @ " << config.fps << " FPS\n";
    return true;
}

bool VideoEncoder::InitializeFFmpeg(int width, int height) {
    int ret = avformat_alloc_output_context2(&format_ctx, nullptr, nullptr,
                                             config.output_path.c_str());
    if (ret < 0 || !format_ctx) {
        char errbuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errbuf, sizeof(errbuf));
        std::cerr << "Could not create output context: " << errbuf << "\n";
        return false;
    }
   
    if (config.use_hardware) {
        // try gpu encoding first
        if (config.hw_device == "cuda") {
            codec = avcodec_find_encoder_by_name("h264_nvenc");
        } else if (config.hw_device == "qsv") {
            codec = avcodec_find_encoder_by_name("h264_qsv");
        } else if (config.hw_device == "amf") {
            codec = avcodec_find_encoder_by_name("h264_amf");
        }
    }
   
    if (!codec) {
        // fallback to cpu encoding
        codec = avcodec_find_encoder(AV_CODEC_ID_H264);
    }
   
    if (!codec) {
        std::cerr << "H.264 encoder not found\n";
        return false;
    }
   
    stream = avformat_new_stream(format_ctx, codec);
    if (!stream) {
        std::cerr << "Could not create video stream\n";
        return false;
    }
   
    stream->id = format_ctx->nb_streams - 1;
   
    codec_ctx = avcodec_alloc_context3(codec);
    if (!codec_ctx) {
        std::cerr << "Could not allocate codec context\n";
        return false;
    }
   
    codec_ctx->width = width;
    codec_ctx->height = height;
    codec_ctx->time_base = AVRational{1, config.fps};
    codec_ctx->framerate = AVRational{config.fps, 1};
    codec_ctx->gop_size = config.gop_size;
    codec_ctx->max_b_frames = 2;
    codec_ctx->pix_fmt = AV_PIX_FMT_YUV420P;
    codec_ctx->bit_rate = config.bitrate;
   
    AVDictionary* opts = nullptr;
    av_dict_set(&opts, "preset", config.preset.c_str(), 0);
    av_dict_set(&opts, "crf", std::to_string(config.crf).c_str(), 0);
    av_dict_set(&opts, "tune", "zerolatency", 0);  // reduces encoding delay
   
    if (config.use_hardware && config.hw_device == "cuda") {
        av_dict_set(&opts, "gpu", "0", 0);
        av_dict_set(&opts, "rc", "vbr", 0);
    }
   
    // mp4 needs global headers
    if (format_ctx->oformat->flags & AVFMT_GLOBALHEADER) {
        codec_ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    }
   
    ret = avcodec_open2(codec_ctx, codec, &opts);
    av_dict_free(&opts);
   
    if (ret < 0) {
        char errbuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errbuf, sizeof(errbuf));
        std::cerr << "Could not open codec: " << errbuf << "\n";
        return false;
    }
   
    ret = avcodec_parameters_from_context(stream->codecpar, codec_ctx);
    if (ret < 0) {
        std::cerr << "Could not copy codec parameters\n";
        return false;
    }
   
    stream->time_base = codec_ctx->time_base;
   
    av_frame = av_frame_alloc();
    if (!av_frame) {
        std::cerr << "Could not allocate frame\n";
        return false;
    }
   
    av_frame->format = codec_ctx->pix_fmt;
    av_frame->width = codec_ctx->width;
    av_frame->height = codec_ctx->height;
   
    ret = av_frame_get_buffer(av_frame, 0);
    if (ret < 0) {
        std::cerr << "Could not allocate frame buffer\n";
        return false;
    }
   
    packet = av_packet_alloc();
    if (!packet) {
        std::cerr << "Could not allocate packet\n";
        return false;
    }
   
    // we capture in bgra but h264 needs yuv420p
    sws_ctx = sws_getContext(
        width, height, AV_PIX_FMT_BGRA,
        width, height, AV_PIX_FMT_YUV420P,
        SWS_BILINEAR, nullptr, nullptr, nullptr
    );
   
    if (!sws_ctx) {
        std::cerr << "Could not initialize scaler\n";
        return false;
    }
   
    if (!(format_ctx->oformat->flags & AVFMT_NOFILE)) {
        ret = avio_open(&format_ctx->pb, config.output_path.c_str(),
                       AVIO_FLAG_WRITE);
        if (ret < 0) {
            char errbuf[AV_ERROR_MAX_STRING_SIZE];
            av_strerror(ret, errbuf, sizeof(errbuf));
            std::cerr << "Could not open output file: " << errbuf << "\n";
            return false;
        }
    }
   
    ret = avformat_write_header(format_ctx, nullptr);
    if (ret < 0) {
        char errbuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errbuf, sizeof(errbuf));
        std::cerr << "Error writing header: " << errbuf << "\n";
        return false;
    }
   
    return true;
}

void VideoEncoder::QueueFrame(const ScreenCapture::Frame& frame) {
    if (!initialized) {
        return;
    }
   
    {
        std::unique_lock<std::mutex> lock(queue_mutex);
       
        // drop frames if we're falling too far behind (~2 seconds at 60fps)
        if (frame_queue.size() >= 120) {
            return;
        }
       
        frame_queue.push(frame);
    }
   
    queue_cv.notify_one();
}

void VideoEncoder::EncodingThreadFunc() {
    while (encoding) {
        ScreenCapture::Frame frame;
       
        {
            std::unique_lock<std::mutex> lock(queue_mutex);
            if (frame_queue.empty()) {
                queue_cv.wait(lock, [this]{ return !frame_queue.empty() || !encoding; });
                if (!encoding && frame_queue.empty()) break;
            }
            if (!frame_queue.empty()) {
                frame = frame_queue.front();
                frame_queue.pop();
            } else {
                continue;
            }
        }
       
        ProcessFrame(frame);
    }
   
    FlushEncoder();
}

bool VideoEncoder::ProcessFrame(const ScreenCapture::Frame& frame) {
    int ret = av_frame_make_writable(av_frame);
    if (ret < 0) {
        return false;
    }
   
    const uint8_t* src_data[1] = { frame.data.data() };
    int src_linesize[1] = { static_cast<int>(frame.row_pitch) };
   
    sws_scale(sws_ctx, src_data, src_linesize, 0, frame.height,
              av_frame->data, av_frame->linesize);
   
    /*
     * use sequential frame number for pts to ensure monotonic timestamps
     * this avoids duplicate pts issues when frames are captured at irregular intervals
     */
    av_frame->pts = frame.sequential_frame;
   
    if (frame.key_frame) {
        av_frame->pict_type = AV_PICTURE_TYPE_I;
    } else {
        av_frame->pict_type = AV_PICTURE_TYPE_NONE;
    }
   
    return EncodeAVFrame(av_frame);
}

bool VideoEncoder::EncodeAVFrame(AVFrame* input_frame) {
    int ret = avcodec_send_frame(codec_ctx, input_frame);
    if (ret < 0) {
        char errbuf[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(ret, errbuf, sizeof(errbuf));
        std::cerr << "Error sending frame to encoder: " << errbuf << "\n";
        return false;
    }
   
    while (ret >= 0) {
        ret = avcodec_receive_packet(codec_ctx, packet);
       
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        } else if (ret < 0) {
            char errbuf[AV_ERROR_MAX_STRING_SIZE];
            av_strerror(ret, errbuf, sizeof(errbuf));
            std::cerr << "Error receiving packet from encoder: " << errbuf << "\n";
            return false;
        }
       
        av_packet_rescale_ts(packet, codec_ctx->time_base, stream->time_base);
        packet->stream_index = stream->index;
       
        ret = av_interleaved_write_frame(format_ctx, packet);
        if (ret < 0) {
            char errbuf[AV_ERROR_MAX_STRING_SIZE];
            av_strerror(ret, errbuf, sizeof(errbuf));
            std::cerr << "Error writing packet: " << errbuf << "\n";
            return false;
        }
       
        av_packet_unref(packet);
    }
   
    return true;
}

void VideoEncoder::FlushEncoder() {
    if (!codec_ctx) {
        return;
    }
   
    // null frame tells encoder we're done
    avcodec_send_frame(codec_ctx, nullptr);
   
    int ret = 0;
    while (ret >= 0) {
        ret = avcodec_receive_packet(codec_ctx, packet);
        if (ret == AVERROR_EOF) {
            break;
        } else if (ret < 0 && ret != AVERROR(EAGAIN)) {
            break;
        }
       
        if (ret >= 0) {
            av_packet_rescale_ts(packet, codec_ctx->time_base, stream->time_base);
            packet->stream_index = stream->index;
            av_interleaved_write_frame(format_ctx, packet);
            av_packet_unref(packet);
        }
    }
}

void VideoEncoder::Finish() {
    if (!initialized) {
        return;
    }
   
    encoding = false;
    queue_cv.notify_all();
   
    if (encoding_thread.joinable()) {
        encoding_thread.join();
    }
   
    if (format_ctx) {
        av_write_trailer(format_ctx);
    }
   
    if (sws_ctx) {
        sws_freeContext(sws_ctx);
        sws_ctx = nullptr;
    }
   
    if (av_frame) {
        av_frame_free(&av_frame);
    }
   
    if (packet) {
        av_packet_free(&packet);
    }
   
    if (codec_ctx) {
        avcodec_free_context(&codec_ctx);
    }
   
    if (format_ctx) {
        if (!(format_ctx->oformat->flags & AVFMT_NOFILE)) {
            avio_closep(&format_ctx->pb);
        }
        avformat_free_context(format_ctx);
        format_ctx = nullptr;
    }
   
    initialized = false;
   
    std::cout << "Video encoder finished\n";
}
