/**
 * @file    custom_proto_packer.c
 * @brief   CustomProtocol packer implementation.
 *
 * Builds a frame:
 *   [0xAC] [LEN_H LEN_L] [CMD] [DATA...] [CRC_H CRC_L] [0xBB]
 *
 * CRC-16/MCRF4XX is computed over CMD + DATA.
 *
 * @see     custom_proto_packer.h
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#include "protocol/custom/custom_proto_packer.h"
#include "utils/crc16.h"
#include <string.h>

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Protocol constants                                                       */
/* ─────────────────────────────────────────────────────────────────────────── */

#define CUSTOM_PROTO_START_BYTE   0xACU
#define CUSTOM_PROTO_EOF_BYTE     0xBBU

/* ─────────────────────────────────────────────────────────────────────────── */
/*  IPacketPacker vtable implementations                                     */
/* ─────────────────────────────────────────────────────────────────────────── */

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
static void CustomProtoPacker_Pack(IPacketPacker_t *self,
                                    uint8_t cmd,
                                    const uint8_t *data, uint16_t len)
{
    CustomProtoPacker_t *p = (CustomProtoPacker_t *)self;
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
    if (p->onDone != NULL) {
        RawFrame_t frame;
        frame.buf = p->frameBuf;
        frame.len = idx;
        p->onDone(&frame, p->onDoneCtx);
    }
}

/**
 * @brief Register the "pack complete" callback.
 */
static void CustomProtoPacker_SetOnDoneCallback(IPacketPacker_t *self,
                                                 PackDoneCb_t cb, void *ctx)
{
    CustomProtoPacker_t *p = (CustomProtoPacker_t *)self;
    if (p != NULL) {
        p->onDone    = cb;
        p->onDoneCtx = ctx;
    }
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public init                                                              */
/* ─────────────────────────────────────────────────────────────────────────── */

void CustomProtoPacker_Init(CustomProtoPacker_t *p)
{
    if (p == NULL) {
        return;
    }

    p->base.pack              = CustomProtoPacker_Pack;
    p->base.setOnDoneCallback = CustomProtoPacker_SetOnDoneCallback;

    p->onDone    = NULL;
    p->onDoneCtx = NULL;
    memset(p->frameBuf, 0, sizeof(p->frameBuf));
}
