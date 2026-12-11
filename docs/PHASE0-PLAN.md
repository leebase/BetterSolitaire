# Phase 0 Plan — Headless Engine, Guile Oracle & s7 Compatibility Gate

**Author (Planning):** Gemini 4 Neon High  
**Supervisor:** Sol 6.2 High  
**Implementation:** Gemini 4 Hydrogen High (via Pi on Google AI Ultra)  
**Independent Review:** Opus 5.5 High (via Claude CLI)  
**Repository:** `/Users/lee/projects/bettersolitaire` (local macOS)

---

## 1. Objective & Scope Discipline
Build the platform-independent headless C11 solitaire engine (`libbettersolitaire`), establish **GNU Guile 3.0.12** as a **permanent regression oracle**, implement the portable **s7 Scheme** backend with its Guile compatibility shim, and execute an automated verification suite (both independent host-invariant tests and cross-backend differential tests) across all **91 playable upstream AisleRiot games** (exact `games_sources` list from `upstream/aisleriot/games/meson.build`, unmodified `.scm` scripts; `template.scm` and `card-monkey.scm` are non-playable upstream files).

**Strict Phase 0 boundary:** **No frontend/GUI code in Phase 0.** Frontend implementation (Phase 1 macOS native AppKit) begins only after Phase 0 passes independent review and produces verified compatibility evidence.

---

## 2. Deliverables
1. **Vendored `s7` runtime (`third_party/s7/`):**
   - `s7.c`, `s7.h`, `LICENSE` (0-clause BSD), and `UPSTREAM.md` pinning exact source URL (`https://ccrma.stanford.edu/software/snd/snd/s7.c` & `s7.h`), fetch UTC timestamp, s7 version banner, SHA-256 hashes, and exact C compile flags.
2. **Headless C11 engine (`include/`, `src/engine/`, `src/scheme/`):**
   - `include/bs_engine.h` — public C11 ABI implementing `docs/ENGINE-CONTRACT.md` verbatim.
   - `src/engine/bs_rng.c` — pinned SplitMix64 + unbiased rejection-sampling PRNG shared identically by both backends (plus test-only RNG injection hook for fixed-fixture independent tests).
   - `src/engine/bs_engine.c` — slot storage, bitmask card encoding, state machine, action transaction table, passive JSON snapshot serializer.
   - `src/engine/bs_backend_guile.c` — permanent GNU Guile 3.0 backend (linked against Homebrew `guile-3.0`, per-game isolated module with fresh `api.scm` mutable bindings, `GUILE_AUTO_COMPILE=0`, empty `%load-compiled-path`, `%compile-fallback-path` disabled, and explicit source loading so stale `.go` files can never load).
   - `src/engine/bs_backend_s7.c` + `src/scheme/s7_guile_shim.scm` — portable `s7` backend + Guile compatibility shim.
3. **Independent Host-Truth Test Suite (`tests/test_host_invariants.c`):**
   - Purpose: **Catch shared C bugs** that could otherwise pass identically in both `s7` and `Guile`!
   - Derived directly from pinned `upstream/aisleriot/reference/` (`game.c`, `ar-card.h`, `board-noclutter.c`) using fixed fixtures / controlled RNG stream. Must explicitly verify:
     1. Card rank/suit/face-up bitmask encoding and polarity (`#t` = face-up).
     2. Bottom-to-top (C) ↔ top-to-bottom (Scheme) card order reversal on `add-slot`, `get-slot`, `set-cards-c!`, `move_cards`.
     3. Deal dispatch & load-time validation: `do-deal-next-cards` symbol lookup vs 14th `set-lambda` arg (explicit fixture where the 14th arg is a distinct sentinel procedure from `do-deal-next-cards`, proving `bs_engine_deal` calls the symbol, not slot 14!), Spider returns `BS_UNAVAILABLE` on `bs_engine_deal` and deals via `bs_engine_click`, and a broken fixture with a missing/non-procedure mandatory or feature-enabled callback fails `bs_engine_load_game` with `BS_ERR_SCHEME`.
     4. Rejected drag, click & exception cleanup: `button-pressed` rejection preserves board; `button-released` rejection restores popped cards to `src_slot` and calls `discard-move` (without suppressing statusbar side effects); refused stock click still runs `test_end_of_game`; a Scheme throw mid-`move_cards` or mid-`drop_valid` restores popped cards, cancels delayed calls, and transitions to `BS_STATE_LOADED`.
     5. `delayed-call` scheduling returns `#t`, GC-roots thunk, executes & chains cleanly, cancels on undo/restart/reload/failure (including cancelling any successor thunk if the callback throws), and triggers `test_end_of_game`.
     6. Terminal state (`OVER` / `WON`): `test_end_of_game` skips `game-over`/`winning-game` once `state >= BS_STATE_OVER`, invokes `winning-game` only when `game-over` returns `#f`, and `undo`/`redo` transitions cleanly back to `RUNNING` and back to terminal state.
     7. Restart, options & passive snapshot invariants: restart after a rejected initial deal replays the exact accepted deal; restart after an undo leaving redo history clears `can_undo`/`can_redo` and returns `BS_UNAVAILABLE` on `redo`; multi-bit radio option change returns `BS_ERR_INVALID_ARG` without mutation; Klondike stock click immediately reflects updated `deal-three` option; an **instrumented passive-snapshot fixture** asserts **zero Scheme entries** during `bs_engine_snapshot_json()`; and a **Guile stale-`.go` test** places a pre-existing `.go` file in cache/load paths and proves the Guile oracle ignores it.
     8. **Negative self-test mode** (e.g., unit tests against an intentionally flipped card polarity or reversed deck order helper) proving the independent checks actually fail on shared-host regressions!
4. **Permanent Cross-Backend Differential Runner (`tests/bs_oracle_runner.c`):**
   - Replays the **exact same concrete input sequences** `(game_id, seed, action_list)` against both `--backend guile` and `--backend s7`.
   - Compares **action `bs_status_t` return code, error presence, explicit hint/options outputs (at explicit trace steps, never inside passive snapshots), AND passive snapshots** after every single step!
   - **Full-catalog gate (all 91 playable games):**
     - Fixed seeds `{1, 2, 3}` per game across all 91 games (273 seeded sessions minimum).
     - Deterministic trace generator (generated once per `(game_id, seed)` from the Guile oracle and replayed verbatim on both backends) exercising: initial deal snapshot, legal moves (click/double-click/drag-drop/deal as applicable), **at least one explicit illegal move** per game verifying identical rejection & rollback, delayed-call drains when scheduled, explicit hint query step, explicit options query step, undo/redo round-trip, and `restart_game` verification against the initial deal snapshot.
     - Reports counts separately for: games passing, total actions executed, **observed state transitions** (measured by an actual passive-snapshot diff before vs after the action — NOT merely `BS_OK`, since `bs_engine_deal` ignores `do-deal-next-cards`'s return value!), **explicit rejections** (`BS_REJECTED`), and **inapplicable actions** (`BS_UNAVAILABLE`). Every game must observe at least one non-trivial passive-snapshot state change (or be verified on an additional seed if a seed has zero legal openings).
   - **Targeted flagship & edge-case behavioral fixtures:**
     - **Klondike:** Draw-1 vs Draw-3 option change + restart geometry check, scoring, undo/redo, forced win completion, plus all 4 `primitive-load-path` variants (`athena`, `aunt-mary`, `gold-mine`, `saratoga`).
     - **FreeCell:** Supermoves, illegal move rejection, explicit `get_hint` step exercising `make-hash-table`/`hash-ref`/`hash-set!` with **structural vector keys** and `sort` tie order, chained `delayed-call` autoplay + single undo verification, `bakers-game` variant, and game completion.
     - **Spider:** 1/2/4-suit option toggle + restart, stock-click deal (verifying `bs_engine_deal` returns `BS_UNAVAILABLE`), `button-pressed` statusbar update, completed suit removal, plus all 3 variants (`spiderette`, `spider-three-decks`, `will-o-the-wisp`).
     - **All non-R5RS / subtle edge-case games:**
       - `gaps` (mutable `rows` vector inside `def-save-var` + undo/redo verifying deep vector copy!)
       - `wall` (`[...]` square-bracket reader + `dealable?` returning a hint list + `delayed-call` reveal/removal + `filter`)
       - `hamilton` (14-arg `set-lambda` + SRFI-1 `last`/`every`/`filter`/`find`/`append-map`/`take-right`/`drop-right` + value-returning `or-map`)
       - `osmosis` (`while` returning `#f` on normal exit + `peek` variant)
       - `ten-across` (explicit `set-slot-y-expansion!` spacing verified in snapshot `dy_set`/`dy`)
       - `eliminator` (`iota`, `make-list`), `maze` (`1+`, `1-`), `triple-peaks` (`integer-expt`), `kings-audience` (`delete`), `australian-patience` (`nil?`), `poker` (`sort`), `cruel`/`giant`/`golf`/`agnes`/`terrace` (`format` `~a`).
5. **Windows Cross-Compile Portability Check:**
   - Cross-compile `libbettersolitaire` (`s7` backend) **and link a minimal `x86_64-windows-gnu` test `.exe`** via `zig cc -target x86_64-windows-gnu`, then inspect its PE import table (via `llvm-objdump -p` or Python PE parser) to confirm zero non-system DLL dependencies (only standard Windows system DLLs such as `KERNEL32.dll`, `msvcrt.dll`/`ucrtbase.dll` — zero GTK/GLib/Guile/MSYS DLLs).
6. **Phase 0 Report (`docs/PHASE0-REPORT.md`):**
   - Exact 91-game pass/fail matrix, action/transition/rejection telemetry, independent host-invariant results, ASan/UBSan + leak/GC stress results, Windows PE import inspection output, and runtime decision verdict.

---

## 3. s7 Guile Compatibility Shim Specification (`src/scheme/s7_guile_shim.scm`)
To run all 91 upstream playable `.scm` files **unmodified**, the `s7` backend must implement and verify:
1. **Isolated per-game environment:** Fresh child environment per `bs_engine_load_game` with its own copy of `api.scm` mutable globals; `eval` with `(current-module)` targets the active game environment; `primitive-load-path` evaluates base games in that same active game environment.
2. **Module/syntax forms:** `(define-module ...)`, `(use-modules ...)`, `(define-public ...)`, `(defmacro-public ...)`, `(fluid-set! ...)`, `[...]` square-bracket reader equivalence (`wall.scm`).
3. **Deep undo/redo cloning:** `copy-tree` MUST recursively clone **both pairs AND vectors** (verified in Guile 3.0.12 for `gaps.scm`'s mutable `rows` vector!).
4. **Exact non-R5RS helper semantics:**
   - `1+`, `1-`, `integer-expt`, `nil?`
   - `and-map` / `or-map` (must return the actual truthy/last value like Guile, NOT coerced `#t`, verified on `hamilton.scm`!)
   - SRFI-1: `last`, `every`, `any`, `filter`, `find`, `append-map`, `delete`, `iota`, `make-list`, `list-head`, `take-right`, `drop-right`, `list-set!`
   - `sort`: `(sort lst less?)` with stable merge-sort tie order matching Guile (`freecell.scm`, `poker.scm`).
   - `make-hash-table` / `hash-ref` / `hash-set!`: structural `equal?` key lookup including **vector keys** (`freecell.scm`).
   - `while`: `(while cond body ...)` returning **`#f`** on normal loop exit (verified in Guile 3.0.12 for `osmosis.scm`).
   - `format`: `(format #f fmt arg ...)` supporting `~a`, `~s`, `~%`, `~~`.
   - `gettext` / `G_` (identity pass-through in Phase 0), `number->locale-string` (number -> UTF-8 string).

---

## 4. Definition of Done & Unambiguous Release Gate (Phase 0)
- **Outcome:** Headless C11 engine + permanent Guile 3.0.12 oracle + portable `s7` backend built and verified on local macOS (`arm64`) with zero modifications to `upstream/aisleriot/`.
- **Accountable Owner:** Chief of Staff (supervised by **Sol 6.2 High**).
- **Acceptance Authority:** Independent review by **Opus 5.5 High** (`claude`), plus Chief post-delivery verification in a clean build.
- **Hard Acceptance Checks (ALL required for `s7` acceptance):**
  1. **Upstream immutability:** `cd upstream/aisleriot && shasum -a 256 -c MANIFEST.sha256` passes 168/168 (`OK`).
  2. **Clean builds & pinned s7:** `third_party/s7/UPSTREAM.md` pins URL/version/SHA-256/0BSD license; both `s7` and `guile` targets compile cleanly on macOS `arm64` with `clang -std=c11 -Wall -Wextra -Werror` on project sources (excluding vendored `s7.c` warnings if isolated in its own TU).
  3. **Independent host-invariant suite passes 100%** (including negative self-tests proving shared C regressions are caught).
  4. **91/91 differential catalog gate passes 100%:** Every one of the 91 playable games passes seeded deals, multi-step transition traces, illegal-move rollback, hints, options, undo/redo, and restart with **0 diffs** between `s7` and `Guile 3.0.12`, plus all targeted flagship (`klondike`, `freecell`, `spider`) and edge-case (`gaps`, `wall`, `hamilton`, `osmosis`, `ten-across`, etc.) fixtures pass 100%. **If ANY game fails on `s7`, Phase 0 does NOT pass `s7` acceptance—instead it stops and triggers an explicit runtime fallback decision (Chief/XO/Lee).**
  5. **Memory, leak & GC stress checks pass:** Zero errors under `-fsanitize=address,undefined` on the `s7` test suite, clean macOS leak check (`leaks --atExit -- ...`), AND explicit GC stress tests covering (a) sequential reload & play across all 91 games in a single engine instance and (b) repeated `delayed-call` scheduling, execution, chaining, and cancellation.
  6. **Windows PE portability check passes:** Minimal `x86_64-windows-gnu` consumer links cleanly via `zig cc` and PE import inspection confirms only standard Windows system DLLs.
  7. **Permanent oracle preserved:** Single reproducible command (`make test-all` / `make test-oracle`) remains permanently runnable in the repo for Phases 1–3.
- **Explicit Limits:** No GUI/AppKit/Win32 UI code in Phase 0; zero edits under `upstream/aisleriot/`; economical supervisor judgment per D270.
