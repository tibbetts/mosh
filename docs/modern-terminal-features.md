# Modern Terminal Features in Mosh — Support Status & Roadmap

*Working document. Grounded in an audit of `src/terminal/` at the current tree
(mosh 1.4.0, master synced to upstream). File/line references are to the tree as
of this writing and are meant as starting points, not exact anchors.*

## Why this document exists

The goal is to make mosh comfortable to drive modern TUIs — **Claude Code**,
**tmux**, and similar full-screen dev tools — which lean on terminal features
that didn't exist (or weren't common) when mosh was written in 2012. The good
news from the audit: **mosh 1.4 already supports most of the important ones.**
The remaining gaps are a small, well-defined set, and this document prioritizes
them.

> **Herdr** ([herdr.dev](https://herdr.dev/agent-guide.md)) is a **tmux-like
> terminal multiplexer purpose-built for AI coding agents**: a background server
> owns the real PTYs and clients attach to render them, so panes keep running
> when the human detaches or drops SSH — the same persistence goal as mosh, one
> layer up. Two of its defining traits map directly onto the gaps below:
>
> - **Mouse-first.** Unlike tmux, "the whole UI is clickable — panes, tabs,
>   workspaces, split borders, right-click menus," plus drag-to-resize and
>   drag-select copy. That leans hard on button-event/motion tracking + SGR
>   encoding — which **mosh 1.4 already supports** (§2).
> - **Modern keyboard protocol with a legacy fallback.** It advertises that it
>   "transmits even in terminals without a modern keyboard protocol" and warns
>   about `ctrl+alt` chord safety — i.e. it wants disambiguated modified keys
>   when the terminal offers them. That's exactly the **kitty keyboard protocol
>   gap (§3.3)**, and mosh sits in the middle of it.
>
> Nothing exotic surfaced (no inline graphics, no bespoke protocol), so the
> feature universe below covers Herdr fully. Running Herdr *inside* mosh is a
> stacked-multiplexer case: both persist independently, and mosh's job is simply
> to render Herdr's output faithfully and pass its mouse/keyboard bytes through.

---

## 1. The one architectural fact that governs everything

Mosh is **not a passthrough**. Unlike SSH (which shuttles bytes) or tmux (which
emulates and re-emits), mosh-server runs a **complete terminal emulator** that
maintains an authoritative **screen-state model** (`Framebuffer`), and
synchronizes a *diff* of that model to mosh-client, which re-renders it onto the
user's real terminal. Keystrokes and mouse events flow the other way as an
opaque byte stream (`terminal_to_host`).

This single fact sorts every terminal feature into one of three buckets, and the
bucket predicts how hard the feature is to add:

| Bucket | What it means for mosh | Difficulty | Examples |
|---|---|---|---|
| **A. Screen-state** | mosh models the state, then replays the right enable/disable/output sequences to the client during the frame diff. Fits the architecture perfectly. | Easy–Medium | colors, text styles, title, hyperlinks, mouse *mode* flags, bracketed-paste *mode* |
| **B. Input-encoding** | The app enables a mode that changes how the *client's* keyboard/mouse should encode events. mosh must (a) track the mode flag so the framebuffer replays it to the client, and (b) forward the resulting input bytes verbatim host-ward. Prediction/local-echo can't model the fancy encodings, so those inputs just aren't predicted (fine). | Medium | kitty keyboard protocol, `modifyOtherKeys`, mouse SGR/pixel encodings |
| **C. Round-trip query** | The app asks the terminal a question and *blocks on the reply* (capability probes, clipboard reads, palette/cursor-position queries). mosh sits in the middle and must synthesize the answer **from its own model, on the server, immediately** — it can't defer to the client's real terminal without adding a full network round-trip and breaking the prediction model. | Hard / requires judgment | DECRQM, XTGETTCAP, OSC 52 *read*, palette queries |

**Design rule of thumb:** Bucket A is "just do it." Bucket B is "track the flag,
pass the bytes." Bucket C is "answer from the model, or answer honestly that you
don't support it — never leave the app blocking." The worst failure mode is a
Bucket-C query that gets no reply: the app hangs or times out.

A second architectural note: mosh's signature feature is **speculative local
echo / prediction** (`terminaloverlay.cc`). It only predicts plain character
keystrokes. Anything routed through a Bucket-B protocol simply bypasses
prediction — acceptable, but worth remembering when a feature interacts with
typing latency (e.g. bracketed paste).

---

## 2. What mosh 1.4 already supports

This is more than the project's old reputation suggests. Verified in the tree:

| Feature | Sequence(s) | Where | Notes |
|---|---|---|---|
| **Mouse reporting** | `?9` (X10), `?1000` (click), `?1002` (button/drag), `?1003` (any-motion) | `terminalfunctions.cc` `CSI_DECSM`; `terminalframebuffer.h` `MouseReportingMode` | Full set of tracking modes modeled and replayed to client. Covers Herdr's drag-to-resize borders and drag-select. |
| **Mouse encoding** | `?1005` (UTF-8), `?1006` (SGR), `?1015` (urxvt) | `CSI_DECSM`; `MouseEncodingMode` | SGR (1006) — the one modern apps want — is supported. |
| **Focus events** | `?1004` | `get_DEC_mode` / `terminaldisplay.cc` | App gets notified on focus in/out. |
| **Alternate scroll** | `?1007` | `get_DEC_mode` | Wheel → arrow keys in pagers. |
| **Bracketed paste** | `?2004` | `get_DEC_mode`, replayed in `terminaldisplay.cc` | Critical for Claude Code (multi-line paste ≠ submit). |
| **True color (24-bit)** | `SGR 38;2;r;g;b` / `48;2;…` | `CSI_SGR`, `make_true_color`, `true_color_mask` | Full RGB, round-tripped through the framebuffer. |
| **256-color** | `SGR 38;5;n` / `48;5;n` | `CSI_SGR` | Indexed palette. |
| **OSC hyperlinks** | `OSC 8 ; params ; URI` | `OSC_8`, `set_hyperlink` | Clickable links preserved. |
| **OSC clipboard (copy)** | `OSC 52 ; c ; <base64>` | `OSC_dispatch`, `set_clipboard` | Copy-to-clipboard from remote apps. **Read is not supported** (see gaps). |
| **Window/icon title** | `OSC 0/1/2` | `OSC_dispatch` | Title propagation. |
| **Device attributes** | Primary DA (`CSI c` → `?62c` vt220), Secondary DA | `CSI_DA`, `func_CSI_SDA` | Apps that probe with DA get a sane identity. |
| **Cursor position report** | DSR (`CSI 6n`) | `func_CSI_DSR` | Answered from the model. |
| **Core VT100/220** | cursor moves, scroll region, ED/EL, IL/DL, ICH/DCH, tabs, origin/wrap, reverse video, app-cursor-keys, DECSTR soft reset | `terminalfunctions.cc` | Solid base. |
| **Unicode/UTF-8** | wide chars, combining chars | terminal core | Mosh's historically strong point. |

**Takeaway:** For a plain interactive session, Claude Code and tmux should
already look correct in mosh 1.4 — true color, mouse, and bracketed paste all
work. The gaps below are about the *last mile* of modern TUI polish and, in one
or two cases, avoiding hangs.

---

## 3. The gaps — prioritized for Claude Code, tmux, and modern TUIs

Each item: what it is · who needs it · bucket & difficulty · implementation
sketch · files to touch.

### Tier 1 — highest impact, do these first

#### 3.1 Synchronized output (mode `?2026`)
- **What:** App wraps a screen update in `CSI ?2026h … CSI ?2026l` so the
  terminal displays it atomically (no tearing/flicker mid-repaint).
- **Who:** Claude Code, tmux 3.4+, most modern TUIs emit it constantly.
- **Bucket:** A (screen-state flag). **Difficulty:** Low.
- **Why it matters for mosh specifically:** mosh already batches its own frames,
  so 2026 is partly *moot for rendering* — but today mosh **silently ignores the
  set/reset** because `2026` isn't in `get_DEC_mode`. That's mostly harmless
  (the mode toggles are swallowed, not printed as garbage — verify this). The
  real win is **(a)** cleanly modeling the flag so DECRQM (3.5) can *honestly
  report support*, and **(b)** optionally using begin/end-sync as a **frame
  boundary hint** to align mosh's own frame emission, reducing intermediate
  frames the client would otherwise render.
- **Sketch:** Add `bool synchronized_output` to `DrawState`; add `case 2026` to
  `get_DEC_mode`. Optionally, in the emulator, treat the `2026l` (end) as a
  signal to flush a frame. Advertise via DECRQM.
- **Files:** `terminalframebuffer.h` (flag), `terminalfunctions.cc`
  (`get_DEC_mode`), optionally `terminal.cc` / frame logic.

#### 3.2 DECRQM — request mode status (`CSI ? Ps $ p`)
- **What:** App asks "is mode Ps set/supported?" Terminal replies
  `CSI ? Ps ; val $ y` (val: 0 unknown, 1 set, 2 reset, 3 permanently set, 4
  permanently reset).
- **Who:** tmux and modern TUIs probe **2026**, **1049**, kitty keyboard, etc.
  before using them, and fall back gracefully **only if they get an answer**.
- **Bucket:** C (round-trip query). **Difficulty:** Low–Medium.
- **Why it matters:** This is the correct, non-hacky way for apps to feature-
  detect. mosh can answer *authoritatively from its own model* — it knows which
  modes it implements — with **zero network round-trip**, because the answer
  lives on the server. Today mosh doesn't implement DECRQM at all, so probing
  apps get silence and must time out or assume "unsupported."
- **Sketch:** Register a handler for CSI with the `$` intermediate and final
  `p`, private (`?`) variant. Map each queried mode to its known state via a
  small table (reuse `get_DEC_mode` presence + the mouse/encoding specials).
  Append the reply to `terminal_to_host`.
- **Files:** `terminalfunctions.cc` (new `Function`), possibly
  `terminaldispatcher` to route the `$` intermediate.

#### 3.3 Kitty keyboard protocol (`CSI > flags u` / `CSI = flags ; mode u` / `CSI ? u`)
- **What:** Modern keyboard input protocol: disambiguates keys, reports
  key-release, and encodes modifiers for *all* keys (so apps can tell
  `Enter` from `Shift+Enter` from `Ctrl+Enter`, etc.).
- **Who:** **Claude Code** (uses it to distinguish submit vs. insert-newline and
  other chords), **Herdr** (disambiguated `ctrl+alt`/prefix chords; it explicitly
  wants a modern keyboard protocol when available), editors (helix, neovim), and
  tmux passes it through.
- **Bucket:** B (input-encoding) + a small C piece (the `CSI ? u` query to read
  current flags). **Difficulty:** Medium.
- **Why it matters:** Without it, mosh's client keyboard reports legacy
  encodings and Claude Code can't see the key chords it wants. This is probably
  **the single most impactful gap for Claude Code specifically.**
- **Sketch:**
  1. Model the protocol flag **stack** in `DrawState` (push/pop enhancement
     flags).
  2. Replay the enable/flags to the client in the frame diff (so the client's
     real terminal — if it supports kitty keyboard — starts encoding that way).
  3. Answer the `CSI ? u` query from the model (Bucket C).
  4. Pass the resulting input bytes host-ward verbatim; **exclude them from the
     prediction engine** (`terminaloverlay.cc`) so speculative echo doesn't
     mis-predict encoded keys.
- **Caveat:** End-to-end benefit requires the *client's* real terminal to
  support kitty keyboard too. mosh's job is to not get in the way and to model
  the state so both ends agree.
- **Files:** `terminalframebuffer.h` (flag stack), `terminalfunctions.cc`
  (CSI `u` with `>`/`=`/`?`), `terminaldisplay.cc` (replay), and a carve-out in
  `terminaloverlay.cc`.

#### 3.4 Alternate screen buffer (`?1049`, `?1047`, `?47`)
- **What:** The classic "enter full-screen app" switch: save the primary screen +
  cursor, switch to a fresh alternate buffer, restore on exit.
- **Who:** tmux, Claude Code's full-screen UI, vim, less, anything full-screen.
- **Bucket:** A (screen-state), but **structurally invasive**. **Difficulty:**
  Medium–High.
- **Why it matters / current behavior:** mosh **does not model a distinct
  alternate buffer** — `1049` isn't in `get_DEC_mode`, so it's silently ignored.
  Full-screen apps still *look* right because they redraw everything, but:
  the primary screen isn't preserved/restored on exit, and scrollback semantics
  differ from a real terminal. This is a long-standing mosh characteristic, not
  a regression. `terminaldisplay.h` already carries `smcup/rmcup` terminfo
  fields, so the plumbing is partially anticipated.
- **Sketch:** Give `Framebuffer` a second row-store (or a save/restore snapshot)
  plus saved cursor; handle `1049`/`1047`/`47` in `get_DEC_mode` (or specials)
  to swap buffers; replay smcup/rmcup to the client on transition. Decide the
  scrollback policy explicitly.
- **Files:** `terminalframebuffer.{h,cc}` (buffer model), `terminalfunctions.cc`
  (mode), `terminaldisplay.cc` (replay). *Highest-risk item here — touches core
  state; needs careful tests.*

### Tier 2 — real polish, lower risk

#### 3.5 Cursor shape / style — DECSCUSR (`CSI Ps SP q`)
- **What:** Set cursor to block/underline/bar, blinking or steady.
- **Who:** Claude Code, vim/neovim (insert-mode bar cursor), most editors.
- **Bucket:** A. **Difficulty:** Low. **Currently:** not handled (no `SP q`).
- **Sketch:** Add a `cursor_style` enum to `DrawState`, parse `CSI Ps SP q`
  (space intermediate, final `q`), replay to client in the diff.
- **Files:** `terminalframebuffer.h`, `terminalfunctions.cc`, `terminaldisplay.cc`.

#### 3.6 `modifyOtherKeys` (xterm) — `CSI > 4 ; Ps m` and query `CSI ? 4 m`
- **What:** xterm's older cousin of the kitty protocol; encodes modified keys as
  `CSI 27 ; mod ; code ~`. Some apps prefer/also support it.
- **Who:** tmux (passthrough), neovim, apps that predate kitty protocol.
- **Bucket:** B (+ small C query). **Difficulty:** Medium.
- **Note:** Implement alongside 3.3; they share the "track keyboard-encoding
  state, pass bytes verbatim, answer the query" machinery. Doing both makes mosh
  agree with the widest set of apps.
- **Files:** same as 3.3.

#### 3.7 Mouse pixel-position mode (`?1016`, SGR-Pixels)
- **What:** Like SGR mouse (1006) but reports pixel coordinates instead of cells.
- **Who:** A few graphics-adjacent TUIs; **not** required by Claude Code/tmux.
- **Bucket:** B. **Difficulty:** Low (mirror the 1006 path). Low priority — mosh
  is cell-based and has no pixel geometry, so this is mostly about not choking on
  the mode; you'd likely report cell-derived pixels or decline.
- **Files:** `terminalfunctions.cc` (`MouseEncodingMode`), `terminalframebuffer.h`.

#### 3.8 OSC 52 clipboard *read* (`OSC 52 ; c ; ?`)
- **What:** App requests the *contents* of the clipboard.
- **Who:** Occasionally editors; **Claude Code doesn't need read**, only write
  (already supported).
- **Bucket:** C + **security**. **Difficulty:** Medium, and a policy decision.
- **Note:** Reading the user's clipboard on behalf of a remote host is a
  deliberate security exposure; xterm gates it behind `allowWindowOps`. Recommend
  **leaving read disabled by default** and, if implemented, putting it behind an
  explicit opt-in. Document the decision rather than silently ignoring the query
  (ideally reply empty so the app doesn't hang).
- **Files:** `terminaldispatcher.cc` (`OSC_dispatch`), plus a config gate.

### Tier 3 — nice-to-have / ecosystem

- **XTVERSION (`CSI > q`)** — apps read the terminal's name/version to tune
  behavior. Cheap Bucket-C reply (`DCS >|mosh(1.4.0) ST`). Helps apps that
  branch on terminal identity. *Low effort, decent compatibility payoff.*
- **XTGETTCAP (`DCS + q … ST`)** — terminfo capability query used by kitty and a
  few others. Bucket C; answer for the caps mosh actually implements. *Medium
  effort, niche.*
- **OSC 7 (working directory report)** — lets terminals open new tabs in the same
  cwd. Bucket A (store + replay a string). *Low effort; nice for tmux/terminal
  integration but not Claude Code.*
- **OSC 133 (shell-integration / semantic prompt marks)** — prompt navigation,
  command boundaries. Bucket A (mark rows in the model, replay). *Medium; growing
  in importance but not required by the three target apps.*
- **OSC 4 / 10 / 11 / 12 (palette / fg / bg / cursor color set + query)** — set is
  Bucket A and easy; the *query* forms are Bucket C. Apps that theme themselves to
  the terminal background use the 11-query. *Low–medium; do set first.*
- **Desktop notifications (OSC 9 / OSC 777)** — Bucket A passthrough of a
  notification string to the client host. *Low effort, occasionally delightful.*
- **Inline graphics (Sixel / kitty graphics / iTerm2)** — mosh has **no image
  model**; this is a large architectural addition and **out of scope** for the
  Claude Code / tmux goal. Note it exists and stop there.

---

## 4. Suggested roadmap

Grouped so related machinery lands together:

1. **Keyboard modernization (biggest Claude Code win):**
   3.3 kitty keyboard + 3.6 modifyOtherKeys + the DECRQM (3.2) query plumbing
   they depend on. Ship 3.2 first as its own reviewable unit, then the keyboard
   protocols on top.
2. **Rendering correctness & honesty:**
   3.1 synchronized output + 3.5 cursor shape. Small, safe, high visible polish.
3. **Alternate screen (3.4):** its own focused effort with heavy tests — highest
   risk, touches core framebuffer state.
4. **Ecosystem niceties (Tier 3):** XTVERSION, OSC 7/133/palette as appetite
   allows.

Deliberately **not** doing: OSC 52 read by default (security), pixel mouse
(no geometry), inline graphics (out of scope).

---

## 5. Testing notes

- The emulator has a test harness under `src/tests/` (see `src/tests/README.md`).
  Terminal features are testable **without the network layer** by feeding byte
  sequences to the `Emulator`/`Framebuffer` and asserting on resulting state and
  on the bytes queued to `terminal_to_host` (for the Bucket-C replies).
- For each feature add: (1) a parse/state test (does the mode flag flip?), (2) a
  replay test (does `terminaldisplay` emit the right enable/disable to the
  client?), and for queries (3) a reply test (exact bytes on `terminal_to_host`).
- Cross-check real behavior against xterm's `ctlseqs` document and the kitty
  keyboard-protocol spec for the exact reply formats.
- Manual end-to-end: run tmux and Claude Code *inside* a mosh session over a real
  terminal that itself supports the feature (Bucket-B features need client-side
  support to show through).

---

## 6. Open questions for you

1. **Herdr** — identified (tmux-like agent multiplexer, mouse-first, modern
   keyboard protocol). Its needs are already reflected above: mouse is covered
   today, and it's a second strong vote for the kitty keyboard work (§3.3). No
   Herdr-specific gap remains open. If its published keyboard-protocol details
   (herdr.dev/docs/keyboard/) turn out to require a non-kitty encoding, flag it.
2. **Scope:** Is the target "Claude Code feels native in mosh" (⇒ Tier 1 is the
   whole job), or a broader "modern terminal" push (⇒ Tiers 2–3 too)?
3. **Upstreaming:** Do you want these as patches you might send to
   mobile-shell/mosh, or fork-local? That affects how conservative the
   alternate-screen and security decisions should be.
4. Want me to turn any Tier-1 item into a concrete implementation plan (with the
   exact sequences, state fields, and a TDD test list)?
