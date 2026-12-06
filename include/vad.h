#ifndef VAD_H
#define VAD_H

#include <stdint.h>
#include <stddef.h>

// Trạng thái Vad
enum class VadState : uint8_t
{
    Idle,       // Chờ nhấn nút
    Calibrating,// Hiệu chỉnh nền
    Listening,  // Chờ nói
    Candidate,  // Có tín hiệu, xác minh đang nói
    Speaking    // Đang nói
};

// Sự kiện vad
enum class VadEvent : uint8_t
{
    None,           // Không có sự kiện
    SpeechStart,    // Bắt dầu nói
    SpeechEnd,      // Kết thúc lời nói hợp lệ
    NoSpeech,       // Chờ nhưng không nói
    MaxDuration,    // Đạt giới hạn nói tối đa
    Rejected,       // Tiếng nói không đạt điều kiện
    InvalidFrame,   // Khung âm thanh không đúng
    Calibrated,          // Hiệu chỉnh hoàn tất
};

// Cấu trúc vad
struct VadStatus
{
    VadState state;
    uint32_t framesProcessed;
    uint16_t rms;
    uint16_t noiseFloor;
    uint32_t calibrationFrames;
    uint16_t startThreshold;
    uint16_t keepThreshold;
};

void vadReset();                                               // Reset vad
void vadStartCalibration();                                    // Bắt đầu phiên nói mới
VadEvent vadProcessFrame(const int16_t* samples, size_t count);// Xử lý 1 khung, trả về sự kiện
VadStatus vadGetStatus();                                      // Lấy bản sao trạng thái hiện tại

#endif // VAD_H