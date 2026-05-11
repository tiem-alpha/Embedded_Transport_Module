/**
 * @file    mock_uart_driver.c
 * @brief   Mock UART driver implementation.
 *
 * @see     mock_uart_driver.h for API documentation.
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#include "driver/mock/mock_uart_driver.h"
#include <string.h>

/* ─────────────────────────────────────────────────────────────────────────── */
/*  IUartDriver vtable implementations                                       */
/* ─────────────────────────────────────────────────────────────────────────── */

static bool MockUartDriver_IInit(IUartDriver_t *self, const UartHwConfig_t *cfg)
{
    (void)cfg;
    MockUartDriver_t *drv = (MockUartDriver_t *)self;
    if (drv == NULL) {
        return false;
    }
    drv->initialised = true;
    return true;
}

static void MockUartDriver_IDeinit(IUartDriver_t *self)
{
    MockUartDriver_t *drv = (MockUartDriver_t *)self;
    if (drv != NULL) {
        drv->initialised = false;
    }
}

static bool MockUartDriver_ISend(IUartDriver_t *self,
                                  const uint8_t *buf, uint16_t len)
{
    MockUartDriver_t *drv = (MockUartDriver_t *)self;
    if ((drv == NULL) || (buf == NULL) || (!drv->initialised)) {
        return false;
    }
    if (drv->sendShouldFail) {
        return false;
    }
    if (len > MOCK_TX_CAPTURE_SIZE) {
        return false;
    }

    memcpy(drv->txCapture, buf, len);
    drv->txCaptureLen = len;
    return true;
}

static void MockUartDriver_IRegisterRxCallback(IUartDriver_t *self,
                                                RxByteCb_t cb, void *ctx)
{
    MockUartDriver_t *drv = (MockUartDriver_t *)self;
    if (drv != NULL) {
        drv->rxCb  = cb;
        drv->rxCtx = ctx;
    }
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public API                                                               */
/* ─────────────────────────────────────────────────────────────────────────── */

void MockUartDriver_Init(MockUartDriver_t *drv)
{
    if (drv == NULL) {
        return;
    }

    memset(drv, 0, sizeof(*drv));

    drv->base.init               = MockUartDriver_IInit;
    drv->base.deinit             = MockUartDriver_IDeinit;
    drv->base.send               = MockUartDriver_ISend;
    drv->base.registerRxCallback = MockUartDriver_IRegisterRxCallback;
}

void MockUartDriver_SimulateRx(MockUartDriver_t *drv,
                                const uint8_t *data, uint16_t len)
{
    if ((drv == NULL) || (data == NULL) || (drv->rxCb == NULL)) {
        return;
    }

    for (uint16_t i = 0U; i < len; i++) {
        drv->rxCb(data[i], drv->rxCtx);
    }
}

const uint8_t *MockUartDriver_GetTxCapture(const MockUartDriver_t *drv,
                                            uint16_t *len)
{
    if (drv == NULL) {
        if (len != NULL) {
            *len = 0U;
        }
        return NULL;
    }

    if (len != NULL) {
        *len = drv->txCaptureLen;
    }
    return drv->txCapture;
}

void MockUartDriver_ResetTxCapture(MockUartDriver_t *drv)
{
    if (drv == NULL) {
        return;
    }
    drv->txCaptureLen = 0U;
    memset(drv->txCapture, 0, sizeof(drv->txCapture));
}

void MockUartDriver_SetSendFail(MockUartDriver_t *drv, bool fail)
{
    if (drv != NULL) {
        drv->sendShouldFail = fail;
    }
}
