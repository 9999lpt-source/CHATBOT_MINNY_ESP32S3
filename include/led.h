#pragma once
#include <Arduino.h>

enum class LedSystemState
{
    DISCONNECTED,   // Mất WiFI
    IDE,            // Sẵn sàng
    LISTENING,      // Đang thu
    PROCESSING,     // Đang gửi STT + LLM
    SPEAKING,       // Đang phát loa TTS
    ERROR_FLASH,    // Lỗi, nháy đỏ 0.5s
};

void initLed();
void ledSetState(LedSystemState state);
