#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>
#include <stddef.h>

// ===== CHÂN (GPIO) =====
namespace pin
{
	// oled
	constexpr int OLED_SDA = 41;
	constexpr int OLED_SCL = 42;

	// button
	constexpr int BUTTON = 2;

	// mic INMP441 (I2S_NUM_1, RX)
	constexpr int MIC_SCK = 5;
	constexpr int MIC_WS = 4;
	constexpr int MIC_SD = 6;

	// speaker MAX98357A (I2S_NUM_0, TX)
	constexpr int SPK_BCLK = 15;
	constexpr int SPK_LRCK = 16;
	constexpr int SPK_DOUT = 7;

	// volume potentiometer (ADC1)
	constexpr int VOLUME_POT = 1;

	// RGB Led
	constexpr int RGB_LED = 48;
} // namespace pin

// ===== OLED =====
namespace oled
{
	constexpr int WIDTH = 128;
	constexpr uint32_t I2C_CLOCK_HZ = 400000;
} // namespace oled

// ===== INPUT (NÚT VÀ BIẾN TRỞ) =====
namespace input
{
	// nút nhấn
	constexpr uint32_t DEBOUNCE_MS = 30;
	constexpr uint32_t POLL_MS = 5; // chu kì đọc nút

} // namespace input

// ===== WIFI & WEBSOCKET =====
namespace net
{
	// ----- WIFI -----
	constexpr uint8_t MAX_SAVED_WIFI = 5;
	constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 10000;
	constexpr uint32_t WIFI_RETRY_MS = 3000;
	constexpr uint32_t WIFI_MAX_ROUNDS = 3;
	constexpr uint32_t PORTAL_TIMEOUT_MS = 180000;
	constexpr uint32_t USER_ACTION_TIMEOUT_MS = 10000;
	constexpr const char *AP_SSID = "MINNY_SETUP_WIFI";

	// ----- WEBSOCKET -----
	constexpr bool USE_LOCAL_SERVER = true;
	constexpr const char *WS_HOST = USE_LOCAL_SERVER ? "192.168.1.247" : "chatbot-minny.onrender.com";
	constexpr uint16_t WS_PORT = USE_LOCAL_SERVER ? 8000 : 443;
	constexpr bool WS_USE_SSL = !USE_LOCAL_SERVER;
	constexpr const char *WS_PATH = "/ws/minny";
	constexpr uint32_t WS_RECONNECT_MS = 3000; // Chờ bao lâu thì thử lại
	constexpr uint32_t WS_LOOP_MS = 5;

	constexpr uint8_t WS_CTRL_QUEUE_LEN = 4; // Tối đa 4 tin điều khiển đang chờ
	constexpr uint16_t WS_MSG_BUF_SIZE = 64; // mảng dựng json (dài nhất ~40 byte)

	constexpr uint32_t WS_PING_INTERVAL_MS = 15000;	// Chu kỳ ping
	constexpr uint32_t WS_PONG_TIMEOUT_MS = 5000;	// Thời gian chờ pong tối đa
	constexpr uint8_t WS_PONG_MISS_MAX = 2; 		// Trượt mấy lần thì ngắt

	constexpr uint32_t WS_OPENING_TIMEOUT_MS = 2000;	// Thời gian chờ Opening tối đa
} // namespace net

// ===== TASK FreeRTOS =====
namespace task
{
	struct Cfg
	{
		const char *name;
		uint32_t stack;
		int prio;
		int core;
	};

	constexpr uint32_t HEALTH_CHECK_INTERVAL_MS = 5000;
	constexpr bool LOG_CHECK_HEALTH = true;

	constexpr Cfg OLED = {"Oled_Task", 4096, 1, 1};
	constexpr Cfg BUTTON = {"Button_Task", 2048, 2, 1};
	constexpr Cfg WIFI = {"Wifi_Task", 6144, 2, 0};
	constexpr Cfg NETWORK = {"Network_Task", 8192, 3, 0};
	constexpr Cfg MIC = {"Mic_Task", 6144, 5, 1};
	constexpr Cfg SPK = {"Speaker_Task", 8192, 4, 1};
	constexpr Cfg LED = {"Led_Task", 2048, 1, 1};

} // namespace task

constexpr int32_t NO_TURN = -1;

// ===== AUDIO =====
namespace audio
{
	constexpr uint32_t SAMPLE_RATE = 16000; // Hz
	constexpr uint32_t FRAME_SAMPLES = 320; // 20ms
	constexpr int MIC_DMA_COUNT = 4; // số khối DMA
	constexpr bool MIC_USE_LEFT = true; // dùng kênh trái của INMP441
	constexpr int MIC_SHIFT = 15;
	constexpr uint32_t MIC_READ_TIMEOUT_MS = 100; // thời gian chờ mic ổn định
	constexpr uint8_t LEVEL_FRAMES = 5; // 5 Khung x 20ms = 100ms	

	constexpr size_t STREAM_CAPACITY_BYTES = 160 * 1024;				// dung lượng PCM mục hiêu
	constexpr size_t STREAM_STORAGE_BYTES = STREAM_CAPACITY_BYTES + 1;	// Vùng nhớ cấp phát
	constexpr size_t STREAM_TRIGGER_BYTES = 1;							// Ngưỡng đánh thức task chờ đọc

	constexpr size_t WS_AUDIO_CHUNK_BYTES = FRAME_SAMPLES * sizeof(int16_t); // 640 byte
	constexpr uint32_t MIC_MUTEX_WAIT_MS = 2;

	constexpr uint32_t MIC_TEST_MS = 5000;
	constexpr uint32_t MIC_TEST_FRAMES = MIC_TEST_MS * SAMPLE_RATE / (FRAME_SAMPLES * 1000);
	static_assert(MIC_TEST_FRAMES == 250, "MIC_TEST_FRAMES phai bang 250");

	constexpr uint32_t BUTTON_AUDIO_GUARD_MS = 200; // Lọc âm thanh nút bấm đầu file wav

	constexpr bool LOG_MIC_SUCCESS = true;
	constexpr bool LOG_MIC_ERROR = true;

	constexpr uint8_t MIC_RESULT_QUEUE_LEN = 8;
}

// ===== VAD =====
namespace vad
{
	constexpr bool DIAG_MODE = false;
	constexpr uint32_t DIAG_FRAMES = 1000;
	constexpr uint32_t DIAG_WINDOW_FRAMES = 25;
	constexpr uint8_t DIAG_QUEUE_LEN = 8;

	constexpr uint32_t CALIBRATE_MS = 500;
	constexpr uint32_t CALIBRATE_FRAMES = CALIBRATE_MS * audio::SAMPLE_RATE / (audio::FRAME_SAMPLES * 1000);
	static_assert (CALIBRATE_FRAMES == 25, "Hieu chinh VAD phai gom 25 khung");

	constexpr uint32_t CONFIRM_MS = 100;
	constexpr uint32_t CONFIRM_FRAMES = CONFIRM_MS * audio::SAMPLE_RATE / (audio::FRAME_SAMPLES * 1000);
	static_assert (CONFIRM_FRAMES == 5, "Xac nhan bat dau noi phai gom 5 khung");

	constexpr uint32_t END_SILENCE_MS = 1200;
	constexpr uint32_t END_SILENCE_FRAMES = END_SILENCE_MS * audio::SAMPLE_RATE / (audio::FRAME_SAMPLES * 1000);
	static_assert (END_SILENCE_FRAMES == 60, "Xac nhan noi xong phai gom 60 khung");

	constexpr uint32_t KEEP_CONFIRM_MS = 100;
	constexpr uint32_t KEEP_CONFIRM_FRAMES = KEEP_CONFIRM_MS * audio::SAMPLE_RATE / (audio::FRAME_SAMPLES * 1000);
	static_assert (KEEP_CONFIRM_FRAMES == 5, "Xac nhan tiep tuc noi sau 5 khung (sau im lang)");

	constexpr uint32_t MIN_SPEECH_MS = 200;
	constexpr uint32_t MIN_SPEECH_FRAMES = MIN_SPEECH_MS * audio::SAMPLE_RATE / (audio::FRAME_SAMPLES * 1000);
	static_assert (MIN_SPEECH_FRAMES == 10, "Xac nhan 1 luot it nhat 10 khung hop le");

	constexpr uint32_t MAX_SPEECH_MS = 15000;
	constexpr uint32_t MAX_SPEECH_FRAMES = MAX_SPEECH_MS * audio::SAMPLE_RATE / (audio::FRAME_SAMPLES * 1000);
	static_assert (MAX_SPEECH_FRAMES == 750, "Xac nhan 1 luot toi da 750 khung gom tieng noi va im lang");

	constexpr uint32_t NO_SPEECH_MS = 4000;
	constexpr uint32_t NO_SPEECH_FRAMES = NO_SPEECH_MS * audio::SAMPLE_RATE / (audio::FRAME_SAMPLES * 1000);
	static_assert (NO_SPEECH_FRAMES == 200, "Xac nhan 1 luot qua gioi han cho noi 4s - 200 khung");

	constexpr uint32_t START_RATIO = 3;		// Nhân mức nền -> ngưỡng bắt đầu
	constexpr uint32_t KEEP_RATIO = 2;		// Công mức nền -> ngướng duy trì
	constexpr uint32_t START_MARGIN = 400;	// Bắt đầu nói trừ cho nền
	constexpr uint32_t KEEP_MARGIN = 150;	// Giữ nói trừ cho nền
	constexpr uint32_t MAX_RMS = 32768;		// RMS tối đa

	constexpr int32_t NOISE_SMOOTH_DIVISOR = 8;	// Bộ chia làm mịn tiếng ồn
	constexpr int32_t NOISE_MAX_STEP = 32;		// Giới hạn mỗi lần thay dổi nền động
}

// ===== PREROLL =====
namespace preroll
{
	constexpr uint32_t DURATION_MS = 300;
	constexpr uint32_t FRAME_COUNT = DURATION_MS * audio::SAMPLE_RATE / (audio::FRAME_SAMPLES * 1000);
	static_assert(FRAME_COUNT == 15, "Bo dem preroll phai gom 15 khung");
}

// ===== SPEAKER =====
namespace spk
{
	constexpr bool LOG_SPEAKER = false;
	constexpr bool TONE_TEST_ENABLED = false;
	constexpr int DMA_COUNT = 8;

	constexpr size_t STREAM_CAPACITY_BYTES = 256 * 1024;				// 256 kb trong PSRAM ~ 8 giây PCM
	constexpr size_t STREAM_STORAGE_BYTES = STREAM_CAPACITY_BYTES + 1;	// Vùng nhớ cấp phát
	constexpr size_t STREAM_TRIGGER_BYTES = 1;						// Ngưỡng đánh thức task chờ đọc
	
	constexpr bool USE_LEFT = true;

	constexpr uint32_t PREBUFFER_MS = 300;				// Đệm 300ms trước khi bắt đầu phát
	constexpr uint32_t PREBUFFER_BYTES = PREBUFFER_MS * audio::SAMPLE_RATE * sizeof(int16_t) / 1000;
	static_assert(PREBUFFER_BYTES == 9600, "Prebuffer loa phai bang 9600 byte");

	constexpr uint32_t VOLUME_CHECK_INTERVAL_MS = 50;	// Thời gian mỗi lần đọc Volume

	// biến trở âm lượng
	constexpr uint16_t POT_RAW_MAX = 4095;
	constexpr uint16_t POT_DEADZONE = 60;      // Dưới ngưỡng này coi như tắt tiếng (0)
	constexpr uint16_t VOLUME_SCALE = 256;     // Thang fixed-point [0 .. 256]
	constexpr uint8_t POT_SMOOTH_SHIFT = 3;    // Làm mượt EMA 1/8

	constexpr uint8_t RESULT_QUEUE_LEN = 8;

	constexpr uint32_t SPK_MUTEX_WAIT_MS = 5;	// Thời gian chờ mutex
}

// ===== LED =====
namespace led
{
	constexpr uint32_t TICK_MS = 25;			// LED_TASK MS
	constexpr uint32_t ERROR_FLASH_MS = 800;	// CHU KỲ NHẤP NHÁY KHI LỖI
	constexpr uint32_t LED_MUTEX_WAIT_MS = 5;
	constexpr bool LOG_LED = false; 
}

#endif // CONFIG_H