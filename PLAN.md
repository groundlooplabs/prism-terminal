# Prism — Qt Quick Terminal Emulator: Implementation Plan

Working name: **Prism**. Target: Linux (Wayland primary, X11 supported). Stack: C++20, Qt 6 (Quick/QML), CMake, single binary.
This document is written so independent agents can each pick up a task, work in isolation, and be verified mechanically.

## 0. Goals and non-goals

**Goals**
- Smooth GPU-rendered terminal, tabs + tiling splits in one window, animations, copy/paste, settings GUI (fonts, themes, etc.).
- Runs any shell (bash, zsh, fish, nushell, sh) via profiles.
- **One place to theme everything**: terminal palette AND shell-side coloring (ls, prompt hooks, syntax highlighting, bat/fzf/eza) from a single theme, applied live, without the user editing dotfiles.
- Follows the Omarchy theme live (optional integration, see M7).

**Non-goals (v1)**: Windows/macOS, sixel/kitty graphics, plugin API, remote/multiplexer server, ligature-perfect complex scripts (basic shaping only).

## 1. Architecture

```
src/
  vtcore/      Pure C++20, NO Qt. Parser + terminal state machine + grid + scrollback. (lib: prism_vtcore)
  pty/         PTY spawn/IO/resize, process lifecycle. Qt-free core + thin QObject wrapper. (lib: prism_pty)
  session/     Session = Pty + VtCore + selection + shell-integration state (OSC 7/133). QObject.
  render/      QQuickItem "TerminalView": glyph atlas, scene-graph nodes, cursor, selection, scrolling.
  layout/      Pure-C++ model: Window > Tabs > split tree (leaf = Session). Commands + serialization.
  config/      TOML config, schema, validation, live reload (file watcher), theme loader.
  theme/       Theme model (palette, ui colors, shell-derived settings) + exporters (see §3).
  shellint/    Integration scripts (bash/zsh/fish) + launcher that injects them. Embedded as resources.
  app/         main.cpp, QML engine setup, global shortcuts, window management.
qml/
  Main.qml, TabBar.qml, SplitView.qml, Pane.qml, settings/*.qml, components/*
tests/
  unit/        Catch2 or QtTest, per library
  vt_conformance/  escape-sequence corpus + golden grids
  integration/ real PTY + real shells (bash/zsh/fish) in a container
  ui/          QtQuickTest + offscreen screenshot goldens
  perf/        throughput + frame-time benchmarks
```

**Dependency rule:** `vtcore`, `layout`, `config`, `theme` must not include Qt GUI headers (QtCore allowed in config only). Enforced by a CMake check target. This keeps them fast to test and safe for agents to change independently.

**Key interfaces (freeze in M0, agents code against these):**
- `vtcore::Terminal`: `feed(span<const byte>)`, `resize(rows, cols)`, `grid()` (read-only view with per-row dirty flags), `scrollback()`, callbacks via `Terminal::Observer` (title, bell, cwd, prompt marks, clipboard request, mode changes, `write_back(bytes)` for replies like DA/DSR/cursor reports).
- `pty::Process`: `spawn(Profile, size)`, `write`, `resize`, signals `readable`, `exited(code)`.
- `layout::Tree`: `split(leaf, dir)`, `close`, `move_focus(dir)`, `resize(divider, delta)`, `zoom`, `to_json/from_json`.
- `theme::Theme`: palette[16], fg, bg, cursor, selection, ui tokens; `export_osc()`, `export_env()`, `export_shell(Shell)`.

## 2. Shell integration (the differentiator)

Prism launches shells with an injected integration layer; **user dotfiles are never modified**.

| Shell | Injection |
|---|---|
| zsh | `ZDOTDIR` → Prism dir whose `.zshenv/.zshrc` source the user's real ones (saved in `PRISM_USER_ZDOTDIR`), then load `prism.zsh` last |
| bash | `--rcfile prism-bashrc` which sources `~/.bashrc` then `prism.bash` |
| fish | prepend Prism dir to `XDG_DATA_DIRS` so `vendor_conf.d/prism.fish` autoloads |
| other | no integration; palette theming still works |

Integration script responsibilities:
1. Emit **OSC 7** (cwd) and **OSC 133** A/B/C/D (prompt start, input start, output start, command end + exit code).
2. Source the **live theme file** `$XDG_RUNTIME_DIR/prism/<session>/theme.{sh,fish}`, which sets `LS_COLORS`, `EZA_COLORS`, `BAT_THEME`, `FZF_DEFAULT_OPTS`, `GCC_COLORS`, `fish_color_*`, zsh-syntax-highlighting / autosuggest styles. Only exports values the user hasn't pinned (`prism.toml: [shell] respect_user_env = true`).
3. **Live reload**: a precmd/`fish_prompt` hook compares the theme file mtime/serial (sent via OSC reply or env) and re-sources on change. Palette changes themselves are instant (app-side), no shell cooperation needed.
4. Handle `PRISM_SHELL_INTEGRATION=0` to disable; must never break the shell if the app is absent (guard on `$PRISM_SESSION`).

App-side use of OSC 133: draw prompt separators, exit-status gutter marks, jump-to-previous/next prompt, select/copy last command output, optional collapsible blocks.

**Known limitation (document in settings UI):** programs hardcoding hex colors (some starship/powerlevel10k configs) won't follow the palette. Settings manager offers "Generate starship palette" and a drift hint.

## 3. Theme & config

- Config: `~/.config/prism/prism.toml` (+ `themes/*.toml`, `profiles.toml`). Schema-validated, defaults embedded, unknown keys warn not fail, atomic write, file-watch reload.
- Theme file = 16 ANSI + fg/bg/cursor/selection + UI tokens + optional `[shell]` overrides. Import converters: Alacritty TOML, kitty conf, iTerm2 `.itermcolors`, base16 YAML. Omarchy `colors.toml` import (M7).
- Settings GUI is a *view* over the same TOML: every control maps to a schema key; edits write the file; the watcher applies live. No hidden state.

## 4. Git workflow (all agents)

- `git init` at M0; default branch `main`; protected by CI (all checks green to merge).
- One branch per task: `m<milestone>/<task-id>-<slug>`; one **git worktree per agent** (`git worktree add ../wt-<task-id>`), never share a working tree.
- Conventional Commits (`feat(vtcore): …`, `test(ui): …`), small commits, each builds and passes tests.
- Merge by rebase onto `main`; PR description lists: task id, acceptance criteria checked, test evidence.
- `.gitignore`: `build/`, `.cache/`, `*.user`, golden-diff output dirs. Goldens (`tests/**/golden/`) ARE tracked; updating one requires an explicit commit `test: update golden <name> (reason)`.
- Tags per milestone: `v0.<M>.0`.
- Pre-commit hooks: `clang-format`, `qmllint`, `qmlformat`, `cmake-format`, `shellcheck` on integration scripts, secrets scan.

## 5. Testing strategy

**5.1 Unit (fast, Qt-free where possible)** — Catch2 for `vtcore/layout/config/theme/pty`; QtTest for QObject glue.
Coverage gate: ≥90% lines for `vtcore`, `layout`, `config`, `theme`.

**5.2 VT conformance**
- Table-driven corpus: `input bytes → expected grid snapshot` (text + attrs + cursor + modes), covering CSI/SGR (incl. 256/truecolor, underline styles), cursor movement, erase, scroll regions, insert/delete, tabs, alt screen, DECSET modes (1,7,25,1000–1006,1049,2004), OSC 0/2/4/7/8/10/11/52/133, UTF-8 incl. split sequences across feeds, wide/combining chars, DA/DSR replies.
- Differential tests: replay recorded sessions (vim, htop, tmux, less, `ls --color`, fzf) captured as byte logs; compare with a reference (`libvterm` or `alacritty_terminal` run offline) and review diffs.
- Fuzzing: libFuzzer on `Terminal::feed` (no crashes/UB/ASan clean); property test: any chunking of the same bytes yields the identical grid.
- Manual/semi-auto: `vttest` script driven through a harness with screenshots.

**5.3 Integration (real PTY, real shells)** — run in a container with bash, zsh, fish installed.
- Spawn each shell via Prism's launcher, run scripted commands (`echo`, `exit 3`, `cd`, `ls --color`), assert: output grid, exit-status via OSC 133;D, cwd via OSC 7, `$TERM/$COLORTERM`, resize → `stty size`/`$COLUMNS`, SIGWINCH, child exit handling, no dotfile modification (hash `~` fixtures before/after).
- Live theme test: change theme → assert palette update event, `theme.sh` serial bump, and the next prompt in each shell shows new `LS_COLORS`/`fish_color_*`.
- Dotfile-compat matrix: bare shell, oh-my-zsh, starship, p10k, fish with fisher; shell starts without errors/warnings.

**5.4 UI tests**
- **Logic**: QtQuickTest (`TestCase`, `mouseClick`, `keyClick`) on QML components with a mock Session.
- **Full app**: `QT_QPA_PLATFORM=offscreen` + software renderer (`QT_QUICK_BACKEND=software` or Mesa llvmpipe); a test driver launches the app with a fixed config/theme/font bundled in repo, scripts actions, and captures `grabWindow()`.
- **Screenshot goldens**: per scenario (single pane, 2x2 split, tab bar w/ 5 tabs, settings pages, each bundled theme, selection, search highlight). Compare with per-pixel tolerance + SSIM threshold; on failure write `actual/diff` PNGs as CI artifacts. Fonts pinned (bundle a test font).
- **Behavior scenarios**: new tab/close/reorder, split H/V/focus/resize/zoom, drag to select + copy → clipboard content, paste (incl. bracketed + multi-line confirm), middle-click primary selection, scrollback with wheel, search, settings change → live effect, config file edited externally → reload, invalid config → error banner, session restore.
- **Animation tests**: inject a controllable clock; assert start/mid/end frame states (tab switch, split open, theme crossfade) and that animations are skipped when `reduce_motion = true`.

**5.5 Performance** (CI-tracked, regress >15% fails)
- `vtcore` throughput: ≥ 400 MB/s parse of `cat`-like text; ≥ 100 MB/s with heavy SGR.
- End-to-end: `yes | head -c 500M` doesn't drop input latency above 50ms; frame time p99 < 8ms at 4K single pane, 144 Hz target; idle CPU ≈ 0% (render-on-demand, no timers when static); memory with 100k-line scrollback < 100 MB.

**5.6 CI**: GitHub Actions (or local `just ci`): matrix gcc/clang, ASan+UBSan build, TSan for session/pty, clang-tidy, qmllint, coverage, offscreen UI tests, container integration tests, artifacts for screenshot diffs.

## 6. Milestones and agent tasks

Each task lists **deliverable → acceptance (machine-checkable)**. Tasks within a milestone marked ∥ are parallelizable.

### M0 — Scaffold (1 agent, sequential)
- T0.1 `git init`, CMake presets (debug/release/asan), dependency setup (Qt6, Catch2, tomlplusplus, fontconfig, freetype, harfbuzz), clang-format/tidy, CI file, pre-commit hooks. → `cmake --preset debug && ctest` runs a placeholder test green.
- T0.2 Freeze interface headers (§1) with doc comments and fake implementations. → compiles; docs generated.
- T0.3 Qt-free dependency check target. → fails if `vtcore` includes Qt.

### M1 — Core engine (∥)
- T1.1 `vtcore` parser: Paul Williams state machine, UTF-8 decoder, chunk-safe. → conformance corpus A (parsing) green; chunking property test green.
- T1.2 `vtcore` screen: grid, SGR, cursor, erase/insert/delete, scroll regions, tabs, alt screen, wrapping, wide chars, resize with reflow. → corpus B green.
- T1.3 scrollback ring buffer + dirty tracking. → unit + memory tests.
- T1.4 modes + replies (DECSET/DECRST, DA1/DA2, DSR, XTVERSION), mouse encoders (X10, SGR 1006), keyboard encoder (xterm modifyOtherKeys, app cursor/keypad), bracketed paste. → corpus C green.
- T1.5 OSC handlers: 0/2/4/7/8/10/11/12/52/133 with observer events. → corpus D green.
- T1.6 `pty::Process`: forkpty/posix_spawn, nonblocking IO, resize, reaping, env/cwd, login shell option. → integration with `/bin/sh` green; no zombie/leak under ASan.
- T1.7 Fuzz harness + differential replay harness. → 10 min fuzz clean; replay report generated.

### M2 — Rendering & single terminal
- T2.1 `Session` glue (pty ↔ vtcore on worker thread, batched updates to GUI thread). → TSan clean; throughput test passes.
- T2.2 Font engine: fontconfig lookup, FreeType rasterization, HarfBuzz (ligatures toggle), fallback chain, glyph atlas (grayscale + color emoji), subpixel positioning, HiDPI. → unit tests for metrics; golden glyph sheet.
- T2.3 `TerminalView` QQuickItem: scene-graph renderer (bg quads, glyph quads, underline/strike, cursor shapes+blink, selection, URL hover), damage-based updates. → UI goldens; idle CPU test.
- T2.4 Input: keys, IME (preedit), mouse reporting, wheel/touchpad smooth scroll, focus events (CSI I/O). → UI behavior tests + vim/htop manual checklist.
- T2.5 Selection + clipboard: char/word/line/block, auto-scroll, Ctrl+Shift+C/V, primary selection, OSC 52 (policy-gated), bracketed paste, multi-line paste confirm, "copy last output" via OSC 133. → clipboard behavior tests on Wayland (headless weston/cage) and X11 (xvfb).
- T2.6 Search (scrollback find, regex, highlight, next/prev). → UI + unit tests.

### M3 — Tabs and tiling
- T3.1 `layout::Tree` model with commands, undo of close (grace period), JSON serialization. → exhaustive unit tests incl. random-op property tests (tree invariants).
- T3.2 QML: TabBar (reorder drag, close, rename, activity/bell badges, overflow), SplitView (draggable dividers, min sizes), Pane chrome (focus ring, title), zoom pane. → QtQuickTest + goldens.
- T3.3 Keybinding system: configurable, chord support, command palette (fuzzy). → unit + UI tests.
- T3.4 Session restore (layout + cwd per pane via OSC 7). → integration test.
- T3.5 Multi-window (shared process, separate windows), detach tab to window. → UI test.

### M4 — Shell integration & profiles (can start after M1.5)
- T4.1 Integration scripts for bash/zsh/fish + launcher injection (§2). → integration matrix green; dotfiles untouched.
- T4.2 Profiles (shell, args, env, cwd, theme/font override), default shell detection (`$SHELL`, `/etc/shells`). → unit + integration tests.
- T4.3 Prompt-mark UI: separators, exit-status gutter, jump prev/next prompt, block collapse. → goldens + behavior tests.
- T4.4 Dotfile-compat matrix in container (omz, starship, p10k, fisher). → CI job green.

### M5 — Theme & settings manager
- T5.1 Config schema, loader, validator, live reload, error reporting. → unit tests incl. malformed/partial/unknown keys.
- T5.2 Theme model + exporters (OSC, env, bash/zsh/fish snippets, LS_COLORS/EZA/bat/fzf). → golden export files; shell integration live-theme test.
- T5.3 Theme importers (Alacritty, kitty, iTerm2, base16) + 15 bundled themes (incl. light/dark). → round-trip tests; contrast validation (WCAG ratio warnings for fg/bg and ANSI-on-bg).
- T5.4 Settings UI pages: Appearance (theme gallery with live preview, opacity, blur, padding), Fonts (family picker w/ monospace filter, size, line height, ligatures, fallback preview), Terminal (scrollback, cursor, bell, copy-on-select), Shell & Profiles, Keybindings editor (conflict detection), Advanced (raw TOML editor + validation). → QtQuickTest per page + goldens; every control maps to a schema key (test enumerates schema vs UI).
- T5.5 Theme editor (edit 16 colors, live preview, export). → UI tests.

### M6 — Animations & polish
- T6.1 Motion system: central `Motion` singleton (durations, easing/spring tokens, global speed, `reduce_motion`, respects system setting). → unit tests w/ injected clock.
- T6.2 Animations: tab switch/open/close, split open/close/resize, pane focus, theme crossfade, smooth scroll, cursor glide (optional), bell flash, settings page transitions. → animation state tests + perf (no frame > 16ms during animation).
- T6.3 Window effects: opacity, background blur (Hyprland/KWin hints), rounded corners, CSD/SSD handling. → manual checklist + goldens.
- T6.4 Accessibility: keyboard-only operation, high-contrast theme, screen-reader labels on chrome (AT-SPI).

### M7 — Omarchy & distribution
- T7.1 Optional Omarchy integration: watch `~/.config/omarchy/current/theme/colors.toml`, map to Prism theme, apply live; follow Omarchy font setting.
- T7.2 PKGBUILD, `.desktop` file, icon, man page, `--help`, CLI (`prism --profile x --working-directory`, `prism msg new-tab`). → install test in clean Arch container.
- T7.3 Crash handling, logging (`--log-level`), `prism doctor` (checks fonts, shells, integration, Wayland features).
- T7.4 Full manual QA pass using checklist in `docs/QA.md` (vttest, tmux, vim/nvim, htop, btop, lazygit, fzf, mosh/ssh, unicode/emoji, large paste, resize storms).

## 7. Definition of done (every task)
1. Acceptance criteria met and automated tests added (no task merges test-less unless purely docs).
2. All CI jobs green incl. sanitizers; no new clang-tidy/qmllint warnings.
3. Public headers documented; behavior changes noted in `docs/` and `CHANGELOG.md`.
4. PR description includes evidence (test output, screenshots for UI).
5. Branch rebased on `main`, conventional commits, worktree cleaned.

## 8. Risks and mitigations
| Risk | Mitigation |
|---|---|
| Own VT core is large and subtle | Interface-isolated; differential tests vs. libvterm/alacritty_terminal; fallback: wrap libvterm behind the same `Terminal` interface |
| Qt Quick text perf with huge grids | Custom scene-graph node + glyph atlas, never `Text` items for the grid; perf gates in CI |
| Shell integration breaks user setups | Never edit dotfiles, env-guarded, compat matrix in CI, `PRISM_SHELL_INTEGRATION=0` kill-switch |
| Hex-colored prompts ignore theme | Documented limitation, starship palette generator, drift hint |
| Wayland clipboard/IME quirks | Dedicated headless compositor tests; manual checklist on Hyprland |
| Screenshot flakiness | Pinned test font, software renderer, tolerance + SSIM, diff artifacts |

## 9. Suggested execution order
M0 → (M1 ∥ T4.1 scripts drafted against a mock) → M2 → M3 ∥ M5.1–5.3 → M4 remainder → M5.4–5.5 → M6 → M7.
Daily-driver milestone: end of M3 + T4.1 (≈ usable terminal with tabs/splits and themed shells).
