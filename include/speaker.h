#ifndef SPEAKER_H
#define SPEAKER_H

#include <stdint.h>
#include <stddef.h>

typedef void (*SpkCallback)(uint16_t gainVolume);  // Callback gọi Speaker_Task

void initSpk(SpkCallback outFrame); // Thiết lập Speaker_Task

void playTestTone(float fegHz, uint32_t durationMS);

int32_t spkGetStackHighWaterMark(); // Hàm kiểm tra sức khỏe


#endif // SPEAKER_H