/**
 * @file    uart_transport.h
 * @brief   UART transport implementation of ITransport.
 *
 * Provides UART-based transport using the existing UartManager logic
 * but wrapped in the ITransport interface for abstraction.
 *
 * @see     i_transport.h
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-11
 */

#ifndef UART_TRANSPORT_H
#define UART_TRANSPORT_H

#ifdef __cplusplus
extern "C" {
#endif

#include "interface/i_transport.h"

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Concrete transport type                                                  */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief UART transport instance.
 *
 * Wraps UartManager_t with ITransport interface.
 *
 * @note The @c base member **must** be the first field so that the pointer
 *       can be safely cast to/from ITransport_t*.
 */
typedef struct {
    ITransport_t     base;        /**< Interface vtable (must be first) */
    /* Embedded UartManager for actual implementation */
    struct {
        IUartDriver_t      *driver;      /**< Hardware driver                    */
        IProtocol_t        *protocol;    /**< Protocol implementation            */
        CircularByteQueue_t  rxQueue;    /**< ISR → RxTask byte queue            */
        CircularFrameQueue_t txQueue;    /**< Application → TxTask frame queue   */
        uint8_t            *rxBuf;       /**< Backing buffer for rxQueue         */
        FrameSlot_t        *txSlots;     /**< Backing slots  for txQueue         */
        uint16_t            rxBufSize;   /**< Size of rxBuf                      */
        uint16_t            txSlotCount; /**< Number of txSlots                  */
        FrameHandler_t      appRxHandler;/**< Frame-received callback            */
        void               *appRxCtx;    /**< Context for appRxHandler           */
        UartErrorStats_t    errorStats;  /**< Runtime error counters             */
        bool                initialised; /**< Guard against use before Init      */
    } manager;
} UartTransport_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public API                                                               */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Initialise a UartTransport instance, populating the vtable.
 *
 * After this call the instance can be used as an ITransport_t*.
 *
 * @param[out] t  Transport instance to initialise.
 */
void UartTransport_Init(UartTransport_t *t);

#ifdef __cplusplus
}
#endif

#endif /* UART_TRANSPORT_H */