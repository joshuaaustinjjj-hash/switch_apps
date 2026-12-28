# Internet Speed Test for Nintendo Switch

A homebrew speed test (.nro) that measures ping, jitter, download and upload
using Cloudflare's speed test servers (speed.cloudflare.com).

## Controls
- A: start test
- B: cancel a running test
- Plus (+): quit to the Homebrew Menu

Every result is added to `sdmc:/switch/speedtest/results.txt`.

## Build (Mac)
1. devkitPro must be installed (same as for Snake), plus the curl library:
   `sudo dkp-pacman -S switch-dev switch-curl`
2. Open a new terminal in this folder and run `make`
3. Copy `speedtest.nro` to `/switch/` on the SD card and launch it from the Homebrew Menu.

Note: launch the Homebrew Menu by holding R while opening a game (title
override mode), not from the Album. Album mode has very little memory and
networking may fail there.
