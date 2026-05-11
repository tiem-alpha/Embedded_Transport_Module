/**
 * @file    i_protocol.h
 * @brief   Abstract protocol interface combining parser and packer.
 *
 * Defines the contract for a complete protocol implementation that can
 * both parse incoming bytes into frames and pack outgoing data into frames.
 * This combines the functionality of IPacketParser and IPacketPacker into
 * a single interface for better cohesion.
 *
 * @par Key constraints
 *      - State machine must be **per-instance** (no static/global state).
 *      - Parser must call reset() internally after each complete frame or error.
 *      - Packer must be non-blocking and invoke callback immediately.
 *@author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-11
 */

#ifndef I_PROTOCOL_H
#define I_PROTOCOL_H

#ifdef __cplusplus
extern "C" {
#endif

#include "core/transport_types.h"

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Interface vtable                                                         */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Abstract protocol interface (vtable style).
 *
 * Concrete protocols (CustomProtocol, ModbusProtocol, NmeaProtocol, …)
 * embed this struct as their first member.
 *
 * @par Example concrete layout
 * @code
 * typedef struct {
 *     IProtocol_t     base;        // must be first
 *     // Parser state
 *     ParserFSMState_t state;
 *     uint8_t          buf[MAX];
 *     // Packer state
 *     uint8_t          frameBuf[TRANSPORT_MAX_FRAME_SIZE];
 *     ParseDoneCb_t    onParseDone;
 *     PackDoneCb_t     onPackDone;
 *     void            *ctx;
 * } CustomProtocol_t;
 * @endcode
 */
typedef struct IProtocol {
    /**
     * @brief Feed a single byte into the parser state machine.
     *
     * Called by TransportManager's RxTask for each byte dequeued from RxQueue.
     *
     * @param[in,out] self  Protocol instance.
     * @param[in]     byte  The received byte.
     */
    void  (*feedByte)(struct IProtocol *self, uint8_t byte);

    /**
     * @brief Reset the parser to its initial state.
     *
     * Discards any partial frame in progress.  Called explicitly by the
     * manager or internally by the protocol on error / completion.
     *
     * @param[in,out] self  Protocol instance.
     */
    void  (*reset)(struct IProtocol *self);

    /**
     * @brief Serialise a command + payload into a protocol frame.
     *
     * The protocol computes LENGTH, CRC, framing bytes, etc., writes them
     * into its internal buffer, then calls the registered PackDoneCb with
     * a RawFrame_t pointing to that buffer.
     *
     * @param[in,out] self  Protocol instance.
     * @param[in]     cmd   Command / message-type byte.
     * @param[in]     data  Payload bytes (may be NULL when @p len is 0).
     * @param[in]     len   Payload length in bytes.
     */
    void  (*pack)(struct IProtocol *self,
                  uint8_t cmd,
                  const uint8_t *data, uint16_t len);

    /**
     * @brief Register the "frame complete" callback for parsing.
     *
     * @param[in,out] self  Protocol instance.
     * @param[in]     cb    Function called when a valid frame is assembled.
     * @param[in]     ctx   Opaque context forwarded to @p cb.
     */
    void  (*setOnParseDoneCallback)(struct IProtocol *self,
                                    ParseDoneCb_t cb, void *ctx);

    /**
     * @brief Register the "pack complete" callback for packing.
     *
     * @param[in,out] self  Protocol instance.
     * @param[in]     cb    Function called when the frame has been built.
     * @param[in]     ctx   Opaque context forwarded to @p cb.
     */
    void  (*setOnPackDoneCallback)(struct IProtocol *self,
                                   PackDoneCb_t cb, void *ctx);
} IProtocol_t;

#ifdef __cplusplus
}
#endif

#endif /* I_PROTOCOL_H */