# OSM-OS Nerdaxe

Fork von [shufps/ESP-Miner-NerdQAxePlus](https://github.com/shufps/ESP-Miner-NerdQAxePlus) (NerdOS) durch
[Open Source Miners](https://opensourceminers.de). Basis ist die jeweils letzte stabile NerdOS-Version
(derzeit v1.1.3, aktuelles Release [v1.1.3.4-osm](https://github.com/opensourceminers/OSM-OS-Nerdaxe/releases/latest)).
Geändert sind die Auslieferungseinstellungen und einige Schutz- und Komfortfunktionen für die Nerdaxe Gaia:

- **Auslieferungseinstellungen** aus [`osm-settings.json`](osm-settings.json): Pool `pool.bitaxe.de:3333`,
  Ersatz-Pool `pool.opensourceminers.de:3333`, Hostname `OSM-Miner`, Lüfter-PID mit 60 °C Zieltemperatur,
  Abschaltung bei 70 °C; NerdAxeGamma 650 MHz / 1150 mV, Nerdaxe Gaia 360 MHz / 940 mV,
  Nerdaxe Gaia Copper Pro (Image `NerdAxeGaiaPro`, Gaia-Platine mit Kupferkühler) 440 MHz / 1020 mV,
  450 und 460 MHz zusätzlich wählbar. Die CI prüft vor jedem Build, dass die Images
  dazu passen (`tools/osm_settings.py --check`).
- **Mining ab Werk:** Nach einer Werksinstallation startet der Miner sofort mit dem voreingestellten Pool.
- **Nerdaxe Gaia und Gaia Copper Pro** (einphasiger Spannungsregler TPS546, Schutzabschaltung bei rund 33 A):
  - *Stromwächter:* Liegt der Reglerstrom 6 s über 31 A, geht die Firmware eine Takt-/Spannungsstufe
    tiefer und speichert das. Schaltet der Regler trotzdem ab, startet sie eine Stufe tiefer neu, statt
    stehen zu bleiben.
  - *Temperaturwächter:* Liegt der Chip 10 s über der Überhitzungsgrenze minus 2 °C (Standard 68 °C),
    geht die Firmware eine Stufe tiefer, statt bei 70 °C abzuschalten.
  - *Auto-Optimierung* (Einstellungen → Mining, ab Werk aus): Hat das Gerät 20 Minuten lang Reserve bei
    Strom und Temperatur, probiert die Firmware die nächste gemessene Stufe (Gaia 350–400 MHz,
    Gaia Copper Pro 420–460 MHz), misst 10 Minuten und behält sie nur, wenn die Hashrate wirklich steigt.
    Eine Stufe, die das nicht schafft, lässt sie 6 Stunden aus, nach jedem weiteren Fehlschlag doppelt so
    lange (bis 48 Stunden). Nach unten gehen die Wächter. Status in der API: `autoOptimize`,
    `autoOptimizeStatus`.
- Web-Oberfläche mit OSM-Branding und Update-Kacheln für OSM- und shufps-Releases.
- **Open Nexus S1 und Open Nexus S2** (bis v1.1.3.10-osm Nexus S1-1 und Nexus S1-2): offene Firmware für die beiden Nexus-S1-Modelle, deren Hersteller-Firmware
  (NerdOS-Basis) ohne Quellcode ausgeliefert wird. Gemeinsame Platine: Spannungsregler TPS546 zweiphasig, 12 V,
  W5500-Ethernet, T-Display S3, zwei Lüfter.
  - *Open Nexus S2* (Modellname in der Firmware `Nexus S1-2`): 2× BM1373 in Reihe, Board `NEXUSS1`, Images `esp-miner-NexusS1-2.bin` und
    `esp-miner-factory-NexusS1-2-<Version>.bin`. Ab Werk 800 MHz / 1150 mV je Chip (Kennfeld 11.12.2026:
    11,0 TH/s, gleiche Hashrate wie 1175 mV mit 9,5 W weniger). Die Spannung gilt je Chip, der Regler liefert das Doppelte.
  - *Open Nexus S1* (Modellname in der Firmware `Nexus S1-1`): 1× BM1373, Board `NEXUSS1_1`, Images `esp-miner-NexusS1-1.bin` und
    `esp-miner-factory-NexusS1-1-<Version>.bin`. Ab Werk vorerst wie der Hersteller 875 MHz / 1225 mV.
  - Schutz vor dem falschen Image: Das S1-2-Image legt die Spannung für zwei Chips an. Bevor es das tut, versorgt
    es die Chips mit 1,2 V und zählt, wie viele antworten: einer bedeutet S1-1, dann bleibt der Regler aus; beim
    S1-2 antworten beide. Das S1-1-Image verweigert umgekehrt ein Board mit zwei Chips (seit v1.1.3.8-osm).
  - Beim ersten Start nach der Hersteller-Firmware ersetzt die Firmware deren Pool-, Lüfter- und Schutzwerte durch
    die OSM-Standards; WLAN und Best Diff bleiben, eine gespeicherte Gesamtspannung wird auf den Wert je Chip
    umgerechnet.
  - Hostname `Open-Nexus-S1` bzw. `Open-Nexus-S2`, Hotspot zur WLAN-Einrichtung `Open-Nexus-S1_XXXX` bzw.
    `Open-Nexus-S2_XXXX`. Der alte Standardname `Nexus-S1` wird beim Update ersetzt, ein eigener Name bleibt.
    Modellname und Image-Namen sind unverändert, daran erkennen Update-Seite und Flasher das richtige Image.
- **OSM-Display** (alle Nerd-Geräte): eigene Bildschirme mit Logo und Farben von Open Source Miners. Hauptseite mit
  Hashrate-Verlauf der letzten Stunde, Pool- und WLAN-Status und Temperaturwarnung, dazu Block Hunt, Uhr mit
  Bitcoin-Kurs, Netzwerk und Details; bei Störungen eine Seite mit Ursache und Abhilfe. In den Einstellungen lässt sich
  statt der Hauptseite eine große, von weitem lesbare Hashrate wählen. Auf dem Display steht der Gerätename wie im
  Flasher, z. B. „Nerdaxe Gaia“, „Gaia Copper Pro“, „NerdQaxe ++“ oder „NerdOctaxe“; der Modellname für Flasher und
  Updates bleibt unverändert. Code: `main/displays/osm_screens.cpp`, Vorschau aller Seiten ohne Gerät:
  `tools/display_sim/run.sh <Ordner>`.
- Versionen: `v<NerdOS-Version>.<Zähler>-osm`, z. B. `v1.1.3.4-osm`.

Flashen im Browser: [flasher.opensourceminers.de](https://flasher.opensourceminers.de) und
[flasher.bitaxe.de](https://flasher.bitaxe.de) · Lizenz: GPLv3 (wie Upstream)

---
<a href="https://github.com/shufps/nerd-os-rs"><img src="docs/images/nerd-os-rs-banner.svg" alt="NerdOS continues in Rust: shufps/nerd-os-rs" width="100%"></a>

[![](https://dcbadge.vercel.app/api/server/3E8ca2dkcC)](https://discord.gg/3E8ca2dkcC)

# NerdOS (ESP-Miner-NerdQAxePlus)

Firmware for the NerdAxe and NerdQAxe family of Bitcoin miners (ESP32-S3, ESP-IDF 5.3). It started as a fork of the NerdAxe firmware, modified for the [NerdQAxe+](https://github.com/shufps/qaxe).

> [!IMPORTANT]
> **Feature freeze:** this firmware is no longer developed. Its successor is [**nerd-os-rs**](https://github.com/shufps/nerd-os-rs), the Rust rewrite, where all new features and fixes go. Only security fixes are still made here.
>
> nerd-os-rs runs on the same boards and uses the same settings on the device, so you can switch with the web flasher. It is currently in alpha; a stable release is expected within the next couple of weeks.
>
> Please open pull requests against nerd-os-rs. Pull requests here are closed automatically.

Credits to the devs:
- BitAxe devs on OSMU: @skot/ESP-Miner, @ben and @jhonny
- NerdAxe dev @BitMaker

## Supported boards

| Device | `BOARD` | ASIC |
| --- | --- | --- |
| NerdAxe | `NERDAXE` | 1× BM1366 |
| NerdAxe Gamma | `NERDAXEGAMMA` | 1× BM1370 |
| NerdAxe Gaia | `NERDAXEGAIA` | 1× BM1373 |
| NerdQAxe+ | `NERDQAXEPLUS` | 4× BM1368 |
| NerdQAxe++ | `NERDQAXEPLUS2` | 4× BM1370 |
| NerdQX | `NERDQX` | 4× BM1370 |
| NerdHaxe-γ | `NERDHAXEGAMMA` | 6× BM1370 |
| NerdOCTAXE+ | `NERDOCTAXEPLUS` | 8× BM1368 |
| NerdOCTAXE-γ | `NERDOCTAXEGAMMA` | 8× BM1370 |
| NerdEKO | `NERDEKO` | 12× BM1370 |
| Q1370 | `Q1370` | 4× BM1370 |
| Q1373 | `Q1373` | 4× BM1373 |

## Installing and updating

For new installations, use [nerd-os-rs](https://github.com/shufps/nerd-os-rs). The releases of this firmware stay available here: https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases

### Web flasher (recommended)

The [web flasher](https://shufps.github.io/nerdqaxe-web-flasher/) (a modified fork of the great [Bitaxe web flasher](https://github.com/bitaxeorg/bitaxe-web-flasher) by [Wantclue](https://github.com/WantClue)) is the easiest way to install or update the firmware on all Nerd*Axe variants. It uses the official releases of this repository and is always up to date.

[<img src="https://github.com/user-attachments/assets/4168f23a-bfe7-4536-91e3-7af6df9a203a" style="border:5px solid red;width:200px">](https://shufps.github.io/nerdqaxe-web-flasher/)

### Updates from the web UI

A running device can update itself from the **System** page, directly from the GitHub releases (firmware and web UI in one step).

### Flashing a factory binary with your own config

You can also flash a factory binary from the releases together with a config file, e.g. to preconfigure WiFi and pool. This uses `bitaxetool` from the Docker image (see [Building the firmware](#building-the-firmware) for building the image):

```bash
# clone the repository and create your config from the example
git clone --recursive https://github.com/shufps/ESP-Miner-NerdQAxePlus
cd ESP-Miner-NerdQAxePlus
cp config.cvs.example config.cvs
# edit config.cvs (stratumurl, wifi, ...)

# put the device into bootloader mode (reset it with the boot button pressed), then:
./docker/bitaxetool.sh --config config.cvs --firmware esp-miner-factory-NerdQAxe++-<version>.bin -p /dev/ttyACM0
```

## Building the firmware

The firmware is built **with Docker only**. The image contains ESP-IDF 5.3.6, Node 20 for the web UI and the flashing tools, so nothing else needs to be installed on the system.

### Quick start

```bash
# clone with submodules (or run `git submodule update --init --recursive` later)
git clone --recursive https://github.com/shufps/ESP-Miner-NerdQAxePlus
cd ESP-Miner-NerdQAxePlus

# build the Docker image (only once)
cd docker && ./build_docker.sh && cd ..

# select the board (see the table above) and build
export BOARD="NERDQAXEPLUS2"
./docker/idf.sh set-target esp32s3
./docker/idf.sh build
```

Afterwards you will find `esp-miner.bin` and `www.bin` in the `build` directory. After changing the source code, `./docker/idf.sh build` is enough. After switching the board, run `set-target` again.

### Working inside the Docker shell

For everything beyond a plain build, start a shell in the container:

```bash
./docker/idf-shell.sh
```

The repository is mounted to `/home/builder/project`, and `/dev` is passed through for flashing. The shell provides `idf.py`, `esptool.py`, `bitaxetool` and `nvs_partition_gen.py`. The `builder` user has `uid:gid = 1000:1000` (like the main user on *buntu/Mint). Leave the shell with `exit`.

Build and flash with your config (inside the shell):

```bash
export BOARD="NERDQAXEPLUS2"
idf.py set-target esp32s3
idf.py menuconfig   # optional, to change the sdkconfig
idf.py build

# either: merge all partitions into a factory binary and flash it with bitaxetool
./merge_bin.sh nerdqaxe+.bin
bitaxetool --config config.cvs --firmware esp-miner-factory-nerdqaxe+.bin -p /dev/ttyACM0

# or: create the config partition yourself, merge everything and flash with esptool
nvs_partition_gen.py generate config.cvs config.bin 12288
./merge_bin_with_config.sh nerdqaxe+.bin
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 \
  --before=default_reset --after=hard_reset write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 nerdqaxe+.bin
```

### Persistent panic core dumps

Panic core dumps are an **opt-in diagnostic feature and are disabled in normal builds**. The raw dump can contain WiFi/pool credentials and other task RAM, and its HTTP download endpoint would expose that on the LAN, so it is only compiled in when explicitly requested. The single switch is `CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH`: `sdkconfig.coredump` enables it, and the firmware compiles the download endpoint in exactly when it is set.

In CI, tick the **`enable_coredump`** checkbox when dispatching the build workflow. If the tag belongs to a **pre-release**, the diagnostic build is published like any other pre-release (GitHub release and webflasher) and additionally attaches the matching `esp-miner-<board>.elf`. If the tag belongs to a stable release, the workflow fails, so a stable release never ships the download endpoint. Without a release, the build is only uploaded as workflow artifacts with a `-coredump` suffix (ELF included). For a local diagnostic build, layer the opt-in config on top of the defaults inside the Docker shell (`set-target` regenerates `sdkconfig`):

```bash
export SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.coredump"
idf.py set-target esp32s3
idf.py build
```

Run `unset SDKCONFIG_DEFAULTS` and `idf.py set-target esp32s3` again to return to a normal build.

When enabled, firmware panic core dumps are stored in the existing 64K `coredump` flash partition. The dump uses ESP-IDF's ELF format and includes task registers and stacks, but not a full DRAM/heap capture. Keep the ELF from the exact firmware build that produced the dump.

On coredump-enabled builds the System status page shows a download button (hidden otherwise, driven by the `coreDumpDownload` capability from `/api/v2/identify`) for the last valid dump without erasing it. The download is deliberately user-initiated and uses the normal OTP/session protection when OTP is enabled. The filename includes the board, firmware version, and the crashing application's ELF SHA-256 from the dump itself to identify the matching build, even if firmware has since been updated. Decode the downloaded raw file with the exact matching board ELF (inside the Docker shell):

```bash
esp-coredump --chip esp32s3 info_corefile --core coredump_<board>_<version>_<elf-sha256>_<timestamp>.bin --core-format raw esp-miner-<board>.elf
```

From the matching local build directory, ESP-IDF can retrieve and decode the dump directly:

```bash
idf.py -p <PORT> coredump-info
```

To retain the raw partition before decoding it with a downloaded release ELF:

```bash
parttool.py --port <PORT> read_partition --partition-name coredump --output coredump.bin
esp-coredump --chip esp32s3 info_corefile --core coredump.bin --core-format raw esp-miner-<board>.elf
```

Use a development device to validate the path. There is no production crash endpoint. For a temporary local test, add `ESP_ERROR_CHECK(ESP_FAIL);` in `app_main()` after normal startup tasks have been created, save that build's ELF, build and flash it, then remove the line. A successful decode identifies the crashed task, program counter, and backtrace.

Five task snapshots is the intended conservative limit for this partition. The ESP-IDF 5.3 revision currently used by CI defines this setting but does not enforce it in the core-dump writer, so a dump taken with many heavily used task stacks can still exceed 64K. Full-load validation is required when the toolchain changes.

Core dumps can contain credentials and other sensitive values present in task RAM. They are not uploaded automatically; do not casually share or attach a raw dump without reviewing how it will be handled.

## Grafana monitoring

<img src="https://github.com/user-attachments/assets/3c485428-5e48-4761-9717-bd88579a747d" width="600px">

The firmware supports InfluxDB, and the repository provides an installation with a Grafana dashboard that can be started with a few bash commands: [monitoring/](monitoring/)

## API

The REST API of the web UI is documented in [docs/API.md](docs/API.md).
