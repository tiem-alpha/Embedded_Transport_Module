# UART Communication Framework Design

## 1. Overview

Tài liệu này mô tả kiến trúc thiết kế của UART Communication Framework theo hướng:

- Hardware Independent
- Protocol Independent
- Multi UART Support
- Multi Protocol Support
- RTOS/Baremetal Portable
- Reusable Middleware Architecture

Framework hỗ trợ:

- Nhiều UART instance
- Mỗi UART sử dụng protocol khác nhau
- Abstract protocol interface
- Queue-based asynchronous communication
- ISR safe architecture
- Scalable cho embedded production systems

---

# 2. System Architecture

## High Level Architecture

```mermaid
flowchart TB

subgraph APPLICATION
    APP1[Bootloader Application]
    APP2[CLI Application]
    APP3[Modbus Application]
end

subgraph COMMUNICATION_CORE
    COMM1[Comm Manager UART1]
    COMM2[Comm Manager UART2]
    COMM3[Comm Manager UART3]
end

subgraph PROTOCOL_LAYER
    PROTO1[Boot Protocol]
    PROTO2[CLI Protocol]
    PROTO3[Modbus Protocol]
end

subgraph TRANSPORT_LAYER
    UART_TRANS1[UART Transport 1]
    UART_TRANS2[UART Transport 2]
    UART_TRANS3[UART Transport 3]
end

subgraph DRIVER_LAYER
    STM32_DRV[STM32 UART Driver]
end

APP1 --> COMM1
APP2 --> COMM2
APP3 --> COMM3

COMM1 --> PROTO1
COMM2 --> PROTO2
COMM3 --> PROTO3

COMM1 --> UART_TRANS1
COMM2 --> UART_TRANS2
COMM3 --> UART_TRANS3

UART_TRANS1 --> STM32_DRV
UART_TRANS2 --> STM32_DRV
UART_TRANS3 --> STM32_DRV
```

---

# 3. Communication Frame Format

## Boot Protocol Frame

```text
+--------+--------+---------+------+--------+------+
| SOF    | LEN    | CMD     | DATA | CRC16  | EOF  |
+--------+--------+---------+------+--------+------+
| 0xAC   | 2 byte | 1 byte  | N    | 2 byte | 0xBB |
+--------+--------+---------+------+--------+------+
```

---

# 4. Software Layer Design

## Layer Structure

```mermaid
flowchart TB

APP[Application Layer]

PROTO[Protocol Layer]

COMM[Communication Manager]

TRANS[Transport Layer]

DRV[Driver Layer]

HW[Hardware]

APP --> PROTO
PROTO --> COMM
COMM --> TRANS
TRANS --> DRV
DRV --> HW
```

---

# 5. Communication Manager Architecture

```mermaid
flowchart TB

subgraph COMM_MANAGER
    RXQ[RX Queue]
    TXQ[TX Queue]

    RXTASK[RX Task]
    TXTASK[TX Task]

    PROTOCOL_IF[Protocol Interface]

    TRANSPORT_IF[Transport Interface]
end

TRANSPORT_IF --> RXQ

RXTASK --> RXQ
RXTASK --> PROTOCOL_IF

PROTOCOL_IF --> TXQ

TXTASK --> TRANSPORT_IF
```

---

# 6. Protocol Interface

```c
typedef struct
{
    int (*encode)(
        void *ctx,
        uint8_t cmd,
        uint8_t *payload,
        uint16_t len,
        uint8_t *out_buf,
        uint16_t *out_len);

    int (*decode)(
        void *ctx,
        uint8_t byte);

    int (*get_frame)(
        void *ctx,
        frame_t *frame);

    void (*reset)(
        void *ctx);

} protocol_if_t;
```

---

# 7. Transport Interface

```c
typedef struct
{
    int (*init)(void *cfg);

    int (*write)(
        uint8_t *data,
        uint16_t len);

    int (*register_rx_callback)(
        void (*cb)(uint8_t byte));

} transport_if_t;
```

---

# 8. Communication Instance

```c
typedef struct
{
    protocol_if_t *protocol;

    transport_if_t *transport;

    queue_t rx_queue;

    queue_t tx_queue;

    void *protocol_ctx;

} comm_instance_t;
```

---

# 9. RX Data Flow

```mermaid
flowchart LR

HW[UART Hardware]
--> ISR[UART RX ISR]

ISR --> RXQ[RX Queue]

RXQ --> TASK[RX Task]

TASK --> PROTOCOL[Protocol Parser]

PROTOCOL --> APP[Application]
```

---

# 10. TX Data Flow

```mermaid
flowchart LR

APP[Application]
--> PROTOCOL[Protocol Encoder]

PROTOCOL --> TXQ[TX Queue]

TXQ --> TRANSPORT[UART Transport]

TRANSPORT --> DRIVER[UART Driver]

DRIVER --> HW[UART Hardware]
```

---

# 11. RX Sequence Diagram

```mermaid
sequenceDiagram

participant HW as UART HW
participant ISR as UART ISR
participant RXQ as RX Queue
participant TASK as RX Task
participant PROTO as Protocol Parser
participant APP as Application

HW->>ISR: RX Byte Interrupt

ISR->>RXQ: push(byte)

loop RX Polling
    TASK->>RXQ: pop(byte)

    RXQ-->>TASK: byte

    TASK->>PROTO: decode(byte)

    alt Frame Completed
        PROTO-->>APP: on_frame(frame)
    end
end
```

---

# 12. TX Sequence Diagram

```mermaid
sequenceDiagram

participant APP as Application
participant PROTO as Protocol Encoder
participant TXQ as TX Queue
participant TRANS as UART Transport
participant DRV as UART Driver
participant HW as UART HW

APP->>PROTO: encode(cmd,data)

PROTO-->>APP: encoded frame

APP->>TXQ: push(frame)

TXQ->>TRANS: send(frame)

TRANS->>DRV: write(frame)

DRV->>HW: transmit(frame)

HW-->>DRV: tx complete irq
```

---

# 13. Parser State Machine

```mermaid
stateDiagram-v2

[*] --> WAIT_SOF

WAIT_SOF --> READ_LEN : SOF detected

READ_LEN --> READ_CMD

READ_CMD --> READ_DATA

READ_DATA --> READ_CRC

READ_CRC --> READ_EOF

READ_EOF --> FRAME_DONE : EOF valid

READ_EOF --> WAIT_SOF : Invalid EOF

FRAME_DONE --> WAIT_SOF
```

---

# 14. Multi UART + Multi Protocol Example

```c
comm_instance_t uart1_comm;
comm_instance_t uart2_comm;

comm_init(
    &uart1_comm,
    &boot_protocol,
    &uart1_transport);

comm_init(
    &uart2_comm,
    &modbus_protocol,
    &uart2_transport);
```

---

# 15. Suggested Folder Structure

```text
communication/
│
├── core/
│   ├── comm_manager.c
│   ├── comm_manager.h
│   ├── queue.c
│   ├── queue.h
│
├── protocol/
│   ├── protocol_if.h
│   ├── protocol_boot.c
│   ├── protocol_modbus.c
│   └── crc16.c
│
├── transport/
│   ├── transport_if.h
│   ├── transport_uart.c
│   └── transport_usbcdc.c
│
├── driver/
│   ├── stm32_uart_driver.c
│   └── stm32_uart_driver.h
│
└── cfg/
    └── comm_cfg.h
```

---

# 16. Design Advantages

- Hardware independent
- Protocol independent
- Multi UART support
- Multi protocol support
- RTOS portable
- Scalable architecture
- Reusable middleware
- ISR safe
- Asynchronous communication

---

# 17. Conclusion

Communication Framework được thiết kế theo kiến trúc phân tầng nhằm:

- Tách biệt Driver / Transport / Protocol
- Tăng khả năng tái sử dụng
- Hỗ trợ nhiều protocol đồng thời
- Hỗ trợ multi-UART systems
- Dễ dàng mở rộng cho production systems
