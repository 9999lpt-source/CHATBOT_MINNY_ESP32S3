#ifndef CONTROL_LED_H
#define CONTROL_LED_H

#include <stdint.h>

enum class LedState : uint8_t
{
	Disconnected = 0,
	Idle = 1,
	Listening = 2,
	Processing = 3,
	Speaking = 4,
	Error = 5
};

void initLed();
void ledSetState(LedState state);
void ledSetCommand(const char *cmd);
int32_t ledGetStackHighWaterMark();

#endif // CONTROL_LED_H