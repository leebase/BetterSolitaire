# BetterSolitaire Project Roadmap

**Primary Target:** Native macOS desktop application (Apple Silicon `arm64`).  
**Secondary Target (Optional):** Native Windows (Win32) frontend if low incremental effort after Phase 1/2.  
**Core Principle:** Preserve upstream GNOME AisleRiot's 91 playable `.scm` solitaire games unmodified on top of a clean, portable headless C11 engine verified continuously against a permanent GNU Guile 3.0 regression oracle.

## Phase 0 — Headless Engine, Guile Oracle & s7 Compatibility Gate *(Authorized Now)*
- Vendored `s7` runtime + Guile compatibility shim (`src/scheme/s7_guile_shim.scm`).
- UI-free C11 headless engine (`libbettersolitaire`) with shared deterministic PRNG.
- Permanent GNU Guile 3.0.12 regression oracle backend (`bs_backend_guile`).
- Differential verification across all 91 playable games (deals, legal/illegal moves, scoring, hints, undo/redo, delayed calls, options, game completion, variants).
- Compile-only `zig cc` cross-compile check for `x86_64-windows-gnu`.
- **Gate:** Independent Opus 5.5 High review + verified compatibility report before any UI work begins.

## Phase 1 — Native macOS App (AppKit) + Flagship Playability
- Thin native macOS frontend (Swift/Objective-C + AppKit) calling `libbettersolitaire` directly.
- Crisp vector SVG card rendering (curated GPL/LGPL/CC0 decks from `upstream/aisleriot/cards/`, cached at Retina/BackingScaleFactor resolution).
- Responsive drag-and-drop, click-to-move/double-click auto-foundation, smooth card movement, undo/redo (`Cmd+Z`/`Cmd+Shift+Z`), hint (`Cmd+H`), new/restart/seed dialog, game options menu, score/timer/statusbar.
- Full game picker for the verified catalog, with flagship UX polish verified on **Klondike**, **FreeCell**, and **Spider**.

## Phase 2 — Full-Catalog UX Polish & Desktop Quality
- Verify layout/scaling edge cases across all 91 playable games (wide boards, partial-expansion piles, right-expanded piles, custom `dx`/`dy`, multi-deck games).
- Game statistics & win/loss persistence, favorites/recent games, card-deck theme switcher, keyboard navigation, and macOS `.app` bundle packaging with complete license/attribution bundle.

## Phase 3 — Optional Win32 Frontend (Evaluate After Phase 1/2)
- Only if desired and cost-effective: thin Win32 (GDI/Direct2D) frontend linked against the exact same `libbettersolitaire` (`s7` backend), cross-compiled on macOS via `zig cc -target x86_64-windows-gnu` and verified on Windows.
