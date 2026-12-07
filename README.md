# PN532 Zephyr SPI module

Zephyr SPI transport for [pn532_cxx](https://github.com/rednblkx/pn532_cxx). This repository provides the transport implementation, public C++ header, Kconfig and CMake integration, and the `nxp,pn532` devicetree binding. The protocol core is a separate West project pinned in the manifest.

## Supported transport

- PN532 SPI, mode 0, LSB-first protocol
- Zephyr SPI controller and GPIO-managed chip select from the devicetree node
- Readiness polling; no IRQ connection is required
- C++17
- RP2350 PL022 bit order is handled by reversing bytes in software

The driver module is board-independent. `samples/pico2` is the hardware-specific example for a Raspberry Pi Pico 2 W (`rpi_pico2/rp2350a/m33_0/w`).

## Build the Pico 2 W sample

Initialize a workspace from this repository's West manifest, then update dependencies:

```sh
west init -l .
west update
west build -b rpi_pico2/rp2350a/m33_0/w samples/pico2
```

For detailed SPI diagnostics, enable the sample's debug fragment:

```sh
west build -b rpi_pico2/rp2350a/m33_0/w samples/pico2 -- -DEXTRA_CONF_FILE=debug.conf
```

The sample uses SEGGER RTT for logging, reads and prints the PN532 firmware version, then polls for NFC targets.

| PN532 signal | Pico 2 W GPIO | Header pin |
|---|---:|---:|
| CSN | GP21 | 27 |
| MISO / RX | GP20 | 26 |
| MOSI / TX | GP19 | 25 |
| SCK | GP18 | 24 |
| GND | — | 23 or 28 |

## Add the module to an existing West workspace

Add both this repository and the `pn532_cxx` revision used by it to the consumer's manifest. The sample manifest in this repository shows the exact project names, paths, and revision. From an existing workspace, the equivalent entries are:

```yaml
manifest:
  remotes:
    - name: rednblkx
      url-base: https://github.com/rednblkx
  projects:
    - name: zephyr-nfc
      remote: rednblkx
      revision: main
      path: modules/zephyr-nfc
    - name: pn532_cxx
      remote: rednblkx
      revision: e29f15305ea21d74e5592a1882ba9a81ab00a993
      path: modules/pn532_cxx
```

The application must enable C++17, SPI, and the full standard library required by the protocol core:

```conf
CONFIG_CPP=y
CONFIG_STD_CPP17=y
CONFIG_SPI=y
CONFIG_REQUIRES_FULL_LIBCPP=y
CONFIG_HEAP_MEM_POOL_SIZE=4096
```

The sample's `prj.conf` has the complete RTT and logging configuration. The transport is built when `CONFIG_PN532_SPI_TRANSPORT=y` (enabled by default when SPI is enabled).

In the application, include `<pn532_zephyr/spi_transport.hpp>`, create a `spi_dt_spec` from the devicetree node, and pass the transport to `pn532::Frontend`:

```cpp
const spi_dt_spec pn532_spi =
    SPI_DT_SPEC_GET(DT_NODELABEL(pn532),
                    SPI_WORD_SET(8) | SPI_HOLD_ON_CS | SPI_LOCK_ON);
ZephyrPn532SpiTransport transport(pn532_spi);
pn532::Frontend pn532(transport);
```

Add an `nxp,pn532` node beneath the chosen SPI controller and configure `reg`, `spi-max-frequency`, controller chip-select GPIO, pinctrl, and status in the application's overlay. The Pico 2 W sample overlay is a working pinmux example; adapt pins and SPI bus for other boards. The IRQ pin is optional for this polling transport.

## Logging

Routine module logging follows Zephyr's configured log level. Detailed SPI dumps are DEBUG records; enable `CONFIG_PN532_SPI_TRANSPORT_LOG_LEVEL_DBG=y` in a debug configuration to include them. The protocol core exposes `pn532::Logger` separately from transport, so applications can bridge its messages to Zephyr logging or omit the logger.

## License

This module is licensed under Apache-2.0. The separately fetched `pn532_cxx` project is licensed under MIT; retain its license when redistributing that dependency.
