/**
 * @file    uart_manager.h
 * @brief   UartManager — the transport module orchestrator.
 *
 * UartManager is a **pure orchestrator**: it contains zero hardware logic
 * and zero protocol logic.  All behaviour is injected via the three
 * interfaces: IUartDriver, IPacketParser, and IPacketPacker.
 *
 * @par Responsibilities
 *      - Accept injected driver, parser, packer at init time.
 *      - Register an ISR callback with the driver to push bytes into RxQueue.
 *      - RxTask: poll bytes from RxQueue → feed into parser.
 *      - TxTask: poll frames from TxQueue → send via driver.
 *      - Forward parsed frames to the application callback.
 *      - Maintain error statistics.
 *
 * @par Thread safety
 *      - RxQueue: ISR writes, RxTask reads (SPSC lock-free).
 *      - TxQueue: application writes (via Send), TxTask reads (SPSC, but
 *        caller must ensure single-writer if called from multiple threads).
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef UART_MANAGER_H
#define UART_MANAGER_H

#ifdef __cplusplus
extern "C" {
#endif

#include "core/transport_types.h"
#include "interface/i_uart_driver.h"
#include "interface/i_packet_parser.h"
#include "interface/i_packet_packer.h"
#include "utils/circular_queue.h"

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Configuration                                                            */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Configuration structure passed to UartManager_Init().
 *
 * All pointer fields must be non-NULL. Buffer sizes determine the capacity
 * of the internal RxQueue (byte-level) and TxQueue (frame-level).
 */
typedef struct {
    IUartDriver_t      *driver;      /**< Concrete UART driver (injected)    */
    IPacketParser_t    *parser;      /**< Concrete packet parser (injected)  */
    IPacketPacker_t    *packer;      /**< Concrete packet packer (injected)  */
    UartHwConfig_t      hwConfig;    /**< Hardware parameters for the driver */
    uint8_t            *rxBuf;       /**< Caller-owned RxQueue byte buffer   */
    uint16_t            rxBufSize;   /**< RxQueue capacity in bytes          */
    FrameSlot_t        *txSlots;     /**< Caller-owned TxQueue frame slots   */
    uint16_t            txSlotCount; /**< Number of TxQueue frame slots      */
} UartManagerConfig_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Manager instance                                                         */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief UartManager runtime instance.
 *
 * All internal state is per-instance — no static/global variables.
 * Multiple UartManager instances can coexist independently.
 *
 * @note  The @c _rxBuf and @c _txSlots arrays are allocated as flexible
 *        members via the init routine (or statically by the user).
 *        For simplicity this reference implementation uses fixed-size
 *        internal arrays dimensioned by the config.
 */
typedef struct {
    /* Injected dependencies */
    IUartDriver_t      *driver;      /**< Hardware driver                    */
    IPacketParser_t    *parser;      /**< Protocol parser                    */
    IPacketPacker_t    *packer;      /**< Protocol packer                    */

    /* Queues */
    CircularByteQueue_t  rxQueue;    /**< ISR → RxTask byte queue            */
    CircularFrameQueue_t txQueue;    /**< Application → TxTask frame queue   */

    /* Caller-provided backing storage (set during Init) */
    uint8_t            *rxBuf;       /**< Backing buffer for rxQueue         */
    FrameSlot_t        *txSlots;     /**< Backing slots  for txQueue         */
    uint16_t            rxBufSize;   /**< Size of rxBuf                      */
    uint16_t            txSlotCount; /**< Number of txSlots                  */

    /* Application callback */
    FrameHandler_t      appRxHandler;/**< Frame-received callback            */
    void               *appRxCtx;    /**< Context for appRxHandler           */

    /* Statistics */
    UartErrorStats_t    errorStats;  /**< Runtime error counters             */

    /* State flag */
    bool                initialised; /**< Guard against use before Init      */
} UartManager_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public API                                                               */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Initialise a UartManager instance.
 *
 * Wires up driver ↔ parser ↔ packer, initialises queues, registers the
 * ISR callback with the driver, and calls driver.init().
 *
 * @param[out] mgr  Manager instance (caller-allocated, zeroed is fine).
 * @param[in]  cfg  Configuration — all pointer fields must be non-NULL.
 * @retval TRANSPORT_OK        Init succeeded.
 * @retval TRANSPORT_ERR_NULL  @p mgr or @p cfg or any required pointer is NULL.
 * @retval TRANSPORT_ERR_PARAM Invalid buffer sizes.
 * @retval TRANSPORT_ERR_INIT  Driver init failed.
 */
TransportStatus_t UartManager_Init(UartManager_t *mgr,
                                   const UartManagerConfig_t *cfg);

/**
 * @brief De-initialise the manager, stop tasks, release resources.
 *
 * Calls driver.deinit() and flushes all queues.  The manager instance
 * may be re-initialised after this call.
 *
 * @param[in,out] mgr  Manager instance.
 */
void UartManager_DeInit(UartManager_t *mgr);

/**
 * @brief Send a command + payload.
 *
 * The payload is serialised by the injected packer and the resulting raw
 * frame is enqueued into the TxQueue.  Actual transmission happens when
 * @ref UartManager_TxProcess() dequeues and calls driver.send().
 *
 * @param[in,out] mgr   Manager instance.
 * @param[in]     cmd   Command byte.
 * @param[in]     data  Payload (may be NULL if @p len is 0).
 * @param[in]     len   Payload length.
 * @retval TRANSPORT_OK        Frame enqueued.
 * @retval TRANSPORT_ERR_FULL  TxQueue is full.
 * @retval TRANSPORT_ERR_INIT  Manager not initialised.
 */
TransportStatus_t UartManager_Send(UartManager_t *mgr,
                                   uint8_t cmd,
                                   const uint8_t *data, uint16_t len);

/**
 * @brief Register the application-level frame-received handler.
 *
 * When the parser delivers a complete frame, UartManager forwards it to
 * this callback.  Only one handler is active; calling this again replaces
 * the previous one.
 *
 * @param[in,out] mgr  Manager instance.
 * @param[in]     cb   Handler function (NULL to unregister).
 * @param[in]     ctx  Opaque context forwarded to @p cb.
 */
void UartManager_RegisterRxHandler(UartManager_t *mgr,
                                   FrameHandler_t cb, void *ctx);

/**
 * @brief Process the receive pipeline (poll RxQueue → parser).
 *
 * Call this periodically from the RxTask or main loop.  It dequeues all
 * available bytes and feeds them to the parser one by one.
 *
 * @param[in,out] mgr  Manager instance.
 */
void UartManager_RxProcess(UartManager_t *mgr);

/**
 * @brief Process the transmit pipeline (poll TxQueue → driver.send).
 *
 * Call this periodically from the TxTask or main loop.  It dequeues one
 * frame per call and sends it via the driver.
 *
 * @param[in,out] mgr  Manager instance.
 */
void UartManager_TxProcess(UartManager_t *mgr);

/**
 * @brief Convenience: run both Rx and Tx processing in one call.
 *
 * Equivalent to calling UartManager_RxProcess() then UartManager_TxProcess().
 *
 * @param[in,out] mgr  Manager instance.
 */
void UartManager_Process(UartManager_t *mgr);

/**
 * @brief Get a read-only pointer to the error statistics.
 *
 * @param[in] mgr  Manager instance.
 * @return Pointer to the internal UartErrorStats_t (never NULL if mgr is valid).
 */
const UartErrorStats_t *UartManager_GetErrorStats(const UartManager_t *mgr);

/**
 * @brief Reset all error counters to zero.
 *
 * @param[in,out] mgr  Manager instance.
 */
void UartManager_ResetErrorStats(UartManager_t *mgr);

#ifdef __cplusplus
}
#endif

#endif /* UART_MANAGER_H */
