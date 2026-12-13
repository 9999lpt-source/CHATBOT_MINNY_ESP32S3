#ifndef VAD_H
#define VAD_H

#include <stdint.h>
#include <stddef.h>

// Trạng thái Vad
enum class VadState : uint8_t
{
    Idle,       // 0. Chờ nhấn nút
    Calibrating,// 1. Hiệu chỉnh nền
    Listening,  // 2. Chờ nói
    Candidate,  // 3. Có tín hiệu, xác minh đang nói
    Speaking    // 4. Đang nói
};

// Sự kiện vad
enum class VadEvent : uint8_t
{
    None,               // 0. Không có sự kiện
    SpeechStart,        // 1. Bắt dầu nói
    SpeechEnd,          // 2. Kết thúc lời nói hợp lệ
    NoSpeech,           // 3. Chờ nhưng không nói
    MaxDuration,        // 4. Đạt giới hạn nói tối đa
    Rejected,           // 5. Tiếng nói không đạt điều kiện
    InvalidFrame,       // 6. Khung âm thanh không đúng
    Calibrated,         // 7. Hiệu chỉnh hoàn tất
    HasNewBackground    // 8. Có nền động mới
};

// Cấu trúc vad
struct VadStatus
{
    VadState state;
    uint32_t framesProcessed;
    uint16_t rms;
    uint16_t noiseFloor;
    uint16_t startThreshold;
    uint16_t keepThreshold;
    uint16_t backgroundNoise;
    uint32_t keepFrames;
    uint32_t silenceFrames;
    uint32_t voicedFrames;
    uint32_t speechFrames;
};

void vadReset();                                               // Reset vad
void vadStartCalibration();                                    // Bắt đầu phiên nói mới
VadEvent vadProcessFrame(const int16_t* samples, size_t count);// Xử lý 1 khung, trả về sự kiện
VadStatus vadGetStatus();                                      // Lấy bản sao trạng thái hiện tại

#endif // VAD_H