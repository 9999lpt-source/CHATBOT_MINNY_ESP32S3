#include <Arduino.h>
#include "controlOled.h"
#include "button.h"
#include "wifiManager.h"
#include "wsClient.h"
#include "protocol.h"
#include "vad.h"
#include "preRoll.h"
#include "micCapture.h"
#include "speaker.h"
#include "led.h"
#include "config.h"
#include <WiFi.h>
#include <stddef.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <atomic>

// ===== CHU KỲ KIỂM TRA SỨC KHỎE =====
static uint32_t lastHealthCheckMs = 0;

static uint32_t micFramePrev = 0; // Số khung âm thanh mic thu được từ i2s

// ===== BỘ ĐẾM LƯỢT =====
static std::atomic<int32_t> turnCounter{0};     // Bộ đếm lượt, tăng khi phát hiện giọng nói
static std::atomic<int32_t> ttsTurn{NO_TURN};   // Lượt TTS đang nhận từ Server
static std::atomic<uint32_t> listenRequest{0};  // Bộ đếm yêu cầu, tăng khi nhấn nút 

// ===== KẾT QUẢ THU MICRO =====
enum class MicResultReason : uint8_t
{
    Success = 0,
    InvalidFrame = 1,
    PushFailed = 2,
    EndFailed = 3,
    Replaced = 4,
    BeginFailed = 5,
    PreRollFailed = 6,
    Rejected = 7,
    NoSpeech = 8,
    CancelFailed = 9
};

struct MicResult
{
    int32_t turn;
    uint32_t frames;
    uint32_t elapsedMs;
    bool ok;
    MicResultReason reason;
    WsPushError pushError;
};

// ===== MIC QUEUE =====
static QueueHandle_t micResultQueue = nullptr;
static std::atomic<uint32_t> droppedMicResults{0};  //phát hiện queue kết quả đầy

// ===== SPEAKER QUEUE =====
static QueueHandle_t spkResultQueue = nullptr;
static std::atomic<uint32_t> droppedSpkResults{0};
static std::atomic<uint32_t> spkTestRequest{0};

// ===== KẾT QUẢ VAD =====
struct 
VadDiagReport
{
    uint32_t request;
    uint32_t frame;
    uint32_t windowFrames;
    VadEvent event;
    VadState state;
    uint16_t rms;
    uint16_t rmsMin;
    uint16_t rmsAvg;
    uint16_t rmsMax;
    uint16_t noiseFloor;
    uint16_t startThreshold;
    uint16_t keepThreshold;
    uint16_t backgroundNoise;
    uint32_t keepFrames;
    uint32_t silenceFrames;
    uint32_t voicedFrames;
    uint32_t speechFrames;
    uint32_t processFrames;
    uint32_t preRollFrames;

};

static QueueHandle_t vadDiagQueue = nullptr;
static std::atomic<uint32_t> vadDiagRequest{0};
static std::atomic<uint32_t> droppedVadReports{0};
static std::atomic<uint32_t> preRollPushErrors{0};

// ===== TRẠNG THÁI KẾT NỐI =====
static std::atomic<bool> wsConnected{false};
static std::atomic<bool> wifiConnected{false};

// ===== HÀM GỌI KHI NHẤN NÚT =====
static void onButtonPress()
{
    if (vad::DIAG_MODE)
    {
        vadDiagRequest.fetch_add(1);
        return;
    }

    listenRequest.fetch_add(1);
    ttsTurn.store(NO_TURN);
    spkCancelAudio();
    // spkTestRequest.fetch_add(1);
    ledSetState(LedState::Listening);
}

// ===== HÀM GỌI KHI THAY ĐỔI TRẠNG THÁI WIFI =====
static void onWifiStatus(WifiStatus s)
{
	switch (s)
	{
	case WifiStatus::Scanning:
		oledSetText("Đang quét Wifi...");
		break;
	case WifiStatus::Connecting:
		oledSetText("Đang kết nối Wifi...");
		break;
	case WifiStatus::Connected:
		oledSetText("IP: " + WiFi.localIP().toString());
		break;
	case WifiStatus::Portal:
		oledSetText("Kết nối vào WiFi: MINNY_SETUP_WIFI");
		break;
	default:
		break;
	}

	if (s == WifiStatus::Connected)
    {
		wsStart();
        wifiConnected.store(true);
    }
	else
    {
        wifiConnected.store(false);
		wsStop();
        ttsTurn.store(NO_TURN);
        spkCancelAudio();
        ledSetState(LedState::Disconnected);
    }
}

// ===== HÀM GỌI KHI THAY ĐỔI TRẠNG THÁI WEBSOCKET =====
static void onWsStatus(WsStatus s)
{
    Serial.printf("[%lu] [MAIN] WS status=%d\n", (unsigned long)millis(), (int)s);
	switch (s)
	{
	case WsStatus::Connected:
        wsConnected.store(true);
		oledSetText("Đã kết nối Server!");
        ledSetState(LedState::Idle);
		break;
	case WsStatus::Disconnected:
    {
		if (WiFi.status() == WL_CONNECTED)
        {
            wsConnected.store(false);
			oledSetText("Mất kết nối Server");
        }
        ttsTurn.store(NO_TURN);
        spkCancelAudio();
        ledSetState(LedState::Disconnected);
		break;
    }
	default:
		break;
	}
}

// ===== LỌC LỜI THOẠI KHI CÓ LỖI =====
static const char *errorText(ErrorCode c)
{
	switch (c)
	{
	case ErrorCode::AudioTooShort:
		return "Bạn nói quá ngắn";
	case ErrorCode::SttFailed:
		return "không nghe rõ, thử lại";
	case ErrorCode::SttEmpty:
		return "Không nhận ra giọng nói";
	case ErrorCode::LlmFailed:
		return "Lỗi khi suy nghĩ";
	case ErrorCode::TtsFailed:
		return "Lỗi tạo giọng nói";
	case ErrorCode::MusicNotFound:
		return "Không tìm thấy bài hát";
	default:
		return "Không có lỗi xảy ra";
	}
}

// ===== HÀM GỌI KHI CÓ TIN MỚI TỪ SERVER =====
static void onWsMessage(const ServerMessage &m)
{
	int32_t current = turnCounter.load();
	if (m.turn != NO_TURN && m.turn != current)
	{
		Serial.printf("[MAIN] Bo tin luot cu: %ld (luot hien tai %ld)\n", (long)m.turn, (long)current);
		return;
	}

	switch (m.type)
	{
	case ServerMsg::State:
    {
		if (m.state == ServerState::Transcribing)
        {
			oledSetText("Đang nhận dạng giọng nói...");
        }
		else if (m.state == ServerState::Thinking)
        {
			oledSetText("Đang suy nghĩ...");
        }
        ledSetState(LedState::Processing);
        break;
    }

	case ServerMsg::Error:
    {
		oledSetText(errorText(m.code));
        ledSetState(LedState::Error);
        break;
    }

    case ServerMsg::TtsStart:
    {
        if (m.turn > 0 && spkBeginAudio(m.turn))
        {
            ttsTurn.store(m.turn);
            ledSetState(LedState::Speaking);
        }
        else
            ttsTurn.store(NO_TURN);
        break;
    }

    case ServerMsg::TtsEnd:
    {
        if (m.turn != NO_TURN && m.turn == ttsTurn.load())
        {
            spkEndAudio(m.turn);
            ttsTurn.store(NO_TURN);
            ledSetState(LedState::Idle);
        }
        break;
    }

    case ServerMsg::Command:
    {
        for (uint8_t i = 0; i < m.actionCount; i++)
        {
            ledSetCommand(m.actions[i]);
        }
    }

	default:
		break;
	}
}

// ===== HÀM GỌI KHI NHẬN BYTES TỪ SERVER =====
static void onWsBinary(const uint8_t *data, size_t len)
{
    int32_t turn = ttsTurn.load();
    if (turn == NO_TURN)
        return;

    if (!spkPushPcm(data, len, turn))
    {
        oledSetText("Lỗi nhận âm thanh");
        Serial.printf("[MAIN] Day PCM vao loa that bai (turn=%ld, len=%u)\n",
                      (long)turn, (unsigned)len);
        ttsTurn.store(NO_TURN);
    }
}

// ===== HÀM HỖ TRỢ KIỂM TRA LỖI MIC =====
static void publishMicResult(const MicResult &result)
{
    if (micResultQueue == nullptr || xQueueSend(micResultQueue, &result, 0) != pdTRUE)
        droppedMicResults.fetch_add(1);
}

// ===== HÀM HỖ TRỢ TEST VAD (DỮ LIỆU THƯC TẾ) =====
static void processVadDiagFrame(const int16_t* samples, size_t count)
{
    static uint32_t currentRequest = 0;
    static uint32_t guardStartedMs = 0;
    static bool calibrating = false;

    static uint32_t frames = 0;
    static uint32_t windowFrames = 0;
    static uint32_t rmsSum = 0;
    static uint16_t rmsMin = UINT16_MAX;
    static uint16_t rmsMax = 0;

    uint32_t requested = vadDiagRequest.load();

    if (requested == 0) return;

    //Một lần nhấn nút mới
    if (requested != currentRequest)
    {
        currentRequest = requested;
        guardStartedMs = millis();
        calibrating = false;
        frames = 0;
        windowFrames = 0;
        rmsSum = 0;
        rmsMin = UINT16_MAX;
        rmsMax = 0;
        vadReset();
        preRollReset();
    }

    // Chống tiếng nút
    if ((uint32_t)(millis() - guardStartedMs) < audio::BUTTON_AUDIO_GUARD_MS)
        return;

    // Bật chế độ nghe
    if (!calibrating)
    {
        vadStartCalibration();
        calibrating = true;
    }

    if (frames >= vad::DIAG_FRAMES)
        return;

    // Chạy pre roll
    VadStatus status = vadGetStatus();
    VadState state = status.state;

    if (state == VadState::Listening || state == VadState::Candidate)
    {
        if(!preRollPushFrame(samples, count))
        {
            preRollPushErrors.fetch_add(1);
            return;
        }
    }

    // Chạy vad
    VadEvent event = vadProcessFrame(samples, count);

    if (event == VadEvent::InvalidFrame)
        return;

    if (event == VadEvent::NoSpeech)
        preRollReset();
    
    frames++;
    windowFrames++;

    VadStatus vadStatusAfter = vadGetStatus();
    VadState vadStateAfter = vadStatusAfter.state;

    // Cộng dồn RMS
    uint16_t rms = vadStatusAfter.rms;
    rmsSum += rms;

    uint16_t rmsAvg = (uint16_t)(rmsSum / windowFrames);
    if (rms < rmsMin) rmsMin = rms;
    if (rms > rmsMax) rmsMax = rms;

    uint32_t preRollFrames = preRollGetValidFrames();

    // Gửi kết quả vào queue cho loop()
    bool periodicReport = (frames % vad::DIAG_WINDOW_FRAMES == 0);
    bool importantEvent = (event == VadEvent::SpeechStart
                        ||event == VadEvent::HasNewBackground
                        ||event == VadEvent::SpeechEnd
                        ||event == VadEvent::Rejected
                        ||event == VadEvent::MaxDuration
                        ||event == VadEvent::NoSpeech);

    if (periodicReport || importantEvent)
    {
        VadDiagReport report = {
            currentRequest,
            frames,
            windowFrames,
            event,
            vadStateAfter,
            rms,
            rmsMin,
            rmsAvg,
            rmsMax,
            vadStatusAfter.noiseFloor,
            vadStatusAfter.startThreshold,
            vadStatusAfter.keepThreshold,
            vadStatusAfter.backgroundNoise,
            vadStatusAfter.keepFrames,
            vadStatusAfter.silenceFrames,
            vadStatusAfter.voicedFrames,
            vadStatusAfter.speechFrames,
            vadStatusAfter.framesProcessed,
            preRollFrames,

        };

        if (vadDiagQueue == nullptr || xQueueSend(vadDiagQueue, &report, 0) != pdTRUE)
            droppedVadReports.fetch_add(1);

        if (windowFrames == vad::DIAG_WINDOW_FRAMES)
        {
            rmsSum = 0;
            rmsMax = 0;
            rmsMin = UINT16_MAX;
            windowFrames = 0;
        }
    }
}

// ===== CALLBACK CHAY TRONG MIC_TASK =====
static void onMicFrame(const int16_t *samples, size_t count)
{
    static int32_t activeTurn = NO_TURN;        // Turn đang hoạt động
    static uint32_t activeRequest = 0;          // Lượt nhấn nút gần nhất
    static bool sessionActive = false;          // Phiên hoạt động
    static bool calibrating = false;            // Cờ hiệu chỉnh
    static uint32_t guardStartedMs = 0;         // Chống tiếng ồn nút

    static uint32_t framesSent = 0;         // Số khung PCM đã đẩy đi trong lượt
    static uint32_t captureStartMs = 0;     // Mốc thời gian bắt đầu đẩy khung đầu tiên

    // Hoàn tất báo cáo lượt, không gửi mạng
    auto finishTurn = [&](int32_t turn, bool ok, MicResultReason reason, WsPushError pushError)
    {
        MicResult result = {
            turn,
            framesSent,
            framesSent > 0 ? millis() - captureStartMs : 0,
            ok,
            reason,
            pushError
        };
        publishMicResult(result);
    };

    // Reset Turn cục bộ
    auto resetTurn = [&]()
    {
        activeTurn = NO_TURN;
        sessionActive = false;
        vadReset();
        preRollReset();
    };

    // Đẩy PCM vào StreamBuffer
    auto pushPcmFrame = [&](const int16_t* pcm, size_t sampleCount) -> bool
    {
        WsPushError pushError = WsPushError::None;
        bool pushed = wsPushAudio(
            reinterpret_cast<const uint8_t*>(pcm),
            sampleCount * sizeof(int16_t),
            activeTurn,
            &pushError
        );

        if (!pushed)
        {
            if (!wsCancelAudio(activeTurn))
                wsFlagAudioFailure(activeTurn);

            finishTurn(activeTurn, false, MicResultReason::PushFailed, pushError);
            resetTurn();
            ledSetState(LedState::Idle);
            return false;
        }
        framesSent++;
        return true;
    };

    // === test vad ===
    if (vad::DIAG_MODE)
    {   
        processVadDiagFrame(samples, count);
        return;
    }
    
    // Lượt nhấn nút mới
    uint32_t req = listenRequest.load();
    if (req == 0)
        return;

    if (req != activeRequest)
    {
        // Lượt mới thay thế lượt 
        if (activeTurn != NO_TURN)
        {
            finishTurn(activeTurn, false, MicResultReason::Replaced, WsPushError::None);
            if (!wsCancelAudio(activeTurn))
                 wsFlagAudioFailure(activeTurn);
        }
        resetTurn();
        activeRequest = req;
        sessionActive = true;
        guardStartedMs = millis();
        calibrating = false;
        framesSent = 0;
        oledSetText("Chuẩn bị nghe...");
        return;
    }

    if (!sessionActive)
        return;

    // Chống tiếng nút
    if ((uint32_t)(millis() - guardStartedMs) < audio::BUTTON_AUDIO_GUARD_MS)
        return;

    // Bắt đầu phiên nói mới
    if (!calibrating)
    {
        vadStartCalibration();
        oledSetText("Minny chờ nói...");
        calibrating = true;
    }

    // Lọc khung, mẫu lỗi
    if (samples == nullptr || count != audio::FRAME_SAMPLES)
    {
        if (activeTurn != NO_TURN)
        {
            finishTurn(activeTurn, false, MicResultReason::InvalidFrame, WsPushError::None);
            wsFlagAudioFailure(activeTurn);
            wsCancelAudio(activeTurn);
        }
        resetTurn();
        return;
    }

    // Đẩy PCM
    VadStatus statusBefore = vadGetStatus();
    VadState stateBefore = statusBefore.state;

    if (stateBefore == VadState::Listening ||
        stateBefore == VadState::Candidate)
    {
        if (!preRollPushFrame(samples, count))
        {
            preRollPushErrors.fetch_add(1);
            return;
        }
    }

    VadEvent event = vadProcessFrame(samples, count);

    // Lỗi khung
    if (event == VadEvent::InvalidFrame)
    {
        if (activeTurn != NO_TURN)
        {
            wsFlagAudioFailure(activeTurn);
            wsCancelAudio(activeTurn);
            ledSetState(LedState::Idle);
        }
        resetTurn();
        return;
    }

    // Phát hiện giọng nói, gửi PCM trong pre-roll
    if (event == VadEvent::SpeechStart)
    {
        if (activeTurn == NO_TURN)
        {
            oledSetText("Minny đang nghe...");
            int32_t newTurn = turnCounter.fetch_add(1) + 1;
            if (wsBeginAudio(newTurn))
            {
                activeTurn = newTurn;
                framesSent = 0;
                captureStartMs = millis();

                uint32_t preRollValid = preRollGetValidFrames();

                if (preRollValid==0)
                {
                    finishTurn(newTurn, false, MicResultReason::PreRollFailed, WsPushError::None);
                    wsFlagAudioFailure(newTurn);
                    wsCancelAudio(newTurn);
                    resetTurn();
                    return;
                }

                for (size_t i = 0; i < preRollValid; i++)
                {
                    if (!pushPcmFrame(preRollGetFrame(i), count))
                        return;
                }
                preRollReset();
                return;
            }
            else
            {
                finishTurn(newTurn, false, MicResultReason::BeginFailed, WsPushError::None);
                oledSetText("Chưa kết nối Server!");
                if (wsConnected.load())
                    ledSetState(LedState::Idle);
                else
                    ledSetState(LedState::Disconnected);
                resetTurn();
                return;
            }
        }
    }

    // Tiếp tục live PCM
    if (activeTurn != NO_TURN && stateBefore == VadState::Speaking)
    {
        if (!pushPcmFrame(samples, count))
            return;
    }

    // Phát hiện nói xong hoặc quá thời gian nói
    if (event == VadEvent::SpeechEnd || event == VadEvent::MaxDuration)
    {
        if (activeTurn != NO_TURN)
        {
            oledSetText("Đã nghe!");
            ledSetState(LedState::Processing);

            if (!wsEndAudio(activeTurn))
            {
                finishTurn(activeTurn, false, MicResultReason::EndFailed, WsPushError::None);
                ledSetState(LedState::Idle);
                wsFlagAudioFailure(activeTurn);
            }
            else
            {
                finishTurn(activeTurn, true, MicResultReason::Success, WsPushError::None);
            }

        }
        resetTurn();
        return;
    }

    // Tiếng nói không đạt
    if (event == VadEvent::Rejected)
    {
        oledSetText("Minny không nghe rõ, thử lại.");
        ledSetState(LedState::Idle);
        if (activeTurn != NO_TURN)
            if (!wsCancelAudio(activeTurn))
            {
                finishTurn(activeTurn, false, MicResultReason::CancelFailed, WsPushError::None);
                wsFlagAudioFailure(activeTurn);
            }
            else
            {
                finishTurn(activeTurn, true, MicResultReason::Rejected, WsPushError::None);
            }
        resetTurn();
        return;
    }

    // Không có tiếng nói
    if (event == VadEvent::NoSpeech)
    {
        oledSetText("Minny không phát hiện giọng nói.");
        finishTurn(activeTurn, true, MicResultReason::NoSpeech, WsPushError::None);
        resetTurn();
        ledSetState(LedState::Idle);
        return;    
    }
}

// ===== CALLBACK CHAY TRONG SPEAKER_TASK =====
static void outSpkFrame(const SpkEvent &event)
{   
    if (spkResultQueue == nullptr || xQueueSend(spkResultQueue, &event, 0) != pdTRUE)
        droppedSpkResults.fetch_add(1);
}

// === TẠO QUEUE GỬI KẾT QUẢ TỪ MIC_TASK -> LOOP ===
static void createdMicResultQueue()
{
    micResultQueue = xQueueCreate(audio::MIC_RESULT_QUEUE_LEN, sizeof(MicResult));
    Serial.println(micResultQueue ? "[MAIN] mic queue ok!" : "[MAIN] mic queue fail!"); 
}

// === TẠO QUEUE VAD ===
static void createdVadQueue()
{
    if (vad::DIAG_MODE)
    {
        vadDiagQueue = xQueueCreate(vad::DIAG_QUEUE_LEN, sizeof(VadDiagReport));
        Serial.println(vadDiagQueue ? "[MAIN] vad queue ok!" : "[MAIN] vad queue fail!");
    }
}

// === TẠO QUEUE SPEAKER ===
static void createdSpkQueue()
{
    spkResultQueue = xQueueCreate(spk::RESULT_QUEUE_LEN, sizeof(SpkEvent));
    Serial.println(spkResultQueue ? "[MAIN] speaker queue ok!" : "[MAIN] speaker queue fail!");  
}

// ===== HÀM SETUP =====
void setup()
{
	Serial.begin(115200);
	delay(1500);
	initOled();
    initLed();
	initButton(onButtonPress);
	initWs(onWsStatus, onWsMessage, onWsBinary);
	initWifi(onWifiStatus);
    createdMicResultQueue();
    createdVadQueue();
    createdSpkQueue();
	initMic(onMicFrame);
    initSpk(outSpkFrame);

    lastHealthCheckMs = millis();
    micFramePrev = micGetFrameCount();
}

// ===== HÀM LOOP =====
void loop()
{
    MicResult result;
    if (micResultQueue != nullptr)
    {
        while (xQueueReceive(micResultQueue, &result, 0) == pdTRUE)
        {
            bool isError =
                result.reason != MicResultReason::Success &&
                result.reason != MicResultReason::Replaced &&
                result.reason != MicResultReason::NoSpeech &&
                result.reason != MicResultReason::Rejected;

            bool shouldLog =
                (result.ok && audio::LOG_MIC_SUCCESS) ||
                (isError && audio::LOG_MIC_ERROR);

            if (shouldLog)
            {
                Serial.printf(
                    "[%lu] [MIC] turn=%ld frames=%lu "
                    "elapsed=%lu ms ok=%d reason=%u pushError=%u\n",
                    (unsigned long)millis(),
                    (long)result.turn,
                    (unsigned long)result.frames,
                    (unsigned long)result.elapsedMs,
                    result.ok ? 1 : 0,
                    (unsigned)result.reason,
                    (unsigned)result.pushError
                );
            }
        }

        uint32_t lost = droppedMicResults.exchange(0);
        if (lost > 0)
        {
            Serial.printf("[MIC] Mat %lu ban ghi ket qua\n",(unsigned long)lost);
        }
    }


    uint32_t prerollLost = preRollPushErrors.exchange(0);
    if (prerollLost > 0)
        Serial.printf("[VAD] Loi %lu lan nap vao ring buffer\n", (unsigned long)prerollLost);

    if (vad::DIAG_MODE && vadDiagQueue != nullptr)
    {
        VadDiagReport report;
        
        while (xQueueReceive(vadDiagQueue, &report, 0) == pdTRUE)
        {
            Serial.printf(
                "[VAD] r=%lu f=%lu ev=%u st=%u "
                "rms=%u max=%u n=%lu th=%lu/%lu "
                "k=%lu s=%lu v=%lu sp=%lu pr=%lu pre=%lu\n",
                (unsigned long)report.request,
                (unsigned long)report.frame,
                (unsigned)report.event,
                (unsigned)report.state,
                (unsigned)report.rms,
                (unsigned)report.rmsMax,
                (unsigned long)report.noiseFloor,
                (unsigned long)report.startThreshold,
                (unsigned long)report.keepThreshold,
                (unsigned long)report.keepFrames,
                (unsigned long)report.silenceFrames,
                (unsigned long)report.voicedFrames,
                (unsigned long)report.speechFrames,
                (unsigned long)report.processFrames,
                (unsigned long)report.preRollFrames
            );
        }

        uint32_t lost = droppedVadReports.exchange(0);
        if(lost > 0)
            Serial.printf("[VAD] Mat %lu bao cao\n", (unsigned long)lost);
    }

    if (spkResultQueue != nullptr)
    {
        SpkEvent spkEvent;
        while (xQueueReceive(spkResultQueue, &spkEvent, 0) == pdTRUE)
        {
            if (spk::LOG_SPEAKER)
                Serial.printf(
                    "[SPK] turn=%ld type=%u underruns=%lu playedBytes=%lu\n",
                    (long)spkEvent.turn,
                    (unsigned)spkEvent.type,
                    (unsigned long)spkEvent.underruns,
                    (unsigned long)spkEvent.playedBytes);
        }

        uint32_t lost =  droppedSpkResults.exchange(0);
        if (lost > 0)
          Serial.printf("[SPK] Mat %lu bao cao\n", (unsigned long)lost);  
    }


    // Kiểm tra sức khỏe các task
    uint32_t now = millis();
    uint32_t dtMs = (uint32_t)(now - lastHealthCheckMs);
    if (dtMs >= task::HEALTH_CHECK_INTERVAL_MS && task::LOG_CHECK_HEALTH)
    {

        int32_t micStackFree = micGetStackHighWaterMark();
        int32_t wsStackFree = wsGetStackHighWaterMark();
        int32_t spkStackFree = spkGetStackHighWaterMark();

        uint32_t micFrameNow = micGetFrameCount();
        float micFps = (dtMs > 0)
                    ? ((float)(micFrameNow - micFramePrev) * 1000.0f / (float)dtMs)
                    : 0.0f;

        uint32_t freeHeap = esp_get_free_heap_size();
        uint32_t minFreeHeap = esp_get_minimum_free_heap_size();
        uint32_t freePsram = ESP.getFreePsram();
        uint32_t totalPsram = ESP.getPsramSize();
        int32_t ledStackFree = ledGetStackHighWaterMark();

        micFramePrev = micFrameNow;
        lastHealthCheckMs = now;
        Serial.printf(
            "%lu [HEALTH] Mic=%ld B Network=%ld B Speaker=%ld micFps=%.2f Led=%ld| "
            "Heap=%lu B (Min=%lu B) PSRAM=%lu/%lu B\n",
            (unsigned long)now,
            (long)micStackFree,
            (long)wsStackFree,
            (long)spkStackFree,
            (long)ledStackFree,
            micFps,
            (unsigned long)freeHeap,
            (unsigned long)minFreeHeap,
            (unsigned long)freePsram,
            (unsigned long)totalPsram
        );
    }

    delay(10);
}