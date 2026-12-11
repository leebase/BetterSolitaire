# AI Development Methodology — How BetterSolitaire Was Built

BetterSolitaire is a working public demonstration of the **AI Employee Factory** development methodology: building real, multi-platform desktop software with a structured team of specialized AI models operating under **human direction**, **division of intellectual labor**, and **evidence-based acceptance** — not vibe-coding and not trusting a single model's self-assessment.

This document is intentionally candid. It describes the exact roles, models, engineering process, real bugs caught by independent review, and remaining runtime checks that have not yet been performed on target hardware.

---

## 1. Core Principles

1. **Human Direction & Product Ownership:**
   Lee Harrington defined the product vision (bringing GNOME AisleRiot's 91 solitaire games natively to macOS, Windows, and **The Lunduke Computer Operating System** / Devuan Linux with a 90's-era look and feel), approved the architectural tradeoffs, chose the licensing posture, and set every phase boundary.
2. **Division of Intellectual Labor:**
   No single model planned, coded, and approved its own work. Distinct models were assigned to distinct organizational roles with explicit authority boundaries:

   | Role | Model | Authority & Responsibility |
   |---|---|---|
   | **Product Owner** | Lee Harrington (Human) | Vision, target platforms, scope, licensing & release decisions |
   | **Executive Advisor (XO)** | Executive Advisor | Architectural challenges, governance review, risk & publication checks |
   | **Chief of Staff / Planner** | **Gemini 4 Neon High** | Technical investigation, phase planning, worktree orchestration, visual inspection, integration & release verification |
   | **Supervisor / Plan Reviewer** | **Sol 6.2 High** | Adversarial review of every phase plan before implementation begins (`APPROVED_WITH_AMENDMENTS`) |
   | **Implementer** | **Gemini 4 Hydrogen High** | Writing C11 / Objective-C / Scheme-shim / Python code & tests inside isolated Git worktrees |
   | **Independent Reviewer** | **Opus 5.5 High** | Strictly **read-only** code audit, adversarial test execution, fuzzing, and final `ACCEPTED` / `REJECTED` verdict |

3. **Evidence-Based Acceptance:**
   Nothing merged to `main` because an implementer reported "tests pass." Every phase required:
   - A written Definition of Done (`docs/PHASE{0..4}-PLAN.md`) approved by the Supervisor **before** writing code.
   - Execution inside an isolated Git worktree (`~/worktrees/bettersolitaire/<phase>`).
   - Independent, read-only verification by **Opus 5.5 High** running tests, writing adversarial `/tmp` harnesses/fuzzers, inspecting binaries, and rendering screenshots.
   - Clean post-merge verification on `main` and retirement of the temporary worktree.

---

## 2. How an Architectural Challenge Shaped the Project

The project began with a straightforward intuition: replace GNOME AisleRiot's GTK + GNU Guile stack with a portable Scheme interpreter and native UIs.

Before commissioning a single line of implementation, the **XO challenged that assumption**: *"Why replace Guile at all? Replacing Guile sounds attractive until you discover how many subtle compatibility problems exist across ~90 games."*

Instead of arguing or capitulating, the **Chief of Staff** inspected all `24,503` lines of upstream GNOME AisleRiot `.scm` files and measured the actual compatibility surface:
- `94` files (`91` playable games)
- Only `20` C-to-Scheme host functions
- Only ~`23` non-R5RS Guile helpers and `1` custom macro
- **`0` GTK calls** inside the game logic

That evidence turned a risky hunch into a provable architecture:
- Embed **s7 Scheme 11.9** (single C file, `0BSD`) behind a 174-line Guile shim.
- Retain **GNU Guile 3.0** as a **permanent differential regression oracle** — not a disposable Phase 0 prototype — testing deals, moves, illegal rejections, undo/redo, options, hints, scoring, and win states across all 91 games.

---

## 3. Phased Execution & Transparent Commit History

The full development history is preserved on `main` so anyone can inspect the exact progression from plan → supervisor amendments → implementation → independent review findings → remediation:

| Phase | Deliverable | Supervisor Amendments | Independent Review Outcome | Merged Commit |
|---|---|---|---|---|
| **Phase 0** | C11 headless engine, SplitMix64 PRNG, s7 backend + shim, permanent Guile 3.0 oracle (`91/91` games, `0` diffs) | 2 rounds of precision amendments (`3d84c90`, `4cc71a4`, `55b6753`) | **1 blocking defect caught** -> fixed -> **ACCEPTED** | `525636b` |
| **Phase 1** | Native macOS AppKit app, pure-C layout core (`bs_layout.c`), uniform SVG deck pipeline (4 decks) | 6 amendments (`77d858f`) | **3 blocking defects caught** -> fixed -> **ACCEPTED** | `33b4d5b` |
| **Phase 2** | Full keyboard navigation, statistics & streaks, Favorites + 91-game Picker, 7 decks (385 PNGs), PCM sound | 6 amendments (`08443b0`) | **ACCEPTED on Pass 1** (0 blockers) | `fc94d2d` |
| **Phase 3** | Shared pure-C controller/gesture/stats/INI core + Win32/GDI+ x86_64 `.exe` via `zig cc` | 6 amendments (`3dd1c82`) | **ACCEPTED** + polish delta (`aa1e982`) **ACCEPTED** | `aa1e982` |
| **Phase 4** | Devuan / **The Lunduke Computer Operating System** 90's-era Linux frontend, pure-C PNG codec, SDL 2.0.14 `dlopen` loader, `95 Desktop Teal` theme, x86_64 ELF & tarball | 6 amendments (`054bf9a`) | **REJECTED on Pass 1** (B1 + N1–N8) -> fixed (`25fc1fa`) -> **ACCEPTED** | `25fc1fa` |

---

## 4. Real Defects Caught by Independent Review

Independent review was not rubber-stamping. Across Phases 0–4, **Opus 5.5 High** caught real engineering bugs that passed the implementer's initial test runs:

1. **Phase 0 — Broken Stale-`.go` Cache Test (`525636b`):**
   The initial stale-bytecode isolation test set `GUILE_LOAD_COMPILED_PATH` *after* Guile had already initialized, making the test vacuous. Independent review caught it; remediation spawned a fresh child process with a poisoned `.go` file in `%compile-fallback-path` to prove stale bytecode is genuinely ignored.
2. **Phase 1 — Off-Board Deck Collapse & Rapid Stock Double-Clicks (`33b4d5b`):**
   - `fourteen.scm` places its unused deck at `x = 3006` (far off-board). Including it in bounding-box calculations collapsed visible cards to `0.35 px` wide.
   - Rapidly clicking the stock pile triggered macOS `clickCount == 2`, causing the second click to be dropped in games without double-click handlers.
   Both were caught in review and fixed with permanent regression assertions in `tests/test_layout.c` and the AppKit smoke suite.
3. **Phase 3 — Win32 Dialog `WM_NCCREATE`, `WM_QUIT`, and Modal Nesting (`aa1e982`):**
   Review caught four custom Win32 dialogs returning `TRUE` instead of `DefWindowProcW` on `WM_NCCREATE` (blanking dialog titles), a nested modal loop not re-posting `WM_QUIT`, a possible nested win prompt while a modal was open, an unchecked `CloseHandle`, and a loose seed parser. All fixed and re-verified under `-Werror`.
4. **Phase 4 — Headless Linux Smoke Blocker, Tarball `uid 501`/`dialout` Leak & Texture UAF (`25fc1fa`):**
   - **B1 (Blocking):** `--smoke-test` initialized `SDL_INIT_VIDEO | SDL_INIT_TIMER`, which works on macOS (Cocoa video driver) but crashes with `"No available video device"` on a headless Linux server or container without X11/Wayland. Opus reproduced the failure locally via `SDL_VIDEODRIVER=x11`, rejected Pass 1, and required switching smoke mode to `SDL_INIT_EVENTS | SDL_INIT_TIMER` plus adding a permanent `SDL_VIDEODRIVER=x11` gate to `make test-linux-ui`.
   - **N1 (Packaging hygiene & security):** Tarball entries inherited the build machine's `uid=501 / gid=20 (staff)` — which maps to `dialout` on Debian/Devuan if extracted with `sudo tar -xzf` and leaked the builder's username. Fixed with a deterministic `tarfile` filter (`uid=0, gid=0, uname="", gname=""`, fixed `mtime`, `gzip mtime=0`) verified bit-for-bit across rebuilds.
   - **N2 (Hidden use-after-free inside SDL):** Smoke teardown called `SDL_DestroyRenderer` *before* `bs_retro_ui_set_renderer(NULL)`, causing 56 `SDL_DestroyTexture` calls against an already-destroyed renderer (invisible to ASan because SDL itself wasn't ASan-instrumented). Fixed by tearing down textures before the renderer.
   - **N3–N6:** Closed deferred win/game-over prompt edge cases on focus loss/menu commands, added missing negative PNG Huffman/IDAT tests (after Opus fuzzed `bs_png.c` with ~306k inputs under ASan/UBSan), surfaced directory `fsync` errors, and hardened `check_linux_elf.py` against missing `DT_VERNEED`.

Every one of those findings is concrete proof of why separating implementation from read-only independent review matters.

---

## 5. By the Numbers (`main` @ `b5db8c2`)

- **Original code written by the AI crew:** `28,281` lines across `60` files (`4,585` engine/shim + `4,139` shared UI core & pure-C PNG + `5,328` macOS AppKit + `4,934` Lunduke/Devuan Linux 90's UI + `2,757` Win32/GDI+ + `5,414` tests/audits + `1,124` build/asset scripts).
- **Unmodified open-source game rules reused:** `24,503` lines (`94` GNOME AisleRiot `.scm` files, `0` lines modified).
- **Vendored open-source Scheme VM:** `106,224` lines (`s7 11.9`, `0BSD`).
- **Compiler warnings across all original code (`-std=c11 -Wall -Wextra -Werror`):** **`0`**.
- **Differential oracle diffs across all 91 games (`273` seeded sessions, `3,459` actions):** **`0`**.
- **Memory errors / leaks under ASan, UBSan, and macOS `leaks`:** **`0`**.

---

## 6. Honest Disclosure of Environmental Limits

Responsible engineering means stating clearly what **has** been verified and what **has not**:

- **Verified live on Apple Silicon macOS:** The complete C11 engine, GNU Guile 3.0 differential oracle, ASan/UBSan/leaks checks, pure-C PNG codec (all 385 deck cards + ~306k fuzz inputs), SDL 2.0.14 ABI struct/offset parity + `dlopen` headless (`SDL_VIDEODRIVER=x11`) 90's UI smoke suite, ELF64/PE32+ static binary audits, and the native macOS AppKit application.
- **Not yet interactively booted on native target hardware:** Because all builds and audits ran on an ARM64 Mac, neither the cross-compiled `x86_64` Linux ELF nor the `x86_64` Windows `.exe` has yet been run interactively on a physical/VM **Lunduke OS / Devuan Linux** desktop or **Windows** PC. Exact post-release runtime verification checklists are tracked openly in [docs/PHASE4-REPORT.md §3](docs/PHASE4-REPORT.md#3-pending-x86-64-linux--devuan--lunduke-os-runtime-verification-checklist) and [docs/PHASE3-REPORT.md](docs/PHASE3-REPORT.md).

Community testing and bug reports from real **Lunduke OS**, **Devuan**, and **Windows** machines are enthusiastically welcome — see [CONTRIBUTING.md](CONTRIBUTING.md).
