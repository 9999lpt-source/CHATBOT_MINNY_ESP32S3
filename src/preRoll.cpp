#include "preRoll.h"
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

// ===== LẤY VỊ TRÍ KHUNG ===== 
const int16_t* preRollGetFrame(uint32_t logicalIndex)
{
    if (logicalIndex >= validFrames)
        return nullptr;

    uint32_t oldestIndex = (validFrames < preroll::FRAME_COUNT) ? 0 : writeIndex;
    uint32_t physicalIndex = (oldestIndex + logicalIndex) % preroll::FRAME_COUNT;

    return pcmBuffer[physicalIndex];
}

// ===== THÊM DỮ LIỆU VÀO BUFFER =====
bool preRollPushFrame(const int16_t* samples, size_t count)
{
    if (samples == nullptr || count != audio::FRAME_SAMPLES)
        return false;

    memcpy(pcmBuffer[writeIndex], samples, sizeof(pcmBuffer[0]));

    writeIndex = (writeIndex + 1) % preroll::FRAME_COUNT;

    if (validFrames < preroll::FRAME_COUNT)
        validFrames++;

    return true;
}

// ===== ĐỌC DỮ LIỆU TỪ BUFFER =====
uint32_t preRollGetValidFrames()
{
    return validFrames;   
}