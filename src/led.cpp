#include "led.h"
#include "config.h"
#include <Arduino.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// ===== BIẾN NỘI BỘ =====
static TaskHandle_t ledTaskHandle = nullptr; 
static SemaphoreHandle_t ledMutex = nullptr;

// ===== BIẾN DÙNG CHUNG (BẢO VỆ BỞI MUTEX) =====
static LedState currentState = LedState::Disconnected;
static uint32_t errorStartedMs = 0;
static uint8_t userR = 0;
static uint8_t userG = 0;
static uint8_t userB = 0;
static bool rainbowMode = false;

// Bộ nhớ đệm màu đã xuất
static bool hasWritten = false;
static uint8_t lastR = 0;
static uint8_t lastG = 0;
static uint8_t lastB = 0;

// ===== GHI MÀU LED =====
static void writeRGB(uint8_t r, uint8_t g, uint8_t b)
{
    if (!hasWritten || r != lastR || g != lastG || b != lastB)
    {
        neopixelWrite(pin::RGB_LED, r, g, b);
        lastR = r;
        lastG = g;
        lastB = b;
        hasWritten = true;
    }
}

// ===== TẠO HIỆU ỨNG CẦU VÒNG =====
static void calcRainbow (uint8_t pos, uint8_t &r, uint8_t &g, uint8_t &b)
{
    if (pos< 85)
    {
        r = 255 - pos * 3; g = pos; b = 0;
    }

    else if (pos < 170)
    {
        pos -= 85; r = 0; r = 255 - pos * 3; b = pos * 3;
    }

    else
    {
        pos -= 170; r = pos * 3; g = 0; b = 255 - pos * 3;
    }
}

// ===== THAY ĐỔI LED THEO TRẠNG THÁI =====
void ledSetState(LedState state)
{
    if (ledMutex == nullptr)
        return;
    
    if (xSemaphoreTake(ledMutex, pdMS_TO_TICKS(led::LED_MUTEX_WAIT_MS)) != pdTRUE)
        return;
    
    currentState = state;
    if (state == LedState::Error)
        errorStartedMs = millis();
    xSemaphoreGive(ledMutex);
}

// ===== THAY ĐỔI LED THEO LỆNH =====
void ledSetCommand(const char *cmd)
{
    if (cmd == nullptr || ledMutex == nullptr)
        return;

    // Bỏ khoảng trống đầu chuỗi
    while (*cmd != '\0' && isspace(static_cast<unsigned char>(*cmd)))
    {
        cmd++;
    }

    // Coppy, chuyển thành chữ thường vào buffer
    char buf[24];
    size_t len = 0;
    while (cmd[len] != '\0' && len < sizeof(buf) - 1) {
        buf[len] = static_cast<char>(tolower(static_cast<unsigned char>(cmd[len])));
        len++;
    }
    buf[len] = '\0';

    // Cắt khoảng trắng cuối chuỗi
    while (len > 0 && isspace(static_cast<unsigned char>(buf[len - 1]))) {
        buf[--len] = '\0';
    }

    // Chiếm mutex, cập nhật trạng thái
    if (xSemaphoreTake(ledMutex, pdMS_TO_TICKS(led::LED_MUTEX_WAIT_MS)) != pdTRUE) {
        return;
    }

    if (strcmp(buf, "led:off") == 0)
    {
        rainbowMode = false;
        userR = 0;
        userG = 0;
        userB = 0;
    }

    else if (strcmp(buf, "led:on") == 0) {
        rainbowMode = false;
        if (userR == 0 && userG == 0 && userB == 0) {
            userR = 255;
            userG = 255;
            userB = 255;
        }
    }

    else if (strcmp(buf, "led:rainbow") == 0) {
        rainbowMode = true;
    }

    else if (strncmp(buf, "led:#", 5) == 0 && len == 11)
    {
        bool validHex = true;
        for (size_t i = 5; i < 11; i++)
        {
            if (isxdigit(static_cast<unsigned char>(buf[i])))
            {
                validHex = false;
                break;
            }
        }

        if (validHex)
        {
            uint32_t rgb = static_cast<uint32_t>(strtoul(buf + 5, nullptr, 16));
            rainbowMode = false;
            userR = (rgb >> 16) & 0xFF;
            userG = (rgb >> 8) & 0xFF;
            userB = rgb & 0xFF;
        }
    }

    xSemaphoreGive(ledMutex);
}

// ===== HÀM TASK CHÍNH =====
static void ledTask(void *pvParameters)
{
    for (;;)
    {
        uint32_t now = millis();
        LedState st = LedState::Disconnected;
        uint8_t uR = 0;
        uint8_t uG = 0;
        uint8_t uB = 0;
        bool rb = false;

        if (xSemaphoreTake(ledMutex, portMAX_DELAY) == pdTRUE)
        {
            if (currentState == LedState::Error &&
                (uint32_t)(now - errorStartedMs) >= led::ERROR_FLASH_MS)
            {
                currentState = LedState::Idle;
                st = currentState;
                uR = userR;
                uG = userG;
                uB = userB;
                rb = rainbowMode;
                xSemaphoreGive(ledMutex);
            }

        uint8_t outR = 0, outG = 0, outB = 0;

        switch (st)
        {
        case LedState::Disconnected:
            outR = (((now / 500) % 2) == 0) ? 255 : 0;
            break;
        
        case LedState::Listening:
            outG = 120; outB = 255;
            break;

        case LedState::Processing:
            if (((now / 150) % 2) == 0)
                outR = 180; outB = 255;

        case LedState::Speaking:
            outG = 255; outB = 180;
            break;

        case LedState::Error:
            outR = (((now / 120) % 2) == 0) ? 255 : 0;
            break;

        case LedState::Idle:
        {
            if (rb)
            {
                calcRainbow((uint8_t)((now / 15) & 0xFF), outR, outG, outB);
            }
            else
            {
                outR = uR; outG = uG; outB = uB;
            }
        }

        default:
            break;
        }

        writeRGB(outR, outG, outB);
        vTaskDelay(pdMS_TO_TICKS(led::TICK_MS));
        }
    }
}

// ===== HÀM KIỂM TRA SỨC KHỎE TASK =====
int32_t ledGetStackHighWaterMark()
{
    if (ledTaskHandle == nullptr)
        return -1;
    return static_cast<int32_t>(uxTaskGetStackHighWaterMark(ledTaskHandle));
}

// ===== HÀM KHỞI TẠO LED =====
void initLed()
{
    pinMode(pin::RGB_LED, OUTPUT);
    neopixelWrite(pin::RGB_LED, 0, 0, 0);

    ledMutex = xSemaphoreCreateMutex();
    if (ledMutex != nullptr) {
        Serial.println("[LED] Led mutex OK");
	}
	else if (ledMutex == nullptr)
	{
		Serial.println("[LED] Led mutex FAIL");
		vSemaphoreDelete(ledMutex);
		ledMutex = nullptr;
		return;
	}


    BaseType_t ok = xTaskCreatePinnedToCore(
        ledTask,
        task::LED.name,
        task::LED.stack, NULL,
        task::LED.prio,
        &ledTaskHandle,
        task::LED.core
    );

    if (ok == pdPASS) 
    {
        Serial.println("[LED] Led_Task OK");
    }
	else
	{
		Serial.println("[LED] Led_Task FAIL");
        ledTaskHandle = nullptr;
		return;
	}
}

