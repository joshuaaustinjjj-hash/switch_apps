# Snake for Nintendo Switch

A homebrew Snake game (.nro) built with libnx.

## Controls
- D-pad or left stick: steer
- A: start / play again
- Minus (-): pause
- Plus (+): quit to the Homebrew Menu

The best score is saved to `sdmc:/switch/snake/highscore.txt`.

## Build (Mac)
1. Install devkitPro: download the macOS installer pkg from
   https://github.com/devkitPro/pacman/releases, then run
   `sudo dkp-pacman -S switch-dev`
2. Open a new terminal (so `DEVKITPRO` is set), go into this folder and run `make`
3. Copy `snake.nro` to `/switch/` on your Switch's SD card and launch it from the Homebrew Menu.
