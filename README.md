# Screen Recorder with Event Capture

Records your screen while capturing mouse and keyboard events synchronized to video frames. Built for Windows using Desktop Duplication API and low-level input hooks.

## Quick Start

1. Open PowerShell as Administrator
2. Navigate to the `bin/` directory
3. Run `.\ScreenRecorder.exe`
4. Press `Ctrl+C` to stop recording
5. Open `ui/index.html` in a browser
6. Load the video and JSON files from `output/`

## Directory Structure

```
bin/                # Executable and dependencies
├── ScreenRecorder.exe
├── avcodec-61.dll  # FFmpeg libraries
├── avformat-61.dll
├── avutil-59.dll
├── swresample-5.dll
└── swscale-8.dll

output/             # Created at runtime (root level)
├── recording_*.mp4
└── events_*.json

src/                # C++ implementation
├── main.cpp        # Entry point
├── screen_capture.* # Desktop duplication
├── input_monitor.*  # Mouse/keyboard hooks
├── video_encoder.*  # FFmpeg H.264 encoding
├── event_logger.*   # JSON event recording
└── timestamp_sync.* # Frame synchronization

ui/                 # Playback validator
├── index.html
└── validator.js
```

## Requirements

- Windows 10 or 11
- Administrator privileges (required for input monitoring)
- Visual C++ Runtime (usually pre-installed)


## How It Works

The recorder runs three components in parallel:

1. **Screen capture** - Uses Windows Desktop Duplication API to capture frames at 60 FPS
2. **Input monitoring** - Low-level hooks capture all mouse and keyboard events
3. **Synchronization** - Events are timestamped relative to video frames for precise playback

Events include mouse position, clicks, and keystrokes with modifier states. The validator overlays these events on the video playback to verify recording accuracy.

## Technical Notes

- Video encoding uses FFmpeg's H.264 codec at 8 Mbps
- Events are buffered and written in batches for efficiency
- Timestamps use Windows performance counters for sub-millisecond accuracy
- The validator handles events that occur between video frames

## Limitations

- Windows only (uses Win32 APIs)
- Requires admin rights (low-level hooks need elevated permissions)
- Single monitor support (captures primary display)
- No audio recording
