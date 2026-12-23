#include "speaker.h"
#include "config.h"
#include <Arduino.h>
#include "driver/i2s.h"
#include "freertos/stream_buffer.h"
#include "freertos/semphr.h"
// #include <atomic>

// ===== THÔNG SỐ CỤC BỘ =====
static const i2s_port_t SPK_PORT = I2S_NUM_0;
static SpkCallback frameCallBack = NULL;

static uint16_t gainVolume = 0;
static uint16_t oldVolume = 0;
static uint32_t lastVolumeCheckMS = 0;  // Hỗ trợ đọc volume
static int32_t smoothRaw = 0;
static bool potInitialized = false;

static TaskHandle_t spkTaskHandle = nullptr;    // Hỗ trợ kiểm tra sức khỏe

// Hỗ trợ test sóng hình sin
static float phase = 0.0f;

//===== BỘ NHỚ ĐỆM ÂM THANH =====
static uint8_t* spkStorage = nullptr; 			// Con trỏ đến vùng chứa PCM trong PSRAM
static StaticStreamBuffer_t spkStruck;			// Cau truc quan ly
static StreamBufferHandle_t spkStream = nullptr;// Handle các Streambuffer sử dụng.

// ===== MUTEX =====
static SemaphoreHandle_t spkMutex = nullptr;

// Các biến dùng chung được bảo vệ bởi Mutex
static int32_t activeTurn = NO_TURN;    // Lượt hoạt động hiện tại
static bool streamEnded = false;        // Cờ báo server gửi tts_end
static bool resetRequested = false;     // Cờ xóa StreamBuffer và i2s_zero_dma_buffer()

// ===== CẤU HÌNH I2S =====
static bool installI2s()
{
    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
    cfg.sample_rate = audio::SAMPLE_RATE;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = spk::USE_LEFT ? I2S_CHANNEL_FMT_ONLY_LEFT : I2S_CHANNEL_FMT_ONLY_RIGHT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count = spk::DMA_COUNT;
    cfg.dma_buf_len = audio::FRAME_SAMPLES;
    cfg.use_apll = false;
    cfg.tx_desc_auto_clear = true;

    if (i2s_driver_install(SPK_PORT, &cfg, 0, NULL) != ESP_OK)
    {
        Serial.println("[SPK] Loi cai I2S");
        return false;
    }

    i2s_pin_config_t pins = {};
    pins.mck_io_num = I2S_PIN_NO_CHANGE;
    pins.bck_io_num = pin::SPK_BCLK;
    pins.ws_io_num = pin::SPK_LRCK;
    pins.data_out_num = pin::SPK_DOUT;
    pins.data_in_num = I2S_PIN_NO_CHANGE;

    if (i2s_set_pin(SPK_PORT, &pins) != ESP_OK)
    {
        i2s_driver_uninstall(SPK_PORT);
        Serial.println("[SPK] Loi cai dat chan I2S");
        return false;
    }

    return true;
}

// ===== ĐỌC GIÁ TRỊ VOLUME VÀ HIỆU CHỈNH =====
static uint16_t readVolumeGain()
{
    uint16_t raw = analogRead(pin::VOLUME_POT);
    if (!potInitialized)
    {
        smoothRaw = raw;
        potInitialized = true;
    }
    else
    {
        if (raw < spk::POT_DEADZONE)
            smoothRaw = 0;
        else if (raw >= spk::POT_RAW_MAX - spk::POT_DEADZONE)
            smoothRaw = spk::POT_RAW_MAX;
        else
        {
            int32_t diff = static_cast<int32_t>(raw) - smoothRaw;
            smoothRaw += (diff >= 0)
                ? (diff >> spk::POT_SMOOTH_SHIFT)
                : -((-diff) >> spk::POT_SMOOTH_SHIFT);
        }
    }

    uint16_t rawVolume = static_cast<uint16_t>(smoothRaw);
    if (rawVolume < spk::POT_DEADZONE) return 0;
    if (rawVolume > spk::POT_RAW_MAX) rawVolume = spk::POT_RAW_MAX;
    uint16_t gain = static_cast<uint16_t>(
        map(rawVolume, spk::POT_DEADZONE, spk::POT_RAW_MAX, 0, spk::VOLUME_SCALE)
    );
    return gain;
}

// ===== ÁP DỤNG VOLUME =====
static inline int16_t adjustVolume(int16_t sample, uint16_t gainVolume)
{
    int32_t out = (static_cast<int32_t>(sample) * static_cast<int32_t>(gainVolume)) >> 8;
    if (out > 32767) return 32767;
    if (out < -32768) return -32768;
    return static_cast<int16_t>(out);
}

// ===== HÀM HỖ TRỢ TEST SÓNG HÌNH SIN =====
void playTestTone(float fegHz, uint32_t durationMS)
{
    const float phaseStep = (TWO_PI*fegHz) / static_cast<float>(audio::SAMPLE_RATE);
    const float toneAmp = 12000.0f;
    int16_t buf[audio::FRAME_SAMPLES];

    // Tính tổng số khung
    uint32_t totalFrames = (durationMS * audio::SAMPLE_RATE ) /
                            (audio::FRAME_SAMPLES * 1000);

    for (uint32_t f = 0; f < totalFrames; f++)
    {
        uint16_t gain = readVolumeGain();
        for (size_t i = 0; i < audio::FRAME_SAMPLES; i++)
        {
            int16_t rawSample = static_cast<int16_t>(sinf(phase) * toneAmp);
            buf[i] = adjustVolume(rawSample, gain);

                phase += phaseStep;
                if (phase >= TWO_PI)
                    phase -= TWO_PI;
        }
        size_t bytesWritten = 0;
        esp_err_t err = i2s_write(
            SPK_PORT,
            buf,
            audio::FRAME_SAMPLES * sizeof(int16_t),
            &bytesWritten,
            pdMS_TO_TICKS(100)
        );
    }
    i2s_zero_dma_buffer(SPK_PORT);
}

// ===== HÀM TASK CHÍNH =====
static void spkTask(void *pvParameters)
{
    for (;;)
    {
        uint32_t now = millis();
        if ((uint32_t)(now - lastVolumeCheckMS) >= spk::VOLUME_CHECK_INTERVAL_MS)
        {
            gainVolume = readVolumeGain();
            lastVolumeCheckMS = now;
        }

        if (frameCallBack != NULL)
            frameCallBack(gainVolume);

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// ===== HÀM KIỂM TRA SỨC KHỎE TASK =====
int32_t spkGetStackHighWaterMark()
{
    if (spkTaskHandle == nullptr)
        return -1;
    return static_cast<int32_t>(uxTaskGetStackHighWaterMark(spkTaskHandle));
}

// ===== HÀM HỖ TRỢ DỌN DẸP TÀI NGUYÊN =====
static void cleanupSpkInit()
{
	if (spkMutex != nullptr)
	{
		vSemaphoreDelete(spkMutex);
		spkMutex = nullptr;
	}

	if (spkStream != nullptr)
	{
		vStreamBufferDelete(spkStream);
		spkStream = nullptr;
	}

	if (spkStorage != nullptr)
	{
		heap_caps_free(spkStorage);
		spkStorage = nullptr;
	}
}

// ===== HÀM THIẾT LẬP SPEAKER_TASK =====
void initSpk(SpkCallback outFrame)
{
	if (spkStorage != nullptr)
		return;

	// CẤP PHÁT BỘ NHỚ CHỨ PCM TRONG PSRAM
	spkStorage = static_cast<uint8_t*>(heap_caps_malloc(spk::STREAM_STORAGE_BYTES,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
	if (spkStorage != nullptr) Serial.println("[SPK] PSRAM OK");
	else if (spkStorage == nullptr)
	{
        Serial.println("[SPK] PSRAM FAIL");
		return;
	}
    
	// TẠO STREAMBUFFER
	spkStream = xStreamBufferCreateStatic
	(
        spk::STREAM_STORAGE_BYTES,
		spk::STREAM_TRIGGER_BYTES,
		spkStorage, &spkStruck
	);
	if (spkStream != nullptr) Serial.println("[SPK] STREAMBUFFER OK");
	else if (spkStream == nullptr)
	{
        Serial.println("[SPK] StreamBuffer FAIL");
		cleanupSpkInit();
		return;
	}

    // CHUẨN BỊ MUTEX
	spkMutex = xSemaphoreCreateMutex();
	if (spkMutex != nullptr) {
        Serial.println("[SPK] Speaker mutex OK");
	}
	else if (spkMutex == nullptr)
	{
		Serial.println("[SPK] Speaker mutex FAIL");
		cleanupSpkInit();
		return;
	}
    
    // CALLBACK
    frameCallBack = outFrame;
    
    // VOLUME vs I2S
    lastVolumeCheckMS = millis();
    analogReadResolution(12);
    pinMode(pin::VOLUME_POT, INPUT);

    if (!installI2s())
    {
        Serial.println("[SPK] Cai I2S that bai");
        return;
    }

        BaseType_t ok =xTaskCreatePinnedToCore(
        spkTask,
        task::SPK.name,
        task::SPK.stack,
        NULL,
        task::SPK.prio,
        &spkTaskHandle,
        task::SPK.core
    );

    if (ok == pdPASS) 
    {
        Serial.println("[SPK] Speaker_Task OK");
    }
	else
	{
		Serial.println("[SPK] Speaker_Task FAIL");
        i2s_driver_uninstall(SPK_PORT);
        spkTaskHandle = nullptr;
        cleanupSpkInit();
		return;
	}
}