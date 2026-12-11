# Oracle of Ages: dual-screen player for 3DS

Top screen = the game. Bottom screen = hearts, rupees, A/B items (tap to press),
inventory, a 16x16 overworld map that fills in as you explore, and MENU / MAP /
VIEW / DBG buttons. It is a homebrew `.3dsx` that wraps the gnuboy core and
reads the game's RAM; it is NOT a patch of the Virtual Console version.

STATUS: runs on a New 3DS. The core was switched from SameBoy to gnuboy because
SameBoy was too slow (~43 ms/frame measured; 16.7 ms is needed for 60 fps).

## Build
1. Install devkitPro with the `3ds-dev` group (devkitARM, libctru, citro2d).
2. `make`  ->  `oracle_dual.3dsx`
   (The gnuboy core is already included in `gnuboy/`; nothing to download.)

## Install
Copy `oracle_dual.3dsx` to `sdmc:/3ds/`, and put these in `sdmc:/3ds/oracle-dual/`:
- your own Oracle of Ages ROM as a `.gbc` (extracting it from the VC install is a
  separate step I haven't verified)
(No boot ROM is needed with gnuboy.)
Saves are written next to the ROM as `<name>.sav` (autosave every minute + on exit).
Audio needs `dspfirm.cdc` (dump it with DSP1); without it the game runs silent.

## Controls
D-pad/Circle Pad, A, B, START, SELECT as on the console. R cycles view modes.
Hold L to fast-forward. Touch the A/B boxes to press those buttons.

## First thing to check
The RAM addresses in `source/ages_ram.h` are from memory and unverified. Tap DBG
on the bottom screen and compare hearts, rupees and items with the top screen;
fix any wrong address using `include/wram.s` in oracles-disasm.

## Performance
gnuboy is a small, fast core (it was written for slow hardware). The old SameBoy
backend is kept in `source/emu_sameboy.c` but is no longer built. `emu.h` is a
small interface, so cores can be swapped by writing another `emu_*.c` file.

## Licenses
`gnuboy/` is gnuboy 1.0.3 (rofl0r's maintained fork), GPL v2, see `gnuboy/COPYING`.
This project is therefore also distributed under the GPL v2.

## Build in the cloud (no PC needed)
1. Create a GitHub repo and upload this folder's contents. On a phone, make the
   workflow with "Add file > Create new file" and the name
   `.github/workflows/build.yml` (the website's uploader skips hidden folders).
2. Open the Actions tab; the build runs on every push, or press "Run workflow".
3. When it's green, open the run and download the `oracle_dual` artifact.
If it fails, open the failed step and copy the error text.
