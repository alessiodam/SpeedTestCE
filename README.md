# SpeedTestCE

SpeedTestCE is a network speed test for the TI-84 Plus CE. It runs on [lwIP-CE](https://github.com/cagscalclabs/lwip-ce) and its interface is built with [CEUI](https://github.com/alessiodam/CEUI).

## What it does

1. Gets the list of Speedtest servers over HTTP.
2. Pings the first few servers and picks the one that answers fastest.
3. Measures ping and jitter, then download and upload speed, for 10 seconds each.

A log at the bottom of the screen shows every step, so you can see where it stops when something goes wrong.

## Install

Get SpeedTestCE from [CEagle](https://ceagle.cc) on its [project page](https://ceagle.cc/p/speedtest). It needs lwIP-CE installed on the calculator, and a network connection that lwIP-CE supports.

## Usage

| Key | During a test | After a test |
| --- | --- | --- |
| `[clear]` or `[graph]` | Cancel | Quit |
| `[enter]` | | Run again |
| Arrows | Scroll the log | Scroll the log |

## Build

You need the [CE C toolchain](https://github.com/CE-Programming/toolchain), with the lwIP-CE library and headers installed into it: `lwip.lib` in `CEdev/lib/libload`, and the headers in `CEdev/include`. Both come in `lwip.zip` on the [lwIP-CE releases page](https://github.com/cagscalclabs/lwip-ce/releases).

```sh
git clone --recursive https://github.com/alessiodam/SpeedTestCE
cd SpeedTestCE
make
```

The program ends up in `bin/SPEEDTST.8xp`.

## Tests

`tests/speedtest.test.lua` runs a full speed test in [CEbox](https://github.com/alessiodam/CEbox), once over the emulated USB Ethernet adapter and once over the emulated lwIP-CE Wi-Fi bridge. `tests/server.py` stands in for the internet: it answers DNS on port 53 with the CEbox host address, serves the server list on port 80 and runs a speed test server on port 8080, all on 127.0.0.1. The test sends DNS to it with the alias `10.0.2.3=127.0.0.1` and checks that the program ends with `Done.`, the local server and plausible ping, download and upload results.

To run it, unzip `lwip.zip` from the lwIP-CE release and `clibs_separately_in_zip.zip` from the [CE libraries release](https://github.com/CE-Programming/libraries/releases), then:

```sh
make
tests/stage.sh path/to/lwip path/to/clibs
python3 tests/server.py &
cebox test tests --rom path/to/rom.rom --timeout 600
```

The server needs ports 53 and 80, so run it as root, after `sudo sysctl -w net.ipv4.ip_unprivileged_port_start=53`, or inside `unshare -rn` together with `cebox` after `ip link set lo up`. CI runs both devices on every push and pull request, and a release is only published when they pass.
