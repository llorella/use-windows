#include "screen_capture.h"
#include <iostream>
#include <chrono>


ScreenCapture::ScreenCapture(TimestampSync* sync) : timer(sync) {
}

ScreenCapture::~ScreenCapture() {
    Shutdown();
}

bool ScreenCapture::Initialize() {
    if (!InitializeD3D11()) return false;
    if (!InitializeDuplication()) return false;
    if (!CreateStagingTexture()) return false;
    return true;
}

bool ScreenCapture::InitializeD3D11() {
    D3D_FEATURE_LEVEL feature_levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };
   
    D3D_FEATURE_LEVEL feature_level;
    UINT flags = 0;
   
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
   
    HRESULT hr = D3D11CreateDevice(
        nullptr,                    // default adapter
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        flags,
        feature_levels,
        ARRAYSIZE(feature_levels),
        D3D11_SDK_VERSION,
        &device,
        &feature_level,
        &context
    );
   
    if (FAILED(hr)) {
        std::cerr << "D3D11CreateDevice failed: 0x" << std::hex << hr << "\n";
        return false;
    }
   
    return true;
}

bool ScreenCapture::InitializeDuplication() {
    IDXGIDevice* dxgi_device = nullptr;
    HRESULT hr = device->QueryInterface(__uuidof(IDXGIDevice),
                                        reinterpret_cast<void**>(&dxgi_device));
    if (FAILED(hr)) {
        return false;
    }
   
    IDXGIAdapter* adapter = nullptr;
    hr = dxgi_device->GetAdapter(&adapter);
    dxgi_device->Release();
    if (FAILED(hr)) {
        return false;
    }
   
    IDXGIOutput* output = nullptr;
    hr = adapter->EnumOutputs(0, &output);  // primary monitor
    adapter->Release();
    if (FAILED(hr)) {
        return false;
    }
   
    output->GetDesc(&output_desc);
    capture_width = output_desc.DesktopCoordinates.right -
                   output_desc.DesktopCoordinates.left;
    capture_height = output_desc.DesktopCoordinates.bottom -
                    output_desc.DesktopCoordinates.top;
   
    // need output1 interface for desktop duplication api
    IDXGIOutput1* output1 = nullptr;
    hr = output->QueryInterface(__uuidof(IDXGIOutput1),
                               reinterpret_cast<void**>(&output1));
    output->Release();
    if (FAILED(hr)) {
        return false;
    }
   
    hr = output1->DuplicateOutput(device, &duplication);
    output1->Release();
   
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE) {
            std::cerr << "Desktop Duplication not available. ";
        } else {
            std::cerr << "DuplicateOutput failed: 0x" << std::hex << hr << "\n";
        }
        return false;
    }
   
    return true;
}

bool ScreenCapture::CreateStagingTexture() {
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = capture_width;
    desc.Height = capture_height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
   
    HRESULT hr = device->CreateTexture2D(&desc, nullptr, &staging_texture);
    if (FAILED(hr)) {
        std::cerr << "CreateTexture2D failed: 0x" << std::hex << hr << "\n";
        return false;
    }
   
    return true;
}

bool ScreenCapture::CaptureFrame(Frame& frame) {
    DXGI_OUTDUPL_FRAME_INFO frame_info;
    IDXGIResource* desktop_resource = nullptr;
   
    HRESULT hr = duplication->AcquireNextFrame(
        100,  // timeout ms
        &frame_info,
        &desktop_resource
    );
   
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        // no new frame yet, this is normal
        return false;
    }
   
    if (FAILED(hr)) {
        if (hr == DXGI_ERROR_ACCESS_LOST) {
            std::cerr << "Desktop Duplication access lost. Reinitializing...\n";
            InitializeDuplication();
        }
        return false;
    }
   
    // update timer's frame count for timestamp calculation
    timer->OnFrameCaptured();
    
    /*
     * we use two different frame numbers:
     * - frame_number: based on video time for event sync
     * - sequential_frame: incremental counter for video pts
     */
    double timestamp_ms = timer->GetVideoMilliseconds();
    uint64_t frame_number = timer->GetVideoFrameNumber();
    uint64_t sequential_frame = frame_counter.load();
   
    ID3D11Texture2D* desktop_texture = nullptr;
    hr = desktop_resource->QueryInterface(__uuidof(ID3D11Texture2D),
                                         reinterpret_cast<void**>(&desktop_texture));
    desktop_resource->Release();
   
    if (FAILED(hr)) {
        duplication->ReleaseFrame();
        return false;
    }
   
    context->CopyResource(staging_texture, desktop_texture);
    desktop_texture->Release();
   
    D3D11_MAPPED_SUBRESOURCE mapped;
    hr = context->Map(staging_texture, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        duplication->ReleaseFrame();
        return false;
    }
   
    frame.width = capture_width;
    frame.height = capture_height;
    frame.row_pitch = mapped.RowPitch;
    frame.timestamp_ms = timestamp_ms;
    frame.frame_number = frame_number;
    frame.sequential_frame = sequential_frame;
    frame.key_frame = (sequential_frame % 60) == 0; // keyframe every second at 60fps
   
    size_t data_size = mapped.RowPitch * capture_height;
    frame.data.resize(data_size);
    memcpy(frame.data.data(), mapped.pData, data_size);
   
    context->Unmap(staging_texture, 0);
    duplication->ReleaseFrame();
   
    frame_counter++;
    return true;
}

void ScreenCapture::Shutdown() {
    if (staging_texture) {
        staging_texture->Release();
        staging_texture = nullptr;
    }
   
    if (duplication) {
        duplication->Release();
        duplication = nullptr;
    }
   
    CleanupD3D11();
}

void ScreenCapture::CleanupD3D11() {
    if (context) {
        context->Release();
        context = nullptr;
    }
   
    if (device) {
        device->Release();
        device = nullptr;
    }
}
