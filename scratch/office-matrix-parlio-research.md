# ESP32-P4 PARLIO/HUB75 output above 16 MHz

## Bottom line

No primary source found documents a 16 MHz ESP32-P4 PARLIO ceiling, and no issue or patch found is an exact match for “20/32 MHz starts, then CLK/LAT/OE are all absent while the node remains alive.” Espressif documents a **40 MHz maximum PARLIO I/O clock** for both the old-silicon ESP32-P4 revision-v1.3 manual and the current P4 datasheet. Thus 20 and 32 MHz are nominally in range, but the v1.3 document is not proof that this engineering-sample **rev1.0** part was validated at those rates [1][2].

The strongest next isolation is a three-step test at 20 MHz: (1) remove only the full uncached framebuffer diagnostic walk, (2) if it still fails, render/flip once and leave the already-mounted DMA loop static, and (3) if it still fails, reduce the PSRAM transaction to one logical panel while preserving the visible first-panel pixels. Those steps separately test probe-induced PSRAM contention, repeated full-buffer cache synchronization/transaction switching, and raw PSRAM/transfer-size pressure.

No device or source changes, builds, or runtime experiments were performed for this research.

## Supplied observations (not claims from online sources)

- With the same single powered 128×64 panel, image, and brightness: 16 MHz produces CLK/LAT/OE activity; 20 MHz is briefly dim and then blank; 32 MHz is blank. The node remains online.
- In the current 20/32 MHz failure, PCNT samples report no CLK/LAT/OE edges and OE is high; PARLIO/DMA bit counters advance, `TX_START=1`, clock gating is enabled, `TX_READY=0`, and raw interrupt status is zero.
- This is distinct from the old rare post-days 16 MHz failure, where CLK continued near 16 MHz while LAT/OE stopped. A recovery test keyed on `CLK edges > 0` cannot exercise the current all-zero-clock case.
- The current build uses IDF 5.5.6, esp-hub75 commit `fe0d26309cfd75616ac40201cca091445bf84501`, 16-bit MSB clock gating, looping PARLIO, double buffering, PSRAM framebuffers, 200 MHz hex PSRAM, and a four-panel-wide logical transfer while only one panel is physically attached.

## Verified primary-source facts

### Clock and bus limits

- ESP32-P4 revision-v1.3 TRM chapter 56 lists a **maximum PARLIO I/O clock of 40 MHz** and widths through 16 bits. It describes the TX path as GDMA → asynchronous FIFO → output bus [1]. The current P4 datasheet gives the same 40 MHz limit [2]. There is no documented 16 MHz threshold.
- The IDF 5.5.3 API says the driver chooses the nearest achievable output frequency, supports a maximum 16-bit bus, supports infinite DMA-loop transmission, and implements clock gating with the bus MSB when the full bus width is selected [3].
- esp-hub75’s own platform documentation maps P4 clocks to `160 MHz / N`: 16, 20, and 32 MHz are exact divisors, claims P4 support through 40 MHz+, and recommends 200 MHz PSRAM [4]. This is useful library intent, not revision-specific silicon qualification. The present configuration already uses the recommended 200 MHz PSRAM.
- esp-hub75 PR 114 reports a Waveshare ESP32-P4 driving five panels at 20 MHz/120 Hz after a PARLIO clock-phase fix [5]. That establishes that 20 MHz works on at least some P4 hardware, but the PR does not identify the silicon revision and its symptom was pixel/phase artifacts, not loss of every output pulse.

### Start/reset sequencing and `TX_READY`

- The rev-v1.3 TRM says asynchronous-FIFO reset takes two core/AXI clock cycles to synchronize. For TX start, software must gate the TX core clock, set `PARL_IO_TX_START`, then re-enable the core clock. Inter-frame transfer requires both a core-clock reset and asynchronous-FIFO reset [1].
- IDF’s PARLIO fix commit `7e1238de…` added the clock/FIFO reset and DMA reset/stop sequencing to disable and transaction start paths [6]. The IDF 5.5.3 driver already performs that sequence: reset core clock, mount the DMA buffer, disable core clock, reset FIFO, start GDMA, wait for `TX_READY`, set TX start, then enable the core clock [7]. The fix landed in the `release/v5.4` branch [6], so it predates the reported IDF 5.5.6 build; this is not an unimplemented fix that the current build simply lacks.
- Because that driver wait is synchronous and occurs **before** setting TX start, a later snapshot of `TX_START=1, TX_READY=0` does not show that startup was stuck waiting for ready. It implies the driver observed ready at least once before start, unless code outside the documented path changed those registers. Post-start `TX_READY=0` still needs interpretation; it is not by itself an identified erratum.

### Errata and silicon revision

- Espressif’s current P4 errata table contains no PARLIO-specific erratum for any listed revision [8]. Absence from the table is not proof that rev1.0 is fault-free.
- `MSPI-750` and `MSPI-751`, sometimes relevant to PSRAM/DMA corruption discussions, are listed only for rev3.0, so they do **not** describe this rev1.0 chip [8].
- `APM-560` does include rev1.0: an unauthorized AHB access may block later PSRAM or flash transactions until reset [9]. There is no supplied evidence of the required unauthorized-access trigger, and this erratum is not PARLIO- or frequency-specific. It is therefore only a weak fallback hypothesis, not a matching diagnosis.

### esp-hub75 update path

- At the pinned esp-hub75 commit, the P4 backend stores the loop buffer in PSRAM by default, performs a full `esp_cache_msync` before handing a buffer to PARLIO, starts a looping transaction, and, on a double-buffer flip, queues the replacement loop transaction and waits for the hardware buffer-switch callback [10]. Thus repeated display updates are materially different from leaving one mounted DMA loop untouched.
- PR 155’s synchronized-flip work prevents drawing into a buffer until hardware has switched away from it [11]. It does not claim to fix a P4 high-clock blank-output condition.
- The `fabkury/p64` primary change log explicitly says **only the ESP32-S3 GDMA backend is changed; PARLIO remains upstream**. Its actual-on-time LUT fit and configurable DMA-priority fixes therefore are not P4/PARLIO fixes [12]. The LUT work can inform brightness/color interpretation, but cannot explain the measured disappearance of CLK/LAT/OE. The DMA-priority fix concerns S3 LCD_CAM/GDMA-AHB arbitration and must not be transferred to P4 without new evidence.

### Nearby reports, but no exact match

- Espressif issue 18002 reports an ESP32-C5 PARLIO transfer from PSRAM hanging with FIFO-empty at 15 MHz; lowering the output clock or raising memory speed helped [13]. This supports PSRAM bandwidth as a mechanism worth isolating, but it is a different SoC and transfer mode. Here PSRAM is already 200 MHz, raw interrupt status is zero, and all external pulses disappear, so the report is not an exact match or a concrete P4 fix.
- esp-hub75 issue 71 reports bad pixels at 32 MHz, not a blank output or missing clock [14]. It is evidence that panel signal integrity can degrade at 32 MHz, but signal integrity downstream of the GPIO does not explain PCNT seeing zero edges at the source pin.
- No reviewed Espressif or esp-hub75 primary report supplied an exact known fix for the current rev1.0/P4 symptom.

## PCNT is a separate measurement question

- The revision-v1.3 TRM specifies a 16-bit signed PCNT and a maximum pulse frequency of `f_APB_CLK / 2` [1, chapter 46]. With the reported 90 MHz APB clock, that is 45 MHz, above a 32 MHz CLK signal. No glitch filter is configured, so a filter cutoff is not suppressing these samples.
- At 32 MHz, a 500 µs rising-edge sample is 16,000 counts; even counting both edges is 32,000, below 32,767. A roughly 520 µs both-edge sample would exceed 32,767, so exact window length and edge mode still matter at that boundary. Overflow of the CLK counter cannot plausibly make the much slower LAT and OE counters all zero as well.
- Therefore the current 500 µs no-filter measurement has no obvious documented 16 MHz PCNT ceiling. An external logic analyzer remains the clean independent confirmation, but PCNT limitations should not be conflated with the output failure.

## Ranked minimal falsifiable experiments (not executed)

1. **Remove only the full uncached framebuffer walk; keep 20 MHz, image, logical width, double buffering, rendering cadence, and pulse probe unchanged.** The diagnostic’s first interval can run before API logs attach and performs hundreds of thousands of uncached PSRAM reads while DMA is active. If output remains alive, the walk is an observer-induced PSRAM contention trigger. If failure is unchanged, the walk is not necessary.
2. **With the walk still absent, render and flip the initial frame once, then stop repeated display updates while leaving the looping DMA transaction running.** Keep the same displayed image and all electrical settings. If the static loop survives but periodic updates fail, focus on full-buffer cache writeback, transaction queuing/remount, and buffer-switch synchronization. If it still blanks before any later flip, focus on initial DMA/PARLIO operation or raw memory delivery.
3. **With the walk absent and loop static, reduce only the logical transfer from four panels wide to one panel while preserving the same pixels visible on the attached panel.** If 20/32 MHz now works, transfer size/PSRAM bandwidth or descriptor-chain length is causal. If it remains blank, raw aggregate framebuffer traffic is not sufficient to explain it. If feasible, repeat that reduced transfer from internal DMA-capable SRAM; PSRAM-fails/SRAM-works is the clearest memory-path result.
4. **Disable MSB clock gating for one otherwise identical static-loop electrical test.** Continuous CLK with valid LAT/OE would implicate the gate-control data path or gated-clock sequencing. No CLK with `TX_START=1` would point upstream toward TX-core clock/start/DMA state. Do not use this as a production panel waveform; it is an isolation test.
5. **Only after the above, capture CLK/LAT/OE with an external analyzer and sweep exact divisors 16, 17.78, 20, 22.86, 26.67, and 32 MHz.** A sharp internal threshold corroborated at the GPIO suggests silicon/driver timing; progressive waveform degradation seen externally while PCNT still counts suggests pad/panel electrical timing. Keep the currently distinct all-zero and free-running-CLK failure signatures separate.

## Primary sources

1. Espressif, *ESP32-P4 Chip Revision v1.3 Technical Reference Manual*, chapters 46 and 56: https://documentation.espressif.com/esp32-p4-chip-revision-v1.3_technical_reference_manual_en.pdf
2. Espressif, *ESP32-P4 Datasheet* (current family): https://documentation.espressif.com/esp32-p4_datasheet_en.pdf
3. ESP-IDF 5.5.3, PARLIO TX driver documentation: https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32p4/api-reference/peripherals/parlio/parlio_tx.html
4. esp-hub75 platform documentation: https://github.com/esphome-libs/esp-hub75/blob/main/docs/PLATFORMS.md
5. esp-hub75 PR 114, P4 clock phase: https://github.com/esphome-libs/esp-hub75/pull/114
6. ESP-IDF commit `7e1238de`, PARLIO clock/FIFO reset sequencing: https://github.com/espressif/esp-idf/commit/7e1238de9784f7c7e05522f6b280fa4d084aa9c9
7. ESP-IDF 5.5.3 P4 PARLIO driver source: https://github.com/espressif/esp-idf/blob/v5.5.3/components/esp_driver_parlio/src/parlio_tx.c
8. Espressif ESP32-P4 errata summary: https://docs.espressif.com/projects/esp-chip-errata/en/latest/esp32p4/02-errata-summary/index.html
9. Espressif APM-560 erratum: https://docs.espressif.com/projects/esp-chip-errata/en/latest/esp32p4/03-errata-description/esp32p4/unauthorized-ahb-access-may-block-subsequent-psram-or-flash-transactions.html
10. Pinned esp-hub75 P4 backend: https://github.com/esphome-libs/esp-hub75/blob/fe0d26309cfd75616ac40201cca091445bf84501/components/hub75/src/platforms/parlio/parlio_dma.cpp
11. esp-hub75 PR 155, synchronized flips/S31 support: https://github.com/esphome-libs/esp-hub75/pull/155
12. fabkury/p64 primary change log: https://github.com/fabkury/p64/blob/main/firmware/components/esp-hub75/P64-CHANGES.md
13. ESP-IDF issue 18002, C5 PARLIO/PSRAM FIFO-empty hang: https://github.com/espressif/esp-idf/issues/18002
14. esp-hub75 issue 71, 32 MHz bad pixels: https://github.com/esphome-libs/esp-hub75/issues/71
