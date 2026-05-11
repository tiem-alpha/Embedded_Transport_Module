/**
 * @file    i_packet_packer.h
 * @brief   Abstract packet packer interface (Strategy pattern).
 *
 * Defines the contract that every protocol packer must implement.
 * The packer serialises application-level (cmd + data) into a raw frame
 * according to the protocol's wire format and delivers the result via the
 * registered PackDoneCb_t callback.
 *
 * @par Key constraints
 *      - pack() must be non-blocking — it builds the frame synchronously
 *        and invokes the callback immediately within the same call.
 *      - The frame buffer owned by the packer is only valid during the
 *        callback invocation; the caller (TxQueue) must copy the data.
 *@author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef I_PACKET_PACKER_H
#define I_PACKET_PACKER_H

#ifdef __cplusplus
extern "C" {
#endif

#include "core/transport_types.h"

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Interface vtable                                                         */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Abstract packet packer interface (vtable style).
 *
 * Concrete packers (CustomProtoPacker, ModbusRtuPacker, NmeaPacker, …)
 * embed this struct as their first member.
 *
 * @par Example concrete layout
 * @code
 * typedef struct {
 *     IPacketPacker_t  base;        // must be first
 *     uint8_t          frameBuf[TRANSPORT_MAX_FRAME_SIZE];
 *     PackDoneCb_t     onDone;
 *     void            *onDoneCtx;
 * } CustomProtoPacker_t;
 * @endcode
 */
typedef struct IPacketPacker {
    /**
     * @brief Serialise a command + payload into a protocol frame.
     *
     * The packer computes LENGTH, CRC, framing bytes, etc., writes them
     * into its internal buffer, then calls the registered PackDoneCb with
     * a RawFrame_t pointing to that buffer.
     *
     * @param[in,out] self  Packer instance.
     * @param[in]     cmd   Command / message-type byte.
     * @param[in]     data  Payload bytes (may be NULL when @p len is 0).
     * @param[in]     len   Payload length in bytes.
     */
    void  (*pack)(struct IPacketPacker *self,
                  uint8_t cmd,
                  const uint8_t *data, uint16_t len);

    /**
     * @brief Register the "pack complete" callback.
     *
     * @param[in,out] self  Packer instance.
     * @param[in]     cb    Function called when the frame has been built.
     * @param[in]     ctx   Opaque context forwarded to @p cb.
     */
    void  (*setOnDoneCallback)(struct IPacketPacker *self,
                               PackDoneCb_t cb, void *ctx);
} IPacketPacker_t;

#ifdef __cplusplus
}
#endif

#endif /* I_PACKET_PACKER_H */
