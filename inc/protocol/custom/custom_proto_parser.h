/**
 * @file    custom_proto_parser.h
 * @brief   CustomProtocol frame parser — default IPacketParser implementation.
 *
 * Parses the wire format:
 *   START(0xAC) | LENGTH(2B) | CMD(1B) | DATA(NB) | CRC16(2B) | EOF(0xBB)
 *
 * Implements a byte-by-byte FSM with per-instance state.  CRC is computed
 * incrementally as bytes arrive (no separate pass over the buffer).
 *
 * @see     i_packet_parser.h
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef CUSTOM_PROTO_PARSER_H
#define CUSTOM_PROTO_PARSER_H

#ifdef __cplusplus
extern "C" {
#endif

#include "interface/i_packet_parser.h"

/* ─────────────────────────────────────────────────────────────────────────── */
/*  FSM states                                                               */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Parser FSM state enumeration.
 */
typedef enum {
    PARSER_STATE_WAIT_START = 0,  /**< Waiting for START byte (0xAC)         */
    PARSER_STATE_READ_LEN_HIGH,   /**< Reading LENGTH high byte              */
    PARSER_STATE_READ_LEN_LOW,    /**< Reading LENGTH low byte               */
    PARSER_STATE_READ_COMMAND,    /**< Reading COMMAND byte                   */
    PARSER_STATE_READ_DATA,       /**< Reading DATA bytes (N bytes)           */
    PARSER_STATE_READ_CRC_HIGH,   /**< Reading CRC16 high byte               */
    PARSER_STATE_READ_CRC_LOW,    /**< Reading CRC16 low byte                */
    PARSER_STATE_WAIT_EOF,        /**< Waiting for EOF byte (0xBB)           */
} CustomParserState_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Concrete parser type                                                     */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief CustomProtocol parser instance.
 *
 * @note The @c base member **must** be the first field so that the pointer
 *       can be safely cast to/from IPacketParser_t*.
 */
typedef struct {
    IPacketParser_t       base;                            /**< Interface vtable (must be first) */
    CustomParserState_t   state;                           /**< Current FSM state                */
    uint8_t               buf[TRANSPORT_MAX_PAYLOAD_SIZE]; /**< Payload accumulation buffer      */
    uint16_t              expectedLen;   /**< LENGTH field value (CMD + DATA byte count)         */
    uint16_t              dataLen;       /**< Expected DATA size = expectedLen − 1               */
    uint16_t              bytesRead;     /**< Bytes read so far in READ_DATA state               */
    uint8_t               command;       /**< Parsed COMMAND byte                                */
    uint16_t              crcCalc;       /**< Incrementally computed CRC16                       */
    uint16_t              crcRecv;       /**< CRC16 received from the frame                     */
    ParseDoneCb_t         onDone;        /**< "Frame complete" callback                          */
    void                 *onDoneCtx;     /**< Context for onDone                                 */
    /* Error counters (local to this parser instance) */
    uint32_t              crcErrorCount;    /**< CRC mismatches                                  */
    uint32_t              eofErrorCount;    /**< Bad EOF bytes                                   */
    uint32_t              resetCount;       /**< Forced resets                                    */
} CustomProtoParser_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public API                                                               */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Initialise a CustomProtoParser instance, populating the vtable.
 *
 * After this call the instance can be used as an IPacketParser_t*.
 *
 * @param[out] p  Parser instance to initialise.
 */
void CustomProtoParser_Init(CustomProtoParser_t *p);

#ifdef __cplusplus
}
#endif

#endif /* CUSTOM_PROTO_PARSER_H */
