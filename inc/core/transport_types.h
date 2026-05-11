/**
 * @file    transport_types.h
 * @brief   Common type definitions for the Transport Module.
 *
 * This header defines all shared data types, callback typedefs, and common
 * structures used across the transport module layers (interfaces, core,
 * protocol implementations, and drivers).
 *
 * @note    This file is platform-independent. No hardware-specific headers
 *          should be included here.
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef TRANSPORT_TYPES_H
#define TRANSPORT_TYPES_H

#ifdef __cplusplus
extern "C" {
#endif

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Standard includes                                                        */
/* ─────────────────────────────────────────────────────────────────────────── */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Module-wide constants                                                    */
/* ─────────────────────────────────────────────────────────────────────────── */

/** @brief Maximum allowed payload size (bytes). Derived from uint16_t LENGTH field minus 1 (CMD). */
#ifndef TRANSPORT_MAX_PAYLOAD_SIZE
#define TRANSPORT_MAX_PAYLOAD_SIZE   1024U
#endif

/** @brief Maximum raw frame size: START(1) + LEN(2) + CMD(1) + PAYLOAD(N) + CRC(2) + EOF(1) */
#define TRANSPORT_MAX_FRAME_SIZE     (1U + 2U + 1U + TRANSPORT_MAX_PAYLOAD_SIZE + 2U + 1U)

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Enumerations                                                             */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Transport module return/status codes.
 */
typedef enum {
    TRANSPORT_OK          = 0,   /**< Operation succeeded                    */
    TRANSPORT_ERR_NULL    = -1,  /**< NULL pointer argument                  */
    TRANSPORT_ERR_PARAM   = -2,  /**< Invalid parameter                     */
    TRANSPORT_ERR_FULL    = -3,  /**< Queue or buffer is full                */
    TRANSPORT_ERR_EMPTY   = -4,  /**< Queue or buffer is empty               */
    TRANSPORT_ERR_INIT    = -5,  /**< Not initialised or init failed         */
    TRANSPORT_ERR_BUSY    = -6,  /**< Resource busy                          */
    TRANSPORT_ERR_CRC     = -7,  /**< CRC mismatch                          */
    TRANSPORT_ERR_FRAME   = -8,  /**< Frame format error (bad EOF, etc.)     */
    TRANSPORT_ERR_TIMEOUT = -9,  /**< Operation timed out                    */
} TransportStatus_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Data structures                                                          */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Parsed frame delivered from parser to application.
 *
 * @warning The @c data pointer is only valid inside the FrameHandler callback
 *          scope. If the application needs the data beyond the callback, it
 *          must copy it.
 */
typedef struct {
    uint8_t   command;    /**< Command / message-type byte                    */
    uint8_t  *data;       /**< Pointer to payload (valid in callback only!)   */
    uint16_t  dataLen;    /**< Payload length in bytes                        */
} ParsedFrame_t;

/**
 * @brief Raw (serialised) frame produced by the packer.
 *
 * @warning The @c buf pointer is only valid inside the PackDoneCb callback
 *          scope. The TxQueue must copy the content before returning.
 */
typedef struct {
    uint8_t  *buf;        /**< Pointer to serialised frame bytes              */
    uint16_t  len;        /**< Total frame length in bytes                    */
} RawFrame_t;

/**
 * @brief UART hardware configuration passed to IUartDriver.init().
 *
 * Fields are intentionally generic; platform drivers cast or map as needed.
 */
typedef struct {
    uint32_t  baudrate;   /**< Baud rate (e.g. 9600, 115200)                  */
    uint8_t   parity;     /**< 0 = none, 1 = even, 2 = odd (platform-mapped) */
    uint8_t   stopBits;   /**< 1 or 2 stop bits                               */
    uint8_t   wordLength; /**< Data bits: 8 or 9                               */
    void     *instance;   /**< Opaque pointer to HW peripheral (e.g. USART1)  */
} UartHwConfig_t;

/**
 * @brief Runtime error statistics maintained by UartManager.
 */
typedef struct {
    uint32_t  rxOverflowCount;   /**< Bytes dropped because RxQueue was full  */
    uint32_t  crcErrorCount;     /**< Frames with CRC mismatch                */
    uint32_t  eofErrorCount;     /**< Frames with wrong EOF byte              */
    uint32_t  txErrorCount;      /**< driver.send() failures                   */
    uint32_t  txQueueFullCount;  /**< Frames dropped because TxQueue was full */
    uint32_t  parserResetCount;  /**< Parser forced resets (error recovery)    */
} UartErrorStats_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Callback typedefs                                                        */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Called by the driver in ISR context when a byte is received.
 *
 * @param[in] byte  The received byte.
 * @param[in] ctx   User context pointer registered with the driver.
 *
 * @warning This runs in ISR — must be fast, no blocking.
 */
typedef void (*RxByteCb_t)(uint8_t byte, void *ctx);

/**
 * @brief Called by the parser when a complete, valid frame has been assembled.
 *
 * @param[in] frame  Parsed frame (pointer valid only during this call).
 * @param[in] ctx    User context pointer registered with the parser.
 */
typedef void (*ParseDoneCb_t)(const ParsedFrame_t *frame, void *ctx);

/**
 * @brief Called by the packer when a frame has been serialised and is ready to send.
 *
 * @param[in] frame  Raw frame (pointer valid only during this call).
 * @param[in] ctx    User context pointer registered with the packer.
 */
typedef void (*PackDoneCb_t)(const RawFrame_t *frame, void *ctx);

/**
 * @brief Application-level callback for received frames (forwarded by UartManager).
 *
 * @param[in] frame  Parsed frame (pointer valid only during this call).
 * @param[in] ctx    User context pointer registered with UartManager.
 */
typedef void (*FrameHandler_t)(const ParsedFrame_t *frame, void *ctx);

#ifdef __cplusplus
}
#endif

#endif /* TRANSPORT_TYPES_H */
