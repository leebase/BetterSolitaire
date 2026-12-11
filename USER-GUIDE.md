# BetterSolitaire User Guide

Welcome to **BetterSolitaire** — a fast, ad-free desktop collection of all **91 GNOME AisleRiot solitaire games**, running natively on **The Lunduke Computer Operating System (Devuan Linux)**, **macOS**, and **Windows**.

---

## 1. Installation & Launching

### The Lunduke Computer Operating System / Devuan Linux (`x86_64`)
BetterSolitaire's Linux edition is crafted specifically for **The Lunduke Computer Operating System** and Devuan Linux (Chimaera, Daedalus, Excalibur, or any `x86_64` Linux with `glibc >= 2.31` and `libsdl2-2.0-0 >= 2.0.14`) — featuring an authentic 1990s beveled-chrome interface, built-in 8×16 IBM VGA bitmap font, and **zero** `systemd`, GTK, GNOME, D-Bus, or Guile dependencies. *(Unofficial community build; not affiliated with or officially endorsed by The Lunduke Journal.)*

#### Portable Tarball (no compiler required)
1. Ensure the base SDL2 runtime package is installed:
   ```bash
   sudo apt install libsdl2-2.0-0
   ```
2. Extract and run from any directory:
   ```bash
   tar -xzf BetterSolitaire-linux-x86_64.tar.gz
   ./BetterSolitaire/BetterSolitaire
   ```
3. *(Optional)* Add a desktop menu launcher (assuming extraction to `/opt/BetterSolitaire`):
   ```bash
   mkdir -p ~/.local/share/applications ~/.local/share/icons/hicolor/256x256/apps
   cp /opt/BetterSolitaire/BetterSolitaire.png ~/.local/share/icons/hicolor/256x256/apps/bettersolitaire.png
   sed 's|^Exec=.*|Exec=/opt/BetterSolitaire/BetterSolitaire|; s|^Icon=.*|Icon=/opt/BetterSolitaire/BetterSolitaire.png|' \
     /opt/BetterSolitaire/BetterSolitaire.desktop > ~/.local/share/applications/BetterSolitaire.desktop
   ```

#### Building Natively from Source on Lunduke OS / Devuan
```bash
sudo apt install build-essential libsdl2-dev
# Optional (only if regenerating deck PNGs from SVGs on a clean git clone):
sudo apt install python3 librsvg2-bin

make linux-native
./build/linux_native/BetterSolitaire
```

### macOS (Apple Silicon `arm64`)
Build the self-contained bundle and open it:
```bash
make app
open build/BetterSolitaire.app
```
You can drag `build/BetterSolitaire.app` into `/Applications` if you want it permanently installed. It has zero third-party dylib dependencies.

### Windows (`x86_64`)
Extract `BetterSolitaire-win64.zip` anywhere (for example `C:\Games\BetterSolitaire\`) and double-click **`BetterSolitaire.exe`**. No installer, runtime redistributable, or administrator privileges are required.

---

## 2. Playing Games & Controls

### Mouse Controls
- **Click:** Deal from stock, turn over a face-down card, select/pair cards (in pairing games such as Treize/Pyramid), or click a destination pile.
- **Double-Click:** Smart auto-move (for example, sending a playable card straight to a foundation pile where supported by the game's rules).
- **Drag & Drop:** Pick up a single card or a legal movable stack and drag it onto a valid destination pile. Dragging continues smoothly even if your pointer briefly leaves the board area; releasing over an invalid pile snaps cards cleanly back.

### Full Keyboard Navigation
You can play every game entirely from the keyboard:

| Key | Action |
|---|---|
| `Arrow Keys` (`←` `→` `↑` `↓`) | Move the focus highlight across piles and stacked cards |
| `Space` | Pick up the focused card/stack, or drop the carried stack onto the focused pile (also supports same-pile pairing in games like **Treize**) |
| `Enter` / `Return` | Click the focused slot (e.g., deal from stock or flip a card) |
| `Shift + Enter` | Double-click the focused slot (auto-move to foundation) |
| `Esc` | Cancel current pickup/drag, close an open menu/dialog, or clear focus |

### Application Shortcuts

| Action | Linux / Windows | macOS |
|---|---|---|
| New Deal | `Ctrl+N` | `Cmd+N` |
| Restart Current Deal | `Ctrl+R` | `Cmd+R` |
| New Seeded Deal | `Ctrl+Shift+N` | `Cmd+Shift+N` |
| Select Game (91-Game Picker) | `Ctrl+G` | `Cmd+G` |
| Toggle Favorite for Current Game | `Ctrl+Shift+F` | `Cmd+Shift+F` |
| Statistics | `Ctrl+I` | `Cmd+I` |
| Deal (in deal-enabled games) | `Ctrl+D` | `Cmd+D` |
| Undo | `Ctrl+Z` | `Cmd+Z` |
| Redo | `Ctrl+Y` or `Ctrl+Shift+Z` | `Cmd+Shift+Z` |
| Hint | `Ctrl+H` | `Cmd+H` |
| Quit | `Ctrl+Q` / `Alt+F4` | `Cmd+Q` |

---

## 3. Choosing Games, Favorites & Seeded Deals

### 91-Game Picker (`Ctrl+G` / `Cmd+G`)
BetterSolitaire includes all **91 playable GNOME AisleRiot games** — including **Klondike**, **FreeCell**, **Spider**, **Spider Three Decks**, **Yukon**, **Canfield**, **Forty Thieves**, **Golf**, **TriPeaks / Triple Peaks**, **Treize**, **Fourteen**, **Baker's Game**, **Seahaven**, **Freecell**, **Scorpion**, **Osmosis**, **Gaps**, **Athena**, **Ten Across**, **Wall**, and dozens more.

Inside **Select Game**:
- Filter with the **All (91)**, **Flagships**, **Favorites**, and **Recent** tabs.
- Type into the **Search** box to filter instantly by name or game ID (use `Tab` / `Shift+Tab`, arrow keys, `Enter` to play, `Esc` to cancel).
- Click **Fav** on the toolbar (or press `Ctrl+Shift+F` / `Cmd+Shift+F`) to star your regular games.

### Per-Game Rules Options
Many games offer official AisleRiot rule variations under the **`Options`** menu — for example:
- **Klondike:** Three-card deals, Single-card deals, No redeals, Deal Three
- **Spider:** One Suit, Two Suits, Four Suits
- **Canfield / Yukon / Golf / etc.:** Game-specific toggles and radio groups loaded dynamically from each game's `.scm` definition.

### Deterministic Seeded Deals (`Ctrl+Shift+N` / `Cmd+Shift+N`)
Every deal is driven by a portable **64-bit SplitMix64 seed** displayed in the status bar (`Seed #...`). You can enter any integer seed (for example `1`, `42`, or a friend's 64-bit seed) to replay the **exact same shuffle** on Linux, macOS, and Windows.

---

## 4. Card Decks, Felt Themes & Sound

Open the **`View`** menu to customize your table:

### 7 Uniform Card Decks (385 Cards)
1. **Anglo Poker** — Classic English-pattern poker deck (default)
2. **Simplistic** — Clean, uncluttered bridge-sized cards with bold letter indices
3. **Tango Nuevo** — Crisp modern vector revision of the classic GNOME Tango deck
4. **Minimum** — High-contrast minimalist design
5. **Minimum Dark** — Dark-card minimalist deck for low-glare play
6. **Neoclassical** — Illustrated traditional court cards and ornamental typography
7. **Neoclassical (4-Color)** — Four-color suits (black spades, red hearts, blue/indigo diamonds, green clubs) for fast suit scanning

### 4 Felt Themes
- **Classic Emerald** — Traditional solitaire green felt
- **Dark Slate** — Muted dark charcoal table
- **Midnight Felt** — Deep navy felt
- **95 Desktop Teal (`#008080`)** — Authentic 1995 desktop teal (available on Linux and Windows)

### Sound Effects
Toggle synthesized PCM sound cues (card slide/place, deal, invalid move, win fanfare) via **`View → Sound Effects`**. On Linux systems without an active audio daemon, BetterSolitaire falls back silently without blocking gameplay.

---

## 5. Statistics & Where Settings Are Saved

Open **`Game → Statistics`** (`Ctrl+I` / `Cmd+I`) to view per-game and overall records: games played, games won, win percentage, current/best win streaks, best win time, and highest score. Restarting or re-dealing a fresh deal tracks attempts accurately without double-counting the same deal.

### Configuration & Data Paths
- **Linux (Lunduke OS / Devuan):**
  `${XDG_CONFIG_HOME:-$HOME/.config}/bettersolitaire/BetterSolitaire.ini`
  *(Saved atomically via temporary file + `fsync` + `rename` so a crash or full disk never corrupts your stats.)*
- **Windows:**
  `%APPDATA%\BetterSolitaire\BetterSolitaire.ini`
- **macOS:**
  Standard `NSUserDefaults` preference domain (`com.bettersolitaire.app`).

---

## 6. Troubleshooting (Linux)

- **`Failed to load libSDL2-2.0.so.0`:** Install SDL2 via `sudo apt install libsdl2-2.0-0`.
- **Headless / VM / No GPU acceleration:** BetterSolitaire automatically falls back to SDL2's software renderer if hardware-accelerated rendering is unavailable.
- **Verify your installation without launching a desktop window:**
  ```bash
  ./BetterSolitaire --smoke-test /tmp/bs_smoke
  ```
  This exercises gameplay, dialogs, XDG persistence, and writes 4 rendered test screenshots into `/tmp/bs_smoke` without requiring an X11/Wayland display server.
