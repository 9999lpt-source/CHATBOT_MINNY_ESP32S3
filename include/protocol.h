#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>
#include <stddef.h>

constexpr size_t MAX_SERVER_MSG = 512;
constexpr uint8_t MAX_COMMAND_ACTIONS = 4;
constexpr size_t MAX_ACTION_LEN = 24;

enum class ClientMsg : uint8_t
{
	AudioStart,
	AudioEnd,
	Cancel
};

size_t buildClientMsg(char *out, size_t outSize, ClientMsg type, int32_t turn);

// ===== TIN SERVER -> ESP32 =====
enum class ServerMsg: uint8_t
{
	State,
	Command,
	TtsStart,
	TtsEnd,
	Error,
	MusicTitle
};

// ===== CÁC GIÁ TRỊ CỦA STATE =====
enum class ServerState: uint8_t
{
	None,
	Transcribing,
	Thinking
};

// ===== CÁC GIÁ TRỊ CỦA ERROR =====
enum class ErrorCode: uint8_t
{
	None,
	Unknown,
	BadMessage,
	AudioTooShort,
	SttFailed,
	SttEmpty,
	LlmFailed,
	TtsFailed,
	MusicNotFound,
	Internal
};

// ===== CẤU TRÚC TYPE TỪ SERVER =====
struct ServerMessage {
	ServerMsg type;
	int32_t turn;		// NO_TURN khi không có turn
	ServerState state;	// Chỉ có nghĩa khi type = state
	ErrorCode code;		// Chỉ có nghĩa khi type = error
	bool recoverable;	// Chỉ có nghĩa khi type = error
	uint8_t actionCount;
	char actions[MAX_COMMAND_ACTIONS][MAX_ACTION_LEN];
};

// TRUE: thành công -> out = kết quả, FALSE: thất bại -> out không đổi.
bool parseServerMessage(const char *json, size_t len, ServerMessage &out);

#endif // PROTOCOL_H
