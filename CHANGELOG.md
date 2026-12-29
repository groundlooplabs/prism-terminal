# Changelog

All notable changes to Prism are documented here. Format follows
[Keep a Changelog](https://keepachangelog.com/); versions match milestone tags
(`v0.<M>.0`).

## [Unreleased]

## [0.9.0]

### Added
- SSH connection manager (`Ctrl+Shift+H`): save connections or pick a host from
  `~/.ssh/config`, and open it in a new tab with the system OpenSSH client.
  Passwords and passphrases are never asked for or stored by Prism. Saved
  connections are readable only by you, SSH tabs are left out of the restored
  session, and agent forwarding and remote clipboard access are off by default.
- Serial console: "New serial connection" (`Ctrl+Shift+S`) detects serial
  ports, or takes a typed path, and opens the connection in a new tab. A status
  bar shows the line settings; a lost adapter is reconnected when it returns.
  `Ctrl+Shift+R` disconnects or reconnects (serial and SSH) and `Ctrl+Shift+B` sends a break.
- Middle click closes a tab.
- The window size and maximized state are remembered between launches.
- `Ctrl++` and `Ctrl+-` change the terminal font size and `Ctrl+0` restores the
  configured size.

### Fixed
- With no tab open the window was fully transparent instead of showing the
  theme background.
- In a second window, shortcuts, commands and new connections act on that window
  instead of the first one, and dialogs appear only where they were opened.
  Closing a window from the keyboard no longer closes the others, and new
  windows get the same shell integration and terminal settings.

### Security
- Programs started in a pane no longer inherit file descriptors belonging to
  other panes or to Prism itself.

## [0.8.2]

### Added
- Copying to the clipboard shows a brief "Copied to clipboard" message in the
  pane, including when a program sets the clipboard through OSC 52.

### Fixed
- Touchpad scrolling follows the finger instead of moving at least three lines
  per event. Applications with mouse reporting and alternate-screen programs
  also receive one step per line, and horizontal swipes no longer scroll down.

### Removed
- openSUSE Tumbleweed packages: inconsistent package versions in its rolling
  repositories blocked the release builds.

## [0.8.1]

### Fixed
- Color swatches in Settings → Appearance (theme cards and preview) were all
  black instead of showing the theme's palette.
- Memory leak when no installed font contains a character shown in the terminal.

## [0.8.0]

### Added — packages
- Release packages for Debian 13, Ubuntu 26.04, Fedora, openSUSE Tumbleweed and
  Arch, built and install-tested by `.github/workflows/packages.yml`.

### Fixed — opening links
- Ctrl+click now opens links in the default browser; previously links were
  only detected on hover. It also works while an application has mouse
  reporting enabled.
- OSC 8 hyperlinks are stored per cell, so they stay clickable after the
  sequence is closed and no longer apply to unrelated cells. Only `http`,
  `https` and `mailto` targets are opened.
- Plain URLs are detected across soft-wrapped rows and inside parentheses.

### Fixed — decimal-comma locales
- Sessions with split panes are restored again under locales such as `ro_RO`
  or `de_DE`: split ratios were saved with a decimal comma (invalid JSON).
- iTerm2 theme import reads color components correctly in those locales.

### Added — UI scale and tab bar
- New `appearance.ui_scale` (0.5–3.0, default 1.0) scales the entire UI live;
  slider in Settings → Appearance.
- The new-tab (+) button now follows the last tab instead of being pinned to
  the right edge.

### Security — hardening against untrusted remote output (ssh)
- Pasted text is sanitized: ESC, other C0 controls, DEL and C1 are stripped, so
  clipboard content containing `ESC[201~` can no longer end a bracketed paste
  early and run commands.
- `CSI 21 t` (report window title) is no longer answered; it let a remote host
  turn a title into keyboard input. Titles are also stripped of control
  characters, capped at 512 bytes and rendered as plain text in the tab bar.
- OSC 7 working directories are only accepted from this machine, must be
  absolute and control-free. Splits/tabs no longer inherit a remote ssh path,
  and a missing cwd no longer kills the new shell with exit 127.
- OSC 52 clipboard writes are capped at 1 MiB.
- IPC socket directory and shell-integration runtime base must be owned by the
  user and are chmod 0700 (matters for the `/tmp` fallback).
- Shell integration percent-encodes `$PWD` in OSC 7.
- UI: the multi-line paste confirmation now shows the line count and a preview.

### Added — terminal background transparency
- New `appearance.background_opacity` (0.1–1.0, default 1.0): the terminal
  background becomes translucent with the desktop showing through, while
  text, cursor, selection and app-colored cells stay fully opaque. It is
  independent of the existing whole-window `appearance.opacity` and the
  compositor `appearance.blur` hint, applies live from the Settings →
  Appearance slider or config edits, and is carried by a single alpha
  layer (the `TerminalView` background) over an alpha-capable window
  surface — no double-blending darkening.
- Fixed whole-window `appearance.opacity` on Wayland: the platform plugin
  does not support `QWindow::setOpacity` (it warned "This plugin does not
  support setting window opacity" and ignored the setting), so window
  opacity had no visible effect. It is now applied via the shell root
  item's opacity on Wayland (native path kept on X11, gated by
  `AppController::windowOpacityNative` to avoid squaring the factor), and
  the unsupported native call is no longer made on Wayland.

### Fixed — invisible typed text and settings controls
- Typed text never rendered: the tinted glyph atlas texture was only
  re-uploaded when its generation changed (atlas clear), so glyphs/colors
  first appearing after the first frame — e.g. everything typed in the
  default foreground — were tinted into the CPU atlas but never reached
  the GPU (the cursor advanced, commands executed, nothing showed).
  `GlyphAtlas` now tracks a dirty flag set by `write()`/`clear()`, and
  `TerminalView` re-uploads while dirty. Regression-tested at the pixel
  level (type a glyph never rendered before, assert its cell lights up).
- Settings fields are no longer stock Qt Basic controls: new compact
  custom components (`qml/settings/controls/PField`, `PArea`, `PCheck`,
  `PCombo`, `PSlider`, `PButton`) subclass the Controls types (same API —
  signals, validators, accessible roles all preserved) with 28–30px flat
  themed boxes, 16px checkboxes, and thin-track sliders, replacing the
  oversized default-themed widgets.

### Fixed — theme-driven chrome and live terminal settings
- Window chrome (tab bar, panes, search bar, command palette, settings
  panel/pages, toasts and dialogs) now follows the active theme's UI tokens
  instead of hardcoded dark greys. `AppController` exposes `themeUi*` plus
  derived `themeChromeBg`/`themeSurface*`/`themeAccentTint` colors computed
  from bg/fg/accent, so light themes and Omarchy themes re-skin the whole
  window, not just the terminal palette.
- The previously decorative `[terminal]` settings now take effect live:
  `scrollback_lines` resizes every session's scrollback (new
  `vtcore::Terminal::set_scrollback_limit`), `cursor_shape`/`cursor_blink`
  set the preferred cursor per session (DECSCUSR from applications still
  overrides), `copy_on_select` copies on selection completion in
  `TerminalView`, and `bell` gates the visual bell flash in `Pane.qml`.
- Shell redesign: floating pill tabs with prompt glyphs and accent
  indicator, new-tab button beside the strip plus palette/settings quick
  actions, hairline pane focus rings (title badge removed), thin split
  dividers, a designed empty state, and shadowed floating cards for the
  palette/search/settings/toast/dialogs. The search bar gained working
  case-sensitive and regex toggles.
- Defaults: pane padding 2.0 → 10.0 px and line height 1.0 → 1.15 so text
  no longer sits on the window edge out of the box.
- Tabs now fall back to the session's working-directory basename (OSC 7,
  `~` for home) instead of a generic "Terminal" when the shell does not set
  a title; panes gained a slim draggable scrollback scrollbar driven by new
  `TerminalView` scroll-position properties.
- Settings controls inherit a theme-derived Qt palette (via the panel's
  ScrollView), fixing washed-out checkbox/combo labels on light themes.
- Command palette, search bar and settings are now mutually exclusive
  overlays in `AppController`, and the window icon resolves from the
  installed `prism` icon theme.

### Changed — general UI polish pass
- Settings controls (`PField`/`PArea`/`PCheck`/`PCombo`/`PSlider`/`PButton`)
  unified on an 8px radius with hover fills, 2px accent focus rings and
  Motion-driven color transitions (replacing a hardcoded 120ms fade);
  `PButton` gained a `primary` variant used for Save profile / Apply /
  Save & Apply, `PCombo`'s chevron now tracks hover/focus/open state, and
  the slider handle animates its hover/pressed size.
- Visible keyboard focus across the chrome: tab-bar icon buttons and tabs,
  search-bar toggles/navigation, undo toast, paste-confirm buttons and
  Appearance theme cards are now Tab stops with accent focus rings and
  Enter/Space activation.
- Settings pages: consistent 12px layout spacing and header subtitles
  (Fonts, Shell & Profiles), clipped card corners in the settings panel
  and command palette, filled-in Appearance/Fonts previews (sample
  prompt lines in palette colors instead of mostly empty boxes), theme
  cards with hover/focus borders and a selected checkmark, and wider
  monospace keybinding fields so sequences like `Ctrl+K Ctrl+T` are no
  longer clipped.
- Quiet where nothing is happening: the pane scrollback scrollbar fades
  out at the live bottom (returns on hover/drag/scroll-up), the search
  match count dims when there are no matches, and split dividers show a
  grab grip only while hovered/dragging.
- Command palette gained a "No matching commands" empty state and hover
  highlighting on results; the search bar gained a drop shadow, a
  flexible query field and a width that shrinks on narrow windows; the
  multi-line paste confirmation now dims the terminal behind it; the
  empty state shows `Ctrl+Shift+T` / `Ctrl+Shift+P` shortcut chips.

### Fixed — washed-out settings text and invisible fields on imported themes
- Imported themes (notably Omarchy's) map `muted`/`lighter_background` —
  background shades with ~1.2–2:1 contrast — directly onto the UI muted-text
  and border tokens, so settings labels were washed out and field borders
  matched the panel surface. `theme::ensure_ui_contrast` now nudges
  `ui_muted` (≥4.2:1) and `ui_border` (≥2:1) toward the foreground at
  bundled/import time; legible themes are unchanged. Derived chrome surfaces
  also step further from the background (surface 9%→14% toward fg, hover
  14%→21%) so fields read clearly against panels on dark and light themes.

### Fixed — keybinding editor and chord usability
- The keybindings editor field pre-fills multi-binding defaults
  (`Ctrl+K Ctrl+T, Ctrl+Shift+T`); typing into it without selecting first
  spliced text into a garbled sequence and produced a confusing
  "invalid key sequence" error when setting e.g. `Ctrl+T`. The field now
  selects its contents on focus so typing replaces the old binding.
- Chord-sequence timeout raised 650ms → 2000ms: deliberate two-stroke
  chords (`Ctrl+K Ctrl+T`) expired before the second stroke landed.

### Changed — new logo and icon artwork
- `packaging/prism.svg` replaced by the full artwork pack:
  `packaging/icons/hicolor/` (scalable SVG, PNGs 16–512px, symbolic) installed
  as a complete icon theme, `packaging/icons/small-sources/` (hand-tuned
  small-size SVGs), and `packaging/logo/` (mark and wordmark in on-dark/
  on-light/mono black/mono white, SVG + PNG, plus the 1024px master). The
  window/taskbar icon (`QIcon::fromTheme("prism")`) picks the new artwork up
  automatically on reinstall.
- The empty-state chip now shows the Prism mark (dark/light variant chosen by
  theme-background luminance) instead of a text glyph.

### Added — `prism -e` command execution (default-terminal support)
- `prism -e <command> [args...]` (alias `--command`) runs a program directly
  in the first terminal instead of a shell — everything after `-e` is the
  command's argv, taken verbatim. `--profile` still supplies theme/font/cwd
  defaults and `--working-directory` sets the start directory; session
  restore is skipped like other explicit launches, and later tabs/splits
  open normal shells. A missing/non-executable command fails fast on stderr
  (exit 2) before any window opens.
- `prism.desktop` now declares `X-TerminalArgExec=-e` and
  `X-TerminalArgDir=--working-directory=` (and drops the unused `%U` field
  code from `Exec=`), so `xdg-terminal-exec` — and through it Omarchy's
  `omarchy-launch-terminal`, TUI launchers and Super+Return — can use Prism
  as the default terminal end-to-end: `~/.config/xdg-terminals.list` with
  `prism.desktop` first is all it takes.

### Added — M0 Scaffold
- Git repository, `.gitignore`, `.clang-format`, `.clang-tidy`.
- CMake top-level build with presets `debug`, `release`, `asan`, `tsan`;
  dependency discovery for Qt6, FreeType, Fontconfig, HarfBuzz, tomlplusplus.
- Vendored Catch2 v2.13.10 single header in `third_party/catch2/`.
- Qt-free dependency rule check (`cmake/CheckNoQt.cmake`, target
  `check_no_qt`, registered as a ctest test).
- Frozen, documented interface headers with stub implementations for
  `prism::vtcore::Terminal`, `prism::pty::Process`, `prism::layout::Tree`,
  and `prism::theme::Theme`.
- Pre-commit hook (`.githooks/pre-commit`), local CI runner
  (`scripts/ci.sh`), GitHub Actions workflow (`.github/workflows/ci.yml`).
- Placeholder Qt Quick application (`src/app/main.cpp`, `qml/Main.qml`).

### Added — M1 Core engine (T1.1–T1.5)
- `vtcore` parser: Paul Williams state machine, UTF-8 decoder (chunk-safe,
  split sequences, U+FFFD replacement, raw C1 compatibility), CSI parameters
  with colon sub-parameters/private markers/intermediates, OSC (BEL/ST),
  DCS pass-through, SOS/PM/APC, CAN/SUB abort, ESC restart.
- `vtcore` screen: primary + alternate buffers, SGR (bold/dim/italic/
  underline styles 4:0–4:5, blink, reverse, hidden, strike, overline,
  16/256/24-bit colors for fg/bg/underline, colon and semicolon forms),
  cursor movement + pending-wrap semantics, ED/EL with BCE, ICH/DCH/ECH,
  IL/DL, DECSTBM scroll regions + origin mode, SU/SD/IND/RI/NEL, tabs
  (HT/HTS/TBC/CHT/CBT), DECSET/DECRST modes, DECSC/DECRC/SCOSC/SCORC,
  DECALN, DEC special graphics charset (G0/G1, SO/SI), REP, RIS/DECSTR,
  wide characters and combining marks, alt screen 47/1047/1049, resize with
  reflow (including scrollback lines) and no-reflow alt screen.
- Scrollback ring buffer with capacity trimming, absolute line addressing,
  `pop_back`, and per-row dirty tracking.
- Replies: DA1, DA2, DSR 5/6, DECXCPR, XTVERSION, DECREQTPARM, window size
  and title queries, modifyOtherKeys resource get/set, DECSCUSR cursor styles.
- Input encoders: keyboard (cursor-key mode, keypad mode, function keys,
  modifiers, modifyOtherKeys levels 1–2, bracketed paste) and mouse (X10,
  normal, button-event, any-event; default, UTF-8 and SGR 1006 encodings).
- OSC handlers: 0/2 title, 4 palette set/query/reset, 7 cwd, 8 hyperlinks,
  10/11/12 default colors with queries, 52 clipboard (base64) with query,
  104/110–112 resets, 133 prompt marks.
- Conformance test suites (corpus A–D, scrollback, resize, unit helpers)
  with chunk-invariance and randomized chunking property tests.

### Added — M1 Core engine (T1.6–T1.7)
- `pty::Process`: POSIX `forkpty` spawn with argv0/login-shell handling,
  default shell detection (`$SHELL`, passwd, `/bin/sh`), environment and cwd
  setup (`TERM`, default `COLORTERM=truecolor` unless pinned), non-blocking
  master fd, buffered writes (`on_writable`, `has_pending_writes`),
  `TIOCSWINSZ` resize, output draining, non-blocking reaping, exit status
  decoding, process-group termination, destructor reaping (no zombies),
  signal-mask blocking around `forkpty`.
- Real-PTY integration tests (`tests/integration/test_pty.cpp`): output and
  exit code, env/TERM/cwd, interactive `stty size` + resize/SIGWINCH, large
  non-blocking write flush, terminate, destructor reap, exec failure 127,
  double-spawn rejection.
- `fuzz/fuzz_feed.cpp`: libFuzzer harness with chunk-invariance assertions and
  resize/reflow invariants, plus a standalone driver mode.
- `tests/unit/test_fuzz_smoke.cpp`: deterministic smoke-fuzz run (seeds +
  3000 pseudo-random inputs), executed under ASan in CI.
- `prism-replay` tool (JSON and text snapshots) with a golden replay test
  (`tests/vt_conformance/golden/replay_basic.txt`).

### Added — M2 Rendering & single terminal
- `session::Session` worker-thread glue (T2.1): PTY read/write notifiers,
  batched immutable `Snapshot`s, scroll offset, selection, search, OSC 52
  clipboard policy, OSC 7/133/133;C..D tracking, copy-last-output.
- Selection geometry/extraction (char/word/line/block, wide chars, trailing
  blank trimming) and literal/regex scrollback search with UTF-8 cell column
  mapping (pure C++20 in `src/session`).
- Font engine (T2.2): fontconfig family matching + fallback chain, FreeType
  rasterization with subpixel buckets and BGRA color glyph support, HarfBuzz
  shaping with ligature feature toggle, glyph atlas shelf packer, metrics
  (cell size, ascent/descent, underline/strikeout); bundled DejaVu test fonts;
  golden glyph sheet test.
- `TerminalView` QQuickItem (T2.3–T2.6): scene-graph rendering with tinted
  glyph atlas texture and vertex-color quads, ANSI palette, reverse/dim/
  hidden/bold/italic/underline-styles/strike/overline, block/underline/bar
  cursor with blink, selection and search highlights, IME preedit overlay,
  URL hover detection; keyboard and IME input, mouse reporting + SGR, wheel
  scrolling, selection drag/double-click/Alt-block, clipboard shortcuts,
  multi-line paste confirmation, bracketed paste, primary-selection paste,
  copy-last-output, search/delegate invokables, QML type registration.
- Offscreen OpenGL UI test suite (`tests/ui/test_terminal_view.cpp`) and
  Qt-event-loop session tests (`tests/unit/test_session.cpp`).
- App now opens a real interactive terminal session in `Main.qml`.

### Added — M3 Tabs, tiling and keybindings
- `layout::Tree` (T3.1): binary split tree with stable node handles, split,
  close (with single-level undo state + `clear_undo` grace API), permanent
  close, geometric focus movement, ratio clamping (`resize`/`set_ratio`),
  zoom toggle, leaf listing, JSON serialization/validation.
- `session::Workspace` (T3.2/T3.4): tabs owning `layout::Tree`s + `Session`s,
  new/close/switch/next/prev/reorder/rename, bell badges, split/focus/zoom,
  draggable dividers, undoable pane close with grace timer, active-tab pane and
  divider list models, JSON state save/restore (atomic file write, per-pane
  cwd, active tab, titles, ratios), `takeTab`/`adoptTab` for detaching tabs.
- `config::Keybindings` (T3.3): key chord/sequence parsing and canonical
  formatting, trie bindings, unambiguous conflict detection with replace mode,
  default Prism bindings, `bindString`/`unbind`/`resolve`/`lookup`/`is_prefix`.
- `config::fuzzy_filter` (T3.3): case-insensitive subsequence command-palette
  matcher with word-boundary/contiguous scoring.
- `AppController` (T3.3/T3.5): window key-event filter routing through the
  keybinding trie (with chord prefix timeout), command dispatch, palette state
  and filtering, search bar state, multi-line paste confirmation, multi-window
  creation and detach-tab-to-new-window, delete-on-close window tracking.
- QML shell (T3.2): `Shell.qml`, `TabBar.qml`, `SplitView.qml`, `Pane.qml`,
  `CommandPalette.qml`, `SearchBar.qml`; command palette overlay, paste
  confirmation overlay, undo-close toast, empty state.
- `TerminalView` fixes/renames: `ansiPalette` property (avoids Qt 6.12 palette
  override warning), ignore degenerate 0-sized geometry when computing grid
  size, render-thread-owned atlas texture in a custom `QSGNode` root.
- Session `Q_INVOKABLE` APIs for QML; search total/current properties;
  Workspace `activeSession` property binding.
- Tests: `test_layout_tree`, `test_keybindings`, `test_workspace`,
  `test_shell` (offscreen UI: tabs, keybindings, palette, search, divider drag,
  paste confirm, multi-window/detach).

### Added — M5.1–M5.3 Config and themes
- `config::Config` with embedded defaults (appearance: theme/font/size/line
  height/ligatures/padding/opacity/blur/reduce-motion; terminal: scrollback,
  cursor shape/blink, copy-on-select, multi-line paste confirm, bell; shell:
  integration, respect_user_env, default_profile; `[[profiles]]` with args,
  env, cwd, login shell, per-profile theme/font overrides; `[keybindings]`).
- Schema registry (`config_schema`) and flat key get/set used by validation and
  the future settings GUI.
- `parse_config` TOML loader with strict type/range/enum/profile/keybinding
  validation, duplicate profile and default-profile checks, user keybinding
  conflict detection, and non-fatal warnings for unknown keys / commands.
- `build_keybindings` merging user overrides onto defaults (incl. overriding
  or extending default chords).
- Atomic save (`QSaveFile`), `default_config_path()` respecting
  `XDG_CONFIG_HOME`, `ConfigStore` QObject with debounced `QFileSystemWatcher`
  reload (atomic replace, in-place writes, deletion fallback to defaults,
  invalid edits reported while retaining the last good config), `setKey`
  validation + persistence.
- Theme TOML (`from_toml`/`to_toml`), 15 bundled themes (`Theme::bundled()`),
  Prism Light, color parser (`#rgb`, `#rrggbb`, 16-bit, `rgb:r/g/b`).
- Theme exporters: `export_osc` (OSC 4 0..15 + 10/11/12), `export_env`
  (`LS_COLORS`, `EZA_COLORS`, `BAT_THEME`, `FZF_DEFAULT_OPTS`, `GCC_COLORS`,
  `[shell]` overrides), `export_shell` for bash/zsh/fish/sh with
  `PRISM_THEME_SERIAL` and ownership-tracked respect-user-env logic; zsh
  syntax-highlighting/autosuggest styles and fish_color_* variables.
- Theme importers: Alacritty TOML, kitty conf, iTerm2 `.itermcolors` plist,
  base16 YAML with light/dark detection.
- WCAG contrast helpers + `contrast_issues` warnings (foreground/background
  4.5:1, ANSI red..cyan and bright variants 3:1).
- Tests: `test_theme` (incl. live bash/zsh snippet execution and golden
  exports in `tests/theme/golden/`) and `test_config` (schema, TOML round
  trips, validation errors/warnings, atomic file save, live watcher reload).

### Added — M4 Shell integration and profiles (T4.1–T4.4)
- `prism_shellint` library with embedded `prism.bash`, `prism.zsh`,
  `prism.fish` scripts and `prepare_launch`/`update_theme`/`cleanup`:
  - bash: `--rcfile` wrapper sourcing `~/.bashrc` then `prism.bash`; OSC 7 and
    OSC 133 via `PROMPT_COMMAND`, `PS0` (C before command) and `PS1` (B), with
    existing `PROMPT_COMMAND` strings/arrays and `PS0`/`PS1` preserved.
  - zsh: `ZDOTDIR` wrapper directory (`.zshenv/.zprofile/.zshrc/.zlogin/
    .zlogout`) sourcing the user's real files via `PRISM_USER_ZDOTDIR`, then
    `prism.zsh` with `precmd`/`preexec` hooks and `PROMPT` B marker.
  - fish: `vendor_conf.d/prism.fish` via prepended `XDG_DATA_DIRS`, event
    hooks (`fish_prompt`, `fish_preexec`, `fish_postexec`).
  - live theme files (`theme.sh`/`theme.fish`) rewritten atomically on theme
    changes with stamp-file invalidation so the shell re-sources on its next
    prompt; unsupported shells get static theme env variables.
- `Session::setShellIntegration` / `Session::setTheme`; `Workspace::
  applyShellIntegration` pushes live theme updates to existing sessions;
  runtime dirs cleaned up when sessions close.
- `pty::available_shells()` (`/etc/shells` filtered by executability) and
  `default_shell()` falling back through `$SHELL`, passwd, `/etc/shells`.
- `session::resolve_profile` / `ResolvedProfile` / `profile_names`:
  shell path or `/etc/shells` name resolution, args/env/cwd validation,
  login-shell flag, per-profile theme/font/size overrides with global
  appearance fallbacks.
- `Theme::bundled_by_name`.
- Prompt-mark UI: `Snapshot::prompt_gutters` / `prompt_separator_rows`,
  exit-status gutter colors and separator lines in `TerminalView`,
  `Session::jumpToPrompt` / `TerminalView::jumpToPrompt`, default bindings
  `Ctrl+Shift+Up/Down` and palette commands `prompt.previous`/`prompt.next`.
- Fish integration fix: vendor config is installed at
  `fish/vendor_conf.d/prism.fish` (fish's documented `$XDG_DATA_DIRS` layout),
  and the fish theme file uses fish syntax for `PRISM_THEME_SERIAL/NAME`.
- App entry point loads `ConfigStore`, resolves the default profile/theme,
  applies shell-integration/theme settings to the workspace, exposes theme
  colors/palette/font to `Pane.qml` via `AppController`, and reloads
  keybindings/appearance/theme live on config changes.
- Reflow fix: blank padding rows below content/cursor are dropped before
  rewrapping so shrinking/narrowing does not scroll real content off the top.
- Tests: `test_shellint_launcher`, live bash/zsh integration
  (`test_shellint_integration`), `test_profiles`, prompt-mark UI tests, and
  `test_compat_matrix` (emulated omz/p10k/starship/bash-array dotfiles; real
  plugin homes via `PRISM_COMPAT_ZSH_HOMES`/`PRISM_COMPAT_FISH_HOME`); container
  Dockerfile + CI job for real oh-my-zsh/zsh-syntax-highlighting/
  zsh-autosuggestions/powerlevel10k/starship/fisher.

### Added — T5.4/T5.5 settings GUI and theme editor
- `prism::app::SettingsController` (QML-friendly `QObject`):
  - schema surface (`schema()`, `values()`, `value(key)`, `setValue(key, v)`)
    persisted through `ConfigStore`, including validation errors;
  - theme gallery (`themes()`) from bundled themes plus custom TOML files in
    `$XDG_CONFIG_HOME/prism/themes/`, with custom themes overriding bundled
    ones by name; `fontFamilies()` (monospace-filtered via `QFontDatabase`),
    `shells()`;
  - profile editing (`profiles()`, `profileNames()`, `updateProfile`,
    `addProfile`, `removeProfile`) with duplicate-name, env/args and
    default-profile validation;
  - keybinding editor (`keybindings()`, `setKeybinding`, `defaultKeybinding`)
    with invalid sequence, duplicate/prefix conflict detection and reset;
  - advanced raw TOML (`rawToml()`, `applyRawToml`, `reloadFromDisk`) with
    validation, unknown-key warning reporting and atomic persistence;
  - theme editor (`themeFields`, `themeToToml`, `saveTheme`) over the 16 ANSI
    colors + foreground/background/cursor/selection, atomic save to the
    custom themes directory and live application by name.
- `theme::find_theme` resolves custom themes before bundled themes;
  `theme::custom_themes_dir` / `custom_themes()` expose the custom directory.
- QML settings GUI: `qml/SettingsPanel.qml` (modal shell with sidebar,
  scrollable page loader, status/error header) and pages
  `AppearancePage`, `FontsPage`, `TerminalPage`, `ShellPage`,
  `KeybindingsPage`, `ThemeEditorPage`, `AdvancedPage`.
- `AppController`: `settings`/`settingsOpen` properties and
  `openSettings`/`closeSettings`/`toggleSettings`, Escape closes the panel,
  palette `settings.open` toggles it; appearance properties
  `terminalLineHeight`, `terminalLigatures`, `terminalPadding`,
  `windowOpacity`, `setWindowAppearance`; `TerminalView::lineHeight`
  (`FontOptions::line_height_scale`); `Pane.qml` binds line height, ligatures
  and padding live; `main.cpp` pushes line height/ligatures/padding, window
  opacity and multi-line paste confirmation from config on startup and reload;
  `SettingsPanel` is part of `Shell.qml`.
- Tests: `test_settings_controller` (schema persistence, profiles, keybinding
  conflicts, raw TOML warnings/validation/reload, theme fields/export/save and
  custom-over-bundled precedence), `test_settings_ui` (schema-to-control
  enumeration across all pages, page interactions, theme editor save/apply,
  Escape handling, golden screenshots `tests/ui/golden/settings_*.png`),
  `TerminalView` line-height/padding test.

### Added — T6.1 central motion system
- `prism::app::Motion` (`src/app/include/prism/app/motion.hpp`):
  - duration tokens `instant` (0 ms), `flash` (90), `fast` (120), `normal`
    (180), `page` (200), `slow` (280); effective `duration()` divides by a
    global `speed` (clamped 0.1–5.0) and returns 0 under reduce motion;
  - easing tokens `linear`/`standard`/`enter`/`exit`/`emphasized`/`bounce`
    and `QEasingCurve easing()`;
  - spring tokens `gentle`/`snappy`/`bouncy`/`stiff` with analytic
    damped-oscillator `springValue(token, elapsed_ms, from, to)` and
    clock-based `springProgress()`;
  - injectable clock (`setClockForTest`) for deterministic `now()`,
    `progress(token, start_ms)` and `finished(token, start_ms)` tests;
  - reduce-motion sources: `configReduceMotion` (from
    `appearance.reduce_motion`), `systemReduceMotion` (env
    `PRISM_REDUCE_MOTION`/`NO_ANIMATIONS`, GTK `gtk-enable-animations=false`,
    KDE `AnimationDurationFactor=0`), `refreshSystemReduceMotion()` and
    `reduceMotion` effective property with change notifications;
  - registered as QML singleton `Prism.Motion` via
    `registerMotionQmlType()` (called in `main.cpp` before views are created;
    `main.cpp` also updates config reduce-motion on startup/live reload).
- Helpers `animatedColor()` and `smoothStep()`.
- Tests: `test_motion` (tokens/speed clamps, reduce-motion config/system/env/
  desktop files, easing, analytic springs with overshoot, injected-clock
  progress/finish, QML singleton resolution).

### Added — T6.2 animations across shell, terminal and settings
- `Motion.revision` property + `revisionChanged` signal (bumped on speed and
  reduce-motion changes); QML duration bindings read
  `(Motion.revision, Motion.duration("token"))` so live speed/reduce-motion
  changes update existing behaviors/animations. `registerMotionQmlType()` now
  uses `qmlRegisterSingletonType` with a factory returning the static singleton
  so multiple/destroyed QML engines keep seeing the same Motion instance.
- `TabsModel` (`workspace.hpp/.cpp`): QAbstractListModel over tabs with roles
  `index/tabId/title/active/bell/paneCount`, incremental insert/remove with
  stable delegates (reset fallback on reorder). `TabBar.qml` uses `tabsModel`
  and animates tab color/indicator/bell opacity plus ListView add/remove/
  displaced transitions via Motion tokens.
- `PanesModel::setPanes` now updates incrementally (remove/insert by
  `sessionId`, dataChanged sweep) so surviving pane delegates animate
  geometry; `SplitView.qml` adds Behaviors on pane x/y/width/height (disabled
  while dragging a divider), hover color animation; `Pane.qml` fades/scales in
  on creation, animates focus-ring border color/width, pane background and
  TerminalView fg/bg/cursor/selection colors (theme crossfade), and a
  `bellFlash_<sessionId>` visual bell animation triggered by `Session::bell`.
- `TerminalView`: `smoothScroll` property (default true) + 12ms timer that
  steps wheel scrolling one line at a time; disabling flushes remaining delta.
  `Pane.qml` binds `smoothScroll: !Motion.reduceMotion`.
- Overlays/transitions: command palette, search bar, paste confirmation and
  undo toast fade in; `SettingsPanel` page changes fade through
  `settingsPageTransition` using the `page` token and skip the animation under
  reduce motion; tab close/open, pane close/zoom geometry animate.
- Tests: `test_shell` motion cases (pane enter/geometry, toast fade, tab
  add/remove/switch, bell flash, palette/search fade, reduce-motion snap),
  `test_settings_ui` page transition + theme crossfade cases,
  `test_terminal_view` smooth scroll on/off, `test_motion` multi-engine QML
  singleton regression and per-frame motion-math budget (<1ms/frame).

### Added — T6.3 window effects
- `prism::app::WindowEffects` (`window_effects.hpp/.cpp`):
  - `roundedWindowRegion(size, radius)` polygon-rounded mask; `WindowEffects`
    attaches to a `QWindow` and applies opacity (`QWindow::setOpacity`), blur
    hint, rounded-corner mask (10 px default) and decoration preference; mask
    tracks resize/visibility/window-state, clears for maximized/fullscreen
    and on Wayland (compositor-owned corners).
  - Blur hints: X11/KWin `_KDE_NET_WM_BLUR_BEHIND_REGION` set/deleted via
    optional xcb connection (`find_package(PkgConfig)` + `xcb`, guarded by
    `PRISM_HAVE_XCB`); Wayland reports `hyprland-rule`/`kwin-wayland-rule`
    based on `XDG_CURRENT_DESKTOP` with documented window rules, plus
    `prismBlurRequested` dynamic property.
  - Decoration detection: `windowDecorationMode` / `decorationModeFor`
    produce `ssd` (xcb), `csd` (wayland) or `none` (frameless/popup/
    offscreen); `AppController::decorationMode` exposed to QML.
- `AppController`: `windowBlur`, `windowCornerRadius` properties;
  `setWindowAppearance(opacity, blur)` applies effects to all existing and
  new windows; `main.cpp` sets desktop file name `prism` and wires
  `appearance.blur` live; settings UI fixture mirrors the wiring.
- Tests: `test_window_effects` (rounded region geometry, decoration/blur
  backend selection, opacity/blur property/mask lifecycle on resize and
  maximize/restore, clamping); settings appearance UI test checks effects
  live through config.
- `docs/QA.md`: manual checklist for opacity, Hyprland/KWin blur hints,
  rounded corners, CSD/SSD on X11/Wayland and golden/screenshot sign-off.

### Added — T6.4 accessibility
- Default `Ctrl+Shift+Comma` binding for `settings.open`.
- `SettingsPanel` keyboard navigation: focusable sidebar `PageTab` delegates
  (`activeFocusOnTab`), Up/Down focus movement with wrap, Return/Enter/Space
  and `Accessible.onPressAction` page activation; opening the panel focuses
  the current page tab; closing restores terminal focus via `Pane.qml`.
- `prism-high-contrast` bundled theme (16th theme): black/white 21:1 text,
  bright ANSI colors >= 3:1 on black, yellow/black selection, zero WCAG
  issues; theme gallery gains a selectable high-contrast card.
- Screen-reader labels/roles/descriptions on: TabBar (PageTabList, tabs,
  close buttons, new tab, bell, rename field), Pane/TerminalView (Terminal
  role/name/description, grouping/title), CommandPalette (Dialog, search
  input, results list/items), SearchBar (ToolBar, input, count, prev/next/
  close buttons), Shell (Application root, undo toast/button, paste
  confirmation/cancel/accept), SettingsPanel (Dialog, Close button, nav
  PageTabs), all 18 schema controls across Appearance/Fonts/Terminal/Shell
  pages, profile selectors/fields/buttons, keybinding fields/Set/Reset buttons
  and error/info labels, Theme Editor fields/swatches/preview/buttons/status,
  Advanced TOML editor/buttons/status labels. Decorative items marked
  `Accessible.ignored`.
- Tests: `test_theme` high-contrast assertions; `test_settings_ui`
  accessibility case (keyboard-only open/nav/page switch/Escape/focus return,
  QAccessible roles/names for panel/nav/close/terminal and every schema
  control, custom theme fields/buttons, live high-contrast application);
  `test_shell` accessibility case (tab bar, terminal, palette, search bar
  roles/names).
- `docs/QA.md`: manual keyboard-only and AT-SPI/Orca screen-reader checklist.

### Added — T7.1 Omarchy integration
- `theme::import::omarchy(colors.toml)` mapper with validation, light/dark
  mode, ANSI/bright/selection/ui mapping and fallbacks.
- `OmarchyIntegration`: colors.toml + fontconfig directory watching with
  debounced reload, `fc-match` monospace font following (injectable for
  tests), env/config/CLI switches (`PRISM_OMARCHY`, `PRISM_OMARCHY_THEME`,
  `--omarchy`/`--no-omarchy`), live theme/font application in `main.cpp`
  (including new shell theme serials); config schema `omarchy.enabled` with
  Settings → Appearance toggle.
- Tests: `test_theme` Omarchy importer suite; `test_omarchy` discovery order,
  live file/font watching, disable lifecycle, env parsing and font query.

### Added — T7.2 CLI, IPC, packaging
- `parse_cli`/`cli_help_text`/`prism_version` (`0.7.0`): `--profile`,
  `--working-directory`, `--config`, `--omarchy`, `--no-omarchy`,
  `--log-level`, `--help`, `--version`, `doctor`, `msg`; headless handling for
  help/version/doctor/msg with exit 2 validation errors.
- `IpcServer`/`sendIpcMessage` local Unix-socket single-instance IPC
  (`PRISM_IPC_SOCKET` or `$XDG_RUNTIME_DIR/prism/ipc-<display>`), stale-socket
  cleanup, `prism msg new-tab|new-window|toggle-settings|show|<command-id>`.
- `packaging/PKGBUILD`, `packaging/prism.desktop`, `packaging/prism.svg`,
  `packaging/prism.1`, `LICENSE`; CMake install rules; CTest `install_layout`;
  Arch container install test (`tests/install/arch/`) and CI `arch-install`
  job; Qt6::Network dependency.
- Tests: `test_cli_ipc` parser cases and live server/client IPC tests
  (socket naming, send, stale socket, failure path).

### Added — T7.3 logging, crash handling and doctor
- `logging`: `--log-level`/`PRISM_LOG_LEVEL` filtering, timestamped severity/
  category output, fatal-message abort, test sink hooks.
- `crash`: fatal-signal handlers writing signal header + backtrace to stderr
  and `$XDG_STATE_HOME/prism/crash.log` (append, fixed buffers, re-raise).
- `doctor`: `prism doctor` headless checks for fonts (monospace/CJK/emoji),
  shells/default shell, integration preparation for each available supported
  shell, embedded scripts, config validation, display/runtime/compositor/
  Wayland socket and Omarchy theme discovery; colored-free status lines and
  failure exit code.
- Tests: `test_diagnostics` logging filtering/env, fork-based crash log/backtrace
  and signal verification, doctor checks incl. invalid-config failure.

### Added — T7.4 manual QA checklist
- Expanded `docs/QA.md` with end-to-end scenarios for vttest, tmux, vim/nvim,
  htop/btop, lazygit, fzf, mosh/ssh, unicode/emoji, large paste, resize storms,
  packaging/CLI/doctor and accessibility sign-off.
