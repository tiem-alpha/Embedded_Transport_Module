/**
 * @file    uart_manager.c
 * @brief   UartManager implementation.
 *
 * @see     uart_manager.h for API documentation.
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#include "core/uart_manager.h"
#include <string.h>

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Private callbacks                                                        */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Driver RX callback — called from ISR context.
 *
 * Pushes the received byte into RxQueue.  If the queue is full, the byte is
 * dropped and rxOverflowCount is incremented.
 */
static void UartManager_OnDriverRxByte(uint8_t byte, void *ctx)
{
    UartManager_t *mgr = (UartManager_t *)ctx;
    if ((mgr == NULL) || (!mgr->initialised)) {
        return;
    }

    if (CircularByteQueue_Push(&mgr->rxQueue, byte) != TRANSPORT_OK) {
        mgr->errorStats.rxOverflowCount++;
    }
}

/**
 * @brief Parser complete callback — called from RxTask context.
 *
 * Forwards the parsed frame to the application callback if registered.
 */
static void UartManager_OnParserDone(const ParsedFrame_t *frame, void *ctx)
{
    UartManager_t *mgr = (UartManager_t *)ctx;
    if ((mgr == NULL) || (!mgr->initialised) || (frame == NULL)) {
        return;
    }

    if (mgr->appRxHandler != NULL) {
        mgr->appRxHandler(frame, mgr->appRxCtx);
    }
}

/**
 * @brief Packer complete callback — called inside UartManager_Send().
 *
 * Copies the produced raw frame into TxQueue.  If TxQueue is full, the frame
 * is dropped and txQueueFullCount is incremented.
 */
static void UartManager_OnPackerDone(const RawFrame_t *frame, void *ctx)
{
    UartManager_t *mgr = (UartManager_t *)ctx;
    if ((mgr == NULL) || (!mgr->initialised) || (frame == NULL)) {
        return;
    }

    if (CircularFrameQueue_Push(&mgr->txQueue, frame) != TRANSPORT_OK) {
        mgr->errorStats.txQueueFullCount++;
    }
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public API                                                               */
/* ─────────────────────────────────────────────────────────────────────────── */

TransportStatus_t UartManager_Init(UartManager_t *mgr,
                                   const UartManagerConfig_t *cfg)
{
    if ((mgr == NULL) || (cfg == NULL)) {
        return TRANSPORT_ERR_NULL;
    }
    if ((cfg->driver == NULL) || (cfg->parser == NULL) || (cfg->packer == NULL) ||
        (cfg->rxBuf == NULL) || (cfg->txSlots == NULL)) {
        return TRANSPORT_ERR_NULL;
    }
    if ((cfg->rxBufSize < 2U) || (cfg->txSlotCount < 2U)) {
        return TRANSPORT_ERR_PARAM;
    }

    memset(mgr, 0, sizeof(*mgr));

    mgr->driver      = cfg->driver;
    mgr->parser      = cfg->parser;
    mgr->packer      = cfg->packer;
    mgr->rxBuf       = cfg->rxBuf;
    mgr->txSlots     = cfg->txSlots;
    mgr->rxBufSize   = cfg->rxBufSize;
    mgr->txSlotCount = cfg->txSlotCount;

    if (CircularByteQueue_Init(&mgr->rxQueue, mgr->rxBuf, mgr->rxBufSize) != TRANSPORT_OK) {
        return TRANSPORT_ERR_PARAM;
    }
    if (CircularFrameQueue_Init(&mgr->txQueue, mgr->txSlots, mgr->txSlotCount) != TRANSPORT_OK) {
        return TRANSPORT_ERR_PARAM;
    }

    /* Wire callbacks before starting hardware reception. */
    if (mgr->parser->setOnDoneCallback != NULL) {
        mgr->parser->setOnDoneCallback(mgr->parser, UartManager_OnParserDone, mgr);
    }
    if (mgr->packer->setOnDoneCallback != NULL) {
        mgr->packer->setOnDoneCallback(mgr->packer, UartManager_OnPackerDone, mgr);
    }
    if (mgr->driver->registerRxCallback != NULL) {
        mgr->driver->registerRxCallback(mgr->driver, UartManager_OnDriverRxByte, mgr);
    }

    if ((mgr->driver->init != NULL) && (!mgr->driver->init(mgr->driver, &cfg->hwConfig))) {
        return TRANSPORT_ERR_INIT;
    }

    mgr->initialised = true;
    return TRANSPORT_OK;
}

void UartManager_DeInit(UartManager_t *mgr)
{
    if (mgr == NULL) {
        return;
    }

    if ((mgr->driver != NULL) && (mgr->driver->deinit != NULL)) {
        mgr->driver->deinit(mgr->driver);
    }

    if (mgr->rxBuf != NULL) {
        CircularByteQueue_Flush(&mgr->rxQueue);
    }
    if (mgr->txSlots != NULL) {
        CircularFrameQueue_Flush(&mgr->txQueue);
    }

    mgr->initialised = false;
}

TransportStatus_t UartManager_Send(UartManager_t *mgr,
                                   uint8_t cmd,
                                   const uint8_t *data, uint16_t len)
{
    if (mgr == NULL) {
        return TRANSPORT_ERR_NULL;
    }
    if (!mgr->initialised || (mgr->packer == NULL) || (mgr->packer->pack == NULL)) {
        return TRANSPORT_ERR_INIT;
    }
    if ((data == NULL) && (len > 0U)) {
        return TRANSPORT_ERR_NULL;
    }

    uint32_t beforeFull = mgr->errorStats.txQueueFullCount;
    mgr->packer->pack(mgr->packer, cmd, data, len);

    return (mgr->errorStats.txQueueFullCount == beforeFull) ? TRANSPORT_OK : TRANSPORT_ERR_FULL;
}

void UartManager_RegisterRxHandler(UartManager_t *mgr,
                                   FrameHandler_t cb, void *ctx)
{
    if (mgr == NULL) {
        return;
    }
    mgr->appRxHandler = cb;
    mgr->appRxCtx     = ctx;
}

void UartManager_RxProcess(UartManager_t *mgr)
{
    if ((mgr == NULL) || (!mgr->initialised) || (mgr->parser == NULL) ||
        (mgr->parser->feedByte == NULL)) {
        return;
    }

    uint8_t byte;
    while (CircularByteQueue_Pop(&mgr->rxQueue, &byte) == TRANSPORT_OK) {
        mgr->parser->feedByte(mgr->parser, byte);
    }
}

void UartManager_TxProcess(UartManager_t *mgr)
{
    if ((mgr == NULL) || (!mgr->initialised) || (mgr->driver == NULL) ||
        (mgr->driver->send == NULL)) {
        return;
    }

    RawFrame_t frame;
    if (CircularFrameQueue_Pop(&mgr->txQueue, &frame) == TRANSPORT_OK) {
        if (!mgr->driver->send(mgr->driver, frame.buf, frame.len)) {
            mgr->errorStats.txErrorCount++;
        }
    }
}

void UartManager_Process(UartManager_t *mgr)
{
    UartManager_RxProcess(mgr);
    UartManager_TxProcess(mgr);
}

const UartErrorStats_t *UartManager_GetErrorStats(const UartManager_t *mgr)
{
    if (mgr == NULL) {
        return NULL;
    }
    return &mgr->errorStats;
}

void UartManager_ResetErrorStats(UartManager_t *mgr)
{
    if (mgr == NULL) {
        return;
    }
    memset(&mgr->errorStats, 0, sizeof(mgr->errorStats));
}
