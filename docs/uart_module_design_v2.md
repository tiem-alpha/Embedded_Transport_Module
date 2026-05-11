# UART Module – Software Design Document

**Version:** 2.0  
**Date:** 2026-05-10  
**Status:** Draft

---

## Table of Contents

1. [Overview](#1-overview)
2. [Design Goals & Principles](#2-design-goals--principles)
3. [Frame Format (Default Protocol)](#3-frame-format-default-protocol)
4. [Software Architecture](#4-software-architecture)
5. [Module Components](#5-module-components)
6. [Class Diagram](#6-class-diagram)
7. [Data Flow Diagram](#7-data-flow-diagram)
8. [Sequence Diagram – RX (Receive)](#8-sequence-diagram--rx-receive)
9. [Sequence Diagram – TX (Transmit)](#9-sequence-diagram--tx-transmit)
10. [Sequence Diagram – Khởi tạo (Init)](#10-sequence-diagram--khởi-tạo-init)
11. [Multi-Instance & Multi-Protocol](#11-multi-instance--multi-protocol)
12. [Parser State Machine](#12-parser-state-machine)
13. [Memory & Buffer Ownership](#13-memory--buffer-ownership)
14. [Error Handling](#14-error-handling)
15. [API Reference](#15-api-reference)
16. [Ví dụ triển khai](#16-ví-dụ-triển-khai)

---

## 1. Overview

**UartManager** là module quản lý giao tiếp UART hoàn toàn độc lập với phần cứng và giao thức. Module được thiết kế theo mô hình **plug-and-play**: cả Driver lẫn Protocol đều là interface trừu tượng có thể gán tự do lúc runtime.

Điều này cho phép:
- Dùng cùng một `UartManager` trên STM32, ESP32, Linux, hay bất kỳ nền tảng nào
- Mỗi instance UART có thể chạy một protocol riêng biệt (custom frame, Modbus, NMEA, ...)
- Chạy nhiều UART instance song song mà không conflict
- Viết unit test dễ dàng bằng cách mock `IUartDriver` và `IProtocol`

---

## 2. Design Goals & Principles

| Nguyên tắc | Mô tả |
|---|---|
| **Separation of Concerns** | UartManager chỉ là orchestrator. Không chứa logic phần cứng hay protocol |
| **Dependency Inversion** | Manager phụ thuộc vào abstraction (interface), không phụ thuộc implementation |
| **Strategy Pattern** | IProtocol (Packer/Parser) là strategy có thể hoán đổi tự do |
| **Open/Closed** | Thêm driver hay protocol mới không cần sửa UartManager |
| **Per-Instance State** | Mỗi instance có state machine riêng, không dùng biến static toàn cục |
| **ISR-Safe Queue** | RxQueue được push từ ISR context, pop từ task context — thread-safe |

### Mối quan hệ giữa ba chiều độc lập

```
  ┌──────────────┐        ┌───────────────────────────────────────┐
  │  IUartDriver │        │            IProtocol                  │
  │  (Hardware)  │        │  ┌─────────────────┐ ┌─────────────┐ │
  │              │        │  │   IPacketParser  │ │ IPacketPacker││
  │ STM32Driver  │        │  │  (byte→frame)   │ │ (data→frame)││
  │ ESP32Driver  │        │  └─────────────────┘ └─────────────┘ │
  │ LinuxDriver  │        │                                       │
  │ MockDriver   │        │ CustomProtocol  ModbusProtocol  ...   │
  └──────┬───────┘        └───────────────────────┬───────────────┘
         │  inject                                 │  inject
         └───────────────┬─────────────────────────┘
                         ▼
               ┌──────────────────┐
               │   UartManager    │  ← orchestrator only
               │  (no HW, no     │
               │   protocol logic)│
               └──────────────────┘
                         │
                         │ API
                         ▼
               ┌──────────────────┐
               │   Application    │
               └──────────────────┘
```

---

## 3. Frame Format (Default Protocol)

> Đây là format của `CustomProtocol` — implementation mặc định. Khi dùng protocol khác (Modbus, NMEA, ...) thì frame format hoàn toàn do implementation đó định nghĩa, UartManager không biết và không quan tâm.

```
 Byte#:  0       1      2      3        3+N    4+N    5+N    6+N
         ┌──────┬───────────────┬──────┬──────┬───────────┬──────┐
         │START │    LENGTH     │ CMD  │ DATA │   CRC16   │ EOF  │
         │1 byte│    2 bytes    │1 byte│N byte│  2 bytes  │1 byte│
         │ 0xAC │   (uint16)    │      │      │           │ 0xBB │
         └──────┴───────────────┴──────┴──────┴───────────┴──────┘
                 ◄────────────────────────────────────────►
                          CRC covers: CMD + DATA
```

| Field   | Size     | Value  | Mô tả |
|---------|----------|--------|-------|
| START   | 1 byte   | `0xAC` | Byte đánh dấu bắt đầu frame |
| LENGTH  | 2 bytes  | uint16 | Số byte từ CMD đến hết DATA (= 1 + N) |
| COMMAND | 1 byte   | –      | Mã lệnh / loại gói tin |
| DATA    | N bytes  | –      | Payload, N = LENGTH − 1 |
| CRC16   | 2 bytes  | –      | CRC-16/MCRF4XX tính trên (CMD + DATA) |
| EOF     | 1 byte   | `0xBB` | Byte kết thúc frame |

**Kích thước tối thiểu (N = 0):** 7 bytes  
**Kích thước tối đa:** Giới hạn bởi `LENGTH` max = 65535, tức payload tối đa 65534 bytes

---

## 4. Software Architecture

### 4.1 Tổng quan phân lớp

```
╔══════════════════════════════════════════════════════════════════════╗
║                        APPLICATION LAYER                            ║
║   - Gọi UartManager_Send() để gửi                                   ║
║   - Đăng ký callback để nhận frame                                  ║
║   - Không biết hardware hay protocol cụ thể                         ║
╚═══════════════════════════╦══════════════════════════════════════════╝
                            ║  UartManager API
╔═══════════════════════════╩══════════════════════════════════════════╗
║                      UART MANAGER LAYER                             ║
║                                                                     ║
║   ┌────────────────────────────────────────────────────────────┐    ║
║   │                      UartManager                           │    ║
║   │  ┌──────────────────┐          ┌──────────────────────┐   │    ║
║   │  │   <<interface>>  │          │    <<interface>>      │   │    ║
║   │  │  IPacketParser   │          │   IPacketPacker       │   │    ║
║   │  │  feedByte()      │          │   pack()              │   │    ║
║   │  │  reset()         │          │   onDone callback     │   │    ║
║   │  └────────┬─────────┘          └──────────┬───────────┘   │    ║
║   │           │ parsed frame                   │ packed frame  │    ║
║   │           ▼                                ▼               │    ║
║   │  ┌──────────────────┐          ┌──────────────────────┐   │    ║
║   │  │     RX Queue     │          │      TX Queue         │   │    ║
║   │  │ (circular buf)   │          │  (circular buf)       │   │    ║
║   │  └────────┬─────────┘          └──────────┬───────────┘   │    ║
║   │           │ RxTask polls                   │ TxTask polls  │    ║
║   └───────────┼────────────────────────────────┼───────────────┘    ║
║               │                                │                    ║
║   ┌───────────┼────────────────────────────────┼───────────────┐    ║
║   │           │    <<interface>> IUartDriver    │               │    ║
║   │           │    registerRxCallback()         │               │    ║
║   │           │    send()                       │               │    ║
║   └───────────┼────────────────────────────────┼───────────────┘    ║
╚═══════════════╬════════════════════════════════╬════════════════════╝
                ║ ISR callback (RX byte)          ║ send(buf, len)
╔═══════════════╩════════════════════════════════╩════════════════════╗
║                   UART DRIVER LAYER (concrete impl)                 ║
║     STM32UartDriver │ ESP32UartDriver │ LinuxUartDriver │ MockDriver ║
╚═══════════════════════════════════════════════════════════════╦══════╝
                                                               ║ HW
╔══════════════════════════════════════════════════════════════╩══════╗
║                          HARDWARE UART                              ║
╚══════════════════════════════════════════════════════════════════════╝
```

### 4.2 Dependency Injection

```
  Khởi tạo thời điểm runtime:

  UartConfig cfg = {
      .driver   = &stm32_uart1_driver,   // implement IUartDriver
      .parser   = &custom_parser,        // implement IPacketParser
      .packer   = &custom_packer,        // implement IPacketPacker
      .rxBufSize = 256,
      .txBufSize = 256,
  };

  UartManager_Init(&manager, &cfg);
```

UartManager không `#include` bất kỳ driver hay protocol cụ thể nào. Toàn bộ phụ thuộc được inject từ ngoài vào qua con trỏ interface.

---

## 5. Module Components

### 5.1 UartManager

**Vai trò:** Orchestrator trung tâm. Không chứa logic phần cứng hay protocol.

**Trách nhiệm:**
- Nhận inject `IUartDriver`, `IPacketParser`, `IPacketPacker` lúc init
- Đăng ký ISR callback với driver để nhận byte thô vào RxQueue
- Chạy `RxTask`: poll byte từ RxQueue → nạp vào parser
- Chạy `TxTask`: poll frame từ TxQueue → gọi driver.send()
- Nhận callback `onParserDone` → forward frame lên Application
- Nhận callback `onPackerDone` → push frame vào TxQueue

---

### 5.2 IUartDriver *(interface)*

**Vai trò:** Trừu tượng hóa phần cứng UART.

| Method | Mô tả |
|--------|-------|
| `init(config)` | Cấu hình phần cứng (baudrate, parity, ...) |
| `send(buf, len)` | Gửi buffer xuống UART HW |
| `registerRxCallback(cb)` | Đăng ký hàm được gọi khi có byte nhận |
| `deinit()` | Giải phóng tài nguyên HW |

**Các implementation tiêu biểu:**

| Class | Mô tả |
|-------|-------|
| `STM32UartDriver` | Dùng HAL_UART của STM32 |
| `ESP32UartDriver` | Dùng uart_driver của ESP-IDF |
| `LinuxUartDriver` | Dùng POSIX termios |
| `MockUartDriver` | Dùng cho unit test, không HW |

---

### 5.3 IPacketParser *(interface)*

**Vai trò:** Strategy phân tích luồng byte thô thành frame có cấu trúc.

| Method | Mô tả |
|--------|-------|
| `feedByte(byte)` | Nạp từng byte vào state machine |
| `reset()` | Reset về trạng thái ban đầu |
| `setOnDoneCallback(cb)` | Đăng ký callback khi parse xong một frame |

**Ràng buộc interface:**
- State machine là **per-instance** — không dùng biến static
- Gọi `onDoneCallback(frame*)` khi frame hợp lệ hoàn chỉnh
- Tự gọi `reset()` sau mỗi lần thành công hoặc lỗi

**Các implementation tiêu biểu:**

| Class | Protocol |
|-------|---------|
| `CustomProtocolParser` | START(0xAC) + LEN + CMD + DATA + CRC16 + EOF(0xBB) |
| `ModbusRtuParser` | Modbus RTU frame |
| `NmeaParser` | NMEA 0183 ($....*xx\r\n) |

---

### 5.4 IPacketPacker *(interface)*

**Vai trò:** Strategy đóng gói dữ liệu thành frame theo protocol tương ứng.

| Method | Mô tả |
|--------|-------|
| `pack(cmd, data, len)` | Đóng gói frame, gọi callback khi xong |
| `setOnDoneCallback(cb)` | Đăng ký callback nhận frame hoàn chỉnh |

**Ràng buộc interface:**
- Không block — thực hiện đồng bộ nhanh, gọi callback ngay trong `pack()`
- Frame buffer do packer cấp phát từ memory pool nội bộ hoặc static buffer
- Sau khi callback trả về, buffer được coi là released

---

### 5.5 RxQueue

**Vai trò:** Hàng đợi vòng (circular buffer) decoupling ISR và task.

**Trách nhiệm:**
- `push(byte)` — gọi từ ISR context, phải atomic/lock-free
- `pop(byte*)` — gọi từ RxTask context
- Báo lỗi overflow nếu đầy (không block ISR)

---

### 5.6 TxQueue

**Vai trò:** Hàng đợi vòng lưu frame hoàn chỉnh chờ gửi.

**Trách nhiệm:**
- `push(frame)` — gọi từ task context sau khi packer xong
- `pop(frame*)` — gọi từ TxTask
- Trả về lỗi nếu đầy

---

## 6. Class Diagram

```
                    ┌─────────────────────────────────────────────────┐
                    │              <<interface>>                      │
                    │              IUartDriver                        │
                    ├─────────────────────────────────────────────────┤
                    │ + init(cfg: UartHwConfig*) : bool               │
                    │ + deinit() : void                               │
                    │ + send(buf: uint8_t*, len: uint16_t) : bool     │
                    │ + registerRxCallback(cb: RxByteCb) : void       │
                    └────────────────────┬────────────────────────────┘
                                         △
                       ┌─────────────────┼──────────────────┐
                       │                 │                  │
              ┌────────┴───────┐ ┌───────┴──────┐ ┌────────┴───────┐
              │ STM32UartDrv   │ │ ESP32UartDrv │ │  MockUartDrv   │
              ├────────────────┤ ├──────────────┤ ├────────────────┤
              │- huart: UART_t │ │- uart_num    │ │- rxSimBuf[]    │
              └────────────────┘ └──────────────┘ └────────────────┘


                    ┌─────────────────────────────────────────────────┐
                    │              <<interface>>                      │
                    │             IPacketParser                       │
                    ├─────────────────────────────────────────────────┤
                    │ + feedByte(b: uint8_t) : void                   │
                    │ + reset() : void                                │
                    │ + setOnDoneCallback(cb: ParseDoneCb) : void     │
                    └────────────────────┬────────────────────────────┘
                                         △
                       ┌─────────────────┼──────────────────┐
                       │                 │                  │
              ┌────────┴──────────┐ ┌────┴──────────┐ ┌────┴────────────┐
              │ CustomProtoParser │ │ ModbusRtuParser│ │   NmeaParser    │
              ├───────────────────┤ ├───────────────┤ ├─────────────────┤
              │- state: FSMState  │ │- state        │ │- state          │
              │- buf: uint8_t[]   │ │- buf          │ │- buf            │
              │- expectedLen      │ │- byteCount    │ │- checksum       │
              │- bytesRead        │ └───────────────┘ └─────────────────┘
              │- crc16Calc        │
              ├───────────────────┤
              │- checkCRC16()     │
              │- notifyDone()     │
              └───────────────────┘


                    ┌─────────────────────────────────────────────────┐
                    │              <<interface>>                      │
                    │             IPacketPacker                       │
                    ├─────────────────────────────────────────────────┤
                    │ + pack(cmd: uint8_t,                            │
                    │        data: uint8_t*,                          │
                    │        len: uint16_t) : void                    │
                    │ + setOnDoneCallback(cb: PackDoneCb) : void      │
                    └────────────────────┬────────────────────────────┘
                                         △
                       ┌─────────────────┼──────────────────┐
                       │                 │                  │
              ┌────────┴──────────┐ ┌────┴──────────┐ ┌────┴────────────┐
              │ CustomProtoPacker │ │ ModbusRtuPacker│ │   NmeaPacker    │
              ├───────────────────┤ ├───────────────┤ ├─────────────────┤
              │- frameBuf[MAX]    │ │- frameBuf     │ │- frameBuf       │
              ├───────────────────┤ └───────────────┘ └─────────────────┘
              │- calcCRC16()      │
              │- buildFrame()     │
              └───────────────────┘


┌─────────────────────────────────────────────────────────────────────────────┐
│                              UartManager                                    │
├─────────────────────────────────────────────────────────────────────────────┤
│ - driver    : IUartDriver*        // injected                               │
│ - parser    : IPacketParser*      // injected                               │
│ - packer    : IPacketPacker*      // injected                               │
│ - rxQueue   : CircularQueue<uint8_t>                                        │
│ - txQueue   : CircularQueue<RawFrame>                                       │
│ - rxTask    : TaskHandle_t                                                  │
│ - txTask    : TaskHandle_t                                                  │
│ - appRxHandler : FrameHandler_t   // registered by application              │
│ - errorStats: UartErrorStats_t                                              │
├─────────────────────────────────────────────────────────────────────────────┤
│ + init(cfg: UartManagerConfig*) : bool                                      │
│ + deinit() : void                                                           │
│ + send(cmd: uint8_t, data: uint8_t*, len: uint16_t) : bool                 │
│ + registerRxHandler(cb: FrameHandler_t) : void                             │
│ + getErrorStats() : UartErrorStats_t*                                      │
│ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ [private] ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ ─ │
│ - onDriverRxByte(byte: uint8_t) : void    // ISR callback                  │
│ - rxTaskFunc() : void                     // polling task                  │
│ - txTaskFunc() : void                     // polling task                  │
│ - onParserDone(frame: ParsedFrame*) : void                                  │
│ - onPackerDone(raw: RawFrame*) : void                                       │
└─────────────────────────────────────────────────────────────────────────────┘


        ┌───────────────────────────────────────┐
        │          <<struct>>                   │
        │          UartManagerConfig            │
        ├───────────────────────────────────────┤
        │ + driver    : IUartDriver*            │
        │ + parser    : IPacketParser*          │
        │ + packer    : IPacketPacker*          │
        │ + hwConfig  : UartHwConfig            │  ← baudrate, parity, ...
        │ + rxBufSize : uint16_t               │
        │ + txBufSize : uint16_t               │
        └───────────────────────────────────────┘

        ┌───────────────────────────────────────┐
        │          <<struct>>                   │
        │          ParsedFrame                  │
        ├───────────────────────────────────────┤
        │ + command : uint8_t                   │
        │ + data    : uint8_t*                  │
        │ + dataLen : uint16_t                  │
        └───────────────────────────────────────┘

        ┌───────────────────────────────────────┐
        │          <<struct>>                   │
        │          RawFrame                     │
        ├───────────────────────────────────────┤
        │ + buf : uint8_t*                      │
        │ + len : uint16_t                      │
        └───────────────────────────────────────┘

        ┌───────────────────────────────────────┐
        │          <<enum>>                     │
        │          FSMState (CustomProto)        │
        ├───────────────────────────────────────┤
        │  WAIT_START                           │
        │  READ_LEN_HIGH                        │
        │  READ_LEN_LOW                         │
        │  READ_COMMAND                         │
        │  READ_DATA                            │
        │  READ_CRC_HIGH                        │
        │  READ_CRC_LOW                         │
        │  WAIT_EOF                             │
        └───────────────────────────────────────┘
```

---

## 7. Data Flow Diagram

### 7.1 Luồng nhận – RX

```
 ┌──────────┐    ┌─────────────┐    ┌─────────────────────────────────────────┐
 │ HW UART  │    │ IUartDriver │    │               UartManager               │
 │          │    │             │    │                                         │
 │  IRQ/DMA │───▶│ ISR handler │    │  ┌──────────────────────────────────┐  │
 │  byte=0xAC    │             │    │  │           RX Queue               │  │
 └──────────┘    │             │───▶│  │  [ISR-safe push]                 │  │
                 │ RxByteCb()  │    │  └──────────────┬───────────────────┘  │
                 └─────────────┘    │                 │ RxTask polls         │
                                    │  ┌──────────────▼───────────────────┐  │
                                    │  │  IPacketParser.feedByte(byte)    │  │
                                    │  │                                  │  │
                                    │  │  [State Machine processes byte]  │  │
                                    │  │                                  │  │
                                    │  │  Frame complete → onParserDone() │  │
                                    │  └──────────────────────────────────┘  │
                                    │                 │                       │
                                    └─────────────────┼───────────────────────┘
                                                      │ ParsedFrame*
                                                      ▼
                                            ┌─────────────────┐
                                            │   Application   │
                                            │  FrameHandler() │
                                            └─────────────────┘
```

### 7.2 Luồng gửi – TX

```
 ┌─────────────────┐    ┌─────────────────────────────────────────┐    ┌─────────────┐
 │   Application   │    │               UartManager               │    │ IUartDriver │
 │                 │    │                                         │    │             │
 │ send(cmd,data)  │───▶│  IPacketPacker.pack(cmd, data, len)     │    │             │
 │                 │    │                                         │    │             │
 │                 │    │  ┌──────────────────────────────────┐   │    │             │
 │                 │    │  │  Packer: build frame             │   │    │             │
 │                 │    │  │    START | LEN | CMD | DATA      │   │    │             │
 │                 │    │  │    | CRC16 | EOF                 │   │    │             │
 │                 │    │  │  onPackerDone(RawFrame*)         │   │    │             │
 │                 │    │  └──────────────────────────────────┘   │    │             │
 │                 │    │                 │                        │    │             │
 │                 │    │  ┌─────────────▼────────────────────┐   │    │             │
 │                 │    │  │           TX Queue               │   │    │             │
 │                 │    │  │  push(RawFrame)                  │   │    │             │
 │                 │    │  │  TxTask polls → pop(RawFrame)    │   │    │             │
 │                 │    │  └──────────────────────────────────┘   │    │             │
 │                 │    │                 │                        │    │             │
 │                 │    └─────────────────┼────────────────────────┘    │             │
 │                 │                      │ send(buf, len)               │             │
 │                 │                      └────────────────────────────▶│             │
 │                 │                                                     │  HW bytes  │
 │                 │                                                     │──────────▶ │
 └─────────────────┘                                                     └─────────────┘
```

---

## 8. Sequence Diagram – RX (Receive)

```
 UartHW    IUartDriver    UartManager       RxQueue     RxTask    IPacketParser    Application
   │             │              │               │           │            │               │
   │  byte irq   │              │               │           │            │               │
   │────────────▶│              │               │           │            │               │
   │             │ RxByteCb(b)  │               │           │            │               │
   │             │─────────────▶│               │           │            │               │
   │             │              │ push(b)        │           │            │               │
   │             │              │  [ISR-safe]   │           │            │               │
   │             │              │──────────────▶│           │            │               │
   │             │              │               │           │            │               │
   │     [Interrupt returns — ISR done]         │           │            │               │
   │             │              │               │           │            │               │
   │             │              │               │  poll()   │            │               │
   │             │              │               │◀──────────│            │               │
   │             │              │               │  byte b   │            │               │
   │             │              │               │──────────▶│            │               │
   │             │              │               │           │ feedByte(b)│               │
   │             │              │               │           │───────────▶│               │
   │             │              │               │           │            │ [update FSM]  │
   │             │              │               │           │            │               │
   │  [Repeat for each subsequent byte]         │           │            │               │
   │             │              │               │           │            │               │
   │             │              │               │           │            │ [Frame OK:    │
   │             │              │               │           │            │  START,LEN,   │
   │             │              │               │           │            │  CMD,DATA,    │
   │             │              │               │           │            │  CRC✓,EOF]   │
   │             │              │               │           │            │               │
   │             │              │◀──────────────────────────────────────│               │
   │             │              │  onParserDone(ParsedFrame*)            │               │
   │             │              │                                        │               │
   │             │              │────────────────────────────────────────────────────────▶
   │             │              │                              appRxHandler(ParsedFrame*) │
   │             │              │                                        │               │
```

---

## 9. Sequence Diagram – TX (Transmit)

```
  Application    UartManager     IPacketPacker      TxQueue      TxTask    IUartDriver    UartHW
      │               │                │               │            │            │            │
      │ send(cmd,      │               │               │            │            │            │
      │  data, len)   │               │               │            │            │            │
      │──────────────▶│               │               │            │            │            │
      │               │ pack(cmd,     │               │            │            │            │
      │               │  data, len)   │               │            │            │            │
      │               │──────────────▶│               │            │            │            │
      │               │               │ [calc LENGTH] │            │            │            │
      │               │               │ [calc CRC16]  │            │            │            │
      │               │               │ [build frame] │            │            │            │
      │               │               │               │            │            │            │
      │               │◀──────────────│               │            │            │            │
      │               │ onPackerDone  │               │            │            │            │
      │               │ (RawFrame*)   │               │            │            │            │
      │               │               │               │            │            │            │
      │               │ push(frame)   │               │            │            │            │
      │               │──────────────────────────────▶│            │            │            │
      │               │               │               │            │            │            │
      │  [send() returns true — frame enqueued]       │            │            │            │
      │◀──────────────│               │               │            │            │            │
      │               │               │               │  poll()    │            │            │
      │               │               │               │◀───────────│            │            │
      │               │               │               │  RawFrame  │            │            │
      │               │               │               │───────────▶│            │            │
      │               │               │               │            │ send(buf,  │            │
      │               │               │               │            │  len)      │            │
      │               │               │               │            │───────────▶│            │
      │               │               │               │            │            │  TX bytes  │
      │               │               │               │            │            │───────────▶│
      │               │               │               │            │            │            │
```

---

## 10. Sequence Diagram – Khởi tạo (Init)

```
  Application       UartManager       IUartDriver     IPacketParser    IPacketPacker
      │                   │                │                │                │
      │  UartManager_Init │               │                │                │
      │  (cfg)            │               │                │                │
      │──────────────────▶│               │                │                │
      │                   │ store driver, parser, packer   │                │
      │                   │               │                │                │
      │                   │ init rxQueue, txQueue          │                │
      │                   │               │                │                │
      │                   │ parser.setOnDoneCallback(      │                │
      │                   │   onParserDone)                │                │
      │                   │──────────────────────────────▶ │                │
      │                   │               │                │                │
      │                   │ packer.setOnDoneCallback(      │                │
      │                   │   onPackerDone)                │                │
      │                   │──────────────────────────────────────────────── │
      │                   │               │                │                │
      │                   │ driver.registerRxCallback(     │                │
      │                   │   onDriverRxByte)              │                │
      │                   │──────────────▶│                │                │
      │                   │               │                │                │
      │                   │ driver.init(hwConfig)          │                │
      │                   │──────────────▶│                │                │
      │                   │               │ [init HW UART] │                │
      │                   │               │                │                │
      │                   │ create RxTask, TxTask          │                │
      │                   │               │                │                │
      │◀──────────────────│               │                │                │
      │  init OK          │               │                │                │
      │                   │               │                │                │
```

---

## 11. Multi-Instance & Multi-Protocol

### 11.1 Nhiều UART với protocol khác nhau

```
 ┌──────────────────────────────────────────────────────────────────────────┐
 │                          APPLICATION                                     │
 │                                                                          │
 │  uart1.send(CMD_READ, data, len)     uart2.send(0x01, reg, 2)           │
 │  uart3.send("$GPRMC,...")            uart1.registerRxHandler(onSensor)  │
 └──────────────────────────────────────────────────────────────────────────┘
         │                      │                       │
         ▼                      ▼                       ▼
 ┌───────────────┐    ┌──────────────────┐    ┌────────────────────┐
 │  UartManager  │    │   UartManager    │    │    UartManager     │
 │   (uart1)     │    │    (uart2)       │    │     (uart3)        │
 │               │    │                 │    │                    │
 │ driver:       │    │ driver:         │    │ driver:            │
 │  STM32_UART1  │    │  STM32_UART2    │    │  ESP32_UART0       │
 │               │    │                 │    │                    │
 │ protocol:     │    │ protocol:       │    │ protocol:          │
 │  CustomProto  │    │  ModbusRTU      │    │  NMEA0183          │
 └───────────────┘    └──────────────────┘    └────────────────────┘
         │                      │                       │
         ▼                      ▼                       ▼
   STM32 UART1            STM32 UART2             ESP32 UART0
   (sensor board)         (PLC / Modbus)          (GPS module)
```

### 11.2 Cùng protocol, nhiều hardware

```
 ┌─────────────────────────────────────────────────────┐
 │                    APPLICATION                      │
 └──────────────────────────┬──────────────────────────┘
              ┌─────────────┴────────────┐
              ▼                          ▼
     ┌─────────────────┐       ┌─────────────────┐
     │   UartManager   │       │   UartManager   │
     │   (primary)     │       │   (redundant)   │
     │                 │       │                 │
     │ driver:         │       │ driver:         │
     │  STM32_UART1    │       │  STM32_UART3    │
     │                 │       │                 │
     │ protocol:       │       │ protocol:       │
     │  CustomProto ──────── share same impl ───▶│
     │  (own instance) │       │  (own instance) │
     └─────────────────┘       └─────────────────┘
```

> **Lưu ý quan trọng:** Dù hai instance cùng dùng loại protocol như nhau, mỗi cái phải tạo **instance parser riêng biệt**. Parser state machine không được dùng chung.

---

## 12. Parser State Machine

### State Machine của `CustomProtocolParser`

```
                              ┌──────────┐
             ┌──────────────▶ │WAIT_START│ ◀─────────── [reset / any error]
             │  byte != 0xAC  │          │
             │   (self loop)  └─────┬────┘
             │                      │ byte == 0xAC
             │                      ▼
             │               ┌──────────────┐
             │               │READ_LEN_HIGH │
             │               └──────┬───────┘
             │                      │ store highByte = b
             │                      ▼
             │               ┌──────────────┐
             │               │ READ_LEN_LOW │
             │               └──────┬───────┘
             │                      │ store lowByte = b
             │                      │ length = (high<<8)|low
             │                      │ [length==0 → WAIT_START]
             │                      ▼
             │               ┌──────────────┐
             │               │ READ_COMMAND │
             │               └──────┬───────┘
             │                      │ store command = b
             │                      │ dataLen = length - 1
             │                      │ bytesRead = 0
             │                      ▼
             │               ┌──────────────┐
             │               │  READ_DATA   │◀──────┐
             │               └──────┬───────┘       │ bytesRead < dataLen
             │                      │ buf[bytesRead++] = b
             │                      │──────────────────────────────────────────▶ (loop)
             │                      │ bytesRead == dataLen
             │                      ▼
             │               ┌──────────────┐
             │               │READ_CRC_HIGH │
             │               └──────┬───────┘
             │                      │ store crcHigh = b
             │                      ▼
             │               ┌──────────────┐
             │               │ READ_CRC_LOW │
             │               └──────┬───────┘
             │                      │ store crcLow = b
             │                      │ recvCRC = (crcHigh<<8)|crcLow
             │                      │ calcCRC = CRC16(CMD+DATA)
             │                      │
             │          ┌───────────┴───────────┐
             │          │                       │
             │   CRC OK │                       │ CRC FAIL
             │          ▼                       ▼
             │  ┌───────────────┐      ┌────────────────┐
             │  │   WAIT_EOF    │      │  [log error]   │
             │  └──────┬────────┘      └───────┬────────┘
             │         │ byte == 0xBB           │
             │         ▼                        │
             │  ┌─────────────────────┐         │
             │  │ onParserDone(frame) │         │
             │  │ notify application  │         │
             │  └──────────┬──────────┘         │
             │             │                    │
             └─────────────┴────────────────────┘
                          WAIT_START (reset)
```

### Bảng chuyển trạng thái

| Trạng thái hiện tại | Điều kiện | Trạng thái tiếp theo | Hành động |
|---|---|---|---|
| WAIT_START | byte == 0xAC | READ_LEN_HIGH | – |
| WAIT_START | byte != 0xAC | WAIT_START | bỏ qua |
| READ_LEN_HIGH | any | READ_LEN_LOW | lưu high byte |
| READ_LEN_LOW | any | READ_COMMAND | lưu low byte, tính length |
| READ_LEN_LOW | length == 0 | WAIT_START | lỗi |
| READ_COMMAND | any | READ_DATA | lưu command, tính dataLen |
| READ_DATA | bytesRead < dataLen | READ_DATA | lưu byte, tăng counter |
| READ_DATA | bytesRead == dataLen | READ_CRC_HIGH | – |
| READ_CRC_HIGH | any | READ_CRC_LOW | lưu CRC high |
| READ_CRC_LOW | any | WAIT_EOF / WAIT_START | kiểm tra CRC |
| WAIT_EOF | byte == 0xBB | WAIT_START | gọi onParserDone |
| WAIT_EOF | byte != 0xBB | WAIT_START | lỗi EOF |

---

## 13. Memory & Buffer Ownership

Ownership rõ ràng là yêu cầu bắt buộc khi có nhiều instance. Quy tắc:

```
 ┌─────────────────────────────────────────────────────────────────────┐
 │                     BUFFER OWNERSHIP RULES                         │
 ├─────────────────────┬──────────────────┬───────────────────────────┤
 │       Buffer        │      Owner       │    Lifetime               │
 ├─────────────────────┼──────────────────┼───────────────────────────┤
 │ RxQueue internal    │ UartManager      │ Tồn tại suốt vòng đời mgr │
 │ TxQueue internal    │ UartManager      │ Tồn tại suốt vòng đời mgr │
 │ Parser frame buffer │ IPacketParser    │ Valid trong onParserDone() │
 │                     │ instance         │ callback scope ONLY        │
 │ Packer frame buffer │ IPacketPacker    │ Valid trong onPackerDone() │
 │                     │ instance         │ callback scope ONLY        │
 │ TxQueue RawFrame    │ TxQueue          │ Copied on push/pop         │
 ├─────────────────────┴──────────────────┴───────────────────────────┤
 │ RULE: Application phải copy ParsedFrame.data nếu cần dùng sau      │
 │       khi callback onParserDone() trả về.                          │
 │                                                                     │
 │ RULE: Packer buffer được tái sử dụng sau khi onPackerDone trả về.  │
 │       TxQueue phải copy RawFrame trước khi pack() được gọi lại.    │
 └─────────────────────────────────────────────────────────────────────┘
```

---

## 14. Error Handling

### 14.1 Bảng lỗi và hành động

| Lỗi | Phát hiện tại | Hành động | Ghi log |
|-----|---------------|-----------|---------|
| Byte START không hợp lệ | IPacketParser | Self-loop tại WAIT_START | Không |
| LENGTH == 0 | IPacketParser | Reset → WAIT_START | Có |
| CRC16 không khớp | IPacketParser | Reset → WAIT_START | Có |
| Byte EOF sai | IPacketParser | Reset → WAIT_START | Có |
| RxQueue overflow | UartManager (ISR) | Bỏ byte, tăng `rxOverflowCount` | Có |
| TxQueue đầy | UartManager | `send()` trả về `false` | Có |
| Driver send thất bại | IUartDriver | Callback lỗi, tăng `txErrorCount` | Có |
| Parser timeout | IPacketParser (tùy chọn) | Reset sau N ms không có byte mới | Có |

### 14.2 Error Statistics

```c
typedef struct {
    uint32_t rxOverflowCount;   // Số byte bị drop do RxQueue đầy
    uint32_t crcErrorCount;     // Số frame CRC fail
    uint32_t eofErrorCount;     // Số frame EOF sai
    uint32_t txErrorCount;      // Số lần driver.send() thất bại
    uint32_t txQueueFullCount;  // Số lần TxQueue đầy
    uint32_t parserResetCount;  // Số lần parser bị reset
} UartErrorStats_t;
```

---

## 15. API Reference

### 15.1 UartManager API

```c
/**
 * @brief Khởi tạo UartManager với driver và protocol được inject từ ngoài
 *
 * @param mgr  Con trỏ đến UartManager instance
 * @param cfg  Cấu hình gồm: driver, parser, packer, buffer size, hw config
 * @return true nếu thành công, false nếu lỗi
 */
bool UartManager_Init(UartManager_t *mgr, const UartManagerConfig_t *cfg);

/**
 * @brief Hủy khởi tạo, dừng task, giải phóng tài nguyên
 *
 * @param mgr  Con trỏ đến UartManager instance
 */
void UartManager_DeInit(UartManager_t *mgr);

/**
 * @brief Gửi dữ liệu — đóng gói bởi IPacketPacker, enqueue vào TxQueue
 *
 * @param mgr   Con trỏ đến UartManager instance
 * @param cmd   Mã lệnh
 * @param data  Payload
 * @param len   Độ dài payload (bytes)
 * @return true nếu enqueue thành công, false nếu TxQueue đầy
 */
bool UartManager_Send(UartManager_t *mgr,
                      uint8_t cmd,
                      const uint8_t *data,
                      uint16_t len);

/**
 * @brief Đăng ký callback nhận frame hợp lệ từ parser
 *
 * @param mgr  Con trỏ đến UartManager instance
 * @param cb   Hàm được gọi khi frame hợp lệ được nhận
 */
void UartManager_RegisterRxHandler(UartManager_t *mgr, FrameHandler_t cb);

/**
 * @brief Lấy thống kê lỗi
 *
 * @param mgr  Con trỏ đến UartManager instance
 * @return Con trỏ đến UartErrorStats_t (read-only)
 */
const UartErrorStats_t* UartManager_GetErrorStats(const UartManager_t *mgr);
```

### 15.2 IUartDriver Interface

```c
typedef struct IUartDriver {
    bool  (*init)               (struct IUartDriver *self, const UartHwConfig_t *cfg);
    void  (*deinit)             (struct IUartDriver *self);
    bool  (*send)               (struct IUartDriver *self,
                                 const uint8_t *buf, uint16_t len);
    void  (*registerRxCallback) (struct IUartDriver *self, RxByteCb_t cb, void *ctx);
} IUartDriver_t;
```

### 15.3 IPacketParser Interface

```c
typedef struct IPacketParser {
    void  (*feedByte)           (struct IPacketParser *self, uint8_t byte);
    void  (*reset)              (struct IPacketParser *self);
    void  (*setOnDoneCallback)  (struct IPacketParser *self,
                                 ParseDoneCb_t cb, void *ctx);
} IPacketParser_t;
```

### 15.4 IPacketPacker Interface

```c
typedef struct IPacketPacker {
    void  (*pack)               (struct IPacketPacker *self,
                                 uint8_t cmd,
                                 const uint8_t *data, uint16_t len);
    void  (*setOnDoneCallback)  (struct IPacketPacker *self,
                                 PackDoneCb_t cb, void *ctx);
} IPacketPacker_t;
```

### 15.5 Callback & Struct Types

```c
/** Được gọi khi frame hợp lệ được parse xong (từ RxTask context) */
typedef void (*FrameHandler_t)(const ParsedFrame_t *frame, void *ctx);

/** Được gọi bởi driver khi có byte mới (ISR context — không block!) */
typedef void (*RxByteCb_t)(uint8_t byte, void *ctx);

/** Được gọi bởi packer khi frame đóng gói xong */
typedef void (*PackDoneCb_t)(const RawFrame_t *frame, void *ctx);

/** Được gọi bởi parser khi frame parse xong */
typedef void (*ParseDoneCb_t)(const ParsedFrame_t *frame, void *ctx);

/** Frame sau khi parse — dùng để giao tiếp với Application */
typedef struct {
    uint8_t   command;
    uint8_t  *data;       // valid ONLY within FrameHandler_t callback scope
    uint16_t  dataLen;
} ParsedFrame_t;

/** Frame thô sau khi đóng gói — dùng để push vào TxQueue */
typedef struct {
    uint8_t  *buf;        // valid ONLY within PackDoneCb_t callback scope
    uint16_t  len;
} RawFrame_t;
```

---

## 16. Ví dụ triển khai

### 16.1 Khởi tạo hệ thống một UART

```c
// --- Khai báo các implementation cụ thể ---
static STM32UartDriver_t  stm32Drv;
static CustomProtoPacker_t customPacker;
static CustomProtoParser_t customParser;
static UartManager_t      uartMgr;

void App_UartInit(void)
{
    // Cấu hình phần cứng
    UartHwConfig_t hwCfg = {
        .baudrate = 115200,
        .parity   = UART_PARITY_NONE,
        .stopBits = UART_STOPBITS_1,
        .instance = USART1,
    };

    // Cấu hình manager — inject driver và protocol
    UartManagerConfig_t mgrCfg = {
        .driver    = (IUartDriver_t*)&stm32Drv,
        .parser    = (IPacketParser_t*)&customParser,
        .packer    = (IPacketPacker_t*)&customPacker,
        .hwConfig  = hwCfg,
        .rxBufSize = 256,
        .txBufSize = 256,
    };

    UartManager_Init(&uartMgr, &mgrCfg);
    UartManager_RegisterRxHandler(&uartMgr, App_OnFrameReceived, NULL);
}

// --- Callback nhận frame ---
void App_OnFrameReceived(const ParsedFrame_t *frame, void *ctx)
{
    if (frame->command == CMD_SENSOR_DATA) {
        // Copy data nếu cần xử lý sau callback
        memcpy(sensorBuf, frame->data, frame->dataLen);
    }
}

// --- Gửi dữ liệu ---
void App_SendCommand(void)
{
    uint8_t payload[] = { 0x01, 0x02 };
    UartManager_Send(&uartMgr, CMD_READ_REG, payload, sizeof(payload));
}
```

### 16.2 Hệ thống nhiều UART với protocol khác nhau

```c
// --- Ba instance độc lập ---
static UartManager_t sensorUart;    // STM32 UART1 + CustomProtocol
static UartManager_t plcUart;       // STM32 UART2 + Modbus RTU
static UartManager_t gpsUart;       // ESP32 UART0 + NMEA 0183

void App_MultiUartInit(void)
{
    // UART 1 — Sensor board, CustomProtocol
    UartManager_Init(&sensorUart, &(UartManagerConfig_t){
        .driver  = (IUartDriver_t*)&stm32Uart1Drv,
        .parser  = (IPacketParser_t*)&customParser1,   // own instance!
        .packer  = (IPacketPacker_t*)&customPacker1,
        .hwConfig = { .baudrate = 115200, .instance = USART1 },
        .rxBufSize = 256, .txBufSize = 256,
    });

    // UART 2 — PLC, Modbus RTU
    UartManager_Init(&plcUart, &(UartManagerConfig_t){
        .driver  = (IUartDriver_t*)&stm32Uart2Drv,
        .parser  = (IPacketParser_t*)&modbusParser,
        .packer  = (IPacketPacker_t*)&modbusPacker,
        .hwConfig = { .baudrate = 9600, .instance = USART2 },
        .rxBufSize = 128, .txBufSize = 128,
    });

    // UART 3 — GPS, NMEA 0183
    UartManager_Init(&gpsUart, &(UartManagerConfig_t){
        .driver  = (IUartDriver_t*)&esp32UartDrv,
        .parser  = (IPacketParser_t*)&nmeaParser,
        .packer  = (IPacketPacker_t*)&nmeaPacker,
        .hwConfig = { .baudrate = 9600 },
        .rxBufSize = 512, .txBufSize = 128,
    });

    UartManager_RegisterRxHandler(&sensorUart, App_OnSensorFrame, NULL);
    UartManager_RegisterRxHandler(&plcUart,    App_OnPlcFrame,    NULL);
    UartManager_RegisterRxHandler(&gpsUart,    App_OnGpsFrame,    NULL);
}
```

### 16.3 Unit Test với MockDriver

```c
void Test_TxPipeline(void)
{
    MockUartDriver_t  mockDrv  = MockUartDriver_Create();
    CustomProtoPacker_t packer = CustomProtoPacker_Create();
    CustomProtoParser_t parser = CustomProtoParser_Create();
    UartManager_t mgr;

    UartManager_Init(&mgr, &(UartManagerConfig_t){
        .driver = (IUartDriver_t*)&mockDrv,
        .packer = (IPacketPacker_t*)&packer,
        .parser = (IPacketParser_t*)&parser,
        .rxBufSize = 64, .txBufSize = 64,
    });

    uint8_t data[] = { 0xDE, 0xAD };
    UartManager_Send(&mgr, 0x01, data, 2);

    // Verify mock received correct frame
    uint8_t *sentBuf = MockUartDriver_GetLastSentBuffer(&mockDrv);
    assert(sentBuf[0] == 0xAC);              // START
    assert(sentBuf[3] == 0x01);              // CMD
    assert(sentBuf[sentBuf[2]+3] == 0xBB);  // EOF
}
```

---

*Tài liệu phiên bản 2.0 — Thiết kế abstract pluggable IUartDriver + IProtocol. Mọi thay đổi interface cần cập nhật tài liệu và toàn bộ implementation.*
