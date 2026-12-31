# Changelog

All notable changes to Costean OS for the VolcMiner D1 Mini Pre. Every build runs from the SD card only and does not write to the miner's flash, except the early costean.1 and costean.2 NAND packages noted below.

## 1.0.0-costean.18

Bug-fix release on top of costean.17. Tested on a real VolcMiner D1 Mini Pre: the schedule saves and the save appears in the power log.

- Fixed the Schedule tab's **Save schedule & power settings** button, which did nothing in costean.17 because of a web interface error. The schedule and power settings now save correctly.
- Failed saves, schedule loading errors, and failed power actions now display an error message. A failed save keeps the values you entered in the form.
- The miner now reports an error if it cannot write the schedule or power settings to its storage.

Existing settings are kept when updating from costean.17.

## 1.0.0-costean.17

Tested on a real VolcMiner D1 Mini Pre and working perfectly.

- **Standby**: pause mining from the web UI. The miner stops cgminer and switches off power to the hashboards, while the controller, web interface, and network remain available. **Resume** starts the hashboards and cgminer again through the normal startup process.
- **Weekly schedule** (Off by default): the new **Schedule** tab lets you set up to four weekly standby windows, including windows that run overnight. The miner checks its own clock every 15 seconds, so no browser needs to stay open. The default time zone is `America/Toronto`, with automatic daylight saving time, and you can choose another time zone. If the miner boots during a scheduled window, it stays in standby. Using **Resume** during a scheduled window overrides the schedule until that window ends. The schedule waits until the clock has synchronized before applying windows.
- **Hashboard power-off method**: by default, standby and safe shut down use the stock command `loadfpga 0 1300`, which resets the hashboard chains, switches off the power supply output, and disables the power-enable signal. If your power supply behaves unexpectedly, change **Hashboard rail power-off method** on the Schedule tab to `cgminer_only` (**Stop cgminer only**). That option stops cgminer without switching off hashboard power.
- **Safe shut down**: stops mining and switches off hashboard power, then runs both fans at full speed. The **SAFE TO UNPLUG** banner appears once live temperature readings are at or below the target (default 40 °C) twice in a row. When live readings are unavailable, which is usual after hashboard power is cut, the miner instead cools for a timed period (default 180 seconds, adjustable from 30 to 600 seconds). The schedule does not resume mining after a safe shut down. This prepares the miner for unplugging; the controller stays powered until you disconnect it.
- **Power and schedule event log**: timestamped entries appear on the Dashboard and Schedule tab and in the Diagnostics report. Recent entries are saved across reboots.
- **Planned pauses stay quiet**: alerts, cgminer startup, and split-pool changes respect standby and safe shut down, so a planned pause does not raise false alerts or restart mining unexpectedly.

Existing settings are kept when updating from costean.16.

## 1.0.0-costean.16

Tested on a real VolcMiner D1 Mini Pre and working great.

- Fixed Discord (and other HTTPS) alerts. The stock curl 7.29 / GnuTLS 2.12 client could not finish the TLS handshake with Discord. Alerts and the profit lookups now use `costean-https`, a small static helper built with Mbed TLS 3.6.5, the same TLS stack as the V1+TLS proxy, checking certificates against the built-in Mozilla CA bundle. Plain `http://` webhooks still use the stock curl.
- The "Send test alert" button now shows the real reason when a send fails (DNS, TCP, TLS, or HTTP status).
- Diagnostics is linked from the top menu and the System page. The report now includes `/etc/resolv.conf`, a DNS lookup of discord.com, and the last webhook attempts. Webhook URLs and passwords stay masked.
- Pool protocols, split, graphs, and power/profit are unchanged from costean.15.

## 1.0.0-costean.15

- Per-pool **Protocol** setting: V1 (default), V1+TLS, and V2 (experimental).
  - V1 is unchanged; with every pool on V1, no proxy runs.
  - V1+TLS uses the on-miner `costean-stratum` proxy with TLS 1.2 and certificate checks against the built-in CA bundle. "Skip certificate check" is opt-in.
  - V2 (experimental) translates between cgminer's Stratum V1 and Stratum V2 with Noise encryption, checking the pool certificate against the pool's authority key. Tested only against a local test pool.
- A `stratum+ssl://` or `stratum+tls://` URL selects V1+TLS automatically. Choosing V1+TLS for a Mining-Dutch URL fills in the TLS port 8888.
- Dashboard pool table shows the real pool URL, a TLS or "V2 exp." badge, and a Difficulty column.
- `costean-stratum-mon` restarts a proxy that stops, and can send Discord alerts when that happens.

## 1.0.0-costean.14

- Discord alerts from the miner itself (Off by default), with per-alert toggles, thresholds, cooldown, and a test button. The webhook URL is stored privately and shown only masked.
- Hashrate, temperature, fan, and pool difficulty graphs (1 hour / 24 hours).
- Power and profit card and settings.

## 1.0.0-costean.13

Earlier build confirmed working on hardware.

- Split now really shares hashrate: `--load-balance` is added to the cgminer start command only when Split is On. With Split Off (the default), cgminer starts exactly as stock.
- The dashboard shows the strategy cgminer is actually running, and warns if a split is configured but the miner is still in failover.
- Diagnostics shows the cgminer configuration (passwords masked) and the cgminer command line.

## 1.0.0-costean.12

- Pool latency works again while split is on, by reading pool URLs from both plain and quota-style pool entries.

## 1.0.0-costean.11

- Split changed from time-slicing (one pool at a time) to simultaneous load-balance quotas. The cycle window and countdown were removed.

## 1.0.0-costean.10

- Split is percentage-only: the timer mode and timer fields were removed.

## 1.0.0-costean.9

- Fixed split, latency, and block-counter services stopping themselves on restart.
- The Split page shows when the split program is not running.

## 1.0.0-costean.8

- Blocks found card, lifetime block counter, and "Block found!" banner.
- Browser cache-buster for the UI files.

## 1.0.0-costean.7

- The line under the Costean OS logo reads "VolcMiner D1 Mini Pre". The version moved to the footer and the System page.

## 1.0.0-costean.6

- Accepted shares come from the pool share counts. The stock "HW" figure, which on this firmware counts found shares, is shown as "Found".

## 1.0.0-costean.5

- Fixed the dashboard showing dashes: invalid status JSON, wrong hashrate units, and misread accepted/URL fields.

## 1.0.0-costean.4

- First SD-card build that mined. The card uses the D1 Mini's own boot image and FPGA bitstream with the SD-boot U-Boot, plus the stock kernel and device tree.
- Fixed pool settings being saved blank.
- Added settings restore from the SD card when needed, and diagnostics snapshots.

## 1.0.0-costean.3

- First SD-card test build.

## 1.0.0-costean.2

- NAND upgrade package (superseded by the SD-card builds).
- Pool split (time-slice), pool latency, Split page, and the copper Lode theme.

## 1.0.0-costean.1

- First build, NAND upgrade package (superseded by the SD-card builds).
- Costean web UI, vendor phone-home disabled, factory pools blanked.
