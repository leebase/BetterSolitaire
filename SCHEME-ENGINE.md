# The Scheme Engine: Unchanged AisleRiot Rules on s7 + GNU Guile Oracle

One of BetterSolitaire's defining architectural choices is **not rewriting a single solitaire game**. All **91 playable games** (`94` files, `24,503` lines of Scheme) from upstream GNOME AisleRiot (`commit 51e1d770ceddfa7ee0fd775f7d59bbe4858ab87a`) live verbatim under `upstream/aisleriot/games/` and are locked by SHA-256 (`make test-manifest` checks all 168 upstream files).

This document explains how BetterSolitaire runs those unchanged Guile Scheme games inside a tiny, portable C11 binary using **s7 Scheme**, and how **GNU Guile 3.0** serves as our permanent ground-truth regression oracle.

---

## 1. Why s7 Scheme Instead of Shipping GNU Guile?

Upstream GNOME AisleRiot embeds **GNU Guile**. Shipping Guile directly inside standalone macOS, Windows, and minimal Devuan/Lunduke OS packages brings heavy transitive dependencies (`libguile`, `libgc` / Boehm GC, `libgmp`, `libunistring`, `libffi`, `libltdl`, compiled `.go` bytecode caches) and substantial Windows/cross-compilation friction.

Before choosing an alternative, we audited all `24,503` lines of upstream `upstream/aisleriot/games/*.scm` and discovered a remarkably narrow host surface:

| Upstream Compatibility Surface | Measured Finding |
|---|---|
| Upstream `.scm` files | `94` files (`91` playable games + `api.scm`, `card-monkey.scm`, `template.scm`) |
| Total Scheme source | `24,503` lines |
| C-to-Scheme host bindings required | `20` C functions (`set-lambda`, `set-feature-word!`, `add-slot`, `get-slot`, `set-cards-c!`, `random`, `delayed-call`, etc.) |
| Non-R5RS / Guile-specific helpers used | ~`23` functions & syntax forms (`copy-tree`, `and-map`, `or-map`, `1+`, `1-`, SRFI-1 helpers, `sort`, `while`, `hash-ref`/`hash-set!`, etc.) |
| Custom macros beyond `api.scm` | `1` (`defmacro-public` / `while`) |
| Direct GTK / UI calls inside `.scm` files | **`0`** |

**s7 Scheme** (by Bill Schottstaedt, Stanford CCRMA, `third_party/s7/`, `0BSD` license) fits this surface like a glove:
- Single C file (`s7.c`) + header (`s7.h`), zero external libraries, compiles cleanly on macOS `clang`, Windows `zig cc -target x86_64-windows-gnu`, Linux `zig cc -target x86_64-linux-gnu.2.31`, and native Linux `gcc`/`clang`.
- Supports R5RS semantics, `define-macro` (`defmacro` compatibility), first-class environments (`inlet` / `curlet` for clean per-game isolation), and predictable C-level GC protection (`s7_gc_protect`).

---

## 2. The 20 C-to-Scheme Host Contract (`include/bs_engine.h`, `src/engine/`)

Both backends (`bs_backend_s7.c` and `bs_backend_guile.c`) expose the exact same C-to-Scheme host primitives that upstream `upstream/aisleriot/games/api.scm` expects, routed through a single UI-free C11 engine (`bs_engine.c`):

- **Game registration & callbacks:** `set-lambda` registers the game's 10 Scheme callbacks (`new-game`, `button-pressed`, `button-released`, `button-clicked`, `button-double-clicked`, `game-over`, `winning-game`, `hint`, `get-options`, `apply-options`, `timeout`, `droppable`).
- **Board & slot mutation:** `reset-surface`, `add-slot`, `get-slot`, `set-cards-c!`, `set-slot-y-expansion!`, `set-slot-x-expansion!`, `set-lambda!`.
- **Game state & metadata:** `set-feature-word!`, `get-feature-word`, `get-score`, `set-score!`, `get-timeout`, `set-timeout!`, `set-statusbar-message-c!`.
- **Deterministic randomness:** `aisleriot-random` routes directly into BetterSolitaire's portable **SplitMix64 PRNG** (`src/engine/bs_rng.c`), guaranteeing that seed `#N` deals the exact same board on s7, Guile, macOS, Windows, and Linux.
- **Undo/Redo & delayed autoplay:** `api.scm` maintains snapshots (`def-save-var` + `record-move`) using `copy-tree`; `delayed-call` schedules host-driven timers (for example, FreeCell chained foundation autoplay) with strict timer-ID cancellation on new deals, undos, or user actions.

Detailed semantics and edge-case invariants are documented in [docs/ENGINE-CONTRACT.md](docs/ENGINE-CONTRACT.md).

---

## 3. The 174-Line Guile Compatibility Shim (`src/scheme/s7_guile_shim.scm`)

Rather than modifying any of the 94 upstream `.scm` files, BetterSolitaire loads **`src/scheme/s7_guile_shim.scm`** (embedded directly into release binaries via `scripts/gen_embedded_shim.py` with `-DBS_FORCE_EMBEDDED_SHIM=1`) into s7's rootlet before creating an isolated environment (`inlet`) for each loaded game.

Everything in the shim is small, auditable, and strictly faithful to Guile semantics:
- **R5RS integer/symbol `eq?` parity:** `(set! (*s7* 'scheme-version) 'r5rs)` so rank/suit comparisons in `api.scm` match Guile.
- **Module & macro forms:** `define-module`, `use-modules`, `define-public`, `defmacro-public`, `%default-port-encoding`, `fluid-set!`.
- **Locale/i18n pass-through:** `gettext`, `number->locale-string`.
- **Deep structural `copy-tree`:** Copies **both pairs AND vectors** recursively — essential for `def-save-var` undo/redo in games like `gaps.scm` that store mutable vectors in saved state.
- **Arithmetic & predicates:** `1+`, `1-`, `integer-expt`, `nil?`.
- **Guile value-returning `and-map` / `or-map` & SRFI-1 helpers:** `and-map`, `or-map`, `every`, `any`, `last`, `filter`, `find`, `append-map`, `delete`, `iota`, `make-list`, `list-head`, `take-right`, `drop-right`, `list-set!`.
- **Stable non-destructive `sort`:** Merge sort preserving Guile's exact tie-break order.
- **Hash tables & loops:** `hash-ref` (with default-value argument), `hash-set!`, and Guile's `(while test body ...)` macro returning `#f` on normal exit (required by `osmosis.scm`).

---

## 4. The Permanent GNU Guile 3.0 Regression Oracle

Treating s7 compatibility as a one-time guess would have been reckless across 91 games. Instead, BetterSolitaire keeps **GNU Guile 3.0** (`src/engine/bs_backend_guile.c`) permanently wired into the repository as a **differential regression oracle** (`make test-oracle`):

1. **Both backends share the exact same C11 host and SplitMix64 PRNG.**
2. **Stale bytecode isolation:** Guile 3 is initialized with `-Ono-letrectify` and isolated from stale `.go` compiled caches (verified by an explicit mutation test that poisons `%compile-fallback-path` in a fresh child process).
3. **Full-catalog differential gate (`tests/bs_oracle_runner.c`):**
   - Runs **all 91 playable games × 3 deterministic seeds = 273 seeded sessions** side-by-side on Guile 3.0 and s7.
   - Exercises **initial deals, legal moves, explicit illegal-move rejections, clicks, double-clicks, hints, undo/redo stacks, option toggles, scoring, status messages, timeouts, and win/game-over checks** (`3,459` total actions, `2,178` observed state transitions).
   - Compares full serialized board state (every slot ID, coordinates, expansion deltas, every card's suit/rank/face-up bit, score, status text, feature word, hint result, win/over flags) after **every single action**.
   - **Result:** **`273 / 273` sessions pass with `0` behavioral diffs**, plus **9/9 flagship behavioral fixture suites** (Klondike, FreeCell, Spider, Yukon, Canfield, Forty Thieves, Golf, Treize, Gaps/Osmosis), GC stress across all 91 games + 200 chained `delayed-call` cycles, ASan/UBSan (`0` errors), and macOS `leaks` (`0` leaks / `0` bytes).

---

## 5. Working With Scheme Games

- **Inspecting any game's rules:** Open `upstream/aisleriot/games/<game-id>.scm` (for example `upstream/aisleriot/games/klondike.scm` or `freecell.scm`). Every rule, deal layout, hint generator, and option menu lives right there in readable Scheme.
- **Testing a game under both s7 and Guile:**
  ```bash
  make test-oracle
  ```
- **Why `upstream/aisleriot/` must never be edited:** Keeping upstream `.scm` files byte-for-byte identical to GNOME AisleRiot (`MANIFEST.sha256`) guarantees clean provenance, clean GPL-3.0-or-later separation from our Apache-2.0 engine/UI code, and frictionless tracking of future upstream AisleRiot bugfixes or new games.
