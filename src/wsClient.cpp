#include "wsClient.h"
#include "config.h"
#include "protocol.h"
#include <Arduino.h>
#include "freertos/stream_buffer.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include <atomic>
#include <WebSocketsClient.h>

// ===== DỮ LIỆU NỘI BỘ =====
static WebSocketsClient ws;
static WsStatusCallback statusCallback = NULL;
static WsMessageCallback messageCallback = NULL;

static std::atomic<bool> wantConnected{false};				// Ý định muốn nối/ngắt
static bool began = false;									// Trạng thái khởi tạo của ws.begin()/beginSSL()
static std::atomic<bool> connected{false};					// Đã kết nối, sẵn sàng sử dụng
static std::atomic<bool> transportResetRequested{false};	// Yêu cầu ngắt để nối lại sau khi nối không thành công

//===== BỘ NHỚ ĐỆM ÂM THANH =====
static uint8_t* audioStorage = nullptr; 			// Con trỏ đến vùng chứa PCM trong PSRAM
static StaticStreamBuffer_t audioStruct;			// Cau truc quan ly
static StreamBufferHandle_t audioStream = nullptr;	// Handle các Streambuffer sử dụng.

static uint32_t audioOpeningSinceMs = 0; 			// Bộ đếm thời gian khi AudioPhase::Opening

// TRạng thái PCM (chờ, gửi, xả)
enum class AudioPhase : uint8_t
{
	Waiting,
	Opening,
	Streaming,
	Draining
};
static AudioPhase audioPhase = AudioPhase::Waiting;

static int32_t audioTurn = NO_TURN;			// Turn do Mic và Network dùng
static int32_t networkTurn = NO_TURN;		// Turn do Network và Server dùng
static int32_t lastPreparedTurn = NO_TURN;	// Turn thành công gần nhất
static bool audioEndRequested = false;		// Phía thu đã yêu cầu kết thúc lượt, không nhận thêm PCM.

static SemaphoreHandle_t audioMutex = nullptr;
static std::atomic<int32_t> failedAudioTurn(NO_TURN);


//===== CẤU TRÚC CLIENT MESSAGE =====
struct ControlMsg
{
	ClientMsg type;
	int32_t turn;
};
static QueueHandle_t ctrlQueue = NULL;

// ===== HÀM CHỐNG LỖI LƯỢT CŨ ĐÈ LỖI LƯỢT MỚI =====
static void markAudioFailure(int32_t turn)
{
	if (turn < 0) return;

	int32_t previous = failedAudioTurn.load();

	while(previous < turn)
		if (failedAudioTurn.compare_exchange_weak(previous, turn)) break;
}


// ===== HÀM KIỂM TRA THỜI GIAN CHỜ TRONG OPENING (KHÔNG TỰ GIỮ MUTEX) =====
static bool isOpeningTimeOutLocked()
{
	bool isOpening = audioPhase == AudioPhase::Opening;
	bool isTimeOut = (uint32_t)(millis() - audioOpeningSinceMs)
					>= net::WS_OPENING_TIMEOUT_MS;
	return isOpening && isTimeOut;
}

// ===== HÀM KIỂM TRA ĐIỀU KIỆN NHẬN PCM =====
static bool canAcceptAudioLocked(int32_t turn)
{
	bool validPhase = (audioPhase == AudioPhase::Opening 
					|| audioPhase == AudioPhase::Streaming);

	bool valid = connected.load()
				&& !transportResetRequested.load()
				&& validPhase
				&& !audioEndRequested
				&& audioTurn == turn
				&& failedAudioTurn.load() != turn;
	return valid;
}

// ===== SẴN SÀNG NHẬN PCM TỪ BÊN NGOÀI =====
bool wsAudioReady(int32_t turn)
{
	if (audioMutex == nullptr)
		return false;
	if (xSemaphoreTake(audioMutex, 0) != pdTRUE)
		return false;

	bool ready = canAcceptAudioLocked(turn);
	xSemaphoreGive(audioMutex);
	return ready;
}

// ===== NHẬN PCM =====
bool wsPushAudio(const uint8_t *data, size_t len, int32_t turn,  WsPushError* error)
{
	if (error != nullptr)
		*error =  WsPushError::None;
	
	auto fail = [&](WsPushError reason) -> bool
	{
		if (error != nullptr)
			*error = reason;
		return false;
	};

	// 1. Kiểm tra đầu vào
	if (data == nullptr || len == 0 || (len % 2) != 0)
		return fail(WsPushError::BadInput);
	if (audioMutex == nullptr || audioStream == nullptr)
		return fail(WsPushError::NotInitialized);
	
	// 2. chiếm quyền truy cập không chờ đợi (audioMutex, 0)
	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(audio::MIC_MUTEX_WAIT_MS)) != pdTRUE)
	{
		markAudioFailure(turn);
		return fail(WsPushError::MutexBusy);
	}

	// 3. Đảm bảo kết nối, đúng phiên, đúng lượt
	if (!canAcceptAudioLocked(turn))
	{
		xSemaphoreGive(audioMutex);
		return fail(WsPushError::InvalidState);
	}

	// 4. Chống chàn & ghi nguyên khung
	if (xStreamBufferSpacesAvailable(audioStream) < len) //kiểm tra chỗ trống
	{
		markAudioFailure(turn);
		xSemaphoreGive(audioMutex);
		return fail(WsPushError::BufferFull);
	}

	// ghi vào bộ đệm
	size_t written = xStreamBufferSend(audioStream, data, len, 0);

	if (written != len)
	{
		markAudioFailure(turn);
		xSemaphoreGive(audioMutex);
		return fail(WsPushError::PartialWrite);
	}

	xSemaphoreGive(audioMutex);
	return true;
}

void wsFlagAudioFailure(int32_t turn)
{
	markAudioFailure(turn);
}

// ===== RESET BỘ ĐỆM, TRẠNG THÁI (KHÔNG TỰ GIỮ MUTEX) ===== 
static bool resetLocalAudioLocked()
{
	if (audioStream == nullptr)
		return false;
	
	audioPhase = AudioPhase::Waiting;
	audioTurn = NO_TURN;
	audioEndRequested = false;
	audioOpeningSinceMs = 0;

	BaseType_t ok = xStreamBufferReset(audioStream);
	return ok == pdPASS;
}

// ===== RESET BỘ ĐỆM, TRẠNG THÁI (TỰ GIỮ MUTEX) =====
static bool resetLocalAudio()
{
	if (audioMutex == nullptr)
		return false;
	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(20)) != pdTRUE)
		return false;
	
	bool ok = resetLocalAudioLocked();
	
	xSemaphoreGive(audioMutex);
	return ok;
}

// ===== HÀM CHUẨN BỊ CỤC BỘ VÀ YÊU CẦU MỞ LƯỢT =====
bool wsBeginAudio(int32_t turn)
{
	if (turn < 0 ||
		!connected.load() ||
		transportResetRequested.load() ||
		audioMutex == nullptr ||
		audioStream == nullptr ||
		ctrlQueue == NULL)
		return false;
		
	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(audio::MIC_MUTEX_WAIT_MS)) != pdTRUE)
		return false;

	if (!connected.load() ||
		transportResetRequested.load() ||
		turn <= lastPreparedTurn)
	{
		xSemaphoreGive(audioMutex);
		return false;
	}

	if (!wsSendControl(ClientMsg::AudioStart, turn))
	{
		xSemaphoreGive(audioMutex);
		return false;
	}

	if (!resetLocalAudioLocked())
	{
		transportResetRequested.store(true);
		xSemaphoreGive(audioMutex);
		return false;
	}

	audioTurn = turn;
	lastPreparedTurn = turn;
	audioOpeningSinceMs = millis();
	audioPhase = AudioPhase::Opening;

	xSemaphoreGive(audioMutex);
	return true;
}

// ===== HÀM GỬI TIN JSON =====
static bool sendControlNow(ClientMsg type, int32_t turn)
{
	char buf[net::WS_MSG_BUF_SIZE];
	size_t len = buildClientMsg(buf, sizeof(buf), type, turn);
	
	if (len == 0)
		return false;

	bool ok = ws.sendTXT(buf, len);

	if (ok && connected.load())
		Serial.printf("[WS] GUI: %s\n", buf);

	return ok && connected.load();
}

// ===== CẬP NHẬT TRẠNG THÁI KẾT NỐI =====
static void setConnected(bool value)
{
	if (!value)
		networkTurn = NO_TURN;

	if (connected.load() == value)
		return;

	// Kết nối
	if (value)
	{
		if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(20)) != pdTRUE)
		{
			Serial.println("[WS] chiem mutex khi noi that bai");
			transportResetRequested.store(true);
			return;
		}
		xQueueReset(ctrlQueue);

		if (!resetLocalAudioLocked())
		{
			xSemaphoreGive(audioMutex);
			Serial.println("[WS] reset audio khi noi that bai");
			transportResetRequested.store(true);
			return;
		}
		networkTurn = NO_TURN;
		connected.store(true);
		xSemaphoreGive(audioMutex);

		if (statusCallback != NULL)
			statusCallback(WsStatus::Connected);
	}
	// ngắt kết nối
	else 
	{
		connected.store(false);
		if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(20)) == pdTRUE)
		{
			xQueueReset(ctrlQueue);
			if (!resetLocalAudioLocked())
				Serial.println("[WS] reset audio khi ngat that bai");
			xSemaphoreGive(audioMutex);
		}
		else
		{
			Serial.println("[WS] chiem mutex khi ngat that bai");
		}

		if (statusCallback != NULL)
			statusCallback(WsStatus::Disconnected);
	}
}

// ===== XỬ LÝ LỖI TRUYỀN MẠNG =====
static void failTransport()
{
	Serial.println("[WS] Loi truyen - ngat ket noi");
	ws.disconnect();
	setConnected(false);
}

// ====== LẮNG NGHE SỰ KIỆN WS =====
static void onWsEvent(WStype_t type, uint8_t *payload, size_t length)
{
	switch (type)
	{
	// có kết nối
	case WStype_CONNECTED:
		Serial.printf("[WS] Da ket noi den: %s\n", (const char *)payload);
		setConnected(true);
		break;

	// ngắt kết nối
	case WStype_DISCONNECTED:
		// Serial.println("[WS] Mat ket noi");
		setConnected(false);
		break;

	// nhận được ti mới
	case WStype_TEXT:
	{
		ServerMessage m;
		if (parseServerMessage((const char *)payload, length, m))
		{
			if (messageCallback != NULL)
				messageCallback(m);
		}
		else
		{
			size_t n = (length < 100) ? length : 100;
			Serial.printf("[WS] Tin khong hop le (%u byte): %.*s\n",
							(unsigned)length, (int)n, (const char *)payload);
		}
		break;
	}

	default:
		break;
	}
}

// ===== CÁC HÀM CON TRONG wsTask() =====
// === TRẠNG THÁI KẾT NỐI WS =====
static void wsTaskConnection()
{
	bool want = wantConnected.load();

	if (want && !began) // NỐI
	{
		if (net::WS_USE_SSL)
			ws.beginSSL(net::WS_HOST, net::WS_PORT, net::WS_PATH);
		else
			ws.begin(net::WS_HOST, net::WS_PORT, net::WS_PATH);

		ws.enableHeartbeat(net::WS_PING_INTERVAL_MS, net::WS_PONG_TIMEOUT_MS, net::WS_PONG_MISS_MAX);
		began = true;
	}
	else if (!want && began) // NGẮT
	{
		ws.disconnect();
		began = false;
		setConnected(false);
	}

	if (began) // ĐANG NỐI
		ws.loop();
}

static void dropTransport()
{
    failTransport();
    began = false;
}

static void wsTaskRecoverTransport()
{
	if (!transportResetRequested.load())
		return;

	dropTransport();
	transportResetRequested.exchange(false);
}

// === XỬ LÝ TÍN HIỆU audio_start ===
static void wsTaskAudioStart(ControlMsg m, int32_t &lastStartedTurn)
{
	// Kiểm tra tín hiệu AudioStart
	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(20)) != pdTRUE)
	{
		dropTransport();
		return;
	}
	bool validBegin = connected.load() &&
					audioTurn == m.turn &&
					audioPhase == AudioPhase::Opening &&
					!transportResetRequested.load() &&
					!isOpeningTimeOutLocked() &&
					failedAudioTurn.load() != m.turn;
	xSemaphoreGive(audioMutex);
	if (m.turn <= lastStartedTurn || !validBegin)
		return;

	// Kiểm tra NetworkTurn
	if (networkTurn != NO_TURN)
	{
		if (!sendControlNow(ClientMsg::Cancel, networkTurn))
		{
			networkTurn = NO_TURN;
			dropTransport();
			return;
		}
		networkTurn = NO_TURN;
	}

	// Kiểm tra lại sau khi gửi Cancel
	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(20)) != pdTRUE)
	{
		dropTransport();
		return;
	}
	bool validAfterCancel = connected.load() &&
					audioTurn == m.turn &&
					audioPhase == AudioPhase::Opening &&
					!transportResetRequested.load() &&
					!isOpeningTimeOutLocked() &&
					failedAudioTurn.load() != m.turn;

	xSemaphoreGive(audioMutex);
	if (!validAfterCancel)
		return;

	// Gửi audio_start
	if (!sendControlNow(ClientMsg::AudioStart, m.turn))
	{
		dropTransport();
		return;
	}

	networkTurn = m.turn;
	lastStartedTurn = m.turn;

	// Kiểm tra sau khi gửi audio_start
	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(20)) != pdTRUE)
	{
		networkTurn = NO_TURN;
		dropTransport();
		return;
	}
	bool validAfterStart = connected.load() &&
					audioTurn == m.turn &&
					audioPhase == AudioPhase::Opening &&
					!transportResetRequested.load() &&
					!isOpeningTimeOutLocked() &&
					failedAudioTurn.load() != m.turn;

	if (validAfterStart)
	{
		// Cập nhật audioPhase
		audioPhase = audioEndRequested ?
					AudioPhase::Draining :
					AudioPhase::Streaming;
	}

	xSemaphoreGive(audioMutex);

	if (!validAfterStart)
	{
		if (!sendControlNow(ClientMsg::Cancel, networkTurn))
		{
			networkTurn = NO_TURN;
			dropTransport();
			return;
		}
		networkTurn = NO_TURN;
	}
}

// === XỬ LÝ TÍN HIỆU audio_end ===
static void wsTaskAudioEnd(ControlMsg m)
{
	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(20)) == pdTRUE)
	{
		if (audioTurn == m.turn && audioPhase == AudioPhase::Streaming)
			audioPhase = AudioPhase::Draining;
		xSemaphoreGive(audioMutex);
	}
	else dropTransport();
}

// === XỬ LÝ TÍN HIỆU cancel ===
static void wsTaskCancel(ControlMsg m)
{
	int32_t oldTurn = NO_TURN;
	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(20)) == pdTRUE)
	{
		if (audioTurn != NO_TURN && (m.turn == NO_TURN || m.turn == audioTurn))
			oldTurn = audioTurn;
		xSemaphoreGive(audioMutex);
	}
	else dropTransport();

	if (oldTurn != NO_TURN && connected.load())
	{
		if (!resetLocalAudio() || !sendControlNow(ClientMsg::Cancel, oldTurn))
			dropTransport();
	}
}

// === TRUYỀN PCM VÀ KẾT THÚC LƯỢT ===
static void wsTaskPumpAudio(uint8_t *chunk, size_t chunkSize)
{
    size_t n = 0;
    int32_t turn = NO_TURN;
    bool broken = false;
	bool resetOk = false;
    bool endReady = false;

	// Điều kiện đọc và gửi PCM
	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(20)) == pdTRUE)
	{
		turn = audioTurn;
		
		if (audioPhase != AudioPhase::Waiting)
		{
			if (isOpeningTimeOutLocked())
				markAudioFailure(turn);
			broken = (failedAudioTurn.load() == turn);
			bool canPump = (audioPhase == AudioPhase::Streaming ||
							audioPhase == AudioPhase::Draining) &&
							(turn == networkTurn);
			if (broken)
			{
				resetOk = resetLocalAudioLocked();
			}
			else if (canPump)
			{
				n = xStreamBufferReceive(audioStream, chunk, chunkSize, 0);
				endReady = (n == 0 && audioPhase == AudioPhase::Draining);

				if (endReady)
					resetOk = resetLocalAudioLocked();
			}
		}
		xSemaphoreGive(audioMutex);
	}
	else dropTransport();

	if (!began ||
		!connected.load() ||
		transportResetRequested.load())
		return;

	// Lượt lỗi
	if (broken)
	{
		if (!resetOk)
		{
			networkTurn = NO_TURN;
			dropTransport();
			return;
		}

		if (networkTurn != NO_TURN)
		{
			if (!sendControlNow(ClientMsg::Cancel, networkTurn))
			{
				networkTurn = NO_TURN;
				dropTransport();
				return;
			}
			networkTurn = NO_TURN;
		}
	}

	// Lượt cũ bị thay thế trên đường truyền
	else if (networkTurn != NO_TURN && networkTurn != turn)
	{
		if (!sendControlNow(ClientMsg::Cancel, networkTurn))
		{
			networkTurn = NO_TURN;
			dropTransport();
			return;
		}
		networkTurn = NO_TURN;
	}

	// 2. Lượt bình thường (n byte PCM đọc từ PSRAM)
	else if (n > 0)
	{
		if (!ws.sendBIN(chunk, n))
			dropTransport();
	}

	 // Gửi PCM xong
	else if (endReady)
	{
		if (!resetOk)
		{
			dropTransport();
			return;
		}

		ClientMsg msg = (failedAudioTurn.load() == turn) ?
						ClientMsg::Cancel :
						ClientMsg::AudioEnd;

		if (!sendControlNow(msg, turn))
		{
			networkTurn = NO_TURN;
			dropTransport();
			return;
		}
		networkTurn = NO_TURN;
	}
}

// === HOÀN THÀNH CUNG CẤP PCM (thay cho wsTaskAudioEnd) ===
bool wsEndAudio(int32_t turn)
{
	if (turn < 0 ||
		audioMutex == nullptr ||
		audioStream == nullptr ||
		ctrlQueue == NULL)
		return false;

	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(audio::MIC_MUTEX_WAIT_MS)) != pdTRUE)
		return false;

	if (!canAcceptAudioLocked(turn))
	{
		xSemaphoreGive(audioMutex);
		return false;
	}

	audioEndRequested = true;

	if (audioPhase == AudioPhase::Streaming)
		audioPhase = AudioPhase::Draining;

	xSemaphoreGive(audioMutex);
	return true;
}

// === HỦY LƯỢT THU CỤC BỘ (thay cho wsTaskCancel)
bool wsCancelAudio(int32_t turn)
{
	if (turn < 0 ||
		audioMutex == nullptr ||
		audioStream == nullptr ||
		ctrlQueue == NULL)
		return false;


	if (xSemaphoreTake(audioMutex, pdMS_TO_TICKS(audio::MIC_MUTEX_WAIT_MS)) != pdTRUE)
		return false;

	if (!connected.load() ||turn != audioTurn || audioPhase == AudioPhase::Waiting)
	{
		xSemaphoreGive(audioMutex);
		return false;
	}

	bool resetOk = resetLocalAudioLocked();
	if (!resetOk)
		transportResetRequested.store(true);

	xSemaphoreGive(audioMutex);
	return resetOk;
}

//===== NETWORK TASK (TASK CHÍNH) =====
static void wsTask(void *pvParameters)
{
	ws.onEvent(onWsEvent);
	ws.setReconnectInterval(net::WS_RECONNECT_MS);

	int32_t lastStartedTurn = NO_TURN;
	uint8_t chunk[audio::WS_AUDIO_CHUNK_BYTES];

	for (;;)
	{
		// === NỐI, NGẮT, GIỮ WS ===
		wsTaskConnection();
		wsTaskRecoverTransport();

		// === XỬ LÝ TÍN HIỆU ĐIỀU KHIỂN ===
		if (began && connected.load())
		{
			ControlMsg m;
			if (xQueueReceive(ctrlQueue, &m, 0) == pdTRUE)
			{
				if (m.type == ClientMsg::AudioStart)
					wsTaskAudioStart(m, lastStartedTurn);
				else if (m.type == ClientMsg::AudioEnd)
					wsTaskAudioEnd(m);
				else if (m.type == ClientMsg::Cancel)
					wsTaskCancel(m);
			}
		}

		wsTaskRecoverTransport();

		// === TRUYỀN PCM / LỆNH KẾT THÚC ===
		if (began && connected.load())
		{
			wsTaskPumpAudio(chunk, sizeof(chunk));
		}
		vTaskDelay(pdMS_TO_TICKS(net::WS_LOOP_MS));
	}
}

// ===== HÀM HỖ TRỢ KHỞI TẠO, DỌN TÀI NGUYÊN =====
static void cleanupWsInit()
{
	if (audioMutex != nullptr)
	{
		vSemaphoreDelete(audioMutex);
		audioMutex = nullptr;
	}

	if (ctrlQueue != nullptr)
	{
		vQueueDelete(ctrlQueue);
		ctrlQueue = nullptr;
	}

	if (audioStream != nullptr)
	{
		vStreamBufferDelete(audioStream);
		audioStream = nullptr;
	}

	if (audioStorage != nullptr)
	{
		heap_caps_free(audioStorage);
		audioStorage = nullptr;
	}
}

// ===== CẤU HÌNH WEBSOCKET =====
void initWs(WsStatusCallback onStatus, WsMessageCallback onMessage)
{
	if (audioStorage != nullptr || ctrlQueue != nullptr)
		return;

	// CẤP PHÁT BỘ NHỚ CHỨ PCM TRONG PSRAM
	audioStorage = static_cast<uint8_t*>(heap_caps_malloc(audio::STREAM_STORAGE_BYTES,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
	if (audioStorage != nullptr) Serial.println("[WS] PSRAM OK");
	else if (audioStorage == nullptr)
	{
		Serial.println("[WS] PSRAM FAIL");
		return;
	}

	// TẠO STREAMBUFFER
	audioStream = xStreamBufferCreateStatic
	(
		audio::STREAM_STORAGE_BYTES,
		audio::STREAM_TRIGGER_BYTES,
		audioStorage, &audioStruct
	);
	if (audioStream != nullptr) Serial.println("[WS] STREAMBUFFER OK");
	else if (audioStream == nullptr)
	{
		Serial.println("[WS] StreamBuffer FAIL");
		cleanupWsInit();
		return;
	}

	// TẠO HÀNG ĐỢI
	ctrlQueue = xQueueCreate(net::WS_CTRL_QUEUE_LEN, sizeof(ControlMsg));
	if (ctrlQueue != NULL) Serial.println("[WS] QUEUE OK");
	else if (ctrlQueue == NULL)
	{
		Serial.println("[WS] Queue FAIL");
		cleanupWsInit();
		return;
	}

	// CHUẨN BỊ MUTEX
	audioMutex = xSemaphoreCreateMutex();
	if (audioMutex != nullptr) {
		Serial.printf("[WS] Tick=%lu ms, MIC mutex wait=%lu ticks\n",
    				(unsigned long)portTICK_PERIOD_MS,
    				(unsigned long)pdMS_TO_TICKS(
        			audio::MIC_MUTEX_WAIT_MS)
		);
	}
	else if (audioMutex == nullptr)
	{
		Serial.println("[WS] Audio mutex FAIL");
		cleanupWsInit();
		return;
	}

	// TẠO Ws_Task
	statusCallback = onStatus;
	messageCallback = onMessage;
	BaseType_t ok = xTaskCreatePinnedToCore(
		wsTask,
		task::NETWORK.name,
		task::NETWORK.stack,
		nullptr,
		task::NETWORK.prio,
		nullptr,
		task::NETWORK.core
	);

	// Khởi tạo Network_Task
	if (ok == pdPASS) Serial.println("[WS] Network_Task OK");
	else if (ok != pdPASS)
	{
		Serial.println("[WS] Network_Task FAIL");
		cleanupWsInit();
		return;
	}

	Serial.printf("[WS] Audio ready, capacity=%u bytes\n",(unsigned)xStreamBufferSpacesAvailable(audioStream));
}

// ===== MỞ KẾT NỐI ĐẾN SERVER =====
void wsStart() { wantConnected.store(true); }
// ===== NGẮT KẾT NỐI SERVER =====
void wsStop() { wantConnected.store(false); }

// ===== LƯU TIN VÀO QUEUE =====
bool wsSendControl(ClientMsg type, int32_t turn)
{
	if (ctrlQueue == NULL || !connected.load())
		return false;
	ControlMsg m = {type, turn};
	return xQueueSend(ctrlQueue, &m, 0) == pdTRUE;
}