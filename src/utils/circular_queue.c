/**
 * @file    circular_queue.c
 * @brief   Implementation of ISR-safe circular byte queue and task-safe
 *          frame queue.
 *
 * @see     circular_queue.h for API documentation.
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#include "utils/circular_queue.h"
#include <string.h>

/* ═══════════════════════════════════════════════════════════════════════════ */
/*  Helper macros                                                            */
/* ═══════════════════════════════════════════════════════════════════════════ */

/** @brief Advance an index with wrap-around. */
#define NEXT_IDX(idx, size)  (((idx) + 1U) % (size))

/* ═══════════════════════════════════════════════════════════════════════════ */
/*  Byte Queue implementation                                                */
/* ═══════════════════════════════════════════════════════════════════════════ */

TransportStatus_t CircularByteQueue_Init(CircularByteQueue_t *q,
                                         uint8_t *buf, uint16_t size)
{
    if ((q == NULL) || (buf == NULL)) {
        return TRANSPORT_ERR_NULL;
    }
    if (size < 2U) {
        return TRANSPORT_ERR_PARAM;
    }

    q->buf  = buf;
    q->size = size;
    q->head = 0U;
    q->tail = 0U;
    return TRANSPORT_OK;
}

TransportStatus_t CircularByteQueue_Push(CircularByteQueue_t *q, uint8_t byte)
{
    uint16_t next = NEXT_IDX(q->head, q->size);
    if (next == q->tail) {
        return TRANSPORT_ERR_FULL;  /* queue full — drop byte */
    }
    q->buf[q->head] = byte;
    q->head = next;
    return TRANSPORT_OK;
}

TransportStatus_t CircularByteQueue_Pop(CircularByteQueue_t *q, uint8_t *byte)
{
    if (q->head == q->tail) {
        return TRANSPORT_ERR_EMPTY;
    }
    *byte   = q->buf[q->tail];
    q->tail = NEXT_IDX(q->tail, q->size);
    return TRANSPORT_OK;
}

bool CircularByteQueue_IsEmpty(const CircularByteQueue_t *q)
{
    return (q->head == q->tail);
}

uint16_t CircularByteQueue_Count(const CircularByteQueue_t *q)
{
    uint16_t h = q->head;
    uint16_t t = q->tail;
    if (h >= t) {
        return (h - t);
    }
    return (q->size - t + h);
}

void CircularByteQueue_Flush(CircularByteQueue_t *q)
{
    q->tail = q->head;
}

/* ═══════════════════════════════════════════════════════════════════════════ */
/*  Frame Queue implementation                                               */
/* ═══════════════════════════════════════════════════════════════════════════ */

TransportStatus_t CircularFrameQueue_Init(CircularFrameQueue_t *q,
                                          FrameSlot_t *slots, uint16_t count)
{
    if ((q == NULL) || (slots == NULL)) {
        return TRANSPORT_ERR_NULL;
    }
    if (count < 2U) {
        return TRANSPORT_ERR_PARAM;
    }

    q->slots = slots;
    q->count = count;
    q->head  = 0U;
    q->tail  = 0U;
    return TRANSPORT_OK;
}

TransportStatus_t CircularFrameQueue_Push(CircularFrameQueue_t *q,
                                          const RawFrame_t *frame)
{
    if ((q == NULL) || (frame == NULL) || (frame->buf == NULL)) {
        return TRANSPORT_ERR_NULL;
    }
    if (frame->len > TRANSPORT_MAX_FRAME_SIZE) {
        return TRANSPORT_ERR_PARAM;
    }

    uint16_t next = NEXT_IDX(q->head, q->count);
    if (next == q->tail) {
        return TRANSPORT_ERR_FULL;
    }

    /* Deep copy frame data into the slot */
    memcpy(q->slots[q->head].buf, frame->buf, frame->len);
    q->slots[q->head].len = frame->len;
    q->head = next;
    return TRANSPORT_OK;
}

TransportStatus_t CircularFrameQueue_Pop(CircularFrameQueue_t *q,
                                         RawFrame_t *outFrame)
{
    if ((q == NULL) || (outFrame == NULL)) {
        return TRANSPORT_ERR_NULL;
    }
    if (q->head == q->tail) {
        return TRANSPORT_ERR_EMPTY;
    }

    outFrame->buf = q->slots[q->tail].buf;
    outFrame->len = q->slots[q->tail].len;
    q->tail = NEXT_IDX(q->tail, q->count);
    return TRANSPORT_OK;
}

bool CircularFrameQueue_IsEmpty(const CircularFrameQueue_t *q)
{
    return (q->head == q->tail);
}

void CircularFrameQueue_Flush(CircularFrameQueue_t *q)
{
    q->tail = q->head;
}
