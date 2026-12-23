# ☢ Trefoil

**Open it: https://mathew3000.github.io/trefoil/**

A single-page viewer for Geiger counters running [Rad Pro](https://github.com/Gissio/radpro):
live dose rate with its 95 % confidence interval, average and accumulated dose since connecting, a graph,
a battery graph with a rough time-remaining estimate (on battery, over Bluetooth), CSV logging, and the history from the counter's own data log with the dose it adds up to.
It runs entirely in the browser over Web Serial or Web Bluetooth; no data is sent anywhere.

**Needs** Chrome or Edge on a desktop computer, served over HTTPS (GitHub Pages works) or from localhost.
The counter must be connected by USB and the serial driver installed (CH340 on the Bosean FS-5000).
Developed for the Bosean FS-5000; other Rad Pro devices are untested.

## Bluetooth bridge
`bridge/` is firmware for an ESP32-C3 Super Mini that fits inside the counter and offers the Rad Pro
protocol as a Bluetooth LE serial service (Nordic UART). Trefoil connects to it with **Connect Bluetooth**
(Chrome or Edge). Tried on one Bosean FS-5000. A 38-minute run on USB power with the bridge unpowered
(23.1 cpm) and a 21-minute wireless run on battery (22.9 cpm) showed no noticeable difference in count rate
(runs this short would not reveal a difference of a few percent). Long-term stability has not been tested.

The bridge is read-only (`GET` requests), but it has no pairing: anyone in radio range can read the counter.

### Wiring (pads of the external flash)
| Counter pad | C3 pin |
|---|---|
| 3V | 3V3 |
| GND | GND |
| CLK | GPIO4 |
| MISO | GPIO5 |
| MOSI | GPIO6 |

Leave the CS pad unconnected. The 3V pad is off when the counter is off, so the C3 switches with it.
A 100 to 470 uF capacitor across 3V3 and GND is recommended for the radio's current peaks.

**Do not plug USB into the C3 while it is wired to the counter.** Its regulator would feed the counter.

### Counter firmware
This needs a modified Rad Pro, which is not an official release (please do not report its problems to the
Rad Pro project). `bridge/radpro-ble-bridge.patch` applies to [Rad Pro](https://github.com/Gissio/radpro) 3.2:

    git apply radpro-ble-bridge.patch
    cd platform.io
    pio run -e bosean-fs5000-en-bridge
    python sign_radpro.py .pio/build/bosean-fs5000-en-bridge/firmware.elf .pio/build/bosean-fs5000-en-bridge/firmware.bin radpro-bt.bin

`sign_radpro.py` (in `bridge/`, needs only Python) adds the checksum; without it the counter shows a warning.
Flash `radpro-bt.bin` as described in Rad Pro's installation guide. The counter then identifies as `3.2-bt2`.
It answers over Bluetooth on battery and while charging. The serial port works as usual; a request from one
side waits while the other is being answered.

### C3 firmware
In `bridge/`: `pio run -e c3-supermini -t upload`, or `-e c3-supermini-sim` to try Bluetooth with simulated
data and no counter.

After that first flash over USB, the bridge can be updated over Bluetooth: in Trefoil, open **Update the
Bluetooth bridge** and choose `bridge/.pio/build/c3-supermini/firmware.bin`. The bridge only accepts an update
in the first five minutes after it powers up (switch the counter off and on). There is no other protection:
anyone in radio range during those minutes could replace the firmware. An update that stops halfway leaves
the old firmware in place, but a firmware that no longer starts Bluetooth has to be replaced over USB.

## Feature requests and bugs
Please use [GitHub issues](https://github.com/Mathew3000/trefoil/issues).

## Publish with GitHub Pages
Push `index.html` to a repository, then choose Settings > Pages > Deploy from a branch.
