BetterSolitaire for Linux (The Lunduke Computer Operating System / Devuan, x86_64)
==================================================================================
(Unofficial community build targeting The Lunduke Computer Operating System & Devuan.)

Quick Start (Portable x86_64 Tarball)
-------------------------------------
1. Extract the tarball:
     tar -xzf BetterSolitaire-linux-x86_64.tar.gz
     cd BetterSolitaire
2. Ensure SDL2 runtime is installed (standard on Devuan Chimaera/Daedalus/Excalibur & Debian 11+):
     sudo apt install libsdl2-2.0-0
3. Run:
     ./BetterSolitaire

Zero systemd, zero GTK, zero GNOME, zero D-Bus, zero Guile, and zero external
font/image libraries are required. BetterSolitaire loads libSDL2-2.0.so.0
dynamically at runtime via dlopen and renders its 90's-era UI using a built-in
8x16 IBM VGA bitmap font and pure-C PNG decoder.

Desktop Integration (.desktop + Icon)
-------------------------------------
To install a launcher entry into your desktop menu (assuming you unpacked to /opt/BetterSolitaire):
  mkdir -p ~/.local/share/applications ~/.local/share/icons/hicolor/256x256/apps
  cp BetterSolitaire.png ~/.local/share/icons/hicolor/256x256/apps/bettersolitaire.png
  sed 's|^Exec=.*|Exec=/opt/BetterSolitaire/BetterSolitaire|; s|^Icon=.*|Icon=/opt/BetterSolitaire/BetterSolitaire.png|' \
    BetterSolitaire.desktop > ~/.local/share/applications/BetterSolitaire.desktop

Building Natively from Source on Devuan / Lunduke OS
----------------------------------------------------
Install build dependencies:
  sudo apt install build-essential libsdl2-dev

If regenerating card deck PNGs from upstream SVGs on a clean checkout:
  sudo apt install python3 librsvg2-bin

Then run:
  make linux-native

Settings & Statistics
---------------------
Preferences, favorites, recent games, and win/streak/time statistics are stored
atomically in:
  ${XDG_CONFIG_HOME:-$HOME/.config}/bettersolitaire/BetterSolitaire.ini

Controls & Shortcuts
--------------------
Mouse:
  - Click: Select / deal / activate slot
  - Double-click: Auto-move card (where supported by game rules)
  - Drag & Drop: Move a card or valid stack between piles

Keyboard:
  - Arrow keys: Move focus ring across cards and piles
  - Space: Pick up card/stack, or drop onto focused pile
  - Enter: Click focused slot
  - Shift+Enter: Double-click focused slot
  - Esc: Cancel pickup/drag and clear focus ring

Menu Shortcuts:
  - Ctrl+N: New Deal
  - Ctrl+R: Restart Deal
  - Ctrl+Shift+N: New Seeded Deal
  - Ctrl+G: Select Game (all 91 games, search, Flagships/Favorites/Recent)
  - Ctrl+Shift+F: Add/Remove Current Game from Favorites
  - Ctrl+I: Statistics
  - Ctrl+D: Deal
  - Ctrl+Z: Undo
  - Ctrl+Y / Ctrl+Shift+Z: Redo
  - Ctrl+H: Hint
  - Ctrl+Q: Exit

Licensing & Attribution
-----------------------
- Original BetterSolitaire code, 90's UI, 8x16 bitmap font, and pure-C PNG codec:
  Apache License 2.0 (see LICENSE and LICENSE-APACHE in the source repository).
- Unmodified game rules (91 games) from GNOME AisleRiot: GPL-3.0-or-later.
- Embedded Scheme runtime: s7 (0BSD).
- Combined distributed application: GPL-3.0-or-later.
- Card decks: Anglo Poker, Simplistic, Tango Nuevo, Minimum, Minimum Dark,
  Neoclassical, and Neoclassical (4-Color).
See the Licenses/ directory for complete license texts and attributions.
