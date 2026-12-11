# BetterSolitaire Phase 0 Report — Headless Engine, Guile Oracle & s7 Compatibility Gate

**Date:** 2026-12-10 (UTC 2026-12-11)  
**Branch:** `phase0/engine-oracle-s7`  
**Platform:** macOS `arm64` (`clang -std=c11 -Wall -Wextra -Werror`)  
**Runtime Decision Verdict:** **GO — `s7` (`11.9`, 0BSD) passes 91/91 games with zero diffs against GNU Guile `3.0.12`.**

---

## 1. Deliverables Built

1. **Vendored `s7` Runtime (`third_party/s7/`):**
   - `s7.c`, `s7.h` (`S7_VERSION "11.9"`, `S7_DATE "10-Dec-2026"`)
   - `LICENSE` (0BSD) and `UPSTREAM.md` recording provenance, UTC fetch timestamp (`2026-12-11T00:44:28Z`), SHA-256 checksums, and exact TU compile flags (`-DWITH_C_LOADER=0 -DWITH_SYSTEM_EXTRAS=0`).
2. **Headless C11 Engine & Backends (`include/`, `src/engine/`, `src/scheme/`):**
   - `include/bs_engine.h` — Public C11 ABI implementing `docs/ENGINE-CONTRACT.md` verbatim (explicit bitmask card encoding, bottom-to-top C storage, passive snapshot API, options & hint APIs).
   - `src/engine/bs_rng.c` — Shared SplitMix64 + unbiased rejection-sampling `bs_rng_int_range` + test-only RNG injection hook.
   - `src/engine/bs_engine.c` — Shared slot storage, state machine, action transaction table, exception rollback/cleanup, radio option validation, and strictly passive canonical JSON snapshot serializer (`bs_engine_snapshot_json`).
   - `src/engine/bs_backend_guile.c` — Permanent GNU Guile `3.0.12` regression oracle with per-game isolated modules (explicitly importing `(ice-9 format)`, `(ice-9 i18n)`, and `(ice-9 copy-tree)`), `GUILE_AUTO_COMPILE=0`, empty `%load-compiled-path`, `%compile-fallback-path #f`, and direct source loading via `scm_primitive_load`.
   - `src/engine/bs_backend_s7.c` + `src/scheme/s7_guile_shim.scm` — Portable `s7` backend with isolated `s7_sublet` game environments, Scheme-aware `[...]` bracket normalization (`wall.scm`), `copy-tree` for pairs and vectors (`gaps.scm`), structural `equal?` hash tables (`freecell.scm`), stable merge-sort (`freecell.scm`, `poker.scm`), SRFI-1 helpers, value-returning `and-map`/`or-map`, `nil?` matching Guile (`#f` and `'()`), `while` returning `#f` (`osmosis.scm`), `format`, `gettext`/`G_`, and `number->locale-string`.
3. **Verification & Build Infrastructure (`tests/`, `Makefile`):**
   - `tests/test_host_invariants.c` — Independent host-truth test suite derived from `upstream/aisleriot/reference/`.
   - `tests/bs_oracle_runner.c` — Cross-backend differential runner across all 91 playable games, flagship/edge-case behavioral fixtures, and GC stress mode.
   - `tests/win32_pe_consumer.c` + `tests/check_win32_pe.py` — `x86_64-windows-gnu` cross-compile and PE32+ import table verification.
   - `Makefile` — Targets: `all`, `test-invariants`, `test-oracle`, `test-asan`, `test-leaks`, `test-gc-stress`, `test-win32-pe`, `test-manifest`, and `test-all`.

---

## 2. Hard Gate Results (`make test-all`)

| Gate | Command | Result | Details |
|---|---|---|---|
| **Upstream Immutability** | `make test-manifest` | **PASS** | `168 / 168` files `OK` against `upstream/aisleriot/MANIFEST.sha256` |
| **Compiler Hygiene** | `make all` | **PASS** | Zero warnings with `-std=c11 -Wall -Wextra -Werror` across all project C files (`s7.c` isolated in its own TU) |
| **Independent Host Invariants** | `make test-invariants` | **PASS** | `14 / 14` checks passed (`0` failed): card polarity/order reversal, negative self-tests, 14th `set-lambda` sentinel vs `do-deal-next-cards`, Spider `BS_UNAVAILABLE` on deal, broken-callback load failures (missing arg, no `set-lambda`, non-procedure mandatory callback, bad `droppable?`/`dealable?`), `nil?` parity (`#f`/`'()`), rejected drag/click/exception card restoration, `delayed-call` `#t`/GC rooting/chaining/cancellation, terminal `OVER`/`WON` gating + undo/redo, restart after rejected deal (asserting `(new-game)` runs exactly 1 time) & undo, multi-bit radio rejection, immediate Klondike option effect, zero-Scheme-entry passive snapshot instrumentation, and Guile stale-`.go` `%compile-fallback-path` isolation (positive control via `guile` `load-in-vicinity` loads poisoned `api.scm.go`=`888` & `stale_test.scm.go`=`999`; clean `--test-stale-go` child with `XDG_CACHE_HOME` set before `scm_init_guile()` ignores both and returns `111`) |
| **91-Game Differential Oracle** | `make test-oracle` | **PASS** | `91 / 91` games passed; `273 / 273` seeded sessions (`seeds {1, 2, 3}`); `3,459` total actions replayed; `2,178` observed state transitions (via passive-snapshot diffs); `273` explicit rejections (`BS_REJECTED`); `197` inapplicable actions (`BS_UNAVAILABLE`); `0` diffs |
| **Flagship & Edge-Case Fixtures** | `make test-oracle` | **PASS** | `9 / 9` suites passed: `klondike` (options, restart, forced win `-> WON`, undo/redo), `freecell` (vector-key hash/sort hint, 52-step chained `delayed-call` autoplay `-> WON`, undo, illegal move), `spider` (1-suit option, stock click, statusbar, 13-card suit removal), `ten-across` (`dy_set=true`, `dy=0.25`), `wall` (`[...]` + truthy `dealable?` list), `hamilton` (14-arg `set-lambda`, SRFI-1, `or-map`), `gaps` (mutable `rows` vector `copy-tree`), `osmosis` (`while` -> `#f`), plus all 20 named variant & edge-case games (`athena`, `aunt-mary`, `gold-mine`, `saratoga`, `bakers-game`, `spiderette`, `spider-three-decks`, `will-o-the-wisp`, `peek`, `eliminator`, `maze`, `triple-peaks`, `kings-audience`, `australian-patience`, `poker`, `cruel`, `giant`, `golf`, `agnes`, `terrace`) |
| **GC Stress (`s7`)** | `make test-gc-stress` | **PASS** | `91` games loaded & played sequentially in a single `s7` instance + `200` `delayed-call` schedule/execute/chain/cancel cycles on `freecell` |
| **ASan + UBSan (`s7`)** | `make test-asan` | **PASS** | `0` sanitizer errors across the `7` `s7`-only host-invariant checks in `test_host_invariants` (`7/7`, since Guile is compiled out with `-DBS_ENABLE_GUILE=0` in the ASan/`s7` build), `bs_oracle_runner --s7-smoke` (`91/91`), and `--gc-stress` |
| **macOS Leak Check (`s7`)** | `make test-leaks` | **PASS** | `leaks --atExit`: `0 leaks for 0 total leaked bytes` on both `test_host_invariants` (`7/7` `s7`-only checks, 308 nodes / 467 KB) and `bs_oracle_runner --s7-smoke` (307 nodes / 467 KB) |
| **Windows PE Portability** | `make test-win32-pe` | **PASS** | `zig cc -target x86_64-windows-gnu` built `libbettersolitaire.a` + `bs_win32_consumer.exe`; PE32+ imports contain only `KERNEL32.dll` and standard `api-ms-win-crt-*.dll` CRT sets |

---

## 3. Key Semantic Findings Resolved During Verification

1. **`set!` return value (`cruel.scm`, `labyrinth.scm`):** Guile's `(set! var val)` returns `#<unspecified>` (truthy), whereas `s7`'s built-in `set!` returns `val`. Upstream games place `(set! just-redealt #f)` and `(set! first-row #f)` inside `(and ...)`. Overriding `set!` in each `s7` game sublet to `(begin (#_set! var val) (if #f #f))` matches Guile/R5RS truthiness without altering upstream scripts.
2. **Sequential `letrec` bindings (`hamilton.scm:293`) & `s7` rootlet GC:** `hamilton.scm` uses `(letrec ((start (car p)) (end (cdr p)) (cards (... start))) ...)`, which relies on upstream `guild compile -Ono-letrectify` sequential binding order. Both Guile's uncompiled `ice-9/eval.scm` and `s7`'s default `letrec` reject or leave `start` unbound. Aliasing `letrec` -> `letrec*` inside per-game modules (both Guile and `s7` sublets — specifically **not** overwriting `s7`'s `rootlet` built-in syntax slot, which `s7` GC does not trace as a heap slot) resolved this cleanly across arbitrary GC cycles.
3. **Integer `eq?` (`api.scm` & multiple games):** Setting `(set! (*s7* 'scheme-version) 'r5rs)` in `s7_guile_shim.scm` aliases `eq?` -> `eqv?`, `memq` -> `memv`, and `assq` -> `assv`, matching Guile's immediate fixnum equality for card ranks and suits.
4. **`glenwood.scm` upstream restart quirk:** `glenwood.scm` defines `(def-save-var BASE-VAL 0)` at top level and does not reset `BASE-VAL` inside `(new-game)`. Both Guile and `s7` preserve `BASE-VAL` identically across `restart_game`, producing identical snapshots between backends.

---

## 4. Full 91-Game Differential Catalog Matrix (`Guile 3.0.12` vs `s7 11.9`)

All 91 playable games from `upstream/aisleriot/games/meson.build` passed seeds `{1, 2, 3}` (273 sessions) with **0 diffs**:

| # | Game ID | Status | # | Game ID | Status | # | Game ID | Status |
|---:|---|---|---:|---|---|---:|---|---|
| 1 | `accordion` | PASS (3/3) | 32 | `forty-thieves` | PASS (3/3) | 63 | `poker` | PASS (3/3) |
| 2 | `agnes` | PASS (3/3) | 33 | `fourteen` | PASS (3/3) | 64 | `quatorze` | PASS (3/3) |
| 3 | `athena` | PASS (3/3) | 34 | `freecell` | PASS (3/3) | 65 | `royal-east` | PASS (3/3) |
| 4 | `auld-lang-syne` | PASS (3/3) | 35 | `gaps` | PASS (3/3) | 66 | `saratoga` | PASS (3/3) |
| 5 | `aunt-mary` | PASS (3/3) | 36 | `gay-gordons` | PASS (3/3) | 67 | `scorpion` | PASS (3/3) |
| 6 | `australian-patience` | PASS (3/3) | 37 | `giant` | PASS (3/3) | 68 | `scuffle` | PASS (3/3) |
| 7 | `backbone` | PASS (3/3) | 38 | `glenwood` | PASS (3/3) | 69 | `seahaven` | PASS (3/3) |
| 8 | `bakers-dozen` | PASS (3/3) | 39 | `gold-mine` | PASS (3/3) | 70 | `sir-tommy` | PASS (3/3) |
| 9 | `bakers-game` | PASS (3/3) | 40 | `golf` | PASS (3/3) | 71 | `spider-three-decks` | PASS (3/3) |
| 10 | `bear-river` | PASS (3/3) | 41 | `gypsy` | PASS (3/3) | 72 | `spider` | PASS (3/3) |
| 11 | `beleaguered-castle` | PASS (3/3) | 42 | `hamilton` | PASS (3/3) | 73 | `spiderette` | PASS (3/3) |
| 12 | `block-ten` | PASS (3/3) | 43 | `helsinki` | PASS (3/3) | 74 | `straight-up` | PASS (3/3) |
| 13 | `bristol` | PASS (3/3) | 44 | `hopscotch` | PASS (3/3) | 75 | `streets-and-alleys` | PASS (3/3) |
| 14 | `camelot` | PASS (3/3) | 45 | `isabel` | PASS (3/3) | 76 | `ten-across` | PASS (3/3) |
| 15 | `canfield` | PASS (3/3) | 46 | `jamestown` | PASS (3/3) | 77 | `terrace` | PASS (3/3) |
| 16 | `carpet` | PASS (3/3) | 47 | `jumbo` | PASS (3/3) | 78 | `thieves` | PASS (3/3) |
| 17 | `chessboard` | PASS (3/3) | 48 | `kansas` | PASS (3/3) | 79 | `thirteen` | PASS (3/3) |
| 18 | `clock` | PASS (3/3) | 49 | `king-albert` | PASS (3/3) | 80 | `thumb-and-pouch` | PASS (3/3) |
| 19 | `cover` | PASS (3/3) | 50 | `kings-audience` | PASS (3/3) | 81 | `treize` | PASS (3/3) |
| 20 | `cruel` | PASS (3/3) | 51 | `klondike` | PASS (3/3) | 82 | `triple-peaks` | PASS (3/3) |
| 21 | `diamond-mine` | PASS (3/3) | 52 | `labyrinth` | PASS (3/3) | 83 | `union-square` | PASS (3/3) |
| 22 | `doublets` | PASS (3/3) | 53 | `lady-jane` | PASS (3/3) | 84 | `valentine` | PASS (3/3) |
| 23 | `eagle-wing` | PASS (3/3) | 54 | `maze` | PASS (3/3) | 85 | `wall` | PASS (3/3) |
| 24 | `easthaven` | PASS (3/3) | 55 | `monte-carlo` | PASS (3/3) | 86 | `westhaven` | PASS (3/3) |
| 25 | `eight-off` | PASS (3/3) | 56 | `napoleons-tomb` | PASS (3/3) | 87 | `whitehead` | PASS (3/3) |
| 26 | `elevator` | PASS (3/3) | 57 | `neighbor` | PASS (3/3) | 88 | `will-o-the-wisp` | PASS (3/3) |
| 27 | `eliminator` | PASS (3/3) | 58 | `odessa` | PASS (3/3) | 89 | `yield` | PASS (3/3) |
| 28 | `escalator` | PASS (3/3) | 59 | `osmosis` | PASS (3/3) | 90 | `yukon` | PASS (3/3) |
| 29 | `first-law` | PASS (3/3) | 60 | `peek` | PASS (3/3) | 91 | `zebra` | PASS (3/3) |
| 30 | `fortress` | PASS (3/3) | 61 | `pileon` | PASS (3/3) | | | |
| 31 | `fortunes` | PASS (3/3) | 62 | `plait` | PASS (3/3) | | | |
