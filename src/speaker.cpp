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
static uint32_t lastVolumeCheckMS = 0;  // Hỗ trợ đọc volume
static int32_t smoothRaw = 0;
static bool potInitialized = false;

static TaskHandle_t spkTaskHandle = nullptr;    // Hỗ trợ kiểm tra sức khỏe

// Hỗ trợ test sóng hình sin
static float phase = 0.0f;

//===== BỘ NHỚ ĐỆM ÂM THANH =====
static uint8_t* spkStorage = nullptr; 			// Con trỏ đến vùng chứa PCM trong PSRAM
static StaticStreamBuffer_t spkStruct;			// Cau truc quan ly
static StreamBufferHandle_t spkStream = nullptr;// Handle các Streambuffer sử dụng.

// ===== TRẠNG THÁI HOẠT ĐỘNG CỦA SPEAKER =====
enum class SpkState: uint8_t
{
    Idle = 0,
    Buffering = 1,
    Playing = 2,
};

// ===== HỖ TRỢ BÁO KẾT THÚC =====
enum class FinishedEvent : uint8_t
{
    None = 0,       // CHưa kết thúc
    Overflow = 2,   // Tràn bộ đệm
    Cancelled = 3,  // Hủy giữ chừng    
};

// ===== MUTEX =====
static SemaphoreHandle_t spkMutex = nullptr;

// Các biến dùng chung được bảo vệ bởi Mutex
static int32_t activeTurn = NO_TURN;    // Lượt hoạt động hiện tại
static bool streamEnded = false;        // Cờ báo server gửi tts_end
static bool needZeroDma = false;        // Cờ i2s_zero_dma_buffer()
static int32_t finishedTurn = 0;        // Turn đã kết thúc
static FinishedEvent finishedEvent = FinishedEvent::None;   // Sự kiện kết thúc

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
void playTestTone(float freqHz, uint32_t durationMS)
{
    const float phaseStep = (TWO_PI*freqHz) / static_cast<float>(audio::SAMPLE_RATE);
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

// ===== HÀM HỖ TRỢ RESET CHO LƯỢT MỚI =====
static bool resetLocalSpkLocked(FinishedEvent reason = FinishedEvent::None)
{
	if (spkStream == nullptr)
		return false;

    if (activeTurn != NO_TURN && reason != FinishedEvent::None)
    {
        finishedTurn = activeTurn;
        finishedEvent = reason;
    }
	
	activeTurn = NO_TURN;
	streamEnded = false;
    needZeroDma = true;

	BaseType_t ok = xStreamBufferReset(spkStream);
	return ok == pdPASS;
}

// ===== CHUẨN BỊ NHẬN PCM TỪ SERVER =====
bool spkBeginAudio(int32_t turn)
{
    if (turn <= 0 ||
        spkMutex == nullptr ||
        spkStream == nullptr)
        return false;

	if (xSemaphoreTake(spkMutex, pdMS_TO_TICKS(spk::SPK_MUTEX_WAIT_MS)) != pdTRUE)
		return false;

    if (activeTurn != NO_TURN && turn < activeTurn)
    {
        xSemaphoreGive(spkMutex);
        return false;
    }
    
    if (!resetLocalSpkLocked(activeTurn != NO_TURN ?
        FinishedEvent::Cancelled : FinishedEvent::None))
    {
        xSemaphoreGive(spkMutex);
        return false;
    }

    activeTurn = turn;
    streamEnded = false;

    xSemaphoreGive(spkMutex);
    return true;
}

// ===== ĐẨY PCM VÀO STREAM BUFFER =====
bool spkPushPcm(const uint8_t *data, size_t len, int32_t turn)
{
    // Kiểm tra đầu vào
    if (data == nullptr || len == 0 || (len % sizeof(int16_t) != 0))
        return false;
    if (spkMutex == nullptr || spkStream == nullptr)
        return false;

    // Chiếm mutex
    if (xSemaphoreTake(spkMutex, pdMS_TO_TICKS(spk::SPK_MUTEX_WAIT_MS)) != pdTRUE)
		return false;

    if (activeTurn != turn || streamEnded) // Kiểm tra turn
    {
        xSemaphoreGive(spkMutex);
        return false;
    }

    if (xStreamBufferSpacesAvailable(spkStream) < len) // Kiểm tra đệm trống
    {
        resetLocalSpkLocked(FinishedEvent::Overflow);
        xSemaphoreGive(spkMutex);
        return false;
    }

    // Ghi vào đệm
    size_t written = xStreamBufferSend(spkStream, data, len, 0);
    if (written != len)
    {
        resetLocalSpkLocked(FinishedEvent::Overflow);
        xSemaphoreGive(spkMutex);
        return false;
    }

    xSemaphoreGive(spkMutex);
    return true;
}

// ===== NHẬN tts_end TỪ SERVER =====
bool spkEndAudio(int32_t turn)
{
    if (turn == NO_TURN || spkMutex == nullptr)
        return false;

    if (xSemaphoreTake(spkMutex, pdMS_TO_TICKS(spk::SPK_MUTEX_WAIT_MS)) != pdTRUE)
		return false;

    if (activeTurn != turn || streamEnded)
    {
        xSemaphoreGive(spkMutex);
        return false;
    }

    streamEnded = true;
    xSemaphoreGive(spkMutex);
    return true;
}

// ===== HỦY GIỮA CHỪNG =====
void spkCancelAudio(int32_t turn)
{
    if (spkMutex == nullptr)
        return;

    if (xSemaphoreTake(spkMutex, pdMS_TO_TICKS(spk::SPK_MUTEX_WAIT_MS)) != pdTRUE)
		return;

    if (activeTurn != NO_TURN && (turn == NO_TURN || turn == activeTurn))
        resetLocalSpkLocked(FinishedEvent::Cancelled);

    xSemaphoreGive(spkMutex);
}


// ===== HÀM HỖ TRỢ GỬI SỰ KIỆN AN TOÀN =====
static void emitEvent(int32_t turn, SpkEventType type, uint32_t underruns, uint32_t playedBytes)
{
    if (frameCallBack != NULL)
    {
        SpkEvent ev = {turn, type, underruns, playedBytes};
        frameCallBack(ev);
    }
}

// ===== HÀM TASK CHÍNH =====
static void spkTask(void *pvParameters)
{
    SpkState state = SpkState::Idle;
    int32_t servingTurn = NO_TURN;
    uint32_t underruns = 0;
    uint32_t playedBytes = 0;
    int16_t pcmBuf[audio::FRAME_SAMPLES];

    for (;;)
    {
        // ----- CẬP NHẬT ÂM LƯỢNG MỖI 50MS -----
        uint32_t now = millis();
        if ((uint32_t)(now - lastVolumeCheckMS) >= spk::VOLUME_CHECK_INTERVAL_MS)
        {
            gainVolume = readVolumeGain();
            lastVolumeCheckMS = now;
        }

        // ----- ĐỌC MUTEX -----
        int32_t curTurn = NO_TURN;
        bool ended = false;
        bool zeroDma = false;
        FinishedEvent finEvent = FinishedEvent::None;
        int32_t finTurn = NO_TURN;
        size_t availBytes = 0;

        if (xSemaphoreTake(spkMutex, portMAX_DELAY) == pdTRUE)
        {
            //đọc trạng thái
            curTurn = activeTurn;
            ended = streamEnded;
            zeroDma = needZeroDma;
            finEvent = finishedEvent;
            finTurn = finishedTurn;
            availBytes = xStreamBufferBytesAvailable(spkStream);

            // reset trạng thái
            needZeroDma = false;
            finishedEvent = FinishedEvent::None;
            finishedTurn = NO_TURN;

            xSemaphoreGive(spkMutex);
        }

        // ----- XỬ LÝ: DỌN DMA, SỰ KIỆN KẾT THÚC BẤT THƯỜNG -----
        if (zeroDma)
            i2s_zero_dma_buffer(SPK_PORT);

        if (finEvent != FinishedEvent::None)
        {
            if (finEvent == FinishedEvent::Overflow)
            {
                emitEvent(finTurn, SpkEventType::Overflow, underruns, playedBytes);
            }
            else
            {
                emitEvent(finTurn, SpkEventType::Cancelled, underruns, playedBytes);
            }
            state = SpkState::Idle;
            servingTurn = NO_TURN;
            underruns = 0;
            playedBytes = 0;
        }

        // ----- CHẠY MÁY TRẠNG THÁI -----
        switch (state)
        {
        case SpkState::Idle:
        {
            if (curTurn != NO_TURN)
            {
                servingTurn = curTurn;
                underruns = 0;
                playedBytes = 0;
                state = SpkState::Buffering;
            }
            else vTaskDelay(pdMS_TO_TICKS(10));
            break;
        }

        case SpkState::Buffering:
        {
            if (curTurn != servingTurn)
            {
                state = SpkState::Idle;
                continue;
            }

            // Đủ 300ms hoặc nhận tts_end khi câu quá ngắn
            if (availBytes >= spk::PREBUFFER_BYTES || ended == true)
            {
                state = SpkState::Playing;
                emitEvent(servingTurn, SpkEventType::Started, 0, 0);
            }
            else vTaskDelay(pdMS_TO_TICKS(5));
            break;
        }
        
        case SpkState::Playing:
        {
            if (curTurn != servingTurn)
            {
                state = SpkState::Idle;
                continue;
            }

            // Đẩy tối đa 1 khung âm thanh
            size_t got = 0;
            bool endedNow = false;

            if (xSemaphoreTake(spkMutex, portMAX_DELAY) == pdTRUE)
            {
                got = xStreamBufferReceive(spkStream, pcmBuf, sizeof(pcmBuf), 0);
                endedNow = streamEnded;
                xSemaphoreGive(spkMutex);
            }

            if (got > 0)
            {
                size_t sampleCount = got / sizeof(int16_t);
                for (size_t i = 0; i < sampleCount; i++)
                {
                    pcmBuf[i] = adjustVolume(pcmBuf[i], gainVolume);
                }

                size_t written = 0;
                i2s_write(SPK_PORT, pcmBuf, sampleCount * sizeof(int16_t), &written, pdMS_TO_TICKS(100));
                playedBytes += written;
            }
            else
            {
                if (endedNow)
                {
                    // Nhận tts_end và phát sạch buffer
                    i2s_zero_dma_buffer(SPK_PORT);
                    if (xSemaphoreTake(spkMutex, portMAX_DELAY) == pdTRUE)
                    {
                        if (activeTurn == servingTurn)
                        {
                            activeTurn = NO_TURN;
                            streamEnded = false;
                        }
                        xSemaphoreGive(spkMutex);
                    }

                    emitEvent(servingTurn, SpkEventType::Finished, underruns, playedBytes);

                    state = SpkState::Idle;
                    servingTurn = NO_TURN;
                }
                else
                {
                    underruns++;
                    vTaskDelay(pdMS_TO_TICKS(5));
                }
            }
            break;
        }
        default:
            break;
        }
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
		spkStorage, &spkStruct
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
        cleanupSpkInit();
        return;
    }

        BaseType_t ok = xTaskCreatePinnedToCore(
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