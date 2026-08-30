# pawr-mocap — BLE 5.4 PAwR Motion Capture System

Wireless motion capture built on **BLE 5.4 PAwR (Periodic Advertising with Responses)**,
running on the Nordic nRF52832 (FDK HY0020).
A master synchronises every slave on a 10 ms cycle (100 Hz), and each slave samples its IMU at
**500 Hz (5 samples/event × 100 Hz)** and streams the data back to be stored on a microSD card.

> **Verification status**: tested on real hardware with **1 master + 2 slaves (1:2)**.
> Three or more nodes (up to 6) are supported by the build configuration and the protocol,
> but are **untested**.

---

## Subprojects

| Directory | Role |
|-----------|------|
| [`mocap_adv/`](mocap_adv/) | **Master** — transmits PAwR, collects responses, writes to microSD |
| [`mocap_sync/`](mocap_sync/) | **Slave** — samples the IMU at 500 Hz, replies in its own slot |
| [`tools/`](tools/) | **Converter** (PC) — turns the binary log into CSV (no dependencies) |

> Per-firmware documentation (`mocap_adv/README.md`, `mocap_sync/README.md`) is written in Japanese.

---

## System overview

![system overview](image/system.svg)

### Data format

![data format](image/format.svg)

## Usage

1. Assign a slot (0..5) to each slave over NUS
2. Power on the master → it discovers and onboards the slaves → READY
3. Press SW to start recording → responses from every slave are stored to microSD every 10 ms
4. Press SW to stop → wait for the save-complete tone, then remove the microSD card
5. Convert to CSV on a PC for analysis (`python tools/bin2csv.py <file.bin>`)

---

## Build and flash

### Prerequisites

- **nRF Connect SDK v3.4.0**
- **nRF Connect for VS Code** extension
- A CMSIS-DAP probe, plus **pyocd** or **openocd** for flashing (see the note below)

### Steps

Both firmware images are built with **nRF Connect for VS Code**.

1. Open either `mocap_adv/` or `mocap_sync/` in VS Code
2. Run **Add build configuration** from the nRF Connect extension
   - **Board**: `HY0020/nrf52832` (the definition in `boards/FDK/HY0020/` is used)
   - This is a custom board, so add `-DBOARD_ROOT=<absolute path to the project>`
     under **Extra CMake arguments**
   - Build-time settings are overridden in the same field with `-D...`
     (see the "設定変更" / configuration section of each firmware's README)
3. **Build** → **Flash**

> **Flashing note (nRF52832)**: depending on how the part is configured, APPROTECT may be
> enabled and a full-chip recover (erase) may be required before writing. See the Nordic
> nRF52832 product specification and errata for details. With a CMSIS-DAP probe, flash using
> **pyocd / openocd** rather than the nrfjprog/J-Link runners the extension defaults to.
> **A recover also wipes the slave's NVS**, so the slot must be reassigned afterwards.

---

## Packet and file format

Each response from a slave is **exactly 64 B**. The master gathers all slots and stores
**396 B per event** on the microSD card. See the diagram above for the byte layout.

```
Offset  Size  Field
0       2     Event Counter (uint16, little-endian)
2       1     Node ID (0..5)
3       1     Flags
                bit 0: Buffer Overflow
                bit 1: IMU Error
                bit 2: SPI Error
                bit 3: Sync Lost
                bit 4-5: Battery bucket (0=<25%, 3=>=75%)
                bit 6-7: Reserved
4       60    IMUSample[5]  (Gyro X/Y/Z + Accel X/Y/Z, int16 LE each)
```

The timestamp of a sample is `event_counter × 10 ms + sample_index × 2 ms`.

---

## Specifications

| Item | Value |
|---|---|
| Sampling | 500 Hz (6-axis: accel ±8 g / gyro ±2000 dps) |
| PAwR interval | 10 ms (1 event = 5 samples per node) |
| Nodes | up to 6 (response slots 0..5) |
| Storage format | 396 B/event (12 B header + 64 B × 6 slots) |
| Radio | Bluetooth 5.4 PAwR, 2M PHY, TX +4 dBm |

For firmware details and build instructions, see the README in each directory.

---

## License

MIT License — see [LICENSE](LICENSE). It applies to the whole repository.

---

## Acknowledgements

The firmware implementation, debugging and documentation were carried out with the help of
Anthropic's **Claude (Claude Code)**.
