# Prism architecture notes

This file records how the frozen interfaces from PLAN.md §1 are realized and
the conventions later milestones must follow.

## Module dependency rule

```
vtcore   (pure C++20, no Qt)
layout   (pure C++20, no Qt)
theme    (pure C++20, no Qt; may use vtcore's header-only Color)
pty      (POSIX, no Qt; QObject wrapper will live in session/)
config   (QtCore allowed; no QtGui/Quick)
session  (QtCore/QtDBus; glue between pty and vtcore)
render   (QtQuick scene graph)
app      (QtQuick/QML)
```

`cmake/CheckNoQt.cmake` scans `src/{vtcore,layout,theme}` for any Qt include or
target link, and `src/config` for any Qt module other than QtCore.

## vtcore (`namespace prism::vtcore`)

- `Terminal` owns a `Parser` (ParserSink implementation) plus two screen
  buffers (`primary`, `alt`), a `Scrollback` ring buffer, the cursor/pen/mode
  state, and the OSC 4/10/11/12 color overrides.
- `Terminal::feed(std::span<const std::byte>)` is chunk-safe: parser state,
  UTF-8 decoder state, CSI parameters, OSC payloads and DCS streams all carry
  across calls. Invalid UTF-8 produces U+FFFD; a raw C1 byte at a character
  boundary is handled as a C1 control for 8-bit stream compatibility.
- `grid()` returns a `Grid` view (pointer to the active buffer's row vector).
  It remains valid until the next `feed()`/`resize()`; the `Grid` object itself
  lives inside `Impl`, so it can be copied cheaply.
- Dirty tracking: every `Row` has a `dirty` flag; `take_dirty_rows()` returns
  the changed rows of the active screen and clears the flags. Cursor changes
  set a separate flag (`cursor_dirty()`). Switching buffers / resizing marks
  all rows of the newly active buffer dirty.
- Cell model: `Cell{codepoint, combining, attrs, width}`. Wide characters are
  stored as a lead cell (`width=2`) followed by a continuation (`width=0`). A
  second grapheme code point (combining mark / variation selector) is stored in
  `combining`. Rewrites that split wide pairs replace the orphan half with an
  erase blank (`sanitize_row`).
- Ops affecting cells use the current SGR background for erased cells (BCE).
  `erase_attr()` only copies the background (attributes such as bold/underline
  are not propagated to blanks).
- Resize: rows-only changes fast-path (shrink scrolls just enough top lines to
  scrollback to keep the cursor visible; grow appends blank rows). Column
  changes reflow the primary screen and scrollback by logical (soft-wrapped)
  lines. A line ending exactly at the cursor's last cell with the cursor right
  after it places the cursor at the end of the previous row with a pending
  wrap instead of creating an extra row. The alternate screen resizes without
  reflow.
- Replies (DA/DSR/XTVERSION/OSC queries) go through
  `Observer::on_write_back`; semantic events (title, bell, cwd, prompt marks,
  hyperlink, clipboard, palette/default colors, mode changes) have dedicated
  callbacks.
- Modes: mouse reporting is modelled as one active mode (X10/Normal/
  ButtonEvent/AnyEvent) — disabling the currently active mode yields None.
- `modifyOtherKeys` resource (`CSI > 4 ; n m`) is stored in
  `Modes::modify_other_keys`; `encode_key` honors it.
- DECSCUSR sets `Terminal::cursor_shape()` / `cursor_blink()`.

### Encoders

`keyboard.hpp` and `mouse.hpp` contain pure functions over `Modes`:

- `encode_key(KeyInput, Modes)`: legacy control mapping for Ctrl+letters,
  Alt as ESC prefix for characters, xterm modifyOtherKeys `CSI 27;mod;cp~`
  for level ≥1 modified keys (level 1 skips keys with legacy control
  mappings; level 2 includes Shift), application cursor/keypad modes, function
  and editing keys.
- `encode_mouse(Modes, MouseInput)`: 1-based cell coordinates; X10/UTF-8
  legacy bytes or SGR 1006; respects the active reporting mode.
- `wrap_bracketed_paste(text, enabled)`.

## pty (`namespace prism::pty`)

Implemented in `src/pty/src/process.cpp` on top of `forkpty(3)`:

- `spawn()` resolves the shell (`Profile::shell` or `default_shell()`), builds
  argv (login shells get `-` prefixed argv0), blocks termination/job-control
  signals around `forkpty` so the child cannot run inherited handlers, resets
  dispositions in the child, applies `cwd`, `TERM` (plus `COLORTERM=truecolor`
  if unset) and `Profile::env` entries, then `execvp`s the shell. The master
  fd is set `O_NONBLOCK` + `FD_CLOEXEC`.
- `write()` tries a direct non-blocking write and buffers any remainder;
  `has_pending_writes()` tells the event loop when to watch for writability
  and call `on_writable()`.
- `on_readable()` drains output in 64 KiB reads and then reaps the child with
  `waitpid(WNOHANG)`; when the child is reaped the master fd is closed and
  `exit_handler` fires once (the `EIO` read on the master is treated as EOF).
  Callers should watch `read_fd()` and call `on_readable()` when it becomes
  readable.
- `resize()` issues `TIOCSWINSZ` (the kernel delivers SIGWINCH to the pty's
  foreground process group).
- `terminate(sig)` signals the child's process group (`kill(-pid, sig)`).
- The destructor sends SIGHUP and reaps a still-running child to avoid zombies.

Note: interactive bash/readline can restore a cached window size if resized
while it is mid-redraw; integration tests synchronize on the shell prompt
before resizing (real users type at the prompt).

## Fuzz & replay (T1.7)

- `fuzz/fuzz_feed.cpp` (`LLVMFuzzerTestOneInput`): feeds arbitrary bytes in
  random chunks, checks chunk invariance and cursor/grid invariants after
  resize/reset; `PRISM_FUZZ_STANDALONE` provides a file/stdin driver.
- `tools/replay/main.cpp` builds `prism-replay`, which replays a raw capture
  and prints a text or JSON snapshot. `cmake/RunReplayTest.cmake` compares
  output to `tests/vt_conformance/golden/` files.

## layout / theme

Interfaces frozen in M0 with stubs; implementations arrive in M3/T3.1 and
M5/T5.2.

## Testing conventions

- Catch2 v2 single header (`third_party/catch2/catch.hpp`) with main in
  `tests/support/catch_main.cpp`. Tests are registered as ctest targets via
  `prism_add_test` in `tests/CMakeLists.txt`.
- Floating-point-free deterministic tests; no Qt required for vtcore tests.
- `testutil::check_chunk_invariance` compares whole-input vs chunked feeding
  across grid, cursor, modes, scrollback and replies.

## Session (T2.1, T2.5, T2.6)

`session::Session` is a QObject facade on the GUI thread; a `SessionWorker`
lives on a dedicated `QThread` and owns `pty::Process` + `vtcore::Terminal` +
`QSocketNotifier`s. Incoming PTY bytes are fed to `Terminal` immediately on the
worker thread; a 4 ms single-shot timer coalesces changes into an immutable
`Snapshot` (view rows around the scroll offset, cursor, modes, selection
spans, search spans, title) delivered to the GUI via a queued invocation.
Snapshots stay valid after newer ones arrive, so the render thread can consume
them without locking.

- Scrollback addressing: absolute line ids. Scrollback occupies
  `[first_screen_line - scrollback_lines, first_screen_line)` and the active
  screen `[first_screen_line, first_screen_line + rows)`. The viewport top is
  `first_view_line = first_screen_line - scroll_offset`.
- Selection is stored on the worker in absolute line ids; highlight spans are
  clipped into the snapshot, while text extraction reads scrollback + screen
  directly. Word mode expands alphanumeric/underscore/non-ASCII runs (wide
  continuation cells map to their lead); line mode selects whole lines; block
  mode is rectangular. `copySelection` emits `textCopied` and the Session sets
  the system clipboard (if a QGuiApplication exists).
- Search scans scrollback + active screen rows, maps UTF-8 byte offsets back to
  cell columns, supports literal (ASCII case fold) and ECMAScript regex
  (`std::regex`), jumps the viewport to the current match, and exposes
  highlights + `searchResultsChanged(total, current)`.
- OSC 52: `Off` ignores; `WriteOnly` (default) writes the clipboard;
  `ReadWrite` also answers `?` queries from the system clipboard. Query
  responses are written back to the PTY.
- OSC 133 C..D marks record a line range; `copyLastOutput()` extracts it.
- User `write()`/paste resets `scroll_offset` to 0 (follow live output).

## Rendering (T2.2, T2.3)

- `FontEngine` (Qt-free, `prism_font`): FreeType faces at
  `pixel_size * dpi / 72` px; fontconfig resolves family/style variants and
  fallback faces on demand (cached per code point + variant). Shaping uses
  HarfBuzz on the primary face when all code points are present; otherwise
  per-code-point fallback. Glyphs are rasterized into an 8-bit RGBA atlas
  (coverage stored as premultiplied white) with 4 horizontal subpixel buckets;
  color bitmaps (BGRA) are preserved.
- `TerminalView` (QtQuick): the font engine is created at
  `fontSize * devicePixelRatio` (device pixels) and all geometry is emitted in
  logical coordinates by dividing by the DPR. Glyph colours are resolved by a
  renderer-side `TintedAtlas` (2048² RGBA shelf atlas keyed by face, glyph,
  subpixel bucket and colour) that is uploaded as a single `QSGTexture`; glyph
  quads use the built-in `QSGTextureMaterial`. Backgrounds, cell colours,
  selection, search highlights, block cursor, underlines/strikes/overlines and
  non-block cursors are vertex-coloured quads (`QSGVertexColorMaterial`) in
  two geometry nodes (behind and in front of glyphs). Three geometry nodes
  hang off one root node and are updated in place in `updatePaintNode`.
- Grid size is derived from item size, padding and cell metrics; changes call
  `Session::resize`. One cell is `round(advance)` device pixels wide and a
  rounded ascent+descent line height tall.
- Cursor blink uses a single 530 ms timer only while focused and when the
  terminal did not request a steady cursor (DECSCUSR 2/4/6); otherwise the
  scene is render-on-demand via `update()`.
- Selection coordinates come from view rows converted to absolute line ids via
  `Snapshot::first_view_line`.

## M3 — Tabs, tiling, keybindings, session restore, multi-window

### layout::Tree (T3.1)
- Node handles are `NodeId{uint32}` assigned monotonically; deleted nodes stay
  in the arena as dead entries. A tree is empty when its root is 0.
- Commands: `split` (leaf -> split with first child keeping the old session,
  second child new session focused), `close` (parent replaced by sibling;
  last leaf empties the tree), `move_focus` (geometric using normalized
  10000x10000 rectangles: nearest edge gap, then overlap, then node id),
  `resize`/`set_ratio` (clamped to [0.1, 0.9]), `zoom` (toggle; clears on
  focus move/split/close of the zoomed leaf), `focus`.
- Undo of close: `close()` snapshots nodes/root/focus/zoom and the closed
  session id; `undo_close()` restores the snapshot; `clear_undo()` discards it
  when the UI grace timer expires. `close_permanent()` skips the snapshot.
- JSON: `{"version":1,"focused":<sid>,"zoomed":<sid>,"root":<node>}` with leaf
  `{"session":N}` and split `{"dir":"h"|"v","ratio":R,"first":...,"second":...}`.
  `from_json` validates version, dir, ratio range, positive unique session ids
  and focus/zoom references; node ids are reassigned on parse (compare by
  session id, not NodeId, across serialization boundaries).

### Workspace (T3.2/T3.4)
- Tabs are `{tab_id, custom_title, Tree, bell}`. Session ids are global to the
  workspace; `next_session_id_` allocates fresh ones; restoring state preserves
  saved ids and sets `next_session_id_ = max + 1`.
- `PanesModel` / `DividersModel` are `QAbstractListModel`s over the active
  tab's normalized rectangles. Structure changes (tab switch, split, close,
  zoom toggle) reset the model; focus/ratio/title changes emit `dataChanged`
  so QML delegates persist. Pane rects use visibility rules: zoomed leaf gets
  (0,0,1,1) and no dividers.
- `closePane`: single-pane tabs collapse to `closeTab`; multi-pane tabs use
  `Tree::close` and keep the `Session` alive for the grace period
  (`undoGraceMs`, default 5000). Expiry or a subsequent close finalizes the
  pending session (destroys it); `undoClosePane()` restores the tree snapshot
  and the still-alive session.
- State file: `$XDG_STATE_HOME/prism/session.json` (default
  `~/.local/state/prism/session.json`): version, activeTab, tabs with
  custom title, tree JSON string, and `cwd` map (session id -> OSC 7 cwd).
  Restore validates everything before touching the current workspace; restored
  sessions spawn with `profile.cwd` set from the saved cwd (or the default).
- `takeTab`/`adoptTab` transfer a tab (Tree + Session pointers) between
  workspaces; `adoptTab` requires non-conflicting ids and reparents sessions.

### Keybindings & palette (T3.3)
- `KeyChord` parses `Ctrl+Alt+Shift+Meta+Key` in any modifier order; canonical
  order is Ctrl, Alt, Shift, Meta. `KeySequence` is whitespace-separated chords
  (`Ctrl+K Ctrl+T`). Trie resolution returns `NoMatch`, `Prefix` or `Matched`.
- Binding is unambiguous: a sequence cannot already be bound, be a prefix of an
  existing binding, or extend an existing binding; conflicts report the
  conflicting command id. `replace=true` removes the conflicting binding(s).
  Defaults live in `Keybindings::withDefaults()`.
- `AppController` installs itself as an event filter on each Prism window. On a
  key press it maps the QKeyEvent to a `KeyChord`, feeds the trie with a chord
  prefix buffer and 650 ms timeout, executes matched commands, and consumes
  handled events; unbound keys pass through to `TerminalView`.
- Palette: `fuzzy_filter` matches a case-insensitive subsequence with bonuses
  for word boundaries/contiguous runs; results are stable-sorted by score.

### QML shell (T3.2/T3.5)
- `Shell.qml` (root Item): `TabBar`, `SplitView` over the workspace models,
  `SearchBar` overlay, `CommandPalette` overlay, paste confirmation overlay,
  undo-close toast and empty state. Context properties: `app` (AppController)
  and `workspace`.
- `Pane.qml` hosts one `TerminalView`; focus follows `paneFocused` and clicks
  call `workspace.focusPane(sessionId)`.
- `SplitView.qml` positions panes from `panesModel` and renders draggable
  divider handles from `dividersModel`; dragging calls `workspace.setDivider`.
- `TabBar.qml`: ListView of `workspace.tabs`; close button, double-click inline
  rename (TextInput), press/release drag reorder (drop index from x position),
  bell dot, horizontal wheel scrolling for overflow, new-tab button.
- `AppController::createWindowForWorkspace` creates a `QQuickView` with
  `qrc:/Shell.qml`, installs the key filter and tracks the window; closing a
  window schedules `deleteLater` (QWindow has no `WA_DeleteOnClose`), destroys
  owned secondary workspaces, and emits `quitRequested` when the last window is
  gone. `openWindow()` creates a fresh workspace; `detachTabToNewWindow()`
  transfers a tab with `takeTab`/`adoptTab`.
- Tests run QML UI offscreen with Mesa OpenGL and `QSG_RENDER_LOOP=basic`
  (the threaded render loop is unstable with llvmpipe/offscreen in this
  environment).

## M5.1–M5.3 — Config and theme

### Config (`src/config`)
- `Config` holds plain structs with embedded defaults; `Config::to_toml()`
  emits canonical TOML (all keys; profiles with inline `env` tables;
  `[keybindings]` only when non-empty). Doubles are formatted with a decimal
  point so TOML treats them as floats.
- `config_schema()` lists every scalar setting (`appearance.*`, `terminal.*`,
  `shell.*`) with type, category, default, range and enum values. The setting
  GUI will enumerate this list; `Config::get_flat/set_flat` handle schema
  validation and typed assignment (booleans accept true/false/1/0).
- `parse_config` starts from defaults and overlays tables. Unknown keys are
  reported as warnings (non-fatal) at every level; type/range/enum errors,
  duplicate profile names, invalid `default_profile`, invalid key sequences,
  conflicting user keybindings and non-string env values are errors.
- `[keybindings]` is validated among user entries first (conflicts are errors),
  then `build_keybindings` overlays them on `Keybindings::withDefaults()` with
  replace semantics (a user chord may replace or extend a default chord).
- `save_config_file` uses `QSaveFile` for atomic writes and creates parent
  directories. `load_config_file` handles missing files as defaults when
  requested.
- `ConfigStore` (QObject) keeps the last good config, warnings and errors. It
  watches both the file and its parent directory (atomic replacement changes
  the inode) via `QFileSystemWatcher` with a debounce timer. Invalid external
  edits set errors and keep the active config; fixing the file clears errors.
  Deleting the file falls back to defaults while continuing to watch the
  directory. `setKey` validates, persists and applies one schema key.
- QtCore is used only here (`config` is in the QtCore-allowed tier).

### Themes (`src/theme`)
- Terminal colors, UI tokens and `[shell]` env overrides. `Theme::bundled()`
  ships 16 themes (prism-dark/light, catppuccin mocha/latte, gruvbox
  dark/light, tokyo-night, nord, dracula, solarized dark/light, one dark/light,
  everforest dark/light); UI tokens are derived from terminal colors.
- `export_osc` emits `OSC 4;i;rgb:rrrr/gggg/bbbb ST` for 0..15 plus OSC 10/11/12.
- `export_env` derives `LS_COLORS`/`EZA_COLORS` using 24-bit SGR from palette
  roles, fzf truecolor options, GCC_COLORS and BAT_THEME, then applies
  `[shell]` overrides.
- `export_shell(shell, serial, respect_user_env)` writes env assignments plus
  shell-specific color configuration (zsh highlight/autosuggest styles, fish
  colors). With `respect_user_env`, each variable has ownership tracking
  (`PRISM_THEME_OWN_<VAR>` / `PRISM_THEME_LAST_<VAR>`): values unset or still
  equal to what the theme wrote are updated on theme changes, while values
  pinned by the user before or after sourcing are left untouched.
  `respect_user_env = false` emits unconditional assignments. Tests execute
  the generated snippets in real bash and zsh.
- Importers: Alacritty TOML (`[colors.primary/cursor/selection/normal/bright]`),
  kitty conf (`background`, `color0..15`, ...), iTerm2 plist (integer/real
  color components), base16 YAML (bare hex accepted; mapping documented in
  `importers.cpp`).
- Contrast: WCAG relative luminance/contrast; `contrast_issues` flags
  foreground/background below 4.5 and palette 1..6 / 9..14 on background below
  3.0.

## M4 — Shell integration and profiles

### Launcher (`src/shellint`)
- `prepare_launch(profile, theme?, options)` detects the shell backend and
  creates `<base>/<session_key>/` (`$XDG_RUNTIME_DIR/prism` or
  `/tmp/prism-<uid>`; 0700) with `scripts/prism.{bash,zsh,fish}`, wrappers,
  `theme.sh` or `theme.fish` and env injection. Failure to write files leaves
  the profile untouched.
- Injection:
  - bash: prepends `--rcfile <scripts>/prism-bashrc` (unless the profile
    already passes `--rcfile`); the wrapper sources `$HOME/.bashrc` then
    `prism.bash` only when `PRISM_SESSION` is set and
    `PRISM_SHELL_INTEGRATION != 0`.
  - zsh: sets `ZDOTDIR=<scripts>/zsh` and `PRISM_USER_ZDOTDIR` (the user's
    existing `ZDOTDIR` or `HOME`); wrapper startup files source the user's
    real files before `prism.zsh` (sourced from the `.zshrc` wrapper).
  - fish: prepends `<runtime>/fish-data` to `XDG_DATA_DIRS` containing
    `fish/vendor_conf.d/prism.fish` (fish's documented vendor config path).
  - other shells: no injection; with a theme, `export_env()` values are added
    to the profile env unless pinned and `respect_user_env` is set.
- Env: `PRISM_SESSION=1`, `PRISM_SHELL_INTEGRATION_DIR`, `PRISM_THEME_STAMP`,
  `PRISM_THEME_FILE`, `PRISM_THEME_SERIAL`.
- Integration scripts: emit OSC 7 (`file://host$PWD`) and OSC 133
  A/B/C/D (`;exit` on D). Bash uses `PROMPT_COMMAND` (D/A/theme reload/OSC7),
  `PS0` (C before the command line runs) and `PS1` (B); zsh uses
  `precmd`/`preexec` hooks (`precmd` captures `$?` first) and `PROMPT` (B);
  fish uses `fish_prompt`/`fish_preexec`/`fish_postexec`. Theme files are
  re-sourced when the stamp file is missing or the theme file is newer.
- `update_theme()` atomically rewrites the theme file and removes the stamp
  file; the next prompt reloads it. `cleanup()` removes the runtime dir when
  the Session is destroyed.

### Profiles (`src/session/profiles.*`)
- `resolve_profile(config, name?)` resolves the default or named profile,
  maps bare shell names through `pty::available_shells()` (`/etc/shells`),
  validates executable shell and existing `cwd`, copies args/env/login shell,
  and computes theme/font/size/line-height/ligature overrides from per-profile
  values with global `appearance.*` fallbacks.
- App startup (`src/app/main.cpp`): loads `ConfigStore`, sets the workspace
  profile + shell integration/theme, restores state or creates a tab, and
  connects `configChanged` to live updates of keybindings, appearance, theme
  colors exposed to QML, and session theme files (monotonic theme serial).

### Prompt-mark UI (T4.3)
- Session worker tracks OSC 133 prompt start lines and command output blocks
  (C..D with exit code). Snapshots carry viewport-clipped
  `prompt_gutters` and `prompt_separator_rows`.
- `TerminalView` draws exit-status gutter bars at the left edge (success =
  palette green, non-zero = red, unknown = yellow) and 1px separator lines at
  prompt starts.
- `Session::jumpToPrompt(±1)` scrolls the viewport to the previous/next prompt
  line (or back to the live bottom); bound to `Ctrl+Shift+Up/Down` and palette
  commands `prompt.previous`/`prompt.next`. Copy-last-output uses the same
  block tracking. Collapsing blocks is not implemented yet.

### Compatibility matrix (T4.4)
- `test_compat_matrix` runs real bash/zsh with emulated plugin-style dotfiles
  (oh-my-zsh hook arrays + highlight style tables, p10k-style prompt reset in
  a user `precmd`, starship-style `prompt_subst` prompt, bash array
  `PROMPT_COMMAND`, custom `PS0`, aliases) and checks marks, exit codes,
  theme env and untouched dotfiles.
- Live fish is also covered locally when `fish` is installed (marks A/B/C/D,
  exit codes 1/6, theme `LS_COLORS` length, user `config.fish` prompt).
- With `PRISM_COMPAT_ZSH_HOMES` / `PRISM_COMPAT_FISH_HOME` set (container
  image `tests/integration/container/Dockerfile`: oh-my-zsh,
  zsh-autosuggestions, zsh-syntax-highlighting, powerlevel10k, starship,
  fisher on Arch), the same test exercises the real plugin homes; a CI job
  builds the image and runs `test_compat_matrix`, `test_shellint_integration`
  and `test_pty` inside it.

## M5.4–M5.5 — Settings UI and theme editor

### Backend (`src/app/settings_controller.*`)
- `SettingsController` wraps `ConfigStore` for QML. Scalar settings use the
  schema registry (`schema()`, `values()`, `setValue()`); `setValue` routes
  through `ConfigStore::setKey`, which validates and atomically saves. The
  controller emits `revisionChanged` whenever the store reloads so QML
  bindings refresh (gallery, profile lists, keybindings, warnings).
- Keybinding edits rewrite the `[keybindings]` map: remove user entries for
  the command, optionally insert a parsed sequence, validate through
  `parse_config` (rejecting duplicate/prefix conflicts among user bindings),
  then save. Reset removes the user entry, restoring defaults.
- Profile edits round-trip through QVariantMaps (`args` space-separated, `env`
  KEY=VALUE lines), validate uniqueness/range/default-profile consistency via
  `parse_config`, and never allow removing the last profile.
- Raw TOML edits parse the text, save the canonical result atomically, and
  reload the store; parse warnings (unknown keys inside known sections) are
  reported in `lastInfo`, while errors leave the active config untouched.
- Theme editing (`themeFields`, `themeToToml`, `saveTheme`) maps the color
  fields onto a `theme::Theme` (UI tokens derived from palette when not
  explicit), validates colors, writes `themes/<name>.toml` via `QSaveFile`,
  and applies by setting `appearance.theme`. `theme::find_theme` checks custom
  themes in `$XDG_CONFIG_HOME/prism/themes` before bundled themes, so editing
  and saving a bundled theme under the same name applies the edit; the gallery
  likewise replaces same-named bundled entries.

### QML (`qml/SettingsPanel.qml`, `qml/settings/*`)
- `SettingsPanel` is a full-window modal overlay in `Shell.qml` bound to
  `app.settingsOpen`; nav entries load one page at a time into a `Loader`
  inside a `ScrollView`, assigning `item.settings = app.settings` on load.
  Pages react to `onSettingsChanged` to populate fields (Profile/Theme/Advanced
  loaders run after the property is assigned).
- Every schema key has a wrapper item named `setting_<key>` with a `configKey`
  property and a control named `control_<key>` (`appearance.theme` maps to the
  gallery grid; `appearance.font_family`/`font_size`/`line_height`/`ligatures`
  live on the Fonts page; the remaining appearance/terminal/shell keys live on
  Appearance, Terminal and Shell & Profiles). `test_settings_ui` walks all
  pages and asserts the set of `configKey` values equals `config_schema()`.
- Theme Editor keeps local editable state (`themeName`, colors, 16 swatches),
  previews it with QML rectangles, exports TOML via `SettingsController` and
  saves/applies it; the gallery reflects new custom themes on revision change.
- Live application: `main.cpp` connects `ConfigStore::configChanged` to
  `AppController` setters (theme palette, font family/size, line height,
  ligatures, padding, window opacity, multi-line paste confirmation,
  keybindings, shell integration/theme). `TerminalView::lineHeight` feeds
  `FontOptions::line_height_scale`; Pane.qml binds all four terminal
  appearance properties.
- Golden screenshots live in `tests/ui/golden/settings_*.png` and are compared
  with pixel-diff tolerances (mean channel diff < 1.0, < 1% pixels with a
  channel diff > 24); regenerate with `PRISM_UPDATE_GOLDEN=1`.

## M6.1 — Motion system

- `Motion` is a process-wide QObject singleton (`Motion::instance()`) in
  `src/app/motion.cpp`, registered as `Prism.Motion` with
  `qmlRegisterSingletonInstance`. QML transitions use
  `Motion.duration("fast")`, `easing.type: Motion.easingType("standard")`,
  etc.; C++ helpers `animatedColor()`/`smoothStep()` complement it.
- Durations are defined as base token milliseconds and divided by `speed`
  (clamped 0.1–5.0, rounded); reduce motion forces effective duration to 0.
  `progress(token, start_ms)` and `finished(token, start_ms)` use the
  injectable `now()` clock, so tests advance a fake clock instead of
  sleeping.
- Reduce-motion detection merges `configReduceMotion` (wired from
  `appearance.reduce_motion` in `main.cpp` on startup and config reload)
  with system detection: `PRISM_REDUCE_MOTION` and `NO_ANIMATIONS` env vars,
  GTK `settings.ini` `gtk-enable-animations=false`, and KDE `kdeglobals`
  `AnimationDurationFactor=0`. `refreshSystemReduceMotion()` re-reads them.
- Springs use the closed-form damped harmonic oscillator (under-, critical
  and over-damped branches) normalized from 0 to 1, allowing overshoot for
  bouncy tokens while keeping deterministic pure-function evaluation.

## M6.2 — Animations

- QML animations (Behaviors, NumberAnimations/ColorAnimations, and
  ListView/State Transitions) read durations from Motion tokens as
  `(Motion.revision, Motion.duration("..."))`; reading `Motion.revision`
  makes the binding re-evaluate when `speed` or reduce-motion changes.
  Easing types use `Motion.easingType(...)`. When reduce motion is active,
  durations are 0 and transitions snap; overlays/pages also explicitly skip
  fades in `SettingsPanel::loadPage` when duration is 0.
- `TabsModel` and `PanesModel` emit incremental row insert/remove plus a
  `dataChanged` sweep instead of always resetting. Tab and pane delegates keep
  their identity so Qt Quick can animate: tab add/remove/displaced transitions
  and indicator/bell/color fades; pane enter opacity/scale, geometry Behaviors
  on x/y/width/height during split/close/zoom (disabled while the divider is
  dragged so resizing follows the pointer directly), and focus-ring
  border/color transitions. Structural reorder falls back to a model reset.
- `Pane.qml` binds TerminalView theme colors with ColorAnimations (theme
  crossfade) and triggers a full-pane white flash (`bellFlash_<sessionId>`,
  `flash` token) on `Session::bell`. Overlays fade via state transitions.
- `TerminalView::smoothScroll`: wheel deltas accumulate into an integer line
  target stepped by a 12ms timer (one line per tick), giving smooth scrollback
  motion; `setSmoothScroll(false)` (or Motion reduce-motion through the Pane
  binding) flushes the remaining delta immediately and makes future wheels
  immediate. Touchpad pixel deltas bypass the animation and scroll one line per
  cell height; fractions of a line carry over between events. Cursor
  glide is intentionally omitted (optional in plan).
- Animation state tests observe intermediate opacity/scale/width/color values
  with slowed Motion speed and verify reduce-motion snapping. The perf guard
  is a 2000-frame motion-math microbenchmark (<1ms average per frame); GPU
  frame timing (`no frame > 16ms`) remains a target-hardware/manual check
  because llvmpipe/ASan wall times are not representative.

## M6.3 — Window effects

- `WindowEffects` is a QObject attached as a direct child of each
  `QQuickView` (`WindowEffects::ensure(window)`), driven by
  `AppController::setWindowAppearance(opacity, blur)` from config startup and
  live reload. It applies `QWindow::setOpacity` and emits `changed` only when
  settings differ.
- Rounded corners use `roundedWindowRegion()` (a 12-segment-per-corner
  polygon region) with a 10 px default radius. The mask is installed only on
  non-Wayland, visible, non-maximized/fullscreen windows; resize/visibility/
  state signals rebuild or clear it. Wayland leaves outer rounding to the
  compositor (Hyprland rounds by default; KWin uses its decoration).
- Background blur: on xcb platforms with xcb development libraries found at
  configure time (`PRISM_HAVE_XCB`) the KWin X11
  `_KDE_NET_WM_BLUR_BEHIND_REGION` CARDINAL[4] property is set/deleted on the
  native window. Wayland compositors require a window rule keyed by the
  `prism` app-id (set via `QGuiApplication::setDesktopFileName`); `blurBackend()`
  reports `hyprland-rule`/`kwin-wayland-rule`/`kwin-x11`/`disabled`/`none`.
  The Wayland `ext-background-effect-v1` protocol request is a documented
  follow-up, not sent yet.
- Decorations: `decorationModeFor()` maps `xcb` → `ssd`, `wayland` → `csd`,
  frameless/popup/offscreen → `none`; the window never forces
  `Qt::FramelessWindowHint`, so X11 WMs keep server-side decorations and
  Wayland uses Qt/xdg-decoration negotiation. `prismDecorationPreference`
  exposes the negotiated/requested mode to tests.
- `docs/QA.md` lists the manual compositor checks (opacity, blur hints,
  rounded corners, CSD/SSD, multi-window, screenshots).

## M6.4 — Accessibility

- Keyboard-only settings: `Ctrl+Shift+Comma` defaults to `settings.open`
  (`Keybindings::withDefaults`). `SettingsPanel` sidebar delegates are
  `activeFocusOnTab` with `Accessible.PageTab` metadata, handle Up/Down to
  move focus (wrapping), Return/Enter/Space (and `Accessible.onPressAction`)
  to load the focused page, and opening the panel focuses the current nav item
  via `Qt.callLater`. Normal Qt Quick Controls tab order moves from the
  sidebar through the page controls. AppController intercepts Escape while
  settings are open; when the panel hides, `Pane.qml` re-focuses the active
  terminal view (`forceActiveFocus`).
- High-contrast theme: `prism-high-contrast` is the 16th bundled theme
  (pure black background, white foreground, bright ANSI colors with > 3:1
  contrast, yellow selection with black text). It participates in the
  theme gallery/custom override precedence and passes `contrast_issues` with
  no warnings.
- Screen-reader metadata: QML `Accessible.role`, `Accessible.name`,
  `Accessible.description`, `Accessible.checkable`/`checked`, and
  `Accessible.focusable` are set on chrome and form controls. TerminalView
  exposes role `Terminal` with localized name/description; decorative
  overlays set `Accessible.ignored: true`. UI tests activate Qt accessibility
  (`QAccessible::setActive(true)`), query `QAccessibleInterface` for roles and
  names on shell chrome and every schema control, and drive settings purely
  with QTest key events (shortcut, arrow navigation, Enter, Escape, focus
  restore).
- Current limitation: the terminal's logical accessibility interface is
  exposed as a `Terminal` role/name; a full accessible text/cell tree (AT-SPI
  text interface for screen reader cell reading) is not implemented yet and
  is listed in `docs/QA.md` for manual/next-step review.

## M7 — Omarchy, packaging, diagnostics and QA

### T7.1 Omarchy integration
- `theme::import::omarchy` maps Omarchy's `colors.toml` onto a Prism theme:
  `background`→ANSI 0/bg, `red..cyan`→1..6, `foreground`→7, `muted` (or
  `dark_foreground`)→8, `bright_*`→9..14/15, `bright_foreground`→cursor and
  selection foreground, `selection`→selection background,
  `lighter_background`→ui border, `muted`→ui muted, `accent`→ui accent,
  `mode`→light/dark. Unknown keys are ignored; invalid colors/mode fail.
- `OmarchyIntegration` (app) locates `colors.toml` via `PRISM_OMARCHY_THEME`,
  `$XDG_STATE_HOME/omarchy/current/theme`, `~/.local/state/omarchy/...`,
  `$XDG_CONFIG_HOME/omarchy/...` or `~/.config/omarchy/...` and watches the
  file, its theme dir/parent and the fontconfig config dir with a 120ms
  debounce. `reload()` re-imports the theme and queries the monospace font
  through `fc-match` (injectable for tests), emitting `themeChanged` /
  `fontFamilyChanged` only on change. Config `[omarchy] enabled` or
  `PRISM_OMARCHY=1`/`--omarchy` enables it; `--no-omarchy` forces off.
- `main.cpp` prefers the Omarchy theme while enabled/loaded, maps shell theme
  updates with a bumped serial so workspace sessions rewrite their live theme
  files, and uses the Omarchy font when the resolved font family is
  `monospace` (explicit custom fonts in prism.toml/profiles still win).

### T7.2 CLI, IPC and packaging
- `parse_cli()` is pure/headless: `--help`, `--version`, `--profile`,
  `--working-directory`, `--config`, `--omarchy`/`--no-omarchy`,
  `--log-level`, `doctor`, `msg <command>`. Help/version/doctor/msg avoid
  creating `QGuiApplication`. Explicit profile/cwd skips saved-state restore;
  invalid profile/cwd/config profiles exit with status 2.
- `IpcServer`/`sendIpcMessage` use `QLocalSocket`/`QLocalServer` on a per-user
  socket `$XDG_RUNTIME_DIR/prism/ipc-<display>` (or `PRISM_IPC_SOCKET`),
  removing stale sockets, user-only permissions and one-line commands. Main
  maps `new-tab`, `new-window`, `toggle-settings`, `show` and built-in command
  ids.
- Packaging: `PKGBUILD` builds a local `prism-<version>.tar.gz` with CMake/Ninja
  and installs `LICENSE`; `prism.desktop`, `prism.svg` and `prism.1` are
  installed by CMake; tests/install/arch runs makepkg/install/CLI/offscreen
  smoke in Arch; CTest `install_layout` validates the CMake install tree.

### T7.3 Logging, crash handling and doctor
- `logging.cpp` installs a Qt message handler filtering by `LogLevel`
  (`--log-level`/`PRISM_LOG_LEVEL`, default info), formatting
  timestamp/severity/category, aborting on `QtFatalMsg`, and optionally
  routing to a test sink.
- `crash.cpp` installs `SA_SIGINFO` handlers for SIGSEGV/SIGABRT/SIGBUS/
  SIGFPE/SIGILL; using fixed buffers and `write()` only, they append a header
  and `backtrace_symbols_fd` output to both stderr and
  `$XDG_STATE_HOME/prism/crash.log`, then reset and re-raise the signal.
- `doctor.cpp` returns structured `DoctorCheck`s: fontconfig monospace + CJK/
  emoji fallback matches, available/default shells and bash/zsh/fish presence,
  actual `shellint::prepare_launch` integration preparation in a temp
  runtime, embedded script presence, config load/validation, display session,
  runtime dir, compositor hint, Wayland display socket and Omarchy theme
  discovery. `prism doctor` prints `[ OK ]/[WARN]/[FAIL]` and exits 1 on
  failures.

### T7.4 Manual QA
- `docs/QA.md` contains the full human checklist: window effects,
  accessibility, packaging/CLI/doctor, and T7.4 application/terminal scenarios
  (vttest, tmux, vim/nvim, htop/btop, lazygit, fzf, mosh/ssh, unicode/emoji,
  large paste, resize storms).
