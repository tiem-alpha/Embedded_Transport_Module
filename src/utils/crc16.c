/**
 * @file    crc16.c
 * @brief   CRC-16/MCRF4XX implementation (bit-by-bit, no lookup table).
 *
 * @see     crc16.h for API documentation.
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#include "utils/crc16.h"

/** @brief CRC-16/MCRF4XX polynomial (reflected). */
#define CRC16_POLY  0x8408U

/** @brief CRC-16/MCRF4XX initial value. */
#define CRC16_INIT  0xFFFFU

uint16_t CRC16_Update(uint16_t crc, uint8_t byte)
{
    crc ^= (uint16_t)byte;
    for (uint8_t i = 0U; i < 8U; i++) {
        if (crc & 0x0001U) {
            crc = (crc >> 1U) ^ CRC16_POLY;
        } else {
            crc >>= 1U;
        }
    }
    return crc;
}

uint16_t CRC16_Calc(const uint8_t *data, uint16_t len)
{
    uint16_t crc = CRC16_INIT;
    if (data == NULL) {
        return crc;
    }
    for (uint16_t i = 0U; i < len; i++) {
        crc = CRC16_Update(crc, data[i]);
    }
    return crc;
}
