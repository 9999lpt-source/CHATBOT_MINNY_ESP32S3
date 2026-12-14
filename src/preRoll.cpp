#include "vad.h"
#include "config.h"
#include <string.h>

// ===== CÁC BIẾN NỘI BỘ =====
static int16_t pcmBuffer[preroll::FRAME_COUNT][audio::FRAME_SAMPLES];

static uint32_t writeIndex = 0;
static uint32_t validFrames = 0;

// ===== RESET =====
void preRollReset()
{
    writeIndex = 0;
    validFrames = 0;
}

// ===== THÊM DỮ LIỆU VÀO BUFFER =====
bool preRollPushFrame(const int16_t* samples, size_t count)
{
    if (samples == nullptr || count != audio::FRAME_SAMPLES)
        return false;

    size_t bytes = audio::FRAME_SAMPLES * sizeof(int16_t);
    memcpy(pcmBuffer[writeIndex], samples, bytes);

    writeIndex = (writeIndex + 1) % preroll::FRAME_COUNT;
    if (validFrames < preroll::FRAME_COUNT)
        validFrames++;

    return;
}

// ===== ĐỌC DỮ LIỆU TỪ BUFFER =====
uint32_t preRollGetValidFrames()
{
    return validFrames;   
}