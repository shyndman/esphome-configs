# Animatrix: 4-Panel HUB75 Animation Notes

Hardware target: **Waveshare ESP32-P4-NANO** (`ESP32-P4NRW32`) driving four P2.5 128×64 HUB75 panels.

## 1. Display Geometry & Raw Frame Math

- **Panel count:** 4 × (128 × 64)
- **Total pixels:** $32,768$ ($2^{15}$ pixels — e.g. 512×64 or 256×128)
- **Uncompressed frame size:**
  - **RGB565 (2 bytes/px):** $32,768 \times 2 = 65,536\text{ bytes} = \mathbf{64\text{ KiB}}$ exact ($16\text{ frames per MiB}$)
  - **RGB888 (3 bytes/px):** $32,768 \times 3 = 98,304\text{ bytes} = \mathbf{96\text{ KiB}}$ exact ($10.67\text{ frames per MiB}$)

## 2. Data Rates by Frame Rate (Uncompressed RGB565)

| Frame Rate | Frame Interval | Data Rate (KiB/s) | Data Rate (MiB/s) | Network Bitrate |
| --- | --- | --- | --- | --- |
| 10 fps | 100.0 ms | 640 KiB/s | 0.625 MiB/s | ~5.24 Mbps |
| 15 fps | 66.7 ms | 960 KiB/s | 0.9375 MiB/s | ~7.86 Mbps |
| 20 fps | 50.0 ms | 1,280 KiB/s | 1.25 MiB/s | ~10.49 Mbps |
| 30 fps | 33.3 ms | 1,920 KiB/s | 1.875 MiB/s | ~15.73 Mbps |

## 3. On-Device Frame Buffering & Caching

The `ESP32-P4NRW32` has **32 MiB of in-package Hex-SPI PSRAM** clocked at 200 MHz (~300+ MB/s throughput; copying a 64 KiB frame from PSRAM takes ~0.2 ms).

*(Note: The 768 KiB internal SRAM is reserved for the OS, network buffers, and the `esp-hub75` PARLIO DMA bitplane buffers, so cached frames live in PSRAM.)*

### Usable PSRAM (~30 MiB after system/application headroom)

| Storage Format | Size per Frame | Max Frames in 30 MiB PSRAM | Loop Duration @ 15 fps | Loop Duration @ 20 fps |
| --- | --- | --- | --- | --- |
| **Raw RGB565** | 64 KiB | **480 frames** | **32.0 s** | **24.0 s** |
| **Raw RGB888** | 96 KiB | **320 frames** | **21.3 s** | **16.0 s** |
| **QOI (Quite OK Image, lossless RGB)** | ~12–24 KiB | **1,280–2,560 frames** | **85–170 s (~1.5–3 min)** | **64–128 s** |

### Why QOI Fits Well Here
- **Whole-frame lossless:** No inter-frame state or scene assumptions (camera pans, full-screen changes, and random seeks into any frame in a loop all work identically).
- **Tiny, allocation-free decoder:** ~300 lines of C with only 256 bytes of state (a 64-pixel running lookup table + previous pixel). No heap allocations, Huffman tables, or sliding windows.
- **Sub-millisecond decode on ESP32-P4:** Single-pass raster scan (1-byte run-length, 1-byte index lookup, 1–2-byte RGB diff, or raw RGB literal) decodes 32,768 pixels in <1 ms on the 360 MHz RISC-V core.

### Secondary / Persistent Storage Options on the Board
- **Onboard QSPI Flash (16 MiB):** ~8–10 MiB available for a data partition (~128–160 raw RGB565 frames), but slow to write (~100–200 KiB/s) and subject to flash wear on frequent updates.
- **Onboard microSD Slot (SDIO 3.0 4-bit on GPIOs 39–44):** Pins 39–44 are currently unused by HUB75 or Ethernet, and internal LDO4 (`vddpst5_ldo`) is already enabled. Can store gigabytes of loops and stream them into PSRAM at 20–40+ MB/s.

## 4. Use Cases & System Boundary

- **Physical role:** Wall-mounted 4-panel matrix covering the power-supply/controller section of the office Ikea Skådis board.
- **Candidate content (all generated server-side):**
  1. Daily generated animations (looping ambient clips, whatever experiment is fun that week).
  2. Grafana telemetry / charts.
  3. Navier-Stokes / fluid eye candy (server-pushed frames, though `../esp32-led-fluid-sim/` also exists for on-device).
  4. House system messages / notifications.
- **Architecture boundary:** The ESP32-P4 is a **dumb display** that only speaks a network protocol. All rendering, typography, layout, and simulation happen server-side; the device receives frames/clips and drives the HUB75 panels.
