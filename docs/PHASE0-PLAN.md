# Phase 0 Plan — Headless Engine, Guile Oracle & s7 Compatibility Gate

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High  
**Implementation:** Gemini 4 Hydrogen High (via Pi on Google AI Ultra)  
**Independent Review:** Opus 5.5 High (via Claude CLI)  
**Repository:** `/Users/lee/projects/bettersolitaire` (local macOS)

## 1. Objective & Scope Discipline
Build the platform-independent headless C11 solitaire engine (`libbettersolitaire`), establish **GNU Guile 3.0.12** as a **permanent regression oracle**, implement the portable **s7 Scheme** backend with its Guile compatibility shim, and execute an automated cross-backend differential verification suite across all **91 playable upstream AisleRiot games** (exact `games_sources` list from upstream `games/meson.build`, unmodified `.scm` scripts; `template.scm` and `card-monkey.scm` are non-playable upstream files).

**Strict Phase 0 boundary:** **No frontend/GUI code in Phase 0.** Frontend implementation (Phase 1 macOS native AppKit) starts only after Phase 0 passes independent review and proves runtime compatibility with evidence.

## 2. Deliverables
1. **Vendored `s7` runtime:** `third_party/s7/s7.c`, `third_party/s7/s7.h`, `third_party/s7/LICENSE` (0-clause BSD, fetched from Stanford CCRMA with recorded source URL and SHA-256).
2. **Headless C11 engine (`src/engine/`):**
   - `include/bs_engine.h` — clean UI-free C11 API per `docs/ENGINE-CONTRACT.md`
   - `src/engine/bs_rng.c` — shared deterministic PRNG (identical across both backends)
   - `src/engine/bs_engine.c` — slot storage, card encoding, state machine, canonical snapshot serializer
   - `src/engine/bs_backend_guile.c` — permanent GNU Guile 3.0 backend (linked against Homebrew `guile-3.0`, loaded with `GUILE_AUTO_COMPILE=0` or `-Ono-letrectify` matching upstream `games/meson.build`)
   - `src/engine/bs_backend_s7.c` + `src/scheme/s7_guile_shim.scm` — portable `s7` backend + Guile compatibility shim
3. **Permanent Differential Test & Regression Harness (`tests/`):**
   - `bs_oracle_runner` CLI: executes deterministic test scenarios against **both** `--backend guile` and `--backend s7` and diffs canonical state snapshots step-by-step.
   - **Full-catalog smoke + transition suite (all 91 playable games per `games/meson.build`):**
     - Loads every playable `.scm` file cleanly in isolation (verifying game switching never leaks state/globals).
     - Deals deterministic seeds (e.g., 3 seeds per game across all 91 games), diffs initial board geometry, slot metadata, card stacks, score, statusbar, dealable/undo/redo flags, initial hint, and options list.
     - Executes deterministic playout traces (clicks, double-clicks, legal drag-and-drop moves, explicit **illegal** drag/drop attempts verifying state rollback, deals, delayed-call drains, hints, undo/redo round-trips, and restart-game verification) and diffs canonical snapshots after **every single action** against the Guile oracle.
   - **Deep behavioral test suites for flagship games + edge-case variants:**
     - **Klondike** (standard + draw-3 option toggle + `athena`/`aunt-mary`/`gold-mine`/`saratoga` `primitive-load-path` variants + illegal moves + scoring + undo/redo + forced win/completion check)
     - **FreeCell** (legal/illegal supermoves + `make-hash-table`/`hash-ref`/`hash-set!` hint engine + `sort` + `bakers-game` variant + undo/redo + game completion)
     - **Spider** (1/2/4-suit options + `dealable` + completed suit removal + `spiderette`/`spider-three-decks`/`will-o-the-wisp` variants)
     - **Non-R5RS edge-case games:** `osmosis` (`while`), `wall` (`[...]` square-bracket syntax + `delayed-call` + `filter`), `hamilton` (`(srfi srfi-1)` `every`/`filter`/`find`/`append-map`/`take-right`/`drop-right`), `eliminator` (`iota`/`make-list`), `maze` (`1+`/`1-`), `triple-peaks` (`integer-expt`), `kings-audience` (`delete`), `australian-patience` (`nil?`), `poker` (`sort`), `gaps`/`cruel`/`giant`/`golf`/`agnes`/`terrace` (`format` `~a`).
4. **Cross-compilation verification (compile-only smoke):**
   - Verify `libbettersolitaire` (with `s7` backend) compiles cleanly on macOS `arm64` (`clang -Wall -Wextra -Werror`) AND cross-compiles cleanly to `x86_64-windows-gnu` via `zig cc` (proving zero platform lock-in with zero extra runtime deps).
5. **Compatibility Report (`docs/PHASE0-REPORT.md`):**
   - Exact pass/fail table across all 91 playable games, total actions diffed against Guile oracle, any edge cases or incompatibilities discovered, and explicit runtime recommendation (`s7` vs fallback).

## 3. s7 Guile Compatibility Shim Specification (`src/scheme/s7_guile_shim.scm`)
To run all 91 upstream playable `.scm` files **unmodified**, the `s7` backend must handle:
1. **Isolated per-game environment:** Each `bs_engine_load_game` creates a fresh child environment inheriting the shim + `(aisleriot interface)` + `(aisleriot api)` (so `DECK`, `HISTORY`, `variable-list`, and game globals never leak between games).
2. **Module forms:** `(define-module ...)`, `(use-modules ...)` (no-op / load dependencies), `(define-public ...)`, `(defmacro-public ...)`, `(fluid-set! ...)`.
3. **Reader syntax:** Square brackets `[...]` treated identically to `(...)` (used in `wall.scm` — note: verify whether `s7` accepts `[...]` natively or requires a reader/preprocessor transform).
4. **Macro & undo reflection:** `def-save-var` (`defmacro-public`) + `(current-module)` + `eval` + `copy-tree` used by `save-variables` / `restore-variables` in `api.scm:847-862`! (Critical: ensure `save-variables` deep-copies lists/vectors and `restore-variables` mutates the game's environment bindings cleanly!)
5. **`primitive-load-path`:** Loads `<name>.scm` from `games_dir` into the active game environment (used by 9 variant games).
6. **Non-R5RS helpers (~23):**
   - `1+`, `1-`, `integer-expt`, `nil?`
   - `and-map`, `or-map`, `filter`, `find`, `every`, `any`, `append-map`, `delete`, `iota`, `make-list`, `list-head`, `take-right`, `drop-right`, `list-set!`
   - `sort` (note Guile arg order: `(sort list less?)`!)
   - `make-hash-table`, `hash-ref`, `hash-set!` (structural `equal?` key semantics matching Guile's `hash-ref`/`hash-set!` in `freecell.scm`!)
   - `while` macro (`(while cond body ...)`)
   - `format` (supporting `(format #f fmt arg ...)` with `~a`, `~s`, `~%`, `~~`)
   - `gettext` / `G_` (identity pass-through for English strings in Phase 0)
   - `number->locale-string` (integer/number to UTF-8 string)
   - `copy-tree` (deep copy of pairs/lists)

## 4. Definition of Done (Phase 0)
- **Outcome:** Headless C11 engine + permanent Guile 3.0.12 oracle + portable `s7` backend built and verified on local macOS (`arm64`) with zero modifications to `upstream/aisleriot/games/*.scm`.
- **Accountable Owner:** Chief of Staff (delegated under Sol 6.2 High supervisor).
- **Acceptance Authority:** Independent code & evidence review by **Opus 5.5 High** (`claude`), plus Chief post-delivery verification in a clean build.
- **Concrete Acceptance Checks:**
  1. **Clean builds:** Both `s7` and `guile` backends compile cleanly on macOS `arm64` with `clang -std=c11 -Wall -Wextra` (zero warnings in project code); `s7` engine compiles cleanly to `x86_64-windows-gnu` via `zig cc`.
  2. **Upstream immutability:** `git diff` shows zero edits inside `upstream/aisleriot/`.
  3. **91/91 catalog differential gate:** Every one of the 91 playable upstream games loads, deals deterministically, executes multi-step action traces (legal moves, illegal moves with verified rollback, clicks/double-clicks/deals, hints, undo/redo, restart, delayed-call drains), and produces **zero snapshot diffs** between `s7` and the `Guile 3.0.12` oracle — OR any failure is explicitly documented with exact game/action reproduction as a gate decision (never silently skipped or weakened).
  4. **Deep flagship & edge-case tests pass:** Klondike (with options & variants), FreeCell (with hash-table hint engine & variant), Spider (with suit options & variants), plus all 10 non-R5RS edge-case games pass dedicated transition, scoring, undo/redo, illegal-move, and game-completion assertions on both backends.
  5. **Memory/hygiene:** Zero crashes/leaks under macOS AddressSanitizer (`-fsanitize=address,undefined`) on the `s7` test suite (and multi-game reload stress test switching across all 91 playable games in one engine instance).
  6. **Permanent oracle preserved:** `make test-oracle` (or equivalent single command) remains permanently runnable in the repo for all future phases.
- **Explicit Limits:** No GUI/AppKit/Win32 code in Phase 0; no patching upstream `.scm` files; economical supervisor judgment per D270.
