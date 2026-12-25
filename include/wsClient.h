#ifndef WS_CLIENT_H
#define WS_CLIENT_H

#include "protocol.h"

enum class WsStatus
{
	Disconnected,
	Connected
};

// danh sách lỗi trong wsPushAudio()
enum class WsPushError : uint8_t
{
    None = 0,
    BadInput = 1,
    NotInitialized = 2,
    MutexBusy = 3,
    InvalidState = 4,
    BufferFull = 5,
    PartialWrite = 6
};

typedef void (*WsStatusCallback)(WsStatus status);
typedef void (*WsMessageCallback)(const ServerMessage &msg);
typedef void (*WsBinaryCallback)(const uint8_t *data, size_t len);

void initWs(WsStatusCallback onStatus, WsMessageCallback onMessage, WsBinaryCallback onBinary);

void wsStart(); // muốn kết nói (chỉ gắn cờ)
void wsStop();	// muốn ngắt (chỉ gắn cờ)

bool wsBeginAudio(int32_t turn); // [MIC] Chuẩn bị cục bộ và yêu cầu mở lượt
bool wsAudioReady(int32_t turn); // [MIC] Kiểm tra có thể đẩy PCM không
bool wsPushAudio(const uint8_t *data, size_t len, int32_t turn, WsPushError* error = nullptr);	// [MIC] đẩy PCM vào streamBuffer 
bool wsEndAudio(int32_t turn); // [MIC] Ngừng nhận PCM mới, xả hết PCM còn lại.
bool wsCancelAudio(int32_t turn); // [MIC] Hủy lượt thu cục bộ, xóa PCM tồn 
void wsFlagAudioFailure(int32_t turn); // Đánh dấu lượt lỗi


int32_t wsGetStackHighWaterMark(); // Kiểm tra sức khỏe 

#endif // WS_CLIENT_H