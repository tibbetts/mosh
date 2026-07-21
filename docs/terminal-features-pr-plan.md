# Modern Terminal Features — PR Decomposition & Integration Plan

> **For agentic workers:** each PR below is sized to be independently reviewable
> and mergeable. When you pick one up, expand it into a full TDD task list using
> `superpowers:writing-plans` before touching code.

**Goal:** Land the roadmap in `modern-terminal-features.md` as a sequence of
small, upstreamable PRs that follow mosh's established conventions, ordered so
each builds on merged work and the risky pieces come last.

**Companion doc:** feature rationale, buckets (A/B/C), and priorities live in
[`modern-terminal-features.md`](./modern-terminal-features.md). This doc is only
about *how to slice and land the work*.

## Status: all 12 PRs implemented

Every PR below is committed on its own branch (stacked on the previous, base =
upstream `master` at `decd9b7`), each test-first via the unit harnesses,
clang-format-14 clean, full build green. Branch → commit:

| PR | Branch | Commit |
|----|--------|--------|
| 1 harness | `terminal-emulation-unit-test` | `7486a72` |
| 2 cursor shape (DECSCUSR) | `cursor-shape-decscusr` | `a9a7af4` |
| 3 synchronized output (2026) | `synchronized-output` | `a60e7dc` |
| 4 DECRQM | `decrqm-mode-query` | `4c0e015` |
| 5 XTVERSION | `xtversion` | `9b01836` |
| 6 kitty kbd: state+query | `kitty-keyboard-state` | `6052a82` |
| 7 kitty kbd: replay | `kitty-keyboard-replay` | `15e5eda` |
| 8 kitty kbd: prediction carve-out | `kitty-keyboard-prediction` | `4d23fac` |
| 9 modifyOtherKeys | `modify-other-keys` | `4cd1758` |
| 10 alternate screen | `alternate-screen` | `172fc77` |
| 11 OSC 7 (cwd) | `osc7-cwd` | `f18c30d` |
| 12 OSC 10/11/12 colors | `osc-default-colors` | `4359f30` |

**Still needed before merge:** the tmux-based e2e emulation tests (CI only — no
tmux locally) and human review, especially for PR10 (alternate screen). PR8's
cross-directory compile also generates `src/frontend/.dirstamp`; add `.dirstamp`
to `.gitignore` when finalizing that PR. Follow-ups documented in commits: OSC 4
palette-by-index (PR12), narrowing the kitty/modifyOtherKeys prediction gate to
specific flags if latency preservation is wanted.

## Progress & revisions

- **Reorder (done):** the unit-test harness moved to the front. Cursor shape,
  DECRQM, XTVERSION, and the keyboard PRs are all bucket B/C features whose
  effect (host replies / client-bound sequences) is invisible to tmux's
  `capture-pane`, so they cannot be tested by the `emulation-*.test` diff and
  can't satisfy TDD's red step without a unit harness. The harness is therefore
  the real PR1.
- ✅ **PR1 — terminal-emulator unit-test harness** — branch
  `terminal-emulation-unit-test`. Drives the emulator in-process and inspects
  `read_octets_to_host()`, the `Framebuffer`, and `Display::new_frame()`.
- ✅ **PR2 — DECSCUSR cursor shape** — branch `cursor-shape-decscusr` (stacked on
  PR1). Test-first via the harness.
- **CI clang-format pin (important):** `.github/workflows/clang-format.yml` runs
  `DoozyX/clang-format-lint-action@v0.16.2` with `clangFormatVersion: 14`.
  Newer local clang-format (e.g. 22) formats differently and will make files CI
  fails on look "clean" locally. **Format with clang-format 14** (e.g.
  `pip install 'clang-format==14.0.6'` in a venv) before pushing.

---

## What a good mosh terminal PR looks like (derived from the codebase)

Every PR below must satisfy these, which we reverse-engineered from the OSC 8
hyperlink series (the most recent comparable feature) and the CI config:

1. **One feature per PR**, matching the granularity of the OSC 8 commits
   (`Add OSC8 hyperlink support` → `Add a test for OSC 8 hyperlink support` →
   review follow-ups). Feature + its test may share a PR.
2. **The 3-part state pattern** for any screen-state (bucket A) feature — miss a
   part and the diff sync silently breaks:
   - add the field to `DrawState` (`src/terminal/terminalframebuffer.h`, init in
     `terminalframebuffer.cc`);
   - add it to `DrawState::operator==` (`terminalframebuffer.h`) so `new_frame`
     detects the change;
   - emit the enable/disable/transform sequence in
     `TerminalDisplay::new_frame` (`src/terminal/terminaldisplay.cc`, alongside
     the existing bracketed-paste / mouse / focus stanzas ~lines 278–316).
3. **No wire-protocol change.** State is synchronized by transmitting the escape
   sequences `new_frame` emits, *not* by serializing structs
   (`Complete::diff_from` → `display.new_frame`). New `DrawState` fields are
   server-internal and reconstructed on the client via emitted sequences — so
   **no protobuf edits, no version bump, no back-compat risk.** Call this out in
   the PR description; it makes review easy.
4. **A differential test against tmux** when the feature affects visible cell
   content, following `src/tests/emulation-attributes-*.test`: emit the
   sequences, let the harness diff mosh vs tmux, gate with `tmux_check <maj>
   <min>` if it needs a minimum tmux, and register the file in the `displaytests`
   list in `src/tests/Makefile.am`. (See "Testability" below — query/input
   features can't use this and need the small unit harness from PR 3.)
5. **clang-formatted.** CI runs `clang-format` lint on PRs (`.clang-format`,
   Mozilla base, 116-col). Run it before pushing.
6. **Commit messages** imperative and terse, matching the log
   (`Add DECSCUSR cursor-shape support`).

---

## Testability: two tiers

- **Content-visible features** (cursor content, alt-screen, sync'd redraw) →
  the tmux-diff `.test` harness works directly. Preferred.
- **Query replies (bucket C) and input-encoding (bucket B)** → the harness
  captures *screen content*, not bytes sent host-ward (`terminal_to_host`) or
  keyboard input, so it can't verify these. **PR 3 adds a tiny unit-test program**
  (a `check_PROGRAMS` entry modeled on `src/tests/base64.cc`) that feeds byte
  sequences to an `Emulator` and asserts on `terminal_to_host`. Every later
  query/keyboard PR reuses it. This is the one piece of new test infrastructure;
  isolating it in PR 3 keeps the rest of the series conventional.

---

## Recommended merge order

```
A. Foundations (safe, establish the pattern)
   PR1  DECSCUSR cursor shape ............ bucket A, screen-state
   PR2  Synchronized output (2026) ....... bucket A, screen-state

B. Query machinery (unlocks feature-detection; adds the unit harness)
   PR3  Unit test harness + DECRQM ....... bucket C   (depends: PR2 for a mode to report)
   PR4  XTVERSION reply .................. bucket C   (depends: PR3 harness)

C. Keyboard modernization (biggest Claude Code / Herdr win)
   PR5  Kitty kbd: state + CSI ? u query . bucket B/C (depends: PR3 harness)
   PR6  Kitty kbd: replay to client ...... bucket A   (depends: PR5)
   PR7  Kitty kbd: prediction carve-out .. bucket B   (depends: PR5)
   PR8  modifyOtherKeys ................. bucket B/C (depends: PR5–7 machinery)

D. Structural, high-risk (isolate, land last)
   PR9  Alternate screen buffer (1049) ... bucket A, structural

E. Tier-3 niceties (independent, any order, optional)
   PR10 OSC 7 (report cwd)
   PR11 OSC 4/10/11/12 palette set
   (later) OSC 52 read behind opt-in · OSC 133 · notifications · pixel mouse 1016
```

Deliberately parallelizable: A, and E are independent of each other; C depends
only on PR3's harness; D is standalone.

---

## The PRs

Each entry: scope · bucket & size · files · test · dependencies.

### PR1 — DECSCUSR cursor shape (`CSI Ps SP q`)
- **Scope:** parse `CSI Ps SP q` (space intermediate, final `q`); model
  block/underline/bar × blink/steady; replay to client.
- **Bucket A · Small.** Ideal first PR: self-contained, exercises the full
  3-part pattern, no new infrastructure.
- **Files:** `terminalframebuffer.h` (add `cursor_shape` enum + field +
  `operator==`), `terminalframebuffer.cc` (init), `terminalfunctions.cc`
  (register a `Function` for `SP q`), `terminaldisplay.cc` (emit in `new_frame`).
- **Test:** `src/tests/emulation-cursor-shape.test` following the OSC 8 test;
  emit DECSCUSR variants followed by text, verify text parity with tmux (proves
  the sequence is consumed and doesn't corrupt following output). Register in
  `Makefile.am`. *Note in the PR that cursor glyph shape isn't captured by
  capture-pane, so the test is a consumption/no-corruption check.*
- **Deps:** none.

### PR2 — Synchronized output (mode `?2026`)
- **Scope:** model the `?2026` set/reset flag and replay it to the client. (mosh
  already *swallows* the mode harmlessly; this makes it explicit and lets PR3
  report it.) Frame-boundary optimization is **out of scope** — keep this PR
  trivial; propose the optimization separately if wanted.
- **Bucket A · Small.**
- **Files:** `terminalframebuffer.h` (`synchronized_output` field + `operator==`),
  `terminalframebuffer.cc` (init), `terminalfunctions.cc` (`case 2026` in
  `get_DEC_mode`), `terminaldisplay.cc` (emit `?2026h/l` in `new_frame`).
- **Test:** `emulation-sync-output.test`; wrap a redraw in `?2026h … ?2026l`,
  verify final content matches tmux (gate `tmux_check 3 4`).
- **Deps:** none (but merge before PR3 so DECRQM has 2026 to report).

### PR3 — Unit test harness + DECRQM (`CSI ? Ps $ p`)
- **Scope:** (a) add a `check_PROGRAMS` unit test that drives an `Emulator` and
  asserts on `terminal_to_host` (model on `src/tests/base64.cc`; wire into
  `src/tests/Makefile.am` `check_PROGRAMS`/`TESTS`); (b) implement DECRQM —
  reply `CSI ? Ps ; val $ y` from mosh's model for each mode it knows (mouse
  modes, bracketed paste `2004`, focus `1004`, alt-scroll `1007`, sync `2026`,
  origin/wrap/etc.), `val`=1 set / 2 reset / 0 unknown.
- **Bucket C · Medium.** Two logical pieces but they ship together because the
  harness is what makes DECRQM testable.
- **Files:** `terminalfunctions.cc` (route the `$` intermediate + `p` final,
  private variant; map modes via `get_DEC_mode` presence + the mouse specials),
  `terminaldispatcher.{h,cc}` if the `$` intermediate needs routing,
  `src/tests/decrqm.cc` (new), `src/tests/Makefile.am`.
- **Test:** the new unit program: feed `CSI ? 2004 $ p`, assert reply bytes;
  repeat for set/reset/unknown modes.
- **Deps:** PR2 (so 2026 is reportable). The harness half has no deps.

### PR4 — XTVERSION (`CSI > q` → `DCS >|mosh(<ver>) ST`)
- **Scope:** reply to the version query with mosh's name+version.
- **Bucket C · Small.**
- **Files:** `terminalfunctions.cc` (register `>`+`q`), reuse `PACKAGE_VERSION`.
- **Test:** unit harness from PR3 — assert exact reply bytes.
- **Deps:** PR3 (harness).

### PR5 — Kitty keyboard protocol: state model + query
- **Scope:** parse the three control sequences — push `CSI > flags u`, pop
  `CSI < u`, set `CSI = flags ; mode u` — maintain the enhancement-flag **stack**
  in `DrawState`, and answer the current-flags query `CSI ? u` from the model.
  **No client replay and no prediction change yet** (those are PR6/PR7).
- **Bucket B/C · Medium.** Splitting kitty into 3 PRs keeps each reviewable.
- **Files:** `terminalframebuffer.h` (flag-stack field + `operator==`),
  `terminalframebuffer.cc` (init), `terminalfunctions.cc` (the `u`-final
  sequences with `>`/`<`/`=`/`?`).
- **Test:** unit harness — push/pop/set flags, assert `CSI ? u` reply reflects
  the top of stack.
- **Deps:** PR3 (harness).

### PR6 — Kitty keyboard: replay enable/flags to the client
- **Scope:** emit the current keyboard-protocol flags in `new_frame` so the
  client's real terminal (if kitty-capable) starts encoding that way; restore on
  reset. Completes the 3-part pattern begun in PR5.
- **Bucket A · Small.**
- **Files:** `terminaldisplay.cc` (`new_frame` stanza), possibly a small helper
  in `terminalframebuffer.*`.
- **Test:** hard to assert end-to-end (needs a kitty-capable client terminal);
  add a `new_frame`-level unit assertion that the enable bytes are emitted when
  the flag transitions. Document the manual end-to-end check (run a kitty-proto
  app under mosh in a supporting terminal).
- **Deps:** PR5.

### PR7 — Kitty keyboard: exclude encoded input from prediction
- **Scope:** when a keyboard-enhancement mode is active, stop the speculative
  local-echo engine from predicting keystrokes (encoded keys must not be
  mis-echoed).
- **Bucket B · Small–Medium.**
- **Files:** `src/frontend/terminaloverlay.cc` (guard prediction on the active
  flag), reading the mode from the framebuffer state.
- **Test:** extend `src/tests/prediction-*.test` or add one asserting no
  prediction occurs while the mode is active.
- **Deps:** PR5 (state), practically after PR6.

### PR8 — modifyOtherKeys (`CSI > 4 ; Ps m`, query `CSI ? 4 m`)
- **Scope:** xterm's older modified-key encoding; reuses the keyboard-state +
  replay + prediction-carveout machinery from PR5–7.
- **Bucket B/C · Small (given PR5–7).**
- **Files:** same set as PR5–7, incremental.
- **Test:** unit harness for the query reply; prediction test as in PR7.
- **Deps:** PR5–7.

### PR9 — Alternate screen buffer (`?1049`, `?1047`, `?47`)
- **Scope:** give `Framebuffer` a second row-store + saved cursor; swap on
  enter/leave; replay smcup/rmcup to the client (`terminaldisplay.h` already
  carries `smcup/rmcup`). Decide and document the scrollback policy explicitly.
- **Bucket A · Large / High-risk / structural.** Land **last** and alone. If the
  reviewer prefers, split into 9a (buffer model + unit tests, no mode wiring) and
  9b (wire `1049/1047/47` + client replay) — but 9a isn't independently valuable,
  so default to one well-tested PR.
- **Files:** `terminalframebuffer.{h,cc}` (buffer model + save/restore),
  `terminalfunctions.cc` (mode handling), `terminaldisplay.cc` (replay).
- **Test:** content-visible → tmux-diff `.test` (enter alt screen, draw, leave,
  verify primary restored) plus focused unit tests on the buffer swap.
- **Deps:** none technically; sequence last to avoid rebasing the smaller PRs
  over a big structural change.

### PR10 — OSC 7 (report working directory)
- **Scope:** store the OSC 7 string in framebuffer state and replay it to the
  client. Bucket A · Small.
- **Files:** `terminaldispatcher.cc` (`OSC_dispatch`), `terminalframebuffer.*`,
  `terminaldisplay.cc`.
- **Test:** tmux-diff not applicable (no visible content); assert state set +
  replay emitted via unit-style check.
- **Deps:** none.

### PR11 — OSC 4/10/11/12 palette/color **set** (query deferred)
- **Scope:** honor palette/default-fg/bg/cursor color *set* forms (bucket A).
  The *query* forms (bucket C, round-trip) are a separate later PR — set first.
- **Files:** `terminaldispatcher.cc`, `terminalframebuffer.*`, `terminaldisplay.cc`.
- **Test:** tmux-diff where the color change is visible; else unit assertion.
- **Deps:** none.

### Deferred (documented, not scheduled)
OSC 52 clipboard **read** (security — behind explicit opt-in, reply-empty rather
than hang) · OSC 133 shell-integration marks · desktop notifications (OSC 9/777)
· mouse pixel mode `?1016` · XTGETTCAP · inline graphics (**out of scope** — no
image model).

---

## Self-review notes

- **Roadmap coverage:** PRs 1–11 cover every Tier-1 and Tier-2 item in
  `modern-terminal-features.md`; Tier-3 is PR10/11 + the documented-deferred set.
- **Dependency consistency:** the only shared new machinery is PR3's unit harness
  (consumed by PR4, PR5, PR8) and PR5's keyboard-flag state (consumed by PR6–8).
  No PR references a field or helper defined only in a *later* PR.
- **Naming:** keep the `DrawState` fields consistently named across PRs
  (`cursor_shape`, `synchronized_output`, `keyboard_flags`) and reflected in
  `operator==` in the same PR that introduces them.

---

## Suggested next step

Pick the first PR and I'll expand it into a full `superpowers:writing-plans` TDD
task list (failing test → run → implement → pass → commit), then we can execute
it. **PR1 (DECSCUSR)** is the natural opener — smallest, no new infrastructure,
and it establishes the 3-part pattern the reviewer will see repeated. Or, if the
Claude Code / Herdr keyboard win is the priority, we start the PR3 → PR5 spine.
