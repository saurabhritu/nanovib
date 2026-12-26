# Nano 33 BLE Sense Rev2

This Zephyr application starts from the upstream Blinky sample. It toggles the
red channel of the onboard RGB LED once per second using the board's `led0`
devicetree alias.

## Environment & Workspace

This repository lives at `~/Code/nano-app` and builds as an out-of-tree Zephyr
application against the shared Zephyr workspace (`~/zephyrproject`, Zephyr
v4.5.0) and Zephyr SDK 1.0.1 (`~/zephyr-sdk-1.0.1`).

Before running any `west` command, load the Zephyr environment helper defined in
`~/.zshrc`:

```sh
zephyr_env
```

`zephyr_env` activates `$HOME/zephyrproject/.venv/bin/activate` and exports:

- `ZEPHYR_BASE="$HOME/zephyrproject/zephyr"`
- `ZEPHYR_SDK_INSTALL_DIR="$HOME/zephyr-sdk-1.0.1"`
- `ZEPHYR_TOOLCHAIN_VARIANT="zephyr"`

<details>
<summary>Setting up a fresh Zephyr workspace from scratch</summary>

`west.yml` pins Zephyr `v4.5.0` and allowlists `cmsis_6` and `hal_nordic`. To
bootstrap a standalone workspace using `nano-app`'s manifest with Python 3.13,
CMake, Ninja, Git, and Zephyr SDK 1.0.1:

```sh
python3.13 -m venv .venv
source .venv/bin/activate
python -m pip install west==1.5.0
west init -l ~/Code/nano-app
west update --narrow
west packages pip --install
```

Install the matching ARM toolchain with
`west sdk install --version 1.0.1 -t arm-zephyr-eabi` if Zephyr SDK 1.0.1 is not
already present.

</details>

## Build

With `zephyr_env` active, build the application into `~/Code/nano-app/build`:

```sh
zephyr_env
west build -p auto -b 'arduino_nano_33_ble@rev2/nrf52840/sense' -d ~/Code/nano-app/build ~/Code/nano-app
```

The USB flash image is `~/Code/nano-app/build/zephyr/zephyr.bin`. To rebuild an
existing configuration, run:

```sh
west build -d ~/Code/nano-app/build
```

## Flash over USB

This board requires Arduino's `bossac` (`1.9.1-arduino2`); mainline or Zephyr
SDK `bossac` builds will not flash the Nano 33 BLE bootloader.

1. Connect the Nano over USB and double-tap **Reset** so the orange bootloader
   LED pulses.
2. With `zephyr_env` active, run:

```sh
west flash -d ~/Code/nano-app/build --bossac="$HOME/Library/Arduino15/packages/arduino/tools/bossac/1.9.1-arduino2/bossac"
```

If prompted on macOS, select the Nano's `/dev/cu.usbmodem…` port (or pass
`--bossac-port="/dev/cu.usbmodem…"` directly).

After flashing, the red RGB LED should toggle once per second.

## Serial Logs (USB CDC ACM)

`app.overlay` and `prj.conf` route Zephyr's console and logging output over USB
CDC ACM (`/dev/cu.usbmodem*` on macOS). After flashing and waiting ~1 second for
the board to reboot and re-enumerate over USB:

1. Find the Nano's USB serial device:

```sh
ls /dev/cu.usbmodem*
```

2. Attach with `screen`:

```sh
screen /dev/cu.usbmodem<your-id> 115200
```

To exit `screen`, press `Ctrl-A`, then `K`, then `y`.

[Zephyr board documentation](https://docs.zephyrproject.org/latest/boards/arduino/nano_33_ble/doc/index.html)
