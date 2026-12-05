# Credits and third-party notices

GB-Link Companion for Switch 2 and GB-Link Companion NX (Switch 1) are made by **Shinygati** and licensed under the GNU General Public License v3.0 ([LICENSE](LICENSE)). They build on the work of many people. Thank you all.

Attribution here describes where things come from; it doesn't mean any of these people or projects endorse this app. Each component keeps its own license, and the full texts are in [LICENSES/](LICENSES).

## GB-Link

| Project / people | What it gives this app | License |
| --- | --- | --- |
| [GB-Link](https://gblink.io): the GB-Link team: **Ashton**, **Starlarkus**, **Raf**, **Lorenzooone** and **Essometer** | The GB-Link USB adapter, its protocol, and the launcher and tools this app is built around | — |
| [GB-Link firmware](https://github.com/GB-Link/gblink-firmware): the GB-Link and Celio-Link firmware contributors | Firmware 3.0.0, bundled unchanged (`gblink.v3.0.0.uf2`, tag v3.0.0, commit `0ffbcd5`) and installed by the app; its USB and link protocols | GPL-3.0 ([text](LICENSES/GB-Link-Firmware-GPL-3.0.txt)) |
| [Celio-Link](https://celi0.link) (celi0.link): the Celio-Link project | The Celio online link server and session protocol used for GBA online link | — |
| [GB-Link Cart Doctor](https://github.com/GB-Link/gb-cart-doctor-web): the GB-Link team and contributors | Game Boy / Game Boy Color cartridge code and the GBA programs for it (`gblink-assets/cartdoctor/`); it credits **FIX94**'s GBA Link Cable Dumper in its lineage | GPL-3.0 ([text](LICENSES/GB-Link-Cart-Doctor-GPL-3.0.txt)) |
| [GB-Link Multiboot](https://github.com/GB-Link/gba-multiboot-web): the GB-Link team | Reference for sending programs to a GBA by multiboot | GPL-3.0 |
| gblink.io's online games: **Tetrilink**, **Yoshilink**, **Dr. Mario**, **Pokémon TCG** and **PokemonGB Online** (built on **Lorenzooone**'s [PokemonGB_Online_Trades](https://github.com/Lorenzooone/PokemonGB_Online_Trades)) | Their web clients run unchanged inside the app (`gblink-assets/gbonline/`), apart from the React parts of the Dr. Mario and TCG bundles; the emulated GB-Link for ROMs follows the pages' own emulated adapter | Copyright stays with their authors |

## Emulator and platform

| Project / people | What it gives this app | License |
| --- | --- | --- |
| [mGBA](https://github.com/mgba-emu/mgba): **Jeffrey Pfau (endrift)** and contributors | The emulator the whole app is built on (0.10.5) | MPL-2.0 ([text](LICENSES/mGBA-MPL-2.0.txt)); mGBA's own third-party code in `src/third-party/` keeps its notices |
| [mGBA for Switch 2](https://github.com/wowilookgood/mgba/tree/switch2): **wowilookgood** | The Switch 2 port of mGBA this tree started from | MPL-2.0 |
| [kaiHEN](https://github.com/ouncebrew/kaihen) and ounce-devkit / libounce: **ouncebrew** (kurumuz) and contributors | The Switch 2 homebrew environment and the devkit the Switch 2 version is built with | See their projects |
| [devkitPro](https://devkitpro.org), [libnx](https://github.com/switchbrew/libnx) and [Switchbrew](https://switchbrew.org): the devkitPro and switchbrew teams | The toolchain, the Switch 1 library, and the documentation of the Switch's services | See their projects |
| [USB Tool for Switch 2](https://github.com/ignotusbucius/usbtool-ns2): **ignotusbucius**, and [nx2-flow](https://github.com/Olmectron/nx2-flow): **Olmectron** | Their notes on the Switch 2's `usb:hs` service, which the Switch 2 USB code follows (the code is written anew) | GPL-2.0-or-later (nx2-flow); see their projects |
| Raspberry Pi: the RP2040 datasheet, [picotool](https://github.com/raspberrypi/picotool) and the Pico SDK | The PICOBOOT protocol the firmware installer speaks to the RP2040's boot ROM | BSD-3-Clause (picotool, Pico SDK) |

## Libraries and fonts

| Project / people | What it gives this app | License |
| --- | --- | --- |
| [QuickJS-ng](https://github.com/quickjs-ng/quickjs): **Fabrice Bellard**, **Charlie Gordon** and the quickjs-ng contributors | The JavaScript engine that runs the gblink.io web clients | MIT ([text](LICENSES/QuickJS-MIT.txt)) |
| [cJSON](https://github.com/DaveGamble/cJSON): **Dave Gamble** and contributors | JSON for the online link | MIT |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) (devkitPro portlibs) | TLS for the online servers | Apache-2.0 |
| Mozilla's CA certificate bundle | Checking the online servers' certificates | MPL-2.0 |
| [Inter](https://rsms.me/inter/): **Rasmus Andersson** | The app's font | SIL OFL 1.1 ([text](LICENSES/Inter-OFL-1.1.txt)) |

## The GBA helper (`gba-helper/`)

| Project / people | What it gives this app | License |
| --- | --- | --- |
| [Burn2Slot](https://github.com/vrodin/Burn2Slot): **vrodin** | The foundation of the GBA helper's cartridge, flash and link code | MIT ([text](LICENSES/Burn2Slot.txt)) |
| **DejaVu Sans Mono**: the DejaVu contributors and **Bitstream** | The helper's 8×12 font | [Text](LICENSES/DejaVu.txt) |
| [Spleen](https://github.com/fcambus/spleen): **Frederic Cambus** | The helper's small font | BSD-2-Clause ([text](LICENSES/Spleen.txt)) |
| [Misaki](https://littlelimit.net/misaki.htm): **Num Kadoma** | The helper's kana | [Text](LICENSES/Misaki.txt) |

## Pokémon features

| Project / people | What it gives this app | License |
| --- | --- | --- |
| [PKHeX](https://github.com/kwsch/PKHeX): **kwsch** and contributors | Generation 1/2 save code (ported), the `.pk3`/`.pk1`/`.pk2` formats and PKHeX's met-location names | GPL-3.0 |
| [pret](https://github.com/pret): the pokeemerald, pokefirered and pokeruby contributors | The decompilations the save, status-screen and ROM-hack (`.sym`) support are based on | See each project |
| [gen3-poke-multiplayer](https://github.com/Wired-Ariel/gen3-poke-multiplayer): **Wired-Ariel** | Multiboot reference work behind the original GB-Link Companion | See the project |

## And

- The original [GB-Link Companion](https://github.com/Shinygati/GB-Link-Companion) for PC, whose features this app ports. Its README and credits are kept in [docs/GB-Link-Companion-PC-README.md](docs/GB-Link-Companion-PC-README.md).
- Everyone who tested GB-Link Companion and reported what went wrong.

Nintendo Switch, Game Boy, Game Boy Advance, Pokémon, Advance Wars, Tetris, Dr. Mario and Yoshi are trademarks of their owners. GB-Link Companion isn't affiliated with or endorsed by Nintendo, The Pokémon Company, Game Freak, Intelligent Systems or the GB-Link project, and comes with no games or game data.
