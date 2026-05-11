/**
 * @file    i_packet_parser.h
 * @brief   Abstract packet parser interface (Strategy pattern).
 *
 * Defines the contract that every protocol parser must implement.
 * The parser receives a raw byte stream one byte at a time via feedByte()
 * and reassembles it into structured ParsedFrame_t objects, notifying the
 * consumer through the registered ParseDoneCb_t callback.
 *
 * @par Key constraints
 *      - State machine must be **per-instance** (no static/global state).
 *      - Parser must call reset() internally after each complete frame or
 *        error to prepare for the next frame.
 *@author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef I_PACKET_PARSER_H
#define I_PACKET_PARSER_H

#ifdef __cplusplus
extern "C" {
#endif

#include "core/transport_types.h"

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Interface vtable                                                         */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Abstract packet parser interface (vtable style).
 *
 * Concrete parsers (CustomProtocolParser, ModbusRtuParser, NmeaParser, …)
 * embed this struct as their first member.
 *
 * @par Example concrete layout
 * @code
 * typedef struct {
 *     IPacketParser_t  base;        // must be first
 *     ParserFSMState_t state;
 *     uint8_t          buf[MAX];
 *     uint16_t         expectedLen;
 *     uint16_t         bytesRead;
 *     ParseDoneCb_t    onDone;
 *     void            *onDoneCtx;
 * } CustomProtoParser_t;
 * @endcode
 */
typedef struct IPacketParser {
    /**
     * @brief Feed a single byte into the parser state machine.
     *
     * Called by UartManager's RxTask for each byte dequeued from RxQueue.
     *
     * @param[in,out] self  Parser instance.
     * @param[in]     byte  The received byte.
     */
    void  (*feedByte)(struct IPacketParser *self, uint8_t byte);

    /**
     * @brief Reset the parser to its initial state.
     *
     * Discards any partial frame in progress.  Called explicitly by the
     * manager or internally by the parser on error / completion.
     *
     * @param[in,out] self  Parser instance.
     */
    void  (*reset)(struct IPacketParser *self);

    /**
     * @brief Register the "frame complete" callback.
     *
     * @param[in,out] self  Parser instance.
     * @param[in]     cb    Function called when a valid frame is assembled.
     * @param[in]     ctx   Opaque context forwarded to @p cb.
     */
    void  (*setOnDoneCallback)(struct IPacketParser *self,
                               ParseDoneCb_t cb, void *ctx);
} IPacketParser_t;

#ifdef __cplusplus
}
#endif

#endif /* I_PACKET_PARSER_H */
