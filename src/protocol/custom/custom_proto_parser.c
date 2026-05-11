/**
 * @file    custom_proto_parser.c
 * @brief   CustomProtocol parser implementation (FSM + incremental CRC).
 *
 * Frame format:
 *   START(0xAC) | LENGTH(2B, big-endian) | CMD(1B) | DATA(NB) | CRC16(2B, big-endian) | EOF(0xBB)
 *   LENGTH = 1 + N  (CMD byte + N data bytes)
 *   CRC covers CMD + DATA bytes.
 *
 * @see     custom_proto_parser.h
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#include "protocol/custom/custom_proto_parser.h"
#include "utils/crc16.h"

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
static void Parser_Reset(CustomProtoParser_t *p)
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
static void Parser_NotifyDone(CustomProtoParser_t *p)
{
    if (p->onDone != NULL) {
        ParsedFrame_t frame;
        frame.command = p->command;
        frame.data    = p->buf;
        frame.dataLen = p->dataLen;
        p->onDone(&frame, p->onDoneCtx);
    }
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  IPacketParser vtable implementations                                     */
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
static void CustomProtoParser_FeedByte(IPacketParser_t *self, uint8_t byte)
{
    CustomProtoParser_t *p = (CustomProtoParser_t *)self;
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
static void CustomProtoParser_Reset(IPacketParser_t *self)
{
    if (self != NULL) {
        Parser_Reset((CustomProtoParser_t *)self);
    }
}

/**
 * @brief Register "frame complete" callback.
 */
static void CustomProtoParser_SetOnDoneCallback(IPacketParser_t *self,
                                                 ParseDoneCb_t cb, void *ctx)
{
    CustomProtoParser_t *p = (CustomProtoParser_t *)self;
    if (p != NULL) {
        p->onDone    = cb;
        p->onDoneCtx = ctx;
    }
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public init                                                              */
/* ─────────────────────────────────────────────────────────────────────────── */

void CustomProtoParser_Init(CustomProtoParser_t *p)
{
    if (p == NULL) {
        return;
    }

    /* Populate the vtable */
    p->base.feedByte          = CustomProtoParser_FeedByte;
    p->base.reset             = CustomProtoParser_Reset;
    p->base.setOnDoneCallback = CustomProtoParser_SetOnDoneCallback;

    /* Zero counters and reset FSM */
    p->crcErrorCount = 0U;
    p->eofErrorCount = 0U;
    p->resetCount    = 0U;
    p->onDone        = NULL;
    p->onDoneCtx     = NULL;

    Parser_Reset(p);
}
