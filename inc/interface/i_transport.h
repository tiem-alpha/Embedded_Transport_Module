/**
 * @file    i_transport.h
 * @brief   Abstract transport interface for different communication mediums.
 *
 * Defines the contract for transport implementations (UART, SPI, CAN, etc.)
 * that can send and receive data using a specific protocol.
 *
 * @par Key constraints
 *      - Transport must be **per-instance** (no static/global state).
 *      - Transport handles both TX and RX processing.
 *@author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-11
 */

#ifndef I_TRANSPORT_H
#define I_TRANSPORT_H

#ifdef __cplusplus
extern "C" {
#endif

#include "core/transport_types.h"
#include "interface/i_protocol.h"
#include "interface/i_uart_driver.h"  // For now, but can be generalized

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Transport configuration                                                   */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Generic transport configuration.
 *
 * This struct can be extended by concrete transports (e.g., UartTransport
 * would add UART-specific fields like baudrate).
 */
typedef struct {
    IProtocol_t    *protocol;     /**< Protocol to use for framing         */
    IUartDriver_t  *driver;       /**< Hardware driver (UART for now)      */
    UartHwConfig_t  hwConfig;     /**< Hardware configuration              */
    uint8_t        *rxBuf;        /**< Caller-owned RxQueue byte buffer    */
    uint16_t        rxBufSize;    /**< RxQueue capacity in bytes           */
    FrameSlot_t    *txSlots;      /**< Caller-owned TxQueue frame slots    */
    uint16_t        txSlotCount;  /**< Number of TxQueue frame slots       */
} TransportConfig_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Interface vtable                                                         */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Abstract transport interface (vtable style).
 *
 * Concrete transports (UartTransport, SpiTransport, CanTransport, …)
 * embed this struct as their first member.
 *
 * @par Example concrete layout
 * @code
 * typedef struct {
 *     ITransport_t   base;        // must be first
 *     // Transport-specific state
 *     CircularByteQueue_t rxQueue;
 *     CircularFrameQueue_t txQueue;
 *     // ...
 * } UartTransport_t;
 * @endcode
 */
typedef struct ITransport {
    /**
     * @brief Initialise the transport instance.
     *
     * Sets up queues, registers callbacks, initialises hardware.
     *
     * @param[in,out] self  Transport instance.
     * @param[in]     cfg   Configuration — all pointer fields must be non-NULL.
     * @retval TRANSPORT_OK        Init succeeded.
     * @retval TRANSPORT_ERR_NULL  @p self or @p cfg or required pointers are NULL.
     * @retval TRANSPORT_ERR_PARAM Invalid buffer sizes.
     * @retval TRANSPORT_ERR_INIT  Hardware init failed.
     */
    TransportStatus_t  (*init)(struct ITransport *self,
                                const TransportConfig_t *cfg);

    /**
     * @brief De-initialise the transport, stop processing, release resources.
     *
     * @param[in,out] self  Transport instance.
     */
    void  (*deinit)(struct ITransport *self);

    /**
     * @brief Send a command + payload.
     *
     * The protocol serialises the data and the resulting raw frame is
     * enqueued into the TxQueue. Actual transmission happens when
     * processTx() is called.
     *
     * @param[in,out] self  Transport instance.
     * @param[in]     cmd   Command byte.
     * @param[in]     data  Payload (may be NULL if @p len is 0).
     * @param[in]     len   Payload length.
     * @retval TRANSPORT_OK        Frame enqueued.
     * @retval TRANSPORT_ERR_FULL  TxQueue is full.
     * @retval TRANSPORT_ERR_INIT  Transport not initialised.
     */
    TransportStatus_t  (*send)(struct ITransport *self,
                                uint8_t cmd,
                                const uint8_t *data, uint16_t len);

    /**
     * @brief Register the application-level frame-received handler.
     *
     * When the protocol delivers a complete frame, the transport forwards
     * it to this callback.
     *
     * @param[in,out] self  Transport instance.
     * @param[in]     cb    Handler function (NULL to unregister).
     * @param[in]     ctx   Opaque context forwarded to @p cb.
     */
    void  (*registerRxHandler)(struct ITransport *self,
                               FrameHandler_t cb, void *ctx);

    /**
     * @brief Process the receive pipeline (poll RxQueue → protocol).
     *
     * Call periodically from RxTask or main loop. Dequeues available bytes
     * and feeds them to the protocol.
     *
     * @param[in,out] self  Transport instance.
     */
    void  (*processRx)(struct ITransport *self);

    /**
     * @brief Process the transmit pipeline (poll TxQueue → driver.send).
     *
     * Call periodically from TxTask or main loop. Dequeues one frame per
     * call and sends it via the driver.
     *
     * @param[in,out] self  Transport instance.
     */
    void  (*processTx)(struct ITransport *self);

    /**
     * @brief Convenience: run both Rx and Tx processing in one call.
     *
     * Equivalent to calling processRx() then processTx().
     *
     * @param[in,out] self  Transport instance.
     */
    void  (*process)(struct ITransport *self);

    /**
     * @brief Get a read-only pointer to the error statistics.
     *
     * @param[in] self  Transport instance.
     * @return Pointer to the internal UartErrorStats_t (never NULL if valid).
     */
    const UartErrorStats_t *(*getErrorStats)(const struct ITransport *self);
} ITransport_t;

#ifdef __cplusplus
}
#endif

#endif /* I_TRANSPORT_H */