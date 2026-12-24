#ifndef SPEAKER_H
#define SPEAKER_H

#include <stdint.h>
#include <stddef.h>

enum class SpkEventType : uint8_t
{
    Started = 0,     // Đã gom đủ pre-buffer và bắt đầu phát ra loa
    Finished = 1,    // Đã phát hết toàn bộ PCM của lượt (sau tts_end)
    Cancelled = 2,   // Bị hủy giữa chừng (cancel / lượt mới đè)
    Overflow = 3     // Bộ đệm 256 KiB bị đầy (mạng đẩy nhanh hơn tốc độ xả)
};

struct SpkEvent
{
    int32_t turn;
    SpkEventType type;
    uint32_t underruns;   // Số lần bị hụt dữ liệu giữa chừng trong lượt
    uint32_t playedBytes; // Tổng số byte đã đẩy ra I2S
};

typedef void (*SpkCallback)(const SpkEvent &event);  // Callback gọi Speaker_Task


void initSpk(SpkCallback outFrame); // Thiết lập Speaker_Task

// Điều khiển vòng đời phát theo lượt.
bool spkBeginAudio(int32_t turn);
bool spkPushPcm(const uint8_t *data, size_t len, int32_t turn);
bool spkEndAudio(int32_t turn);
void spkCancelAudio(int32_t turn = -1);


void playTestTone(float fegHz, uint32_t durationMS);    // Hàm kiểm tra phần cứng
int32_t spkGetStackHighWaterMark();                     // Hàm kiểm tra sức khỏe


#endif // SPEAKER_H