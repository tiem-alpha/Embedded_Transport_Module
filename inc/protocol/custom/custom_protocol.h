/**
 * @file    custom_protocol.h
 * @brief   CustomProtocol implementation combining parser and packer.
 *
 * Serialises (cmd, data, len) into the wire format:
 *   START(0xAC) | LENGTH(2B) | CMD(1B) | DATA(NB) | CRC16(2B) | EOF(0xBB)
 *
 * Parses the same wire format back into ParsedFrame_t.
 *
 * @see     i_protocol.h
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-11
 */

#ifndef CUSTOM_PROTOCOL_H
#define CUSTOM_PROTOCOL_H

#ifdef __cplusplus
extern "C" {
#endif

#include "interface/i_protocol.h"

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
/*  Concrete protocol type                                                   */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief CustomProtocol instance combining parser and packer.
 *
 * @note The @c base member **must** be the first field so that the pointer
 *       can be safely cast to/from IProtocol_t*.
 */
typedef struct {
    IProtocol_t          base;                                /**< Interface vtable (must be first) */
    /* Parser state */
    CustomParserState_t  state;                               /**< Current FSM state                */
    uint8_t              buf[TRANSPORT_MAX_PAYLOAD_SIZE];     /**< Payload accumulation buffer      */
    uint16_t             expectedLen;   /**< LENGTH field value (CMD + DATA byte count)         */
    uint16_t             dataLen;       /**< Expected DATA size = expectedLen − 1               */
    uint16_t             bytesRead;     /**< Bytes read so far in READ_DATA state               */
    uint8_t              command;       /**< Parsed COMMAND byte                                */
    uint16_t             crcCalc;       /**< Incrementally computed CRC16                       */
    uint16_t             crcRecv;       /**< CRC16 received from the frame                     */
    ParseDoneCb_t        onParseDone;   /**< "Frame complete" callback                          */
    void                *onParseDoneCtx;/**< Context for onParseDone                            */
    /* Packer state */
    uint8_t              frameBuf[TRANSPORT_MAX_FRAME_SIZE];  /**< Internal serialisation buffer    */
    PackDoneCb_t         onPackDone;    /**< "Pack complete" callback         */
    void                *onPackDoneCtx; /**< Context for onPackDone           */
    /* Error counters (local to this protocol instance) */
    uint32_t             crcErrorCount;    /**< CRC mismatches                                  */
    uint32_t             eofErrorCount;    /**< Bad EOF bytes                                   */
    uint32_t             resetCount;       /**< Forced resets                                    */
} CustomProtocol_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public API                                                               */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Initialise a CustomProtocol instance, populating the vtable.
 *
 * After this call the instance can be used as an IProtocol_t*.
 *
 * @param[out] p  Protocol instance to initialise.
 */
void CustomProtocol_Init(CustomProtocol_t *p);

#ifdef __cplusplus
}
#endif

#endif /* CUSTOM_PROTOCOL_H */