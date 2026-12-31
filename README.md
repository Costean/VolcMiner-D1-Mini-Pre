# VolcMiner D1 Mini Pre

> [!WARNING]
> **For the VolcMiner D1 Mini Pre only** (Litecoin/Dogecoin Scrypt, stock firmware "VolcMiner D1 MINI" dated 2025-11-10). Do not use it on any other miner.
>
> **Hardware testing status:** `1.0.0-costean.18` is a bug fix for `1.0.0-costean.17`, which was tested on a real VolcMiner D1 Mini Pre and is working great. The costean.18 fix has also been tested on a real VolcMiner D1 Mini Pre: the schedule now saves and the save shows in the power log. Use at your own risk, and keep your stock firmware and a recovery card handy (see [Back to stock](#back-to-stock)).

Costean OS is custom firmware for the VolcMiner D1 Mini Pre. (A *costean*, pronounced COS-teen, is an old mining word for a trench dug to find the lode.) It keeps the stock VolcMiner boot loader, FPGA bitstream, kernel, cgminer, and hash-board drivers, and adds a new web UI plus monitoring, pool, and alert features around them.

Version: **1.0.0-costean.18**, based on the stock VolcMiner D1 MINI firmware **2025-11-10**.

**Costean OS runs from an SD card only. Nothing is written to the miner's flash.** The stock firmware stays untouched in NAND, so going back to stock is as simple as removing the card.

**Not affiliated with, or endorsed by, VolcMiner.**

![Dashboard, 1 hour graphs](docs/screenshots/dashboard-1h.png)

## What Costean OS adds

- **Costean web UI** in the copper "Lode" theme: Dashboard, Pools, Split, Schedule, Network, Settings, System, and Diagnostics. The stock web page is kept as `stock.html`. The stock login (digest authentication) is unchanged.
- **Dashboard**: hashrate, accepted/rejected shares, chains, fans, temperatures, uptime, a **Blocks found** card with a lifetime counter and a "Block found!" banner, and a pool table with latency.
- **Graphs** (1 hour / 24 hours): hashrate, chain temperatures, fans, and pool accepted difficulty.
- **Power and profit card**: estimated watts (default 500 W at 2.2 GH/s, or your own meter reading), electricity cost, and optional profit estimate.
- **Pool split**: split hashrate across up to 3 pools by fixed percentages, mined **at the same time** (cgminer load balance). Split is **Off by default**; with Split Off, cgminer starts exactly as stock (plain failover).
- **Pool latency**: TCP connect time to each pool, shown with a small history graph.
- **Per-pool protocol** (since costean.15):
  - **V1** (default): plain Stratum, identical to earlier builds.
  - **V1+TLS**: an on-miner proxy (`costean-stratum`) encrypts the connection to the pool. The pool certificate is checked against the built-in Mozilla CA bundle unless you opt in to "Skip certificate check".
  - **V2 (experimental)**: a Stratum V2 translator (`costean-stratum`). No known Scrypt (LTC/DOGE) pool supports Stratum V2 yet, so this has only been tested against a local test pool. Use V1 or V1+TLS for real mining.
- **Discord alerts** (Off by default): low hashrate, pool dead, high temperature, fan failure, reboot/cgminer restart, block found, and split mismatch. Since costean.16, HTTPS webhooks are sent by a small helper (`costean-https`, Mbed TLS 3.6) because the stock curl/GnuTLS cannot finish a TLS handshake with Discord. The test-alert button reports the real failure reason.
- **Standby, weekly schedule, and safe shut down** (since costean.17): see [Standby and safe shut down](#standby-and-safe-shut-down).
- **Diagnostics** page: a read-only report (mounts, processes, pool URLs, cgminer command line, DNS, last webhook attempts). Passwords and webhook URLs are masked.
- **Privacy**: the stock vendor phone-home scripts (`netmonitor` and `poolConnect`) are replaced by do-nothing stubs, and the stock factory pool entries are blanked. Costean OS contacts only the pools and the alert webhook that you configure.

### Standby and safe shut down

- **Standby**: pause mining from the web UI. The miner stops cgminer and switches off power to the hashboards, while the controller, web interface, and network remain available. **Resume** starts the hashboards and cgminer again through the normal startup process.
- **Weekly schedule** (Off by default): the new **Schedule** tab lets you set up to four weekly standby windows, including windows that run overnight. The miner checks its own clock every 15 seconds, so no browser needs to stay open. The default time zone is `America/Toronto`, with automatic daylight saving time, and you can choose another time zone. If the miner boots during a scheduled window, it stays in standby. Using **Resume** during a scheduled window overrides the schedule until that window ends. The schedule waits until the clock has synchronized before applying windows.
- **Hashboard power-off method**: by default, standby and safe shut down use the stock command `loadfpga 0 1300`, which resets the hashboard chains, switches off the power supply output, and disables the power-enable signal. If your power supply behaves unexpectedly, change **Hashboard rail power-off method** on the Schedule tab to `cgminer_only` (**Stop cgminer only**). That option stops cgminer without switching off hashboard power.
- **Safe shut down**: stops mining and switches off hashboard power, then runs both fans at full speed. The **SAFE TO UNPLUG** banner appears once live temperature readings are at or below the target (default 40 °C) twice in a row. When live readings are unavailable, which is usual after hashboard power is cut, the miner instead cools for a timed period (default 180 seconds, adjustable from 30 to 600 seconds). The schedule does not resume mining after a safe shut down. This prepares the miner for unplugging; the controller stays powered until you disconnect it.
- **Power and schedule event log**: timestamped entries appear on the Dashboard and Schedule tab and in the Diagnostics report. Recent entries are saved across reboots.
- **Planned pauses stay quiet**: alerts, cgminer startup, and split-pool changes respect standby and safe shut down, so a planned pause does not raise false alerts or restart mining unexpectedly.

Schedule and power settings are saved in /config, with a backup copy on the SD card's costean/ folder that is used to restore them if needed.

### Zero dev fee

Costean OS has **no developer fee**. It never mines to any developer pool or address, and it does not add a fee pool or redirect any share. The default pool settings are **blank**: you enter your own pools and workers.

### Unchanged from stock

Boot loader (FSBL), FPGA bitstream, device tree, Linux kernel, cgminer, `loadfpga`, FPGA kernel modules, and the stock frequency/voltage settings.

## Screenshots

All screenshots use demo data, not a real miner.

| Dashboard, 24 h | Settings: alerts and power |
|---|---|
| ![Dashboard 24h](docs/screenshots/dashboard-24h.png) | ![Alerts and power](docs/screenshots/settings-alerts-power.png) |

## Why source only?

The finished SD-card files contain VolcMiner's own boot loader, FPGA bitstream, kernel, and root filesystem. Those are VolcMiner's proprietary files, so this repository does **not** redistribute them, and the release is **source only**. You build the SD-card files yourself from **your own copy of the stock VolcMiner firmware**. The build recreates the few edited stock files from your stock firmware (`tools/prepare_overlay.py`), so no stock VolcMiner file is stored here.

## Build the SD-card files

### What you need

- A Linux computer (or WSL) with `sh`, `python3`, `tar`, `gzip`, and `sha256sum`.
- Your own **stock VolcMiner D1 MINI firmware package dated 2025-11-10** (the `.tar.gz` / `fw.gz` upgrade package), or a folder containing its `BOOT-NAND.bin`, `devicetree.dtb`, `uImage`, and `initramfs.bin.SD`.
- `BOOT.BIN` from the official **VolcMiner SD maintenance package** (`SD_maintian`). Only its SD-boot U-Boot is used.
- A toolchain folder (not included) with:
  - Python with the `ziglang` package (Zig 0.17 was used), which cross-compiles static ARM binaries;
  - the **Mbed TLS 3.6.5** source tree in `mbedtls-3.6.5/`;
  - the **libsecp256k1 0.7.0** source tree in `secp256k1-0.7.0/`.

  Layout:

  ```
  toolchain/
    zigvenv/            (python -m ziglang cc ...)
    mbedtls-3.6.5/
    secp256k1-0.7.0/
  ```

### Build

```sh
TC=/path/to/toolchain tools/build.sh /path/to/stock-firmware.tar.gz /path/to/SD_maintian/BOOT.BIN
```

`TC` defaults to `./toolchain`. The build warns if your stock files differ from the 2025-11-10 stock hashes, and `prepare_overlay.py` stops if the stock files it edits do not look as expected.

The result is in `build-out/`:

| File | What it is |
|---|---|
| `card/BOOT.BIN` | Stock D1 Mini boot image with only the U-Boot part swapped for the SD-boot U-Boot |
| `card/devicetree.dtb` | Stock device tree |
| `card/uImage` | Stock kernel |
| `card/uramdisk.image.gz` | Stock root filesystem plus the Costean OS overlay |
| `card/README-COSTEAN-SD-TEST.txt` | Short card instructions |
| `Costean-OS-D1-1.0.0-costean.18-SD-TEST.zip` | The five card files zipped |
| `SHA256SUMS` | SHA-256 of the output files |
| `entry-diff.txt` | Check of the new root filesystem against stock (every stock entry kept, device nodes identical) |

The build is reproducible: the same inputs give byte-identical output.

To build only the helper programs for your own computer (for the test suites):

```sh
TC=/path/to/toolchain TARGET=host sh src/costean-stratum/build.sh
TC=/path/to/toolchain TARGET=host sh src/costean-https/build.sh
```

## Use the SD card

1. Use a microSD card of **32 GB or less**, formatted **FAT32** with a single partition.
2. Copy the five files from `build-out/card/` to the **root** of the card (no folder).
3. Power the miner **off**, insert the card, and power it **on**. Wait 3–4 minutes.
4. Open `http://<miner IP>/`. The line under the Costean OS logo reads **VOLCMINER D1 MINI PRE**. The Costean OS version is in the footer and on the System page.
5. Enter your own pools on the Pools page.

### Update from costean.17

1. Keep a copy of your current costean.17 `uramdisk.image.gz` in case you want to go back.
2. Power the miner off and put the SD card in your computer.
3. Build costean.18 and replace `uramdisk.image.gz` at the top level of the card with the new one. The other three boot files are unchanged. Replacing `README-COSTEAN-SD-TEST.txt` is optional. Leave the card's `costean/` folder in place.
4. Eject the card, put it back in the miner, and power on. Wait 3–4 minutes and check that the footer shows `1.0.0-costean.18`.
5. Reload the web page if the browser shows the old interface.

Your existing pools and other settings are kept, including any saved schedule.

### Roll back to costean.17

1. Power the miner off and put the SD card in your computer.
2. Replace `uramdisk.image.gz` on the card with the costean.17 copy you saved.
3. Eject the card, put it back in the miner, and power on. Wait 3–4 minutes and check that the footer shows `1.0.0-costean.17`.

Existing settings remain. Costean.17 still runs any saved standby schedule, but its Save schedule & power settings button does not work.

## Back to stock

- **Normal way:** power the miner off, remove the SD card, and power it on. The miner boots the untouched stock firmware from its flash.
- **Settings:** Costean OS keeps settings in the miner's `/config` area, the same place stock uses. If you want a completely clean stock state (for example before selling), use the stock web UI's factory reset after removing the card.
- **If the stock firmware itself ever needs restoring:** use VolcMiner's own stock firmware package through the stock web upgrade page, or VolcMiner's official SD maintenance card, following VolcMiner's instructions.

## Repository layout

```
overlay/     Costean OS files added to the stock root filesystem (web UI, CGI scripts, daemons, default configs, CA bundle)
src/         costean-stratum (V1+TLS and SV2 proxy) and costean-https (HTTPS alert sender)
tools/       build.sh and the image tools, including prepare_overlay.py
docs/        card README, screenshots
LICENSE      GPL-3.0
CHANGELOG.md
```

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

## Licences

- Costean OS code: **GPL-3.0** (see [LICENSE](LICENSE)).
- Mbed TLS 3.6.5: Apache-2.0, statically linked into `costean-stratum` and `costean-https`.
- libsecp256k1 0.7.0: MIT, statically linked into `costean-stratum`.
- CA bundle: Mozilla CA certificates (as distributed by curl.se).
- Stock VolcMiner files are not included; they remain VolcMiner's.
