/**
 * @file    circular_queue.h
 * @brief   Generic ISR-safe circular (ring) buffer for byte-level and
 *          frame-level queuing.
 *
 * Provides two flavours:
 *   - @ref CircularByteQueue_t  — single-byte push/pop (RxQueue, ISR→Task).
 *   - @ref CircularFrameQueue_t — fixed-slot frame push/pop (TxQueue, Task→Task).
 *
 * Both use a single-producer / single-consumer (SPSC) lock-free design
 * with volatile head/tail indices, safe for one ISR writer + one task reader
 * without additional locks.
 *
 * @par Memory
 *      The caller supplies the backing buffer at init time.  The queue itself
 *      does not allocate any dynamic memory.
 *@author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef CIRCULAR_QUEUE_H
#define CIRCULAR_QUEUE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "core/transport_types.h"

/* ═══════════════════════════════════════════════════════════════════════════ */
/*  Byte Queue  (RxQueue — ISR pushes single bytes, RxTask pops)             */
/* ═══════════════════════════════════════════════════════════════════════════ */

/**
 * @brief ISR-safe single-byte circular queue (SPSC).
 *
 * Intended use: driver ISR pushes received bytes; RxTask pops them for the
 * parser.  One slot is always wasted to distinguish full from empty
 * (usable capacity = @c size − 1).
 */
typedef struct {
    uint8_t          *buf;      /**< Backing buffer (caller-owned)           */
    volatile uint16_t head;     /**< Next write position  (producer/ISR)     */
    volatile uint16_t tail;     /**< Next read  position  (consumer/Task)    */
    uint16_t          size;     /**< Total buffer length (power-of-2 ideal)  */
} CircularByteQueue_t;

/**
 * @brief Initialise a byte queue.
 *
 * @param[out] q       Queue instance to initialise.
 * @param[in]  buf     Caller-allocated backing buffer.
 * @param[in]  size    Size of @p buf in bytes (≥ 2).
 * @retval TRANSPORT_OK       Success.
 * @retval TRANSPORT_ERR_NULL @p q or @p buf is NULL.
 * @retval TRANSPORT_ERR_PARAM @p size < 2.
 */
TransportStatus_t CircularByteQueue_Init(CircularByteQueue_t *q,
                                         uint8_t *buf, uint16_t size);

/**
 * @brief Push one byte into the queue (ISR-safe, non-blocking).
 *
 * @param[in,out] q     Queue instance.
 * @param[in]     byte  Byte to enqueue.
 * @retval TRANSPORT_OK       Byte enqueued.
 * @retval TRANSPORT_ERR_FULL Queue is full — byte discarded.
 */
TransportStatus_t CircularByteQueue_Push(CircularByteQueue_t *q, uint8_t byte);

/**
 * @brief Pop one byte from the queue (task context).
 *
 * @param[in,out] q       Queue instance.
 * @param[out]    byte    Destination for the dequeued byte.
 * @retval TRANSPORT_OK        Byte dequeued.
 * @retval TRANSPORT_ERR_EMPTY Queue is empty.
 */
TransportStatus_t CircularByteQueue_Pop(CircularByteQueue_t *q, uint8_t *byte);

/**
 * @brief Check whether the queue is empty.
 *
 * @param[in] q  Queue instance.
 * @retval true  Queue is empty.
 * @retval false Queue has data.
 */
bool CircularByteQueue_IsEmpty(const CircularByteQueue_t *q);

/**
 * @brief Get the number of bytes currently stored.
 *
 * @param[in] q  Queue instance.
 * @return Number of bytes available for reading.
 */
uint16_t CircularByteQueue_Count(const CircularByteQueue_t *q);

/**
 * @brief Flush (discard) all data in the queue.
 *
 * @param[in,out] q  Queue instance.
 */
void CircularByteQueue_Flush(CircularByteQueue_t *q);

/* ═══════════════════════════════════════════════════════════════════════════ */
/*  Frame Queue  (TxQueue — task pushes RawFrame, TxTask pops)               */
/* ═══════════════════════════════════════════════════════════════════════════ */

/**
 * @brief Single fixed-size slot in the frame queue.
 *
 * Each slot holds a **copy** of the raw frame bytes so that the packer's
 * internal buffer can be reused immediately after the callback returns.
 */
typedef struct {
    uint8_t   buf[TRANSPORT_MAX_FRAME_SIZE]; /**< Copied frame data          */
    uint16_t  len;                           /**< Actual frame length         */
} FrameSlot_t;

/**
 * @brief Task-safe frame-level circular queue (SPSC).
 */
typedef struct {
    FrameSlot_t      *slots;    /**< Array of frame slots (caller-owned)     */
    volatile uint16_t head;     /**< Next write position                      */
    volatile uint16_t tail;     /**< Next read  position                      */
    uint16_t          count;    /**< Number of slots (usable = count − 1)     */
} CircularFrameQueue_t;

/**
 * @brief Initialise a frame queue.
 *
 * @param[out] q       Queue instance to initialise.
 * @param[in]  slots   Caller-allocated array of FrameSlot_t.
 * @param[in]  count   Number of elements in @p slots (≥ 2).
 * @retval TRANSPORT_OK        Success.
 * @retval TRANSPORT_ERR_NULL  @p q or @p slots is NULL.
 * @retval TRANSPORT_ERR_PARAM @p count < 2.
 */
TransportStatus_t CircularFrameQueue_Init(CircularFrameQueue_t *q,
                                          FrameSlot_t *slots, uint16_t count);

/**
 * @brief Push a raw frame into the queue (deep copy).
 *
 * @param[in,out] q      Queue instance.
 * @param[in]     frame  Frame to enqueue (contents are copied).
 * @retval TRANSPORT_OK       Frame enqueued.
 * @retval TRANSPORT_ERR_FULL Queue is full — frame discarded.
 */
TransportStatus_t CircularFrameQueue_Push(CircularFrameQueue_t *q,
                                          const RawFrame_t *frame);

/**
 * @brief Pop a raw frame from the queue into the caller's RawFrame_t.
 *
 * After this call, @c outFrame->buf points into the queue's internal slot
 * buffer and is valid until the next Pop or Flush.
 *
 * @param[in,out] q         Queue instance.
 * @param[out]    outFrame  Destination — buf will point into the slot.
 * @retval TRANSPORT_OK        Frame dequeued.
 * @retval TRANSPORT_ERR_EMPTY Queue is empty.
 */
TransportStatus_t CircularFrameQueue_Pop(CircularFrameQueue_t *q,
                                         RawFrame_t *outFrame);

/**
 * @brief Check whether the frame queue is empty.
 *
 * @param[in] q  Queue instance.
 * @retval true  Empty.
 * @retval false Has frames.
 */
bool CircularFrameQueue_IsEmpty(const CircularFrameQueue_t *q);

/**
 * @brief Flush (discard) all frames in the queue.
 *
 * @param[in,out] q  Queue instance.
 */
void CircularFrameQueue_Flush(CircularFrameQueue_t *q);

#ifdef __cplusplus
}
#endif

#endif /* CIRCULAR_QUEUE_H */
