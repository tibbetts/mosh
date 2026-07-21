# mobile-shell/mosh — reviewer profile & PR bar (research brief)

*Compiled from the last ~2 years of PRs/reviews on mobile-shell/mosh to guide
submitting our terminal-feature branches. Source: gh API, July 2026.*

## Who reviews (last ~2y, by review volume)

- **achernya** — lead / most exacting reviewer. Deep C++. Sets the bar.
- **zedinosaur** — maintainer; authored the OSC 8 hyperlink feature (#1360), our
  closest precedent; terminal-feature-friendly and responsive.
- **vapier** — build/portability/security (getrandom/getentropy, signals, NACL).
- **eminence** — CI, and catches correctness bugs (e.g. an off-by-substr-length).

Mosh is **low volume** (~8 merges since 2024) and **slow to merge** — several
terminal PRs sit open for months. Expect a high bar and patience.

## What they care about (evidenced)

1. **Forwards/backwards compatibility — achernya's top concern.** On #1394 he
   objected to passing state via environment variables over "concern about
   forwards and backwards compatibility." → **Our strongest card: every one of
   our feature branches makes ZERO wire/protocol change** (state syncs as
   escape sequences via `new_frame`; `apply_string` re-emulates them). Lead with
   this in each PR description.
2. **Citations for magic constants / escape sequences.** achernya on #1360:
   "Where did this come from? Can we have some sort of kConstants or citation?"
   → **Cite the spec** for each sequence (xterm `ctlseqs`, the kitty keyboard
   protocol doc, DEC STD 070) in a comment. We currently comment intent but
   rarely cite the source.
3. **C++ idioms & simplicity, anti-premature-optimization.** From #1360:
   - don't accept `shared_ptr` by reference (by value or pass contents);
   - skeptical of clever `shared_ptr`/pointer-chasing "optimizations";
   - watch SSO/copy-elision (`substr` into locals then `std::move` = pessimizing);
   - "this logic deserves a helper function" for anything nontrivial.
4. **Correctness edge cases** — index/`substr` length bugs get caught (eminence
   on #1360). Our OSC/param parsing (OSC 7/10/11/12, DECRQM, kitty) must be
   airtight on bounds.
5. **public-before-private** ordering in class definitions.
6. **Tests are expected**, and BOTH styles are accepted:
   - tmux-diff `.test` scripts for visible attributes (#1380 SGR faint/strike);
   - **in-process emulator unit tests** — #1394 adds
     `src/tests/terminal-osc-default-colors.cc` + Makefile.am + .gitignore,
     i.e. **the exact harness pattern we built independently.** Good: our
     approach is already blessed. Caveat: align naming/placement with theirs.
7. **clang-format 14** — CI-enforced (`DoozyX/clang-format-lint-action@0.16.2`,
   `clangFormatVersion: 14`). Newer local clang-format diverges.
8. **Small, focused PRs** — they merge tightly-scoped changes.

## In-flight work to deconflict against (all OPEN as of July 2026)

- **#1394 "terminal: answer OSC default color queries"** (amir-jakoby) —
  OSC 10/11/12 **queries** (the round-trip read). **Overlaps our PR12 (OSC
  10/11/12 set)** and touches the same test infra. Ours is complementary (set
  vs query) and far simpler (no wrapper/server handoff), but we must reference
  #1394 and coordinate. Our harness (`terminal-emulation.cc`) also overlaps
  their `terminal-osc-default-colors.cc` — propose one shared harness.
- **#1380 "SGR 2 faint / SGR 9 strikethrough"** (antonme) — parallel terminal
  attribute PR; uses the tmux-diff `.test`. No conflict, but shows the current
  bar for terminal features.
- **#1388 "remote IP in window title"**, **#1104 "additional OSC 52 clipboard
  types"** — other open terminal PRs; no direct overlap.

## Practical implications for our stack

- Emphasize "no wire change" in every PR body (compat = achernya's hot button).
- Add spec citations to each escape-sequence handler.
- Re-audit param/substr/index bounds in OSC 7, OSC 10/11/12, DECRQM, kitty.
- Coordinate PR1 (harness) + PR12 (colors) explicitly with #1394; consider
  offering the harness as shared infrastructure.
- Keep each PR small and independently reviewable (our stacking already does).
