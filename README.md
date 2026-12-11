# Oracle of Ages: dual-screen player for 3DS

Top screen = the game. Bottom screen = hearts, rupees, A/B items (tap to press),
inventory, a 16x16 overworld map that fills in as you explore, and MENU / MAP /
VIEW / DBG buttons. It is a homebrew `.3dsx` that wraps the SameBoy core and
reads the game's RAM; it is NOT a patch of the Virtual Console version.

STATUS: written but never compiled or run. Expect to fix small build errors.

## Build
1. Install devkitPro with the `3ds-dev` group (devkitARM, libctru, citro2d).
2. `git clone https://github.com/LIJI32/SameBoy sameboy` in this folder.
3. `make`  ->  `oracle_dual.3dsx`
   - If SameBoy rejects a `-DGB_DISABLE_*` flag or a callback signature differs
     in your version, adjust the Makefile / `source/emu_sameboy.c`.

## Install
Copy `oracle_dual.3dsx` to `sdmc:/3ds/`, and put these in `sdmc:/3ds/oracle-dual/`:
- your own Oracle of Ages ROM as a `.gbc` (extracting it from the VC install is a
  separate step I haven't verified)
- `cgb_boot.bin`: a CGB boot ROM built/shipped with SameBoy
Saves are written next to the ROM as `<name>.sav` (autosave every minute + on exit).
Audio needs `dspfirm.cdc` (dump it with DSP1); without it the game runs silent.

## Controls
D-pad/Circle Pad, A, B, START, SELECT as on the console. R cycles view modes.
Hold L to fast-forward. Touch the A/B boxes to press those buttons.

## First thing to check
The RAM addresses in `source/ages_ram.h` are from memory and unverified. Tap DBG
on the bottom screen and compare hearts, rupees and items with the top screen;
fix any wrong address using `include/wram.s` in oracles-disasm. If the game
image is upside-down, remove the `TEX_H - 1 - y` flip in `upload_frame()`.

## Performance
SameBoy is accurate but heavy. Expect it to run well on New 3DS and possibly
slow on Old 3DS; `emu.h` is a small interface so another core can replace it.

## Build in the cloud (no PC needed)
1. Create a GitHub repo and upload this folder's contents. On a phone, make the
   workflow with "Add file > Create new file" and the name
   `.github/workflows/build.yml` (the website's uploader skips hidden folders).
2. Open the Actions tab; the build runs on every push, or press "Run workflow".
3. When it's green, open the run and download the `oracle_dual` artifact.
If it fails, open the failed step and copy the error text.
SameBoy is cloned from its latest master; if a newer SameBoy breaks the build,
pin it by adding `--branch <tag>` to the clone command in `build.yml`.
