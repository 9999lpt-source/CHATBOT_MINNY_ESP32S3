#include "vad.h"
#include "config.h"
#include <math.h>

// ===== CÁC BIẾN NỘI BỘ ===== 
static VadState currentState = VadState::Idle;
static uint32_t processedFrames = 0;
static uint16_t currentRms = 0;

// hiệu chỉnh
static uint16_t noiseFloor = 0;                             // Nền
static uint16_t calibrationRms[vad::CALIBRATE_FRAMES] = {}; // Mảng chứa 25 khung hiệu chỉnh
static uint32_t calibrationsFrame = 0;                      // Bộ đếm khung hiệu chỉnh


static uint16_t startThreshold = 0;
static uint16_t keepThreshold = 0;

static uint32_t candidateFrames = 0;

// ===== RESET VAD =====
void vadReset()
{
    currentState = VadState::Idle;
    processedFrames = 0;
    currentRms = 0;
    noiseFloor = 0;
    calibrationsFrame = 0;
    keepThreshold = 0;
    startThreshold = 0;
    candidateFrames = 0;
}

// ===== BẮT ĐẦU NGHE (NHẤN NÚT, CHỜ NÓI) =====
void vadStartCalibration()
{
    currentState = VadState::Calibrating;
    processedFrames = 0;
    currentRms = 0; 
    noiseFloor = 0;
    calibrationsFrame = 0;
    keepThreshold = 0;
    startThreshold = 0;
    candidateFrames = 0;
}

// ===== TÍNH RMS =====
static void calculateRmsValue(const int16_t* samples, size_t count)
{
    int64_t sumSq = 0;
    for (size_t i = 0; i < count; i++)
    {
        int32_t sample = samples[i];
        sumSq += (int64_t)sample * sample;
    }

    float meanSq = (float)sumSq / (float)count;
    currentRms = (uint16_t)sqrtf(meanSq);
}

// ===== TÍNH TRUNG VỊ =====
static uint16_t calculateMedianValue()
{
    for (size_t i = 1; i < vad::CALIBRATE_FRAMES; i++)
    {
        uint16_t rms = calibrationRms[i];
        size_t j = i;
        while (j > 0 && calibrationRms[j - 1] > rms)
        {
            calibrationRms[j] = calibrationRms[j - 1];
            j--;
        }
        calibrationRms[j] = rms;
    }
    return calibrationRms[vad::CALIBRATE_FRAMES / 2];
}

// ===== HÀM TÍNH NGƯỠNG PHÁT HIỆN VÀ GIỮ NÓI =====
static void calculateThresholds()
{
    uint32_t tempsNoiseFloor = noiseFloor;

    // Tính ngưỡng phát hiện giọng nói
    uint32_t startByRatio = tempsNoiseFloor * vad::START_RATIO;
    uint32_t startByMargin = tempsNoiseFloor + vad::START_MARGIN;
    uint32_t start = startByRatio > startByMargin ? startByRatio : startByMargin;
    if (start > vad::MAX_RMS)
        start = vad::MAX_RMS;

    // Tính ngưỡng giữ giọng nói
    uint32_t keepByRatio = tempsNoiseFloor * vad::KEEP_RATIO;
    uint32_t keepByMargin = tempsNoiseFloor + vad::KEEP_MARGIN;
    uint32_t keep = keepByRatio > keepByMargin ? keepByRatio : keepByMargin;
    if (keep >= start)
        keep = start -1;

    startThreshold = (uint16_t)start;
    keepThreshold = (uint16_t)keep;

}

// ===== XỬ LÝ VAD (TÍNH RMS) =====
VadEvent vadProcessFrame(const int16_t* samples, size_t count)
{
    if (samples == nullptr || count != audio::FRAME_SAMPLES)
        return VadEvent::InvalidFrame;

    // Trạng thái chờ
    if (currentState == VadState::Idle)
        return VadEvent::None;

    // Trạng thái hiệu chỉnh
    if (currentState == VadState::Calibrating)
    {
        if (calibrationsFrame >= vad::CALIBRATE_FRAMES)
            return VadEvent::InvalidFrame;

        calculateRmsValue(samples, count);
        calibrationRms[calibrationsFrame] = currentRms;
        calibrationsFrame++;

        if (calibrationsFrame < vad::CALIBRATE_FRAMES)
            return VadEvent::None;
        
        // Tính trung vị
        noiseFloor = calculateMedianValue();

        // Tính ngưỡng bắt đầu, giữ
        calculateThresholds();

        currentState = VadState::Listening;
        return VadEvent::Calibrated;
    }

    calculateRmsValue(samples, count);
    processedFrames++;

    // Trạng thái lắng nghe
    if (currentState == VadState::Listening)
    {
        if (currentRms >= startThreshold)
        {
            currentState = VadState::Candidate;
            candidateFrames = 1;
        }
        return VadEvent::None;
    }

    // Trạng thái phát hiện giọng nói
    if (currentState == VadState::Candidate)
    {
        if (currentRms < startThreshold)
        {
            currentState = VadState::Listening;
            candidateFrames = 0;
            return VadEvent::None;
        }

        candidateFrames++;

        if (candidateFrames >= vad::CONFIRM_FRAMES)
        {
            currentState = VadState::Speaking;
            return VadEvent::SpeechStart;
        }

        return VadEvent::None;
    }

    return VadEvent::None;
}

VadStatus vadGetStatus()
{
    VadStatus result = {
        currentState,
        processedFrames,
        currentRms,
        noiseFloor,
        startThreshold,
        keepThreshold,
        candidateFrames
    };
    return result;
}