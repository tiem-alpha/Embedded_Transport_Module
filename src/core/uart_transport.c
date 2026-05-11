/**
 * @file    uart_transport.c
 * @brief   UART transport implementation.
 *
 * @see     uart_transport.h for API documentation.
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-11
 */

#include "core/uart_transport.h"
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
static void UartTransport_OnDriverRxByte(uint8_t byte, void *ctx)
{
    UartTransport_t *transport = (UartTransport_t *)ctx;
    if ((transport == NULL) || (!transport->manager.initialised)) {
        return;
    }

    if (CircularByteQueue_Push(&transport->manager.rxQueue, byte) != TRANSPORT_OK) {
        transport->manager.errorStats.rxOverflowCount++;
    }
}

/**
 * @brief Protocol parse complete callback — called from RxTask context.
 *
 * Forwards the parsed frame to the application callback if registered.
 */
static void UartTransport_OnProtocolParseDone(const ParsedFrame_t *frame, void *ctx)
{
    UartTransport_t *transport = (UartTransport_t *)ctx;
    if ((transport == NULL) || (!transport->manager.initialised) || (frame == NULL)) {
        return;
    }

    if (transport->manager.appRxHandler != NULL) {
        transport->manager.appRxHandler(frame, transport->manager.appRxCtx);
    }
}

/**
 * @brief Protocol pack complete callback — called inside send().
 *
 * Copies the produced raw frame into TxQueue.  If TxQueue is full, the frame
 * is dropped and txQueueFullCount is incremented.
 */
static void UartTransport_OnProtocolPackDone(const RawFrame_t *frame, void *ctx)
{
    UartTransport_t *transport = (UartTransport_t *)ctx;
    if ((transport == NULL) || (!transport->manager.initialised) || (frame == NULL)) {
        return;
    }

    if (CircularFrameQueue_Push(&transport->manager.txQueue, frame) != TRANSPORT_OK) {
        transport->manager.errorStats.txQueueFullCount++;
    }
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  ITransport vtable implementations                                        */
/* ─────────────────────────────────────────────────────────────────────────── */

static TransportStatus_t UartTransport_Init(ITransport_t *self,
                                            const TransportConfig_t *cfg)
{
    UartTransport_t *transport = (UartTransport_t *)self;
    if ((transport == NULL) || (cfg == NULL)) {
        return TRANSPORT_ERR_NULL;
    }
    if ((cfg->driver == NULL) || (cfg->protocol == NULL) ||
        (cfg->rxBuf == NULL) || (cfg->txSlots == NULL)) {
        return TRANSPORT_ERR_NULL;
    }
    if ((cfg->rxBufSize < 2U) || (cfg->txSlotCount < 2U)) {
        return TRANSPORT_ERR_PARAM;
    }

    memset(&transport->manager, 0, sizeof(transport->manager));

    transport->manager.driver      = cfg->driver;
    transport->manager.protocol    = cfg->protocol;
    transport->manager.rxBuf       = cfg->rxBuf;
    transport->manager.txSlots     = cfg->txSlots;
    transport->manager.rxBufSize   = cfg->rxBufSize;
    transport->manager.txSlotCount = cfg->txSlotCount;

    if (CircularByteQueue_Init(&transport->manager.rxQueue, transport->manager.rxBuf, transport->manager.rxBufSize) != TRANSPORT_OK) {
        return TRANSPORT_ERR_PARAM;
    }
    if (CircularFrameQueue_Init(&transport->manager.txQueue, transport->manager.txSlots, transport->manager.txSlotCount) != TRANSPORT_OK) {
        return TRANSPORT_ERR_PARAM;
    }

    /* Wire callbacks before starting hardware reception. */
    if (transport->manager.protocol->setOnParseDoneCallback != NULL) {
        transport->manager.protocol->setOnParseDoneCallback(transport->manager.protocol, UartTransport_OnProtocolParseDone, transport);
    }
    if (transport->manager.protocol->setOnPackDoneCallback != NULL) {
        transport->manager.protocol->setOnPackDoneCallback(transport->manager.protocol, UartTransport_OnProtocolPackDone, transport);
    }
    if (transport->manager.driver->registerRxCallback != NULL) {
        transport->manager.driver->registerRxCallback(transport->manager.driver, UartTransport_OnDriverRxByte, transport);
    }

    if ((transport->manager.driver->init != NULL) && (!transport->manager.driver->init(transport->manager.driver, &cfg->hwConfig))) {
        return TRANSPORT_ERR_INIT;
    }

    transport->manager.initialised = true;
    return TRANSPORT_OK;
}

static void UartTransport_DeInit(ITransport_t *self)
{
    UartTransport_t *transport = (UartTransport_t *)self;
    if (transport == NULL) {
        return;
    }

    if ((transport->manager.driver != NULL) && (transport->manager.driver->deinit != NULL)) {
        transport->manager.driver->deinit(transport->manager.driver);
    }

    if (transport->manager.rxBuf != NULL) {
        CircularByteQueue_Flush(&transport->manager.rxQueue);
    }
    if (transport->manager.txSlots != NULL) {
        CircularFrameQueue_Flush(&transport->manager.txQueue);
    }

    transport->manager.initialised = false;
}

static TransportStatus_t UartTransport_Send(ITransport_t *self,
                                            uint8_t cmd,
                                            const uint8_t *data, uint16_t len)
{
    UartTransport_t *transport = (UartTransport_t *)self;
    if (transport == NULL) {
        return TRANSPORT_ERR_NULL;
    }
    if (!transport->manager.initialised || (transport->manager.protocol == NULL) || (transport->manager.protocol->pack == NULL)) {
        return TRANSPORT_ERR_INIT;
    }
    if ((data == NULL) && (len > 0U)) {
        return TRANSPORT_ERR_NULL;
    }

    uint32_t beforeFull = transport->manager.errorStats.txQueueFullCount;
    transport->manager.protocol->pack(transport->manager.protocol, cmd, data, len);

    return (transport->manager.errorStats.txQueueFullCount == beforeFull) ? TRANSPORT_OK : TRANSPORT_ERR_FULL;
}

static void UartTransport_RegisterRxHandler(ITransport_t *self,
                                            FrameHandler_t cb, void *ctx)
{
    UartTransport_t *transport = (UartTransport_t *)self;
    if (transport == NULL) {
        return;
    }
    transport->manager.appRxHandler = cb;
    transport->manager.appRxCtx     = ctx;
}

static void UartTransport_ProcessRx(ITransport_t *self)
{
    UartTransport_t *transport = (UartTransport_t *)self;
    if ((transport == NULL) || (!transport->manager.initialised) || (transport->manager.protocol == NULL) ||
        (transport->manager.protocol->feedByte == NULL)) {
        return;
    }

    uint8_t byte;
    while (CircularByteQueue_Pop(&transport->manager.rxQueue, &byte) == TRANSPORT_OK) {
        transport->manager.protocol->feedByte(transport->manager.protocol, byte);
    }
}

static void UartTransport_ProcessTx(ITransport_t *self)
{
    UartTransport_t *transport = (UartTransport_t *)self;
    if ((transport == NULL) || (!transport->manager.initialised) || (transport->manager.driver == NULL) ||
        (transport->manager.driver->send == NULL)) {
        return;
    }

    RawFrame_t frame;
    if (CircularFrameQueue_Pop(&transport->manager.txQueue, &frame) == TRANSPORT_OK) {
        if (!transport->manager.driver->send(transport->manager.driver, frame.buf, frame.len)) {
            transport->manager.errorStats.txErrorCount++;
        }
    }
}

static void UartTransport_Process(ITransport_t *self)
{
    UartTransport_ProcessRx(self);
    UartTransport_ProcessTx(self);
}

static const UartErrorStats_t *UartTransport_GetErrorStats(const ITransport_t *self)
{
    const UartTransport_t *transport = (const UartTransport_t *)self;
    if (transport == NULL) {
        return NULL;
    }
    return &transport->manager.errorStats;
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Public init                                                              */
/* ─────────────────────────────────────────────────────────────────────────── */

void UartTransport_Init(UartTransport_t *t)
{
    if (t == NULL) {
        return;
    }

    /* Populate the vtable */
    t->base.init             = UartTransport_Init;
    t->base.deinit           = UartTransport_DeInit;
    t->base.send             = UartTransport_Send;
    t->base.registerRxHandler= UartTransport_RegisterRxHandler;
    t->base.processRx        = UartTransport_ProcessRx;
    t->base.processTx        = UartTransport_ProcessTx;
    t->base.process          = UartTransport_Process;
    t->base.getErrorStats    = UartTransport_GetErrorStats;

    /* Zero the manager state */
    memset(&t->manager, 0, sizeof(t->manager));
}