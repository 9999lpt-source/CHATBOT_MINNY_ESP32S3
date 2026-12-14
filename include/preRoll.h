#ifndef PRE_ROLL_H
#define PRE_ROLL_H

#include <stdint.h>
#include <stddef.h>

void preRollReset();
bool preRollPushFrame(const int16_t* samples, size_t count);
uint32_t preRollGetValidFrames();

# endif //PRE_ROLL_H