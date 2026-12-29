<p>
  <img src="packaging/logo/prism-logo-on-light.png#gh-light-mode-only" width="300" alt="Prism">
  <img src="packaging/logo/prism-logo-on-dark.png#gh-dark-mode-only" width="300" alt="Prism">
</p>

# Prism

A GPU-rendered terminal emulator for Linux (Wayland primary, X11 supported)
built with C++20, Qt 6 (Quick/QML), and CMake, shipping as a single binary.
Prism's differentiator is **one place to theme everything**: the terminal
palette and shell-side coloring (`ls`, prompt hooks, syntax highlighting,
`bat`, `fzf`, `eza`) come from one theme and update live without editing
dotfiles.

The full implementation plan lives in [`PLAN.md`](PLAN.md).

## Status

- **M0 — Scaffold: complete.** CMake presets (`debug`, `release`, `asan`,
  `tsan`), Catch2 test harness (vendored v2 single header), Qt-free dependency
  check, CI workflow, pre-commit hooks, and frozen interface headers for
  `vtcore`, `pty`, `layout`, `theme`.
- **M1 — Core engine: complete.**
  - T1.1 parser: complete (Williams-compatible state machine, UTF-8,
    chunk-safe, property-tested).
  - T1.2 screen: complete (grid, SGR incl. 256/truecolor/underline styles,
    cursor, erase, insert/delete, scroll regions, tabs, alt screen, wrapping,
    wide/combining chars, reflowing resize).
  - T1.3 scrollback + dirty tracking: complete.
  - T1.4 modes, replies, mouse/keyboard encoders, bracketed paste: complete.
  - T1.5 OSC 0/2/4/7/8/10/11/12/52/104/110–112/133: complete.
  - T1.6 `pty::Process`: complete — `forkpty` spawn, non-blocking IO and
    write buffering, `TIOCSWINSZ` resize/SIGWINCH, reaping, group signals,
    env/cwd/login-shell handling; integration-tested against `/bin/sh`.
  - T1.7 fuzz + replay harnesses: libFuzzer target / standalone driver,
    deterministic smoke-fuzz test, and `prism-replay` with a golden snapshot.
- **M2 — Rendering & single terminal: complete.**
  - T2.1 `Session`: worker thread owns `pty::Process` + `vtcore::Terminal`, coalesces
    updates into immutable snapshots (~4 ms flush), OSC 7/52/133 events, scroll
    offset, selection, search, clipboard policy.
  - T2.2 Font engine: fontconfig lookup/fallback, FreeType rasterization, HarfBuzz
    shaping (ligatures toggle), subpixel buckets, HiDPI, 8-bit glyph atlas; golden
    glyph sheet and metrics tests.
  - T2.3 `TerminalView`: custom scene-graph renderer (colored quads + tinted glyph
    atlas texture), colors/ANSI palette, bold/italic/underline styles, cursor
    shapes/blink, selection/search highlight, IME preedit, URL hover; offscreen
    OpenGL UI tests.
  - T2.4 Input: keyboard encoder (app cursor/keypad, modifyOtherKeys, function
    keys), IME commit/preedit, mouse reporting (X10/1000/1002/1003, SGR 1006),
    wheel scrollback / alt-screen wheel / mouse wheel, focus events.
  - T2.5 Selection & clipboard: char/word/line/block selection via mouse drag,
    double-click, Alt-drag, auto-scroll, Ctrl+Shift+C/V, middle-click primary
    selection, OSC 52 policy (Off/WriteOnly/ReadWrite), bracketed paste,
    multi-line paste confirmation, copy last command output (OSC 133).
  - T2.6 Search: literal/regex, case sensitivity, scrollback search, next/prev
    navigation, highlighted matches.
- **M3 — Tabs and tiling: complete.**
  - T3.1 `layout::Tree`: split/close/move-focus/resize/zoom, close undo with
    grace-period API, JSON serialization, randomized invariant property tests.
  - T3.2 QML shell: `TabBar.qml` (switch, close, double-click rename,
    drag-to-reorder on release, bell badge, overflow scroll, new-tab button),
    `SplitView.qml` (tiled panes + draggable dividers with min ratios),
    `Pane.qml` (focus ring, title badge, `TerminalView`).
  - T3.3 Keybindings + command palette: chord trie (single chords and
    `Ctrl+K Ctrl+T`-style sequences), conflict detection, defaults, fuzzy
    subsequence palette (`Ctrl+Shift+P`) with keyboard navigation.
  - T3.4 Session restore: workspace state saved/restored as JSON (tabs, split
    trees, ratios, custom titles, active tab, per-pane cwd) on quit/startup.
  - T3.5 Multi-window: `Ctrl+Shift+N` opens a new window with a fresh
    workspace; tabs can be detached into new windows with their sessions.
  - App entry point opens `Shell.qml`; `AppController` routes window key
    events through the keybinding trie.
- **M5.1–M5.3 Config & themes: complete.**
  - T5.1 Config: `prism.toml` schema (appearance/terminal/shell, `[[profiles]]`,
    `[keybindings]`), embedded defaults, strict validation with unknown-key
    warnings, schema-driven flat get/set keys, atomic save, `ConfigStore` with
    debounced file-watch live reload (external edits, deletions, invalid-edit
    error reporting while keeping last good config), `build_keybindings`.
  - T5.2 Theme model/exporters: OSC 4/10/11/12, env (`LS_COLORS`,
    `EZA_COLORS`, `FZF_DEFAULT_OPTS`, `GCC_COLORS`, `BAT_THEME`, overrides),
    bash/zsh/fish/sh snippets with `PRISM_THEME_SERIAL`, user-env preservation
    and live theme updates (executed in real bash/zsh in tests), golden
    exports.
  - T5.3 Theme TOML + importers (Alacritty, kitty, iTerm2 `.itermcolors`,
    base16 YAML), 16 bundled themes (15 dark/light palettes plus
    `prism-high-contrast`), WCAG contrast validation.
- **T5.4–T5.5 Settings UI & theme editor: implemented.**
  - `SettingsController` (`src/app`): schema-driven flat values, theme gallery
    (bundled + custom `$XDG_CONFIG_HOME/prism/themes/*.toml`, custom overrides
    by name), monospace font list, shell list, profile CRUD, keybinding editor
    with conflict detection, raw TOML validate/apply/reload.
  - `SettingsPanel.qml` + pages under `qml/settings/`: Appearance (clickable
    theme gallery with live preview, opacity/padding sliders, blur,
    reduce-motion), Fonts (monospace family picker, size, line height,
    ligatures, fallback preview), Terminal (scrollback, cursor shape/blink,
    copy-on-select, multi-line paste confirmation, bell), Shell & Profiles
    (integration toggles, default profile, profile fields/add/remove),
    Keybindings (per-command shortcut field with Set/Reset and inline
    conflict errors), Theme Editor (16 ANSI colors + fg/bg/cursor/selection,
    live preview, TOML export, Save / Save & Apply), Advanced (raw TOML with
    validation errors, unknown-key warnings and reload-from-disk).
  - Every schema key maps to a `setting_<key>` wrapper and a
    `control_<key>` UI control (enumerated by `test_settings_ui`).
  - Live wiring: appearance values reach `Pane.qml`/`TerminalView`
    (`fontFamily`, `fontSize`, `lineHeight`, `ligatures`, `padding`,
    `background_opacity` for a translucent terminal background with opaque
    text), window opacity applies to open/new windows, multi-line paste confirmation follows
    `terminal.confirm_multiline_paste`, theme changes update palette
    bindings and live shell theme files, and **all window chrome** (tab bar,
    panes, search, palette, settings) follows the theme's UI tokens
    (`themeUi*`/`themeChromeBg`/`themeSurface*` on `AppController`), so tabs
    and settings re-skin with the terminal — including Omarchy themes.
  - Terminal behavior settings are live too: `terminal.scrollback_lines`
    resizes each session's scrollback immediately, `terminal.cursor_shape` /
    `terminal.cursor_blink` set the preferred cursor (applications still
    override via DECSCUSR), `terminal.copy_on_select` copies on mouse
    release, and `terminal.bell` gates the visual bell flash.
  - Offscreen UI tests cover all seven pages, profile/keybinding/TOML/theme
    editor interactions, Escape open/close, and golden screenshots in
    `tests/ui/golden/settings_*.png`.
- **M4 Shell integration & profiles (T4.1–T4.4): implemented.**
  - T4.1 `shellint` library: embedded bash/zsh/fish integration scripts
    (OSC 7 cwd, OSC 133 A/B/C/D with exit status), launcher injection
    (bash `--rcfile`, zsh `ZDOTDIR` wrappers preserving `ZDOTDIR`, fish
    `XDG_DATA_DIRS/vendor_conf.d`), per-session runtime dir
    (`$XDG_RUNTIME_DIR/prism/sN`), live `theme.{sh,fish}` files with mtime/stamp
    reload, `PRISM_SHELL_INTEGRATION=0` kill-switch and `$PRISM_SESSION` guard,
    static theme env for unsupported shells, cleanup on session close.
  - T4.2 Profiles: `/etc/shells`-aware default shell detection
    (`available_shells()`), `resolve_profile()` with shell/args/env/cwd/login
    shell plus per-profile theme/font overrides, end-to-end launch through
    `Workspace`; app loads config + theme and applies keybindings/appearance
    live on config reload.
  - T4.3 Prompt-mark UI: snapshot gutter spans (exit-status colors) and prompt
    separator rows rendered by `TerminalView`; `Session::jumpToPrompt()` and
    `Ctrl+Shift+Up/Down` bindings + palette commands for previous/next prompt;
    copy last output remains available. (Block collapsing not yet implemented.)
  - T4.4 Compatibility matrix: emulated oh-my-zsh/p10k/starship/bash-array/
    alias dotfiles tested live in real zsh/bash (`test_compat_matrix`), fish
    test ready (skips when fish is absent), plus Arch container Dockerfile for
    real oh-my-zsh + zsh-syntax-highlighting + zsh-autosuggestions + p10k +
    starship + fisher in CI.
- **M6.1 Motion system: complete.**
  - Central `prism::app::Motion` singleton exposed to QML as `Prism.Motion`:
    duration tokens (`instant`, `flash`, `fast`, `normal`, `page`, `slow`),
    easing tokens (`linear`, `standard`, `enter`, `exit`, `emphasized`,
    `bounce`), spring tokens (`gentle`, `snappy`, `bouncy`, `stiff`) with
    analytic damped-spring evaluation, global speed multiplier (0.1–5.0),
    injected clock for tests, `progress()`/`finished()` helpers.
  - Reduce-motion combines config `appearance.reduce_motion`, environment
    (`PRISM_REDUCE_MOTION`, `NO_ANIMATIONS`) and desktop settings
    (`gtk-3.0`/`gtk-4.0` `gtk-enable-animations=false`, KDE
    `AnimationDurationFactor=0`); when active every duration collapses to 0
    and progress helpers complete immediately. `main.cpp` wires config
    changes live.
- **M6.2 Animations: complete.**
  - `Motion.revision` lets QML duration bindings re-evaluate reactively when
    speed or reduce-motion changes; all transitions use Motion tokens.
  - Tabs: `TabsModel` preserves delegates across open/close/activation; tab
    color/active-indicator fade, bell badge fade, ListView add/remove/
    displaced transitions.
  - Splits/panes: `PanesModel` updates incrementally so surviving delegates
    animate geometry on split/close/zoom; new panes fade/scale in, focus ring
    border color/width transitions, divider hover color transitions.
  - Theme crossfade: pane background and TerminalView fg/bg/cursor/selection
    colors animate via ColorAnimation; visual bell flash on `Session::bell`
    (`bellFlash_<id>`); palette/search/paste-confirm/undo-toast fade;
    settings page transitions fade via Motion (skipped when reduced motion).
  - Smooth scroll: `TerminalView.smoothScroll` (bound to
    `!Motion.reduceMotion`) steps wheel scrolling one line per 12ms tick;
    disabling flushes the remaining delta immediately. Cursor glide skipped
    (optional).
  - UI tests observe mid-animation opacity/scale/color/geometry and verify
    reduce-motion snaps; a motion-math microbenchmark enforces a 1ms/frame
    budget (GPU compositing perf measured separately on target hardware).
- **M6.3 Window effects: implemented.**
  - `WindowEffects` (`src/app/window_effects.*`): per-window attachment for
    opacity, background blur hints, rounded-corner masks and CSD/SSD
    detection. Opacity applies live to open/new windows; blur sets the KWin
    X11 `_KDE_NET_WM_BLUR_BEHIND_REGION` hint (when xcb is available) and
    exposes `prism` app-id/rule hints for Hyprland/KWin Wayland; rounded
    corners use a 10 px `QRegion` window mask on X11/headless (removed when
    maximized/fullscreen, Wayland relies on compositor rounding);
    decoration mode reports `ssd`/`csd`/`none`.
  - `main.cpp` sets `QGuiApplication::setDesktopFileName("prism")`; config
    `appearance.opacity`/`appearance.blur` are wired live through
    `AppController::setWindowAppearance(opacity, blur)`. Manual checklist in
    `docs/QA.md`; tests in `test_window_effects` and settings UI.
  - Limitation: the Wayland `ext-background-effect-v1` blur request is not
    sent yet; Hyprland/KWin Wayland use documented window rules.
- **M6.4 Accessibility: implemented.**
  - Keyboard-only: default `Ctrl+Shift+,` opens settings; sidebar pages are
    focusable `PageTab`s navigable with Up/Down + Enter/Space; Tab reaches
    page controls; Escape closes and restores focus to the active terminal;
    palette/search keybindings and tab rename remain keyboard-driven.
  - High-contrast theme: bundled `prism-high-contrast` (pure black/white
    21:1, yellow/black 19.5:1 selection, every chromatic ANSI color >= 3:1
    on black, zero `contrast_issues`), selectable from the theme gallery and
    live via config.
  - Screen-reader chrome metadata (`Accessible.role`/`name`/`description`):
    tabs/tab list/tab close/new tab/bell, terminals (`Terminal` role),
    panes, command palette dialog/list/input/items, search bar controls,
    undo toast, paste confirmation, settings dialog/close/nav and every
    schema control, profile/keybinding/theme-editor/advanced fields and
    buttons; verified via `QAccessible` interfaces in UI tests.
  - `docs/QA.md` includes manual keyboard-only and AT-SPI/Orca checks.
- **M7.1 Omarchy integration: implemented.**
  - Pure C++ `theme::import::omarchy(colors.toml)` maps background/foreground,
    ANSI/bright colors, selection, accent, muted and UI tokens, light/dark
    mode, with validation and fallback derivation.
  - `OmarchyIntegration` watches the active `colors.toml`
    (`$XDG_STATE_HOME/omarchy/current/theme/...` and
    `$XDG_CONFIG_HOME/omarchy/current/theme/...`, plus `PRISM_OMARCHY_THEME`)
    and fontconfig directory with debounced reload; maps and applies theme
    live (palette + workspace shell theme files with incrementing serial) and
    follows the Omarchy monospace font (`fc-match monospace`) when the
    configured font is the default `monospace`. Opt-in via
    `[omarchy] enabled = true`, `PRISM_OMARCHY=1`, or `--omarchy`;
    `--no-omarchy` forces off. Settings → Appearance has the toggle.
- **M7.2 Packaging & CLI: implemented.**
  - `--help`, `--version`, `--profile <name>`, `--working-directory <dir>`,
    `--config <path>`, `--omarchy`/`--no-omarchy`, `--log-level <level>` and
    `prism doctor`; explicit profile/cwd starts a fresh workspace (skips
    restore) and applies the CLI working directory to the process default
    profile.
  - Single-instance IPC (`QLocalSocket`, `$XDG_RUNTIME_DIR/prism/ipc-<display>`
    or `PRISM_IPC_SOCKET`) with `prism msg new-tab|new-window|
    toggle-settings|show|<command-id>`.
  - `packaging/PKGBUILD` (Arch), `packaging/prism.desktop`,
    `packaging/icons/hicolor/` (full icon theme: scalable + 16–512px PNGs +
    symbolic), `packaging/logo/` (mark/wordmark variants),
    `packaging/prism.1` man page, `LICENSE`, CMake
    install rules (bin/desktop/icon/man/license), CTest `install_layout`
    check, and clean-Arch-container install test
    (`tests/install/arch/Dockerfile` + `run.sh`, CI job `arch-install`).
- **M7.3 Diagnostics & crash handling: implemented.**
  - Structured logging handler with `--log-level`/`PRISM_LOG_LEVEL`
    (trace/debug/info/warning/error/critical/off), timestamps/severity/category,
    fatal-message handling and test sink.
  - Crash signal handlers (SIGSEGV/SIGABRT/SIGBUS/SIGFPE/SIGILL) writing
    header + backtrace to stderr and `$XDG_STATE_HOME/prism/crash.log`
    (async-signal-safe fixed buffers, re-raises with default disposition).
  - `prism doctor`: headless checks for fonts (monospace + CJK/emoji fallback),
    available/default shells, embedded integration preparation for
    bash/zsh/fish, config validity, display/Wayland runtime/display socket,
    compositor hints and Omarchy theme discovery with `[ OK ]/[WARN]/[FAIL]`
    output and failure exit status.
- **M7.4 Manual QA checklist: documented in `docs/QA.md`.** Automated suites
  cover VT conformance, shell integration/compat, UI/goldens, animations,
  window effects, accessibility, CLI/IPC, diagnostics and install layout.
  Manual GUI passes for `vttest`, `mosh`/remote SSH,
  `tmux`, `nvim`, `htop`/`btop`, `lazygit`, `fzf`, unicode/emoji, large paste
  and resize storms remain a human sign-off item; the checklist now covers
  each scenario. Block collapse (T4.3) remains deferred.

## Build and test

Dependencies on Arch/Omarchy or Ubuntu:

```
qt6-base qt6-declarative freetype2 fontconfig harfbuzz tomlplusplus cmake g++
```

```sh
cmake --preset debug
cmake --build build/debug -j
ctest --preset debug
cmake --build build/debug --target check_no_qt

# Other presets
cmake --preset asan && cmake --build build/asan -j && ctest --preset asan
./scripts/ci.sh debug asan
```

Run the terminal:

```sh
./build/debug/bin/prism
```

Offscreen UI tests use OpenGL and need an X display (`DISPLAY`); on a headless
machine run them under `xvfb-run -a`:

```sh
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=opengl QSG_RHI_BACKEND=opengl \
  ctest --preset debug -R test_terminal_view
```

Regenerate goldens after intentional output changes:

```sh
PRISM_UPDATE_GOLDEN=1 ./build/debug/bin/test_theme
PRISM_UPDATE_GOLDEN=1 ./build/debug/bin/test_font "FontEngine: golden glyph sheet"
PRISM_UPDATE_GOLDEN=1 ctest --preset debug -R test_settings_ui  # uses the bundled fonts
```

Replay a recorded pty capture through `vtcore` (differential harness):

```sh
./build/debug/bin/prism-replay --rows 24 --cols 80 capture.bin
./build/debug/bin/prism-replay --json --chunk 1 capture.bin
```

Fuzz `Terminal::feed` (libFuzzer needs clang):

```sh
cmake -B build/fuzz -DCMAKE_CXX_COMPILER=clang++ -DPRISM_BUILD_FUZZERS=ON
cmake --build build/fuzz --target prism_fuzz_feed
./build/fuzz/bin/prism_fuzz_feed -max_total_time=600
```

Enable the repository hooks once per clone:

```sh
git config core.hooksPath .githooks
```

## Serial console

`Ctrl+Shift+S` (or "New serial connection" in the command palette) opens the
connection dialog. Detected ports are listed and refreshed while it is open; any
other path can be typed. Defaults are 115200 8N1 without flow control, and the
last successful settings are remembered.

| Shortcut       | Action                          |
|----------------|---------------------------------|
| `Ctrl+Shift+S` | New serial connection           |
| `Ctrl+Shift+R` | Disconnect or reconnect         |
| `Ctrl+Shift+B` | Send break                      |

Serial tabs are not reopened at the next launch. To open a port without root,
your user must be in the group that owns it (`uucp` on Arch, `dialout` on
Debian, Ubuntu and Fedora).

## SSH connections

`Ctrl+Shift+H` (or "SSH connections" in the command palette) opens the
connection manager. It lists your saved connections and the `Host` aliases in
`~/.ssh/config`; `Ctrl+Shift+R` disconnects or reconnects the focused one.
Prism runs the system `ssh` client, so your config, agent, known hosts and host
key checks work as usual.

What happens to sensitive data:

- **Secrets.** There is no password field. `ssh` prompts in the terminal, and
  a key is referred to by its path only.
- **Saved connections.** Only what you explicitly save goes to
  `~/.local/state/prism/ssh.json` (mode `0600`, not encrypted): name, host,
  user, port, key path, jump host and the two options below.
- **Session restore.** SSH tabs and panes are never written to the session file.
- **The server.** It cannot read your clipboard, and can set it only if you
  allow that for the connection (needed for copying from remote tmux or
  Neovim). Directories it reports are ignored.
- **Agent forwarding** is off unless enabled, and the status bar says when it is
  on. Hosts from `~/.ssh/config` follow that file instead.
- **Process list.** As with `ssh` typed in a shell, other users of this machine
  may see the host, user and key path with `ps`. Use a `~/.ssh/config` alias if
  that matters.

## Install

Packages (x86_64) are on the
[releases page](https://github.com/groundlooplabs/prism-terminal/releases).
Download the one for your distribution, then:

```sh
sudo apt install ./prism-*.deb        # Debian 13, Ubuntu 26.04
sudo dnf install ./prism-*.rpm        # Fedora
sudo pacman -U ./prism-*.pkg.tar.zst  # Arch
```

Prism needs Qt 6.5 or newer, so Ubuntu 24.04 is not supported.

### From source

Arch/Omarchy packaging files live in `packaging/` (`PKGBUILD`,
`prism.desktop`, `icons/hicolor/` icon theme, `prism.1`). A normal CMake
install installs the binary, desktop entry, icon theme, man page and license:

```sh
cmake --preset release -G Ninja
cmake --build build/release
cmake --install build/release --prefix /usr
```

To build an Arch package from a checkout, create `prism-0.9.0.tar.gz` next to
`packaging/PKGBUILD` and run `makepkg -si` there (or use
`tests/install/arch/run.sh` in a clean Arch container).

## Repository layout

```
src/vtcore/    pure C++20 VT parser + state machine + grid + scrollback (no Qt)
src/pty/       PTY spawn/IO/resize/lifecycle (Qt-free core; QObject wrapper in session/)
src/layout/    Window > Tabs > split-tree model
src/theme/     Theme model + shell/env/OSC exporters
src/app/       main.cpp, AppController, SettingsController
qml/           Shell.qml, TabBar.qml, SplitView.qml, Pane.qml, CommandPalette.qml,
               SearchBar.qml, SettingsPanel.qml, settings/*Page.qml
tests/         Catch2 unit + VT conformance + UI/integration tests, goldens
cmake/         CheckNoQt.cmake and helper modules
docs/          Architecture and milestone notes
```

**Dependency rule:** `vtcore`, `layout`, `theme` never include Qt headers
(`config` is limited to QtCore). Enforced by `cmake/CheckNoQt.cmake` as both a
build target and a test.

## Testing

`tests/vt_conformance` holds the VT conformance corpus:

- `test_parser.cpp` — corpus A: escapes, UTF-8, OSC/DCS, chunking property test.
- `test_screen.cpp` — corpus B: SGR, cursor, erase, regions, editing, wrapping,
  alt screen, wide characters, charsets.
- `test_scrollback.cpp` — ring buffer, limits, dirty tracking.
- `test_modes.cpp` — corpus C: DECSET/DECRST, replies, mouse/keyboard encoders.
- `test_osc.cpp` — corpus D: OSC handlers and observer events.
- `test_resize.cpp` — resize and reflow.

## Theme

See `src/theme/include/prism/theme/theme.hpp`. Themes can be
edited in Settings → Theme Editor.
