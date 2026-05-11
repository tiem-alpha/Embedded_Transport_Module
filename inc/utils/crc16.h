/**
 * @file    crc16.h
 * @brief   CRC-16/MCRF4XX calculation utility.
 *
 * Polynomial: 0x8408 (reflected representation of 0x1021).
 * Init value: 0xFFFF.
 * Used by the CustomProtocol parser and packer to verify/generate CRC
 * over the CMD + DATA region of each frame.
 *@author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef CRC16_H
#define CRC16_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/**
 * @brief Compute CRC-16/MCRF4XX over a data buffer.
 *
 * @param[in] data  Pointer to the data buffer.
 * @param[in] len   Number of bytes to process.
 * @return    16-bit CRC value.
 */
uint16_t CRC16_Calc(const uint8_t *data, uint16_t len);

/**
 * @brief Incrementally update an existing CRC with one additional byte.
 *
 * Useful when computing CRC byte-by-byte inside a parser state machine
 * without buffering the entire payload.
 *
 * @param[in] crc   Current CRC accumulator value.
 * @param[in] byte  Next data byte.
 * @return    Updated 16-bit CRC value.
 */
uint16_t CRC16_Update(uint16_t crc, uint8_t byte);

#ifdef __cplusplus
}
#endif

#endif /* CRC16_H */
