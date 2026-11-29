# Wireless Zigbee Communication

**Author:** Kyaw Linn Khant

![C++](https://img.shields.io/badge/C%2B%2B-Mbed_OS_6-00599C?style=flat-square&logo=cplusplus)
![STM32](https://img.shields.io/badge/STM32-Nucleo-03234B?style=flat-square&logo=stmicroelectronics)
![Zigbee](https://img.shields.io/badge/Zigbee-XBee_S2C-EB0443?style=flat-square&logo=zigbee)
![AES](https://img.shields.io/badge/AES--128-Mbed_TLS-444444?style=flat-square)

A wireless remote control between two STM32 Nucleo boards over Zigbee (XBee S2C radios). The transmitter reads a potentiometer or a light sensor, encrypts the reading with AES-128, and sends it as an XBee API frame. The receiver decrypts it and drives a continuous-rotation servo.

Portfolio page: [kyawlinnkhant.github.io/KyawLinnKhant/project.html?id=zigbee-communication](https://kyawlinnkhant.github.io/KyawLinnKhant/project.html?id=zigbee-communication)

---

## Files

| File | Role |
|------|------|
| `transmit.cpp` | Transmitter node, fully commented |
| `receive.cpp` | Receiver node, fully commented |
| `t.cpp` | Transmitter, compact version of the same logic |
| `r.cpp` | Receiver, compact version of the same logic |

## How it works

```
Transmitter Nucleo                                Receiver Nucleo
pot (A5) or LDR (A4)                              servo (D9), LED1
      │                                                 ▲
      │ read, scale to 0-255                            │ pulse width
      ▼                                                 │
"128P" or "200L"  ──►  AES-128-CBC encrypt  ──►  XBee  ~~~  XBee  ──►  decrypt  ──►  parse value + mode
                       (Mbed TLS)              0x10 TX frame   0x90 RX frame
```

**Transmitter**
- Samples the active sensor every 200 ms and scales it to 0-255.
- Builds a payload of three digits plus a mode letter (`P` for potentiometer, `L` for LDR).
- Encrypts the payload with AES-128 in CBC mode using Mbed TLS and wraps it in an XBee API Transmit Request frame (type `0x10`) at 9600 baud.
- Holding the user button (PB_13) for 3 seconds switches between potentiometer and LDR mode.

**Receiver**
- Parses incoming XBee RX Indicator frames (type `0x90`), extracts the 16-byte encrypted payload and decrypts it with the same key.
- Potentiometer mode: a centre dead band (values 120 to 130) stops the servo; either side spins it clockwise or counter-clockwise, with a quadratic curve from 1500 µs out to 1000 or 2000 µs so it starts gently.
- LDR mode: three fixed zones. Bright light (above 230) spins one way, dark (below 120) the other, and anything in between stops.
- LED1 lights while the servo is stopped, and a text speed bar is printed over USB serial at 115200 baud.

## Hardware

- 2 x XBee S2C Zigbee radios (UART on PA_11 / PA_12)
- 2 x STM32 Nucleo boards (F411RE and F401RE)
- Potentiometer and light-dependent resistor on the transmitter
- SG90 continuous-rotation servo on the receiver

## Building

Create an Mbed OS 6 project for each board, add `transmit.cpp` or `receive.cpp` as `main.cpp`, and make sure the Mbed TLS library is enabled. Configure both XBee radios in API mode on the same PAN ID. The destination address in `transmit.cpp` must match the receiver radio's 64-bit address.

## Note on the key

The AES key and the zero IV are hard-coded for demonstration. For anything beyond a lab demo, provision a per-device key and use a fresh random IV for every message.
