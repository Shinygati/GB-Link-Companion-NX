# GB-Link Companion for Switch 2 — 0.4.0 alpha

GB-Link Companion for Switch 2 runs mGBA under kaiHEN and talks to a GB-Link adapter plugged straight into the Switch 2 over USB. You no longer need the PC relay, a network or a Windows app.

## Install

On system 20.0.0 the Switch 2's USB host service refuses a game's process, and kaiHEN runs homebrew inside a game. So the USB connection is handled by a small **kaiHEN plugin**, `gblink-usb.nso`, which kaiHEN starts as its own process. The app talks to the plugin through kaiHEN.

1. Copy the zip's `switch` and `kaihen` folders to the root of the microSD card. That puts `switch/gb-link-companion-switch2.nro` and `kaihen/plugins/gblink-usb.nso` in place.
2. Restart the Switch and start kaiHEN again: plugins are only loaded when kaiHEN starts. `/kaihen/plugin-status.txt` says whether `gblink-usb` started.
3. Plug the GB-Link into the Switch 2's USB-C port (or the dock), open the app, and go to **Settings → Test connection**.

If it fails, **Settings → USB diagnostics** says which step failed, and **View USB log** shows `/switch/GB-Link/usb-plugin-log.txt`.

If kaiHEN itself stops starting after you add the plugin, delete `/kaihen/plugins/gblink-usb.nso` from the microSD card on a PC.

You no longer need `GB-Link Relay.exe` or `/switch/GB-Link/relay.txt`.

## What it does

### Play with your GBA cartridge
- The app reads the cartridge's save over GB-Link before the game starts, keeps copies on the microSD card while you play, and writes the save back when you finish. You can also write it back from the pause menu.
- The **whole save** is written every time and read back to check it. A 128 KB Pokémon save that comes back with half a save slot is read again.
- The cartridge's save is backed up before every write. If a write is interrupted, the save on the microSD card is kept, and the next write simply writes the whole save again.
- The GBA can be switched off while you play. When it's time to save, the app asks you to switch it back on, and offers **Try again** if writing fails.

### The GBA as a controller
While you play, the GBA's buttons control the game in mGBA, alongside the Switch controllers. You can turn this off in **Settings → GBA as controller**.

### The GBA as a second screen (Pokémon Ruby, Sapphire, Emerald, FireRed, LeafGreen)
Hold **SELECT on its own** on the GBA for its menu:
- **RNG state:** the current and initial seed, advances, and the next shiny frame with its nature and IVs.
- **Wild Pokémon:** species, nature, ability, IVs, HP and status, the frame it was made on, and catch chances for each ball, all with its sprite. In the Safari Zone it shows Safari Ball and flee chances, plus Rock/Bait (FireRed/LeafGreen) or Pokéblock counts.
- **Trainer's team:** the whole team, including Pokémon not sent out yet, with party icons.
- **Map location:** the region map with your position, trainers and hidden items still left in each place, and where the roaming Pokémon is. Press A to move a cursor from place to place.
- **Encounter tracker:** START turns counting on and off, and A sets the count.

On any of these screens, holding SELECT on its own lets the GBA's buttons play the game too. English games (every revision) are supported, plus German Ruby/Sapphire and the pokeemerald/pokefirered QoL builds.

**Settings → Pokémon Enhancements → Emerald seed fix** gives unmodified retail Emerald a random starting seed. It checks the ROM's CRC first, so it never touches a ROM hack.

### Game Boy and Game Boy Color games
Choose **Play a Game Boy / Color cartridge** and pick the `.gb` or `.gbc` ROM.
1. The app asks you to switch the GBA off, take the cartridge out, and switch the GBA on again with no cartridge in.
2. It then sends a program that turns the GBA into a Game Boy Color, and asks you to push the cartridge in.
3. The save is copied into mGBA. When you save the game, it is written back to the cartridge and checked.

The GBA can't be a controller for these games, because it is busy being a Game Boy Color.

### Pokémon Bank (Emerald, FireRed, LeafGreen)
- **Open the bank** works without a cartridge. **Load from cartridge** reads one over GB-Link. **Open a save file** opens a `.sav` from a flash cart's SD card or from an emulator.
- **Controls:**
  - **A:** pick up and put down (one Pokémon onto another swaps them).
  - **L/R:** turn the box on the side the cursor is on. **ZL/ZR:** turn both sides at once, so the boxes stay lined up.
  - **Y:** change mode between Move, Move Multi and Release.
  - **X:** show the full summary in Move mode, move the marked Pokémon in Move Multi, or release them in Release. Moving clears the marks.
  - **+:** save. **−:** undo everything since the last save.
- The summary shows level, nature, ability, IVs, EVs, Hidden Power, moves, held item, OT and IDs, where and how it was met (with PKHeX's place names), ball, language, Pokérus and ribbons.
- The bank is kept at `/switch/GB-Link/Pokemon Bank/Boxes/Box 01 - BANK 1/Slot 05 - NAME - PID.pk3`. These are PKHeX-compatible decrypted `.pk3` files, so PKHeX `.pk3` files can be dropped in. `Backups/` keeps a dated copy of the boxes from before each save (the last 30).
- **Saving:** a note of the change is kept first. Then the cartridge's save is backed up, written in the other save slot as the game itself does, and read back. Only then is the bank updated. If anything stops part way, the next time that cartridge is loaded the bank is matched to what's on it, so no Pokémon are lost.
- **Names and box icons** come from your own game. The app first looks for an Emerald, FireRed or LeafGreen ROM on the microSD card; if there isn't one, it reads them from the cartridge (English games). They are kept in the bank's folder afterwards.

### Game Boy Pokémon Bank (Red, Blue, Yellow, Gold, Silver, Crystal)
- It works like the GBA bank, with boxes of 20 and `.pk1`/`.pk2` files in `/switch/GB-Link/Pokemon Bank GB/Boxes`.
- Moving between generations follows the Time Capsule's rules. A Gold, Silver or Crystal Pokémon can go to Red, Blue or Yellow only if it is one of the first 151, isn't an Egg, and knows only generation 1 moves; its held item becomes a catch rate.
- Japanese, Korean and international Pokémon stay with games of their own kind, and Japanese/Korean names show as (JP)/(KO).
- A flash cart showing its own menu (such as the EZ-Flash Junior) has its save memory read and written directly.

### Cartridge tools
- Back up a GBA game and save, or only the save, and write a `.sav` to a GBA cartridge.
- Do the same for Game Boy / Color cartridges.
- Backups go to `/switch/GB-Link/backups/`, and a cartridge's save is always backed up before anything is written to it.

## Not in this version
- Writing games to GBA or Game Boy flash/repro carts. The PC app's flash-cart support depends on FlashGBX's chip profiles and detection, and couldn't be tested here, so it wasn't ported blind.
- Wonder Cards (left out on purpose).
- The second screen's place pictures and region-map artwork (the map is drawn as a grid), and status screens for French, Italian, Spanish and Japanese games.

## Status
This build was cross-compiled with devkitA64 and ounce-devkit 20261115b (libounce d1718bb). It has not been run on a Switch 2 yet. The Gen 3 save and `.pk3` code, the Gen 1/2 save code, and the RNG maths were checked with host tests.

## Source and build
- Base: [wowilookgood/mgba, switch2](https://github.com/wowilookgood/mgba/tree/switch2)
- Features ported from [Shinygati/GB-Link-Companion](https://github.com/Shinygati/GB-Link-Companion)
- The gblink-usb plugin is built with the ounce-devkit's kaiHEN plugin runtime
- Game Boy cartridge code from [GB-Link Cart Doctor](https://github.com/GB-Link/gb-cart-doctor-web) (GPL-3.0)
- Generation 1/2 save code ported from [PKHeX](https://github.com/kwsch/PKHeX) (GPL-3.0)

The GB-Link Companion additions are GPL-3.0-only, and mGBA keeps its MPL-2.0 notices. Credits to the GB-Link team (Cashton) and vrodin (Burn2Slot).

To build, install ounce-devkit and devkitPro, set `DEVKITPRO`, put `$DEVKITPRO/tools/bin` on `PATH`, and run `bash src/platform/switch/build-hen.sh`. The output is `build-hen/switch/mgba.nro`. The plugin builds with `make` in `gblink-usb-plugin/` (output `gblink-usb.nso`).
