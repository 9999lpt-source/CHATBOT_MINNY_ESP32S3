#ifndef PRE_ROLL_H
#define PRE_ROLL_H

#include <stdint.h>
#include <stddef.h>

void preRollReset();                                            // Reset bộ đếm
bool preRollPushFrame(const int16_t* samples, size_t count);    // Thêm dữ liệu vào buffer
uint32_t preRollGetValidFrames();                               // Số khung hợp lệ

/*
Trả về vị trí khung mong muốn
0: Cũ nhất
1: khung kế tiếp
validFrames - 1: mới nhất
>= validFrames: nullptr
*/
const int16_t* preRollGetFrame(uint32_t logicalIndex);

# endif //PRE_ROLL_H