# lightning-detect

A C++20 desktop notifier for the AS3935 lightning sensor. It listens for the sensor's IRQ, then sends a timestamped desktop notification for lightning, electrical noise, or a nearby source of interference. Lightning notifications report the sensor's estimate for the distance to the head of the storm.

## Run on EmbarcOS

On a system configured for the EmbarcOS APT repository, install the package.

```sh
sudo apt install lightning-detect
```

Enable I²C and connect the AS3935 as described in the [DFRobot SEN0290 wiring guide](https://wiki.dfrobot.com/sen0290/). The defaults are `/dev/i2c-1`, address `0x03`, and BCM GPIO24 (header pin 18) on `/dev/gpiochip0`. The sensor uses the indoor gain setting and a watchdog threshold of 5.

Run from a desktop session as a user with permission to access both device nodes. The session needs a notification service and `notify-send`, which the Debian package installs through its `libnotify-bin` dependency. The desktop controls how long notifications remain visible.

```sh
lightning-detect
```

Override the I²C device, address, GPIO chip, or GPIO line offset with `lightning-detect --help`. If the cable is connected to a Raspberry Pi 5 running an older kernel, use the GPIO chip labeled `pinctrl-rp1` in `gpiodetect`. On systems where that is `gpiochip4`, run `lightning-detect --gpio-chip /dev/gpiochip4`.

## Build from source

Use CMake 3.16 or later, a C++20 compiler, and Linux development headers exposing GPIO character-device API v2 and I²C device ioctls. Linux 5.10 or later is required at runtime.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests cover register programming, IRQ decoding, distance codes, and the command-line entry point without sensor hardware.

This is a port of the [original Bareboat Necessities lightning detector](https://github.com/bareboat-necessities/rust-modules/tree/main/lightning-detect), distributed under GPL-3.0-only.
