# Contributing to BetterSolitaire

Contributions — especially bug reports, runtime test results from **The Lunduke Computer Operating System**, **Devuan Linux**, and **Windows**, UI polish, and new platform frontends — are warmly welcomed.

---

## 1. Licensing of Contributions

- All **original contributions** to BetterSolitaire (`src/`, `include/`, `scripts/`, `tests/`, `docs/`, `Makefile`, and root documentation) are accepted under the **[Apache License, Version 2.0](LICENSE-APACHE)**.
- By submitting a pull request, you confirm that your contribution is your own original work (or properly licensed under a compatible permissive license with clear attribution) and that you agree to license it under **Apache-2.0**, understanding that combined BetterSolitaire distributions incorporating `upstream/aisleriot/` are governed by **GNU GPL v3.0 or later** ([LICENSE](LICENSE), [COPYING](COPYING)).
- **Do not add third-party assets, fonts, or libraries** without documenting their exact provenance and license in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

---

## 2. Golden Rules of the Codebase

1. **Never modify `upstream/aisleriot/`:**
   All 168 files under `upstream/aisleriot/` are pinned verbatim to upstream `GNOME/aisleriot` and checked by `make test-manifest`. If a game behaves differently on s7 than on GNU Guile, fix `src/scheme/s7_guile_shim.scm` or `src/engine/` — never patch the `.scm` game file.
2. **Zero warnings under strict C11:**
   All original C code must compile cleanly with `-std=c11 -Wall -Wextra -Werror` across macOS `clang`, Linux (`gcc`/`clang`/`zig cc`), and Windows (`zig cc`).
3. **Keep runtime dependencies minimal:**
   - macOS: Apple system frameworks only.
   - Windows: standard Windows system DLLs only.
   - Linux (Lunduke OS / Devuan): `libc` (`<= GLIBC_2.31`), `libm`, `libdl`, `libpthread`, and `libSDL2-2.0.so.0` (`>= 2.0.14`) via `dlopen` (or direct link via `make linux-native`). No `systemd`, GTK, GNOME, D-Bus, `SDL_image`, `SDL_ttf`, `libpng`, or `zlib` dependencies.
4. **No unverified claims:**
   Every bug fix or feature must add or update an automated test (or clearly document any platform runtime check that could not be executed in your build environment).

---

## 3. Mandatory Verification Before Opening a Pull Request

Run the relevant gates for the layers you touch (and all gates if modifying shared code in `src/engine/`, `src/scheme/`, or `src/ui_core/`):

```bash
make test-manifest      # Always required (168/168 upstream SHA-256 intact)
make test-all           # Required for engine / Scheme shim / s7 changes (91-game Guile vs s7 oracle)
make test-layout        # Required for layout / hit-test / keyboard nav changes
make test-win32-core    # Required for controller / stats / INI / theme changes
make test-png           # Required for PNG decoder/encoder or deck pipeline changes
make test-linux-ui      # Required for Linux 90's UI / SDL2 loader / XDG persistence changes
make linux && make test-linux   # Required for Linux packaging / ELF64 / Makefile changes
make win32 && make test-win32   # Required for Win32 frontend / packaging changes
make app && make test-app       # Required for macOS AppKit changes
```

---

## 4. Most Helpful First Contributions (Live Target-OS Testing)

If you run **The Lunduke Computer Operating System**, **Devuan** (Chimaera / Daedalus / Excalibur), or **Windows 10/11**, you can immediately help close the remaining live runtime checklists:

### On Lunduke OS / Devuan (`x86_64`)
1. Run the headless check from the unpacked tarball:
   ```bash
   ./BetterSolitaire --smoke-test /tmp/bs_smoke
   ```
2. Launch `./BetterSolitaire` interactively on your desktop and test window resizing, menus, `Select Game` (`Ctrl+G`), `95 Desktop Teal`, 4-color deck, drag-and-drop across window edges, `Alt+Tab` focus loss, FreeCell autoplay, audio cues, and XDG INI persistence across restarts.
3. Try `make linux-native` from a git clone.
4. Open an issue reporting your distro/version, `ldd --version`, SDL2 version (`dpkg -l libsdl2-2.0-0`), and pass/fail results!

### On Windows (`x86_64`)
1. Extract `BetterSolitaire-win64.zip` and run `BetterSolitaire.exe` from a path containing spaces/Unicode.
2. Test mouse drag/drop, keyboard nav, all 4 felt themes (including `95 Desktop Teal`), dialogs, and `%APPDATA%\BetterSolitaire\BetterSolitaire.ini` persistence across restarts.
3. Report your Windows version and any UI or DPI scaling glitches via GitHub Issues.
