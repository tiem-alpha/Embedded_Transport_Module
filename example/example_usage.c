/**
 * @file    example_usage.c
 * @brief   Example: initialising and using the transport module.
 *
 * Demonstrates:
 *   1. Single UART instance with CustomProtocol.
 *   2. Sending a command.
 *   3. Simulating RX via MockDriver (for testing).
 *   4. Processing the Rx/Tx pipeline.
 *
 * @note    This file is for illustration only — it will not compile as-is
 *          on bare metal without a main loop or RTOS task infrastructure.
 *
 * @author Nguyen Tiem
 * @version 2.0
 * @date    2026-05-10
 */

#include "core/uart_manager.h"
#include "protocol/custom/custom_proto_parser.h"
#include "protocol/custom/custom_proto_packer.h"
#include "driver/mock/mock_uart_driver.h"

#include <stdio.h>
#include <string.h>

/* ─────────────────────────────────────────────────────────────────────────── */
/*  Static instances (no dynamic allocation)                                 */
/* ─────────────────────────────────────────────────────────────────────────── */

static MockUartDriver_t    mockDriver;
static CustomProtoParser_t parser;
static CustomProtoPacker_t packer;
static UartManager_t       manager;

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
    CustomProtoParser_Init(&parser);
    CustomProtoPacker_Init(&packer);

    /* 2. Configure and init UartManager */
    UartManagerConfig_t cfg = {
        .driver      = (IUartDriver_t *)&mockDriver,
        .parser      = (IPacketParser_t *)&parser,
        .packer      = (IPacketPacker_t *)&packer,
        .hwConfig    = { .baudrate = 115200 },
        .rxBuf       = rxBuffer,
        .rxBufSize   = sizeof(rxBuffer),
        .txSlots     = txSlots,
        .txSlotCount = sizeof(txSlots) / sizeof(txSlots[0]),
    };

    TransportStatus_t st = UartManager_Init(&manager, &cfg);
    if (st != TRANSPORT_OK) {
        printf("UartManager_Init failed: %d\n", st);
        return -1;
    }

    UartManager_RegisterRxHandler(&manager, App_OnFrameReceived, NULL);

    /* ─── TX demo: send a command ─── */
    uint8_t payload[] = { 0xDE, 0xAD, 0xBE, 0xEF };
    st = UartManager_Send(&manager, 0x01, payload, sizeof(payload));
    printf("UartManager_Send returned: %d\n", st);

    /* Process TxQueue → driver.send() */
    UartManager_TxProcess(&manager);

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

    /* Process RxQueue → parser → application callback */
    UartManager_RxProcess(&manager);

    /* ─── Error stats ─── */
    const UartErrorStats_t *stats = UartManager_GetErrorStats(&manager);
    printf("\n--- Error Stats ---\n");
    printf("  rxOverflow : %lu\n", (unsigned long)stats->rxOverflowCount);
    printf("  crcError   : %lu\n", (unsigned long)stats->crcErrorCount);
    printf("  eofError   : %lu\n", (unsigned long)stats->eofErrorCount);
    printf("  txError    : %lu\n", (unsigned long)stats->txErrorCount);
    printf("  txQueueFull: %lu\n", (unsigned long)stats->txQueueFullCount);

    /* Cleanup */
    UartManager_DeInit(&manager);

    return 0;
}
