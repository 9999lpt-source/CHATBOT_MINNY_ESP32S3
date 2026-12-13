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

// Nền động sau hiệu chỉnh
static uint16_t backgroundRms[vad::CALIBRATE_FRAMES] = {};  // Mảng chứ 25 khung nền động
static uint32_t backgroundFrames = 0;                       // Bộ đếm mẫu nền động
static uint16_t backgroundNoise = 0;                        // Trung vị nền động

// Bộ đếm im lặng
static uint32_t silenceFrames = 0;  // Số khung im lặng
static uint32_t keepFrames = 0;     // Bộ đếm quay lại tiếp tục nói sau khi xác nhận im lặng

// Số khung hợp lệ trong lượt
static uint32_t voicedFrames = 0;

// Số khung tối da trong 1 lượt
static uint32_t speechFrames = 0;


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
    backgroundFrames = 0; 
    backgroundNoise = 0;
    silenceFrames = 0;
    keepFrames = 0;
    voicedFrames = 0;
    speechFrames = 0;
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
    backgroundFrames = 0; 
    backgroundNoise = 0;
    silenceFrames = 0;
    keepFrames = 0;
    voicedFrames = 0;
    speechFrames = 0;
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
static uint16_t calculateMedianValue(uint16_t *array, uint32_t count)
{
    for (size_t i = 1; i < count; i++)
    {
        uint16_t rms = array[i];
        size_t j = i;
        while (j > 0 && array[j - 1] > rms)
        {
            array[j] = array[j - 1];
            j--;
        }
        array[j] = rms;
    }
    return array[count / 2];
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

// ===== THU THẬP NỀN ĐÔNG =====
static VadEvent collectBackgroundRms()
{
    if (currentState != VadState::Listening)
        return VadEvent::None;
    
    if (currentRms >= startThreshold)
        return VadEvent::None;
    
    if (backgroundFrames >= vad::CALIBRATE_FRAMES)
        return VadEvent::None;
        
    backgroundRms[backgroundFrames] = currentRms;
    backgroundFrames++;

    if (backgroundFrames < vad::CALIBRATE_FRAMES)
        return VadEvent::None;

    backgroundNoise = calculateMedianValue(backgroundRms, vad::CALIBRATE_FRAMES);
    backgroundFrames = 0;
    return VadEvent::HasNewBackground;
}

// ===== CẬP NHẬT NỀN ĐỘNG =====
static void updateNoiseFloor(VadEvent background)
{
    if (currentState != VadState::Listening)
        return;

    if (background != VadEvent::HasNewBackground)
        return;

    // ép kiểu trước khi trừ
    int32_t currentBackground = static_cast<int32_t>(backgroundNoise);
    int32_t currentNoiseFloor = static_cast<int32_t>(noiseFloor);
    
    int32_t delta = currentBackground - currentNoiseFloor;
    int32_t step = delta / vad::NOISE_SMOOTH_DIVISOR;

    // giới hạn mức thay đổi nền động
    if (step < -vad::NOISE_MAX_STEP)
        step = -vad::NOISE_MAX_STEP;
    else if (step > vad::NOISE_MAX_STEP)
        step = vad::NOISE_MAX_STEP;
    else if (step == 0)
        return;

    noiseFloor = noiseFloor + step;
    calculateThresholds();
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
        noiseFloor = calculateMedianValue(calibrationRms, vad::CALIBRATE_FRAMES);

        // Tính ngưỡng bắt đầu, giữ
        calculateThresholds();

        currentState = VadState::Listening;
        return VadEvent::Calibrated;
    }

    calculateRmsValue(samples, count);
    processedFrames++;

    // Kiểm tra quá thời gian chờ nói
    if (currentState == VadState::Listening || currentState == VadState::Candidate)
    {
        if (processedFrames >= vad::NO_SPEECH_FRAMES)
        {
        currentState = VadState::Idle;
        return VadEvent::NoSpeech;
        }
    }

    // Trạng thái lắng nghe
    if (currentState == VadState::Listening)
    {
        if (currentRms >= startThreshold)
        {
            currentState = VadState::Candidate;
            candidateFrames = 1;
        }

        // Thu thập nền động
        VadEvent background = collectBackgroundRms();
        updateNoiseFloor(background);
        return background;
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
            backgroundFrames = 0;
            silenceFrames = 0;
            keepFrames = 0;
            voicedFrames = candidateFrames;
            speechFrames = candidateFrames;
            return VadEvent::SpeechStart;
        }

        return VadEvent::None;
    }

    // Trạng thái người dùng đang nói
    if (currentState == VadState::Speaking)
    {
        speechFrames++;

        if (currentRms >= keepThreshold)
        {
            keepFrames++;

            if (keepFrames == vad::KEEP_CONFIRM_FRAMES)
                voicedFrames += keepFrames;

            if ( keepFrames > vad::KEEP_CONFIRM_FRAMES)
                voicedFrames++;

            if (keepFrames >= vad::KEEP_CONFIRM_FRAMES)
                silenceFrames = 0;
        }
        else
        {
            keepFrames = 0;
            silenceFrames++;
        }

        // Kiểm tra Kết thúc tự nhiên
        if (silenceFrames >= vad::END_SILENCE_FRAMES)
        {
            currentState = VadState::Idle;

            if (voicedFrames < vad::MIN_SPEECH_FRAMES)
                return VadEvent::Rejected;

            return VadEvent::SpeechEnd;
        }

        // Kiểm tra Giới hạn thời lượng
        if (speechFrames >= vad::MAX_SPEECH_FRAMES)
        {
            currentState = VadState::Idle;

            if (voicedFrames < vad::MIN_SPEECH_FRAMES)
                return VadEvent::Rejected;

            return VadEvent::MaxDuration;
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
        backgroundNoise,
        keepFrames,
        silenceFrames,
        voicedFrames,
        speechFrames
    };
    return result;
}