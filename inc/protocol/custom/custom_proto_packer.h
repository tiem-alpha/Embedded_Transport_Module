/**
 * @file    custom_proto_packer.h
 * @brief   CustomProtocol frame packer — default IPacketPacker implementation.
 *
 * Serialises (cmd, data, len) into the wire format:
 *   START(0xAC) | LENGTH(2B) | CMD(1B) | DATA(NB) | CRC16(2B) | EOF(0xBB)
 *
 * @see     i_packet_packer.h
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef CUSTOM_PROTO_PACKER_H
#define CUSTOM_PROTO_PACKER_H

#ifdef __cplusplus
extern "C" {
#endif

#include "interface/i_packet_packer.h"

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Concrete packer type                                                     */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief CustomProtocol packer instance.
 *
 * @note The @c base member **must** be the first field so that the pointer
 *       can be safely cast to/from IPacketPacker_t*.
 */
typedef struct {
    IPacketPacker_t  base;                                /**< Interface vtable (must be first) */
    uint8_t          frameBuf[TRANSPORT_MAX_FRAME_SIZE];   /**< Internal serialisation buffer    */
    PackDoneCb_t     onDone;                               /**< "Pack complete" callback         */
    void            *onDoneCtx;                            /**< Context for onDone               */
} CustomProtoPacker_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public API                                                               */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Initialise a CustomProtoPacker instance, populating the vtable.
 *
 * After this call the instance can be used as an IPacketPacker_t*.
 *
 * @param[out] p  Packer instance to initialise.
 */
void CustomProtoPacker_Init(CustomProtoPacker_t *p);

#ifdef __cplusplus
}
#endif

#endif /* CUSTOM_PROTO_PACKER_H */
