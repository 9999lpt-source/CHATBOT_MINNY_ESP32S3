#ifndef SPEAKER_H
#define SPEAKER_H

#include <stdint.h>
#include <stddef.h>

typedef void (*SpkCallback)(const int16_t *samples, size_t count);  // Callback gọi Speaker_Task

void initSpk(SpkCallback outFrame); // Thiết lập Speaker_Task
int32_t spkGetStackHighWaterMark(); // Hàm kiểm tra sức khỏe


#endif // SPEAKER_H