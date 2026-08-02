# gr-rfnm

GNU Radio (3.10) out-of-tree module for [RFNM](https://rfnm.com) software-defined
radios, built on **librfnm v2** (>= 0.2.1).

Blocks:

- **RFNM Source** (`gr::rfnm::source`, GRC category `[RFNM]`) — multi-channel complex
  float RX source.

## Features

- One output port per requested RX channel (`channels=[0]`, `[0, 1]`, ...; ports follow
  ascending channel order), all delivered by a single aligned librfnm `rx_stream`.
- Works over every librfnm transport: `usb[:serial]`, `eth:<ip>`, `local` (running on
  the RFNM itself) or `""` = first device found. `source.find()` lists devices with the
  exact device string that reopens them.
- Runtime control while streaming: frequency, gain, antenna (RF path), analog filter
  bandwidth, bias tee, FM notch, AGC, automatic DC offset removal. Setters exist per
  output port; a UHD-style `cmd` message port takes a PMT dict (or single `(key . value)`
  pair) with the keys `freq`, `gain`, `antenna`, `bandwidth`, `rate` and `chan`
  (`chan` = output port, default all ports).
- `rx_time` / `rx_rate` / `rx_freq` tags on stream start, after configuration changes
  and after a transport overflow (drop), UHD tag conventions. `rx_time` carries the
  librfnm stream timestamp (ns since stream start) as the usual
  `(uint64 seconds, double fraction)` pair.
- Transport drop accounting from the librfnm counters, rate-limited log while dropping,
  `dropped_packets()` getter for flowgraph health checks, and an up-front warning when
  the requested rate exceeds the transport budget (samples travel as 24 bits each).
- Analog filter bandwidth `0` = automatic: tracks the sample rate with
  `rfnm::device::suggested_lpf_bw()` (apps must not re-derive that policy) and is
  re-tightened once the stream has committed the actual ADC rate.

## Requirements

- GNU Radio 3.10 development files (`gnuradio-dev`)
- librfnm >= 0.2.1 installed with its pkg-config file (`librfnm.pc`)
- asio headers (`libasio-dev`) — librfnm's public headers include asio

## Build

```sh
cmake -B build -DCMAKE_INSTALL_PREFIX=/usr -DGR_PYTHON_DIR=/usr/lib/python3/dist-packages
cmake --build build -j
ctest --test-dir build --output-on-failure
cmake --build build --target install && ldconfig
```

On Debian-family systems the two `-D` options make the module land in the same prefix
and python path as the distro GNU Radio; with a self-built GNU Radio just match its
`CMAKE_INSTALL_PREFIX` and drop `GR_PYTHON_DIR`. With the RFNM SDK
([github.com/rfnm/sdk](https://github.com/rfnm/sdk)), `./rfnm-sdk build gr-rfnm` builds
it together with a matching librfnm.

## Usage

GRC: the **RFNM Source** block under `[RFNM]`. `examples/rfnm_capture.grc` captures one
second of IQ to `capture.cf32`.

Python:

```python
from gnuradio import rfnm

print(rfnm.source.find())          # discover; do NOT run while another process streams
src = rfnm.source(dev="eth:192.168.1.50", samp_rate=2.4e6, channels=[0],
                  freq=100e6, gain=20)
src.set_freq(751e6)                # per-port control: src.set_freq(f, port)
```

A sample-rate change reclocks the device's baseband processor (a multi-second hard
reset); the block stops and restarts the stream around it — expect a gap. Every other
setter keeps the stream running.

With more than one channel, the GRC-generated variable callbacks drive port 0 only;
control the other ports through the `cmd` message port or the python API.

## Design notes (device rules baked into the block)

- **Apply masks name only fully-configured channels.** The device validates every
  channel in an apply mask; the block applies each of its own channels individually and
  never touches channels it does not own.
- **Killed-session recovery goes through the driver**: at open the block calls
  `rfnm::device::rx_disable_stale_channels()` (librfnm >= 0.2.1), the canonical guarded
  sweep that force-offs any channel a dead client left enabled — stale channels block
  stream creation. Its own channels are additionally staged RF-off with the initial
  configuration.
- **Applies use a 20 s timeout** — a Data Converter Subsystem retune inside an apply is
  a multi-second hard reset of the baseband processor, not a failure.
- **Stream health is judged by the librfnm drop counters only**, never by log lines
  (older librfnm builds log a benign `rx pool timeout` on healthy streams).
- Read timeouts while the stream ramps up after a reclock are normal and return zero
  samples to the scheduler instead of erroring.

The bundled QA is deliberately **local-transport-only**: USB/network discovery claims
interfaces that other processes on a shared machine may be streaming from. Never add a QA
test that probes `usb`/`eth`.

## License

MPL-2.0, see `LICENSE`.
