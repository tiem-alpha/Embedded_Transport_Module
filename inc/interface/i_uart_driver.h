/**
 * @file    i_uart_driver.h
 * @brief   Abstract hardware driver interface for UART peripherals.
 *
 * This interface decouples the transport manager from any specific MCU or
 * platform.  Concrete implementations (STM32, ESP32, Linux, Mock, …) must
 * populate every function pointer before passing an instance to UartManager.
 *
 * @par Design pattern
 *      Dependency Inversion — UartManager depends on this abstraction,
 *      not on concrete hardware code.
 *@author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#ifndef I_UART_DRIVER_H
#define I_UART_DRIVER_H

#ifdef __cplusplus
extern "C" {
#endif

#include "core/transport_types.h"

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Interface vtable                                                         */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Abstract UART driver interface (vtable style).
 *
 * Each concrete driver embeds this struct as its first member so that
 * UartManager can call methods through the base pointer.
 *
 * @par Example concrete layout
 * @code
 * typedef struct {
 *     IUartDriver_t  base;          // must be first member
 *     UART_HandleTypeDef  huart;    // STM32 HAL handle
 *     RxByteCb_t          rxCb;     // stored callback
 *     void               *rxCtx;   // stored context
 * } STM32UartDriver_t;
 * @endcode
 */
typedef struct IUartDriver {
    /**
     * @brief Initialise the UART hardware.
     *
     * @param[in,out] self  Driver instance.
     * @param[in]     cfg   Hardware configuration (baudrate, parity, …).
     * @retval true   Hardware initialised successfully.
     * @retval false  Initialisation failed.
     */
    bool  (*init)(struct IUartDriver *self, const UartHwConfig_t *cfg);

    /**
     * @brief De-initialise the UART hardware and release resources.
     *
     * @param[in,out] self  Driver instance.
     */
    void  (*deinit)(struct IUartDriver *self);

    /**
     * @brief Transmit a buffer of bytes over the UART.
     *
     * This call may be blocking or non-blocking depending on the concrete
     * implementation.  UartManager calls it from the TxTask context.
     *
     * @param[in,out] self  Driver instance.
     * @param[in]     buf   Data to transmit.
     * @param[in]     len   Number of bytes.
     * @retval true   Transmission started / completed successfully.
     * @retval false  Transmission failed.
     */
    bool  (*send)(struct IUartDriver *self,
                  const uint8_t *buf, uint16_t len);

    /**
     * @brief Register a per-byte receive callback (called from ISR context).
     *
     * @param[in,out] self  Driver instance.
     * @param[in]     cb    Callback invoked for each received byte.
     * @param[in]     ctx   Opaque context forwarded to @p cb.
     *
     * @warning The callback will be called from ISR — it must be very fast
     *          and must not block.
     */
    void  (*registerRxCallback)(struct IUartDriver *self,
                                RxByteCb_t cb, void *ctx);
} IUartDriver_t;

#ifdef __cplusplus
}
#endif

#endif /* I_UART_DRIVER_H */
