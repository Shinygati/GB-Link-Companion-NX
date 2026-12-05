# GB-Link Companion NX

**GB-Link Companion** for Nintendo Switch 2 (kaiHEN) and **GB-Link Companion NX** for Nintendo Switch 1 (Atmosphère): play your real Game Boy Advance and Game Boy cartridges in [mGBA](https://github.com/mgba-emu/mgba) with their saves, link games online, and manage your Pokémon, all through a [GB-Link](https://gblink.io) USB adapter plugged straight into the console.

GB-Link Companion for Switch 2 runs mGBA under kaiHEN, and GB-Link Companion NX is the same app for a Switch 1 running Atmosphère homebrew. Both talk to a GB-Link adapter plugged **straight into the console**:
- **Handheld:** the GB-Link in the USB-C port (on a Switch 1, through a USB-C OTG adapter).
- **Docked:** the GB-Link in one of the dock's USB ports.

The Switch 2's USB host service is a different service from the Switch 1's, which is why the usual homebrew USB code was refused there. The Switch 2 version speaks the Switch 2 form of it (as worked out by USB Tool for Switch 2 and nx2-flow) and uses the GB-Link's WebUSB interface, the same one the [GB-Link launcher](https://launcher.gblink.io) web page uses. It writes what happens to `/switch/GB-Link/usb-log.txt`.

Online link needs the internet: the Switch talks to the servers itself.

## Screenshots

| | |
|:---:|:---:|
| ![Main menu](docs/screenshots/main-menu.png) | ![Online link: choose the game](docs/screenshots/online-link.png) |
| Main menu | Online link: GBA games through Celio, Game Boy games through gblink.io |
| ![Online link session: Pokémon with a GBA cartridge](docs/screenshots/celio-session.png) | ![Online link session: Advance Wars 2 from a ROM](docs/screenshots/celio-advance-wars.png) |
| A Pokémon session, linked (GBA cartridge in mGBA) | An Advance Wars 2 session from a ROM, waiting for the other player |
| ![ROM browser](docs/screenshots/rom-browser.png) | ![Settings](docs/screenshots/settings.png) |
| The ROM browser | Settings, with the built-in GB-Link firmware 3.0.0 installer |

The screenshots are the app's own drawing code rendered off the console.

## GB-Link firmware 3.0.0

The app runs only with **GB-Link firmware 3.0.0**, and refuses a GB-Link with any other firmware, older or newer. Firmware 3.0.0 comes with the app (the official release, `gblink.v3.0.0.uf2` from [GB-Link/gblink-firmware](https://github.com/GB-Link/gblink-firmware/releases/tag/v3.0.0), GPL-3.0), so no PC is needed:
- When the app finds a GB-Link with other firmware, it offers to install 3.0.0.
- You can also install it from **Settings → Install GB-Link firmware 3.0.0**.

The app restarts the GB-Link into its bootloader, writes the firmware and restarts it. If the GB-Link doesn't restart into its bootloader by itself, unplug it, hold its **BOOTSEL** button while plugging it back in, and choose **Try again**. The RP2040's bootloader is in ROM, so an install that stops part way only needs doing again.

## Install

Copy the zip's `switch` folder to the root of the microSD card, so `switch/gb-link-companion-switch2.nro` (Switch 2) or `switch/gb-link-companion-nx.nro` (Switch 1) is in place. Open it from the Homebrew Menu, preferably over a game (hold R while starting one) rather than the Album, so it gets the full memory. Plug the GB-Link in and go to **Settings → Test connection**.

If you used the GB-Link Bridge (ESP32) with an earlier version, it isn't needed any more: plug the GB-Link into the Switch 2 instead, and delete `/switch/GB-Link/bridge.txt`.

## What it does

### Play with your GBA cartridge
- The app reads the cartridge's save over GB-Link before the game starts, keeps copies on the microSD card while you play, and writes the save back when you finish. You can also write it back from the pause menu.
- The **whole save** is written every time and read back to check it. A 128 KB Pokémon save that comes back with half a save slot is read again.
- The cartridge's save is backed up before every write. If a write is interrupted, the save on the microSD card is kept, and the next write simply writes the whole save again.
- As on PC, an in-game save goes to the cartridge **right away**, in the background, once the game has finished saving. The game keeps running, and the GBA's buttons pause for those few seconds. To write only when you stop playing instead, change **Settings → Write saves to the cartridge**.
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

**ROM hacks:** a hack built from pret's decomp (pokeemerald, pokefirered or pokeruby) works too. Put its `.sym` file beside the ROM, either with the same name (`Pokemon Emerald.gba` + `Pokemon Emerald.sym`) or as `pokeemerald.sym`. The status screens then find the hack's data from the symbols. If a Pokémon game still isn't recognised, the app says why when the game starts, and the GBA stays a controller.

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


## Online link (Celio)

**Online link** in the main menu links GBA games with players anywhere, through Celio, the server [celi0.link](https://celi0.link) uses:
- **Pokémon** Ruby, Sapphire, Emerald, FireRed and LeafGreen: trades, battles and record mixing.
- **Advance Wars** and **Advance Wars 2**: Link Mode battles.
- **Other GBA games** that link by cable in multiplayer mode. These may not work.

Choose the game, then how you'll play. Players on real GBAs and players on ROMs can be in the same session.
- **GBA cartridge:** choose the cartridge game's .gba ROM and switch the GBA on holding START + SELECT, like Play GBA cart. Once everyone's in the session, the game starts by itself in mGBA with the cartridge's save, linked through Celio, and saves go back to the cartridge.
- **ROM here in mGBA:** no GB-Link or GBA needed. The Switch connects to Celio itself and emulates the GB-Link on mGBA's link port. Choose the ROM and create or join the session: the game starts by itself once everyone's in. If you close it, you can stay in the session and press A to start it again.

**Create a session** shows a number to give the other players. **Join a session** asks for theirs. Once everyone is in, the link starts. In Pokémon, go upstairs in a Pokémon Center and talk to the clerk.

## Online link: Game Boy and Game Boy Color games

The same **Online link** menu lists these games under **Game Boy**. They link through [gblink.io](https://gblink.io)'s game servers, so you can play people using the gblink.io pages in a browser too:
- **Tetris**: Tetris, Tetris 2, Tetris Blast, Tetris DX, Tetris Attack and Tetris Plus (Tetrilink).
- **Yoshi**: Yoshi and Yoshi's Cookie (Yoshilink).
- **Dr. Mario**.
- **Pokémon TCG**: Pokémon Trading Card Game and Pokémon Card GB2 duels.
- **Pokémon Red, Blue, Yellow, Gold, Silver, Crystal**: trades, the trade pool, battles and the Time Capsule (PokemonGB Online, built on PokemonGB_Online_Trades).
- **Pokémon Ruby, Sapphire, Emerald, FireRed, LeafGreen**: trades and the trade pool through PokemonGB Online. These need a real GBA.

For each game, the app runs that game's own gblink.io web client in a built-in JavaScript engine (QuickJS-ng). The link protocols, the server messages and the timing are the pages' own.
- **Real Game Boy:** the cartridge is in a Game Boy, with its link cable in the GB-Link. The session screen lists the choices the page would show (music, start, next round...); use the D-pad and A.
- **ROM here in mGBA:** choose the ROM, and the game starts with an emulated GB-Link (firmware 3.0) on its link port. The session shows beside the game: **L** steps through the choices and **R** presses one. Closing the game ends the session.

Choose **Find a match**, **Create a lobby** (you get a code to give a friend) or **Join a lobby** (enter theirs). Pokémon uses a room number of up to 5 digits that both players enter instead. If something goes wrong, `switch/GB-Link/online-log.txt` on the microSD card has the scripts' errors.

## Not in this version
- Writing games to GBA or Game Boy flash/repro carts. The PC app's flash-cart support depends on FlashGBX's chip profiles and detection, and couldn't be tested here, so it wasn't ported blind.
- Wonder Cards (left out on purpose).
- The second screen's place pictures and region-map artwork (the map is drawn as a grid), and status screens for French, Italian, Spanish and Japanese games.

## Status
This build was cross-compiled with devkitA64 and ounce-devkit 20261115b (libounce d1718bb); GB-Link Companion NX with devkitA64 and libnx. The GB-Link over USB has been run on a Switch 2; the firmware installer hasn't been run on a console yet. The Gen 3 save and `.pk3` code, the Gen 1/2 save code, and the RNG maths were checked with host tests. The Game Boy online clients were run on a PC build of the same engine against the real gblink.io servers (lobbies, matchmaking, rooms, and a 2-player Tetris game with stand-in Game Boys), but not with a real Game Boy or ROM linked.

## Building

Both versions build from this one tree.

**GB-Link Companion NX (Switch 1):** install devkitPro with libnx and the Switch portlibs, set `DEVKITPRO`, put `$DEVKITPRO/tools/bin` on `PATH`, and run `bash src/platform/switch/build-switch1.sh`. The output is `build-switch1/switch/mgba.nro`.

**GB-Link Companion (Switch 2):** install ounce-devkit from the kaiHEN developers (as `libounce` in your devkitPro tree) and devkitPro, set `DEVKITPRO`, put `$DEVKITPRO/tools/bin` on `PATH`, and run `bash src/platform/switch/build-hen.sh`. The output is `build-hen/switch/mgba.nro`.

Where things are:
- `src/platform/switch/gblink-*.c`: GB-Link Companion itself (menus, cartridge saves, Pokémon Bank, status screens, online link, USB, firmware installer).
- `src/platform/switch/gblink-assets/`: files bundled into the app (the GBA helper, Cart Doctor programs, the gblink.io web clients, GB-Link firmware 3.0.0).
- `gba-helper/`: source of the GBA helper program that's sent to the GBA by multiboot (built from Burn2Slot for GB-Link).
- Everything else is [mGBA](https://github.com/mgba-emu/mgba) 0.10.5 with the [Switch 2 port by wowilookgood](https://github.com/wowilookgood/mgba/tree/switch2); its original README is in `docs/mgba/`.

## License

GB-Link Companion is licensed under the **GNU General Public License v3.0** (see [LICENSE](LICENSE)).

It's built on mGBA, whose files keep their own **Mozilla Public License 2.0** notices ([LICENSES/mGBA-MPL-2.0.txt](LICENSES/mGBA-MPL-2.0.txt)); MPL-2.0 allows them to be combined into this GPL-3.0 work. Other bundled components keep their own licenses, listed in [CREDITS.md](CREDITS.md) with the texts in [LICENSES/](LICENSES).

## Credits

GB-Link Companion is made by **Shinygati**, with thanks to everyone whose work it builds on: the [GB-Link](https://gblink.io) team (**Ashton**, **Starlarkus**, **Raf**, **Lorenzooone** and **Essometer**) and the [GB-Link firmware](https://github.com/GB-Link/gblink-firmware), the [Celio-Link](https://celi0.link) and [gblink.io](https://gblink.io) projects, **endrift** and the [mGBA](https://github.com/mgba-emu/mgba) contributors, **wowilookgood** ([mGBA for Switch 2](https://github.com/wowilookgood/mgba/tree/switch2)), **vrodin** (Burn2Slot), **kwsch** and the PKHeX contributors, the pret contributors, the kaiHEN and devkitPro developers, and more. See [CREDITS.md](CREDITS.md) for the full list.

GB-Link Companion isn't affiliated with or endorsed by Nintendo, The Pokémon Company, Game Freak, Intelligent Systems or the GB-Link project. Game names and trademarks belong to their owners.
