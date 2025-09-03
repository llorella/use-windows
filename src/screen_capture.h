#pragma once
#include <d3d11.h>
#include <dxgi1_2.h>
#include <memory>
#include <vector>
#include <queue>
#include <mutex>
#include <atomic>
#include "timestamp_sync.h"

class ScreenCapture {
public:
    struct Frame {
        std::vector<uint8_t> data;
        uint64_t frame_number;      // timestamp-based for event correlation
        uint64_t sequential_frame;  // sequential counter for video pts
        double timestamp_ms;
        uint32_t width;
        uint32_t height;
        uint32_t row_pitch;
        bool key_frame;
    };
   
private:
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    IDXGIOutputDuplication* duplication = nullptr;
    ID3D11Texture2D* staging_texture = nullptr;
   
    DXGI_OUTPUT_DESC output_desc;
    uint32_t capture_width = 0;
    uint32_t capture_height = 0;
   
    TimestampSync* timer;
    std::atomic<uint64_t> frame_counter{0};
   
    bool InitializeD3D11();
    bool InitializeDuplication();
    bool CreateStagingTexture();
    void CleanupD3D11();
   
public:
    ScreenCapture(TimestampSync* sync);
    ~ScreenCapture();
   
    bool Initialize();
    bool CaptureFrame(Frame& frame);
    void Shutdown();
   
    uint32_t GetWidth() const { return capture_width; }
    uint32_t GetHeight() const { return capture_height; }
};
