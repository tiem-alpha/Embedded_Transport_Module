/**
 * @file    example_usage.c
 * @brief   Example: initialising and using the transport module.
 *
 * Demonstrates:
 *   1. Single UART transport instance with CustomProtocol.
 *   2. Sending a command.
 *   3. Simulating RX via MockDriver (for testing).
 *   4. Processing the Rx/Tx pipeline.
 *
 * @note    This file is for illustration only — it will not compile as-is
 *          on bare metal without a main loop or RTOS task infrastructure.
 *
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-11
 */

#include "core/uart_transport.h"
#include "protocol/custom/custom_protocol.h"
#include "driver/mock/mock_uart_driver.h"

#include <stdio.h>
#include <string.h>

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Static instances (no dynamic allocation)                                 */
/* ─────────────────────────────────────────────────────────────────────────── */

static MockUartDriver_t    mockDriver;
static CustomProtocol_t    protocol;
static UartTransport_t     transport;

/* Backing storage for queues */
static uint8_t     rxBuffer[256];
static FrameSlot_t txSlots[8];

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Application callback                                                     */
/* ─────────────────────────────────────────────────────────────────────────── */

/**
 * @brief Called by UartManager when a valid frame is received.
 */
static void App_OnFrameReceived(const ParsedFrame_t *frame, void *ctx)
{
    (void)ctx;

    printf("[RX] CMD=0x%02X  DataLen=%u  Data=",
           frame->command, frame->dataLen);

    for (uint16_t i = 0; i < frame->dataLen; i++) {
        printf("0x%02X ", frame->data[i]);
    }
    printf("\n");
}

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Example main                                                             */
/* ─────────────────────────────────────────────────────────────────────────── */

int main(void)
{
    /* 1. Initialise concrete implementations */
    MockUartDriver_Init(&mockDriver);
    CustomProtocol_Init(&protocol);
    UartTransport_Init(&transport);

    /* 2. Configure and init transport */
    TransportConfig_t cfg = {
        .driver      = (IUartDriver_t *)&mockDriver,
        .protocol    = (IProtocol_t *)&protocol,
        .hwConfig    = { .baudrate = 115200 },
        .rxBuf       = rxBuffer,
        .rxBufSize   = sizeof(rxBuffer),
        .txSlots     = txSlots,
        .txSlotCount = sizeof(txSlots) / sizeof(txSlots[0]),
    };

    TransportStatus_t st = transport.base.init(&transport.base, &cfg);
    if (st != TRANSPORT_OK) {
        printf("Transport_Init failed: %d\n", st);
        return -1;
    }

    transport.base.registerRxHandler(&transport.base, App_OnFrameReceived, NULL);

    /* ─── TX demo: send a command ─── */
    uint8_t payload[] = { 0xDE, 0xAD, 0xBE, 0xEF };
    st = transport.base.send(&transport.base, 0x01, payload, sizeof(payload));
    printf("Transport_Send returned: %d\n", st);

    /* Process TxQueue → driver.send() */
    transport.base.processTx(&transport.base);

    /* Verify what the mock driver captured */
    uint16_t txLen = 0;
    const uint8_t *txData = MockUartDriver_GetTxCapture(&mockDriver, &txLen);
    printf("[TX] Captured %u bytes:", txLen);
    for (uint16_t i = 0; i < txLen; i++) {
        printf(" 0x%02X", txData[i]);
    }
    printf("\n");

    /* ─── RX demo: simulate receiving the same frame ─── */
    printf("\n--- Simulate RX (feeding the TX frame back) ---\n");
    MockUartDriver_SimulateRx(&mockDriver, txData, txLen);

    /* Process RxQueue → protocol → application callback */
    transport.base.processRx(&transport.base);

    /* ─── Error stats ─── */
    const UartErrorStats_t *stats = transport.base.getErrorStats(&transport.base);
    printf("\n--- Error Stats ---\n");
    printf("  rxOverflow : %lu\n", (unsigned long)stats->rxOverflowCount);
    printf("  crcError   : %lu\n", (unsigned long)stats->crcErrorCount);
    printf("  eofError   : %lu\n", (unsigned long)stats->eofErrorCount);
    printf("  txError    : %lu\n", (unsigned long)stats->txErrorCount);
    printf("  txQueueFull: %lu\n", (unsigned long)stats->txQueueFullCount);

    /* Cleanup */
    transport.base.deinit(&transport.base);

    return 0;
}
