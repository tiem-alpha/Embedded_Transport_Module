/**
 * @file    mock_uart_driver.h
 * @brief   Mock UART driver for unit testing — IUartDriver implementation.
 *
 * Simulates UART hardware in software:
 *   - Stores bytes "sent" via send() in an internal capture buffer.
 *   - Provides MockUartDriver_SimulateRx() to inject bytes as if they
 *     arrived from hardware, triggering the registered RX callback.
 *
 * No actual hardware is involved; purely for testing the transport pipeline.
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef MOCK_UART_DRIVER_H
#define MOCK_UART_DRIVER_H

#ifdef __cplusplus
extern "C" {
#endif

#include "interface/i_uart_driver.h"

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Configuration                                                            */
/* ─────────────────────────────────────────────────────────────────────────── */

/** @brief Maximum bytes the mock TX capture buffer can hold. */
#ifndef MOCK_TX_CAPTURE_SIZE
#define MOCK_TX_CAPTURE_SIZE  2048U
#endif

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Concrete type                                                            */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Mock UART driver instance.
 */
typedef struct {
    IUartDriver_t  base;                            /**< Interface vtable (must be first)     */
    RxByteCb_t     rxCb;                            /**< Registered RX byte callback          */
    void          *rxCtx;                           /**< Context for rxCb                      */
    uint8_t        txCapture[MOCK_TX_CAPTURE_SIZE]; /**< Captured TX bytes                     */
    uint16_t       txCaptureLen;                    /**< Number of bytes captured               */
    bool           initialised;                     /**< init() was called                      */
    bool           sendShouldFail;                  /**< If true, send() returns false          */
} MockUartDriver_t;

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public API                                                               */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Initialise the mock driver, populating the IUartDriver vtable.
 *
 * @param[out] drv  Mock driver instance.
 */
void MockUartDriver_Init(MockUartDriver_t *drv);

/**
 * @brief Simulate receiving bytes from hardware.
 *
 * Each byte in @p data triggers the registered RX callback as if an ISR
 * had fired.
 *
 * @param[in] drv   Mock driver instance.
 * @param[in] data  Bytes to inject.
 * @param[in] len   Number of bytes.
 */
void MockUartDriver_SimulateRx(MockUartDriver_t *drv,
                                const uint8_t *data, uint16_t len);

/**
 * @brief Get a pointer to the captured TX data.
 *
 * @param[in]  drv  Mock driver instance.
 * @param[out] len  Receives the number of captured bytes.
 * @return Pointer to the internal capture buffer (valid until next send/reset).
 */
const uint8_t *MockUartDriver_GetTxCapture(const MockUartDriver_t *drv,
                                            uint16_t *len);

/**
 * @brief Clear the TX capture buffer.
 *
 * @param[in,out] drv  Mock driver instance.
 */
void MockUartDriver_ResetTxCapture(MockUartDriver_t *drv);

/**
 * @brief Configure whether send() should fail (return false).
 *
 * Useful for testing the error path in UartManager.
 *
 * @param[in,out] drv    Mock driver instance.
 * @param[in]     fail   true to make send() return false.
 */
void MockUartDriver_SetSendFail(MockUartDriver_t *drv, bool fail);

#ifdef __cplusplus
}
#endif

#endif /* MOCK_UART_DRIVER_H */
