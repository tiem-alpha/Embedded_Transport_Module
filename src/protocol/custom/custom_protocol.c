/**
 * @file    custom_protocol.c
 * @brief   CustomProtocol implementation combining parser and packer.
 *
 * Builds and parses frames:
 *   [0xAC] [LEN_H LEN_L] [CMD] [DATA...] [CRC_H CRC_L] [0xBB]
 *
 * CRC-16/MCRF4XX is computed over CMD + DATA.
 *
 * @see     custom_protocol.h
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-11
 */

#include "protocol/custom/custom_protocol.h"
#include "utils/crc16.h"
#include <string.h>

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Protocol constants                                                       */
/* ─────────────────────────────────────────────────────────────────────────── */

#define CUSTOM_PROTO_START_BYTE   0xACU
#define CUSTOM_PROTO_EOF_BYTE     0xBBU
#define CRC16_INIT_VALUE          0xFFFFU

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Internal helpers                                                         */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Reset the FSM to WAIT_START and clear transient state.
 */
static void Parser_Reset(CustomProtocol_t *p)
{
    p->state       = PARSER_STATE_WAIT_START;
    p->expectedLen = 0U;
    p->dataLen     = 0U;
    p->bytesRead   = 0U;
    p->command     = 0U;
    p->crcCalc     = CRC16_INIT_VALUE;
    p->crcRecv     = 0U;
}

/**
 * @brief Deliver the parsed frame through the registered callback.
 */
static void Parser_NotifyDone(CustomProtocol_t *p)
{
    if (p->onParseDone != NULL) {
        ParsedFrame_t frame;
        frame.command = p->command;
        frame.data    = p->buf;
        frame.dataLen = p->dataLen;
        p->onParseDone(&frame, p->onParseDoneCtx);
    }
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  IProtocol vtable implementations                                         */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Feed one byte into the FSM.
 *
 * Transitions:
 *   WAIT_START  → byte==0xAC → READ_LEN_HIGH
 *   READ_LEN_HIGH → any     → READ_LEN_LOW   (store high byte)
 *   READ_LEN_LOW  → any     → READ_COMMAND    (compute length; if 0 → reset)
 *   READ_COMMAND   → any     → READ_DATA       (store cmd, CRC update, compute dataLen)
 *   READ_DATA      → loop    → READ_CRC_HIGH   (accumulate, CRC update)
 *   READ_CRC_HIGH  → any     → READ_CRC_LOW    (store CRC high)
 *   READ_CRC_LOW   → CRC ok  → WAIT_EOF
 *                  → CRC bad → WAIT_START      (error)
 *   WAIT_EOF       → 0xBB    → WAIT_START      (success, notify)
 *                  → other   → WAIT_START      (error)
 */
static void CustomProtocol_FeedByte(IProtocol_t *self, uint8_t byte)
{
    CustomProtocol_t *p = (CustomProtocol_t *)self;
    if (p == NULL) {
        return;
    }

    switch (p->state) {

    case PARSER_STATE_WAIT_START:
        if (byte == CUSTOM_PROTO_START_BYTE) {
            p->crcCalc = CRC16_INIT_VALUE;
            p->state   = PARSER_STATE_READ_LEN_HIGH;
        }
        /* else: stay in WAIT_START, silently discard */
        break;

    case PARSER_STATE_READ_LEN_HIGH:
        p->expectedLen = (uint16_t)byte << 8U;
        p->state = PARSER_STATE_READ_LEN_LOW;
        break;

    case PARSER_STATE_READ_LEN_LOW:
        p->expectedLen |= (uint16_t)byte;
        if (p->expectedLen == 0U) {
            /* LENGTH == 0 is invalid — no CMD byte */
            p->resetCount++;
            Parser_Reset(p);
        } else {
            p->state = PARSER_STATE_READ_COMMAND;
        }
        break;

    case PARSER_STATE_READ_COMMAND:
        p->command  = byte;
        p->crcCalc  = CRC16_Update(p->crcCalc, byte);
        p->dataLen  = p->expectedLen - 1U;
        p->bytesRead = 0U;
        if (p->dataLen == 0U) {
            /* No DATA bytes — jump straight to CRC */
            p->state = PARSER_STATE_READ_CRC_HIGH;
        } else if (p->dataLen > TRANSPORT_MAX_PAYLOAD_SIZE) {
            /* Payload too large for buffer — reject */
            p->resetCount++;
            Parser_Reset(p);
        } else {
            p->state = PARSER_STATE_READ_DATA;
        }
        break;

    case PARSER_STATE_READ_DATA:
        p->buf[p->bytesRead] = byte;
        p->crcCalc = CRC16_Update(p->crcCalc, byte);
        p->bytesRead++;
        if (p->bytesRead >= p->dataLen) {
            p->state = PARSER_STATE_READ_CRC_HIGH;
        }
        break;

    case PARSER_STATE_READ_CRC_HIGH:
        p->crcRecv = (uint16_t)byte << 8U;
        p->state   = PARSER_STATE_READ_CRC_LOW;
        break;

    case PARSER_STATE_READ_CRC_LOW:
        p->crcRecv |= (uint16_t)byte;
        if (p->crcRecv == p->crcCalc) {
            p->state = PARSER_STATE_WAIT_EOF;
        } else {
            /* CRC mismatch */
            p->crcErrorCount++;
            Parser_Reset(p);
        }
        break;

    case PARSER_STATE_WAIT_EOF:
        if (byte == CUSTOM_PROTO_EOF_BYTE) {
            Parser_NotifyDone(p);
        } else {
            p->eofErrorCount++;
        }
        Parser_Reset(p);
        break;

    default:
        Parser_Reset(p);
        break;
    }
}

/**
 * @brief Reset the parser to initial state.
 */
static void CustomProtocol_Reset(IProtocol_t *self)
{
    if (self != NULL) {
        Parser_Reset((CustomProtocol_t *)self);
    }
}

/**
 * @brief Build the frame and invoke the completion callback.
 *
 * Frame layout:
 *   Byte 0       : START  (0xAC)
 *   Byte 1-2     : LENGTH (big-endian, = 1 + len)
 *   Byte 3       : CMD
 *   Byte 4..3+len: DATA
 *   Byte 4+len   : CRC16 high
 *   Byte 5+len   : CRC16 low
 *   Byte 6+len   : EOF    (0xBB)
 */
static void CustomProtocol_Pack(IProtocol_t *self,
                                 uint8_t cmd,
                                 const uint8_t *data, uint16_t len)
{
    CustomProtocol_t *p = (CustomProtocol_t *)self;
    if (p == NULL) {
        return;
    }
    if ((data == NULL) && (len > 0U)) {
        return;
    }
    if (len > TRANSPORT_MAX_PAYLOAD_SIZE) {
        return;
    }

    uint16_t idx = 0U;

    /* START */
    p->frameBuf[idx++] = CUSTOM_PROTO_START_BYTE;

    /* LENGTH = 1 (CMD) + len (DATA) */
    uint16_t length = 1U + len;
    p->frameBuf[idx++] = (uint8_t)(length >> 8U);
    p->frameBuf[idx++] = (uint8_t)(length & 0xFFU);

    /* CMD */
    p->frameBuf[idx++] = cmd;

    /* DATA */
    if (len > 0U) {
        memcpy(&p->frameBuf[idx], data, len);
        idx += len;
    }

    /* CRC16 over CMD + DATA */
    uint16_t crc = CRC16_Calc(&p->frameBuf[3], length);   /* buf[3] = CMD */
    p->frameBuf[idx++] = (uint8_t)(crc >> 8U);
    p->frameBuf[idx++] = (uint8_t)(crc & 0xFFU);

    /* EOF */
    p->frameBuf[idx++] = CUSTOM_PROTO_EOF_BYTE;

    /* Deliver via callback */
    if (p->onPackDone != NULL) {
        RawFrame_t frame;
        frame.buf = p->frameBuf;
        frame.len = idx;
        p->onPackDone(&frame, p->onPackDoneCtx);
    }
}

/**
 * @brief Register the "parse complete" callback.
 */
static void CustomProtocol_SetOnParseDoneCallback(IProtocol_t *self,
                                                   ParseDoneCb_t cb, void *ctx)
{
    CustomProtocol_t *p = (CustomProtocol_t *)self;
    if (p != NULL) {
        p->onParseDone    = cb;
        p->onParseDoneCtx = ctx;
    }
}

/**
 * @brief Register the "pack complete" callback.
 */
static void CustomProtocol_SetOnPackDoneCallback(IProtocol_t *self,
                                                  PackDoneCb_t cb, void *ctx)
{
    CustomProtocol_t *p = (CustomProtocol_t *)self;
    if (p != NULL) {
        p->onPackDone    = cb;
        p->onPackDoneCtx = ctx;
    }
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public init                                                              */
/* ─────────────────────────────────────────────────────────────────────────── */

void CustomProtocol_Init(CustomProtocol_t *p)
{
    if (p == NULL) {
        return;
    }

    /* Populate the vtable */
    p->base.feedByte                = CustomProtocol_FeedByte;
    p->base.reset                   = CustomProtocol_Reset;
    p->base.pack                    = CustomProtocol_Pack;
    p->base.setOnParseDoneCallback  = CustomProtocol_SetOnParseDoneCallback;
    p->base.setOnPackDoneCallback   = CustomProtocol_SetOnPackDoneCallback;

    /* Zero counters and reset FSM */
    p->crcErrorCount = 0U;
    p->eofErrorCount = 0U;
    p->resetCount    = 0U;
    p->onParseDone    = NULL;
    p->onParseDoneCtx = NULL;
    p->onPackDone     = NULL;
    p->onPackDoneCtx  = NULL;

    Parser_Reset(p);
    memset(p->frameBuf, 0, sizeof(p->frameBuf));
}