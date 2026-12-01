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
