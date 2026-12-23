# Prism manual QA checklist

Automated tests cover behavior and offscreen goldens; the checks below need a
real compositor/desktop session.

## Window effects (T6.3)

Use `prism.toml` `[appearance]` (`opacity = 0.85`, `blur = true`) or the
Settings → Appearance page, then verify:

### Opacity
- [ ] Setting opacity to `0.85` makes the terminal translucent live (existing
      and newly opened windows); text remains legible and input/IME/mouse
      selection behave normally.
- [ ] Opacity below `1.0` persists in `prism.toml` and survives restart.
- [ ] Maximizing/restoring does not change the configured opacity; opacity is
      independent of terminal background alpha.

### Background blur hints
- [ ] **Hyprland (Wayland):** `class`/app-id is `prism` (desktop file name).
      Add a window rule, e.g. `windowrulev2 = blur, class:^(prism)$` (and
      optionally `opacity 0.85 0.80`), reload Hyprland; with `blur = true`
      terminal transparency shows blurred content behind the window.
      Prism currently exposes the rule hint via the `prism` app-id; it does
      not yet bind the Wayland `ext-background-effect-v1` protocol.
- [ ] **KWin X11:** with `blur = true`, `xprop -id <win>` lists
      `_KDE_NET_WM_BLUR_BEHIND_REGION(CARDINAL) = 0, 0, <width>, <height>`;
      KWin blurs behind the translucent window. With `blur = false` the
      property is removed.
- [ ] **KWin Wayland:** add the matching KWin blur rule for window class
      `prism` manually; confirm transparency shows blur behind. (No native
      KWin Wayland blur request is sent yet; document the rule in the desktop's
      window rules.)
- [ ] Other compositors: `blur = true` is a no-op with no errors; opacity still
      applies where supported.

### Rounded corners
- [ ] **X11 / headless:** normal windows have 10 px rounded corners with no
      black/artifacts at the corners; window mask follows live resize.
- [ ] Maximized and fullscreen windows are square (mask removed); restoring
      brings rounded corners back.
- [ ] **Wayland:** outer corner rounding is owned by the compositor (Hyprland
      rounding / KWin decoration); Prism does not double-mask the client
      surface. Corners match other native windows.
- [ ] Terminal content is not clipped away from the window controls/titlebar
      at any size or scale factor.

### CSD / SSD handling
- [ ] **X11:** window manager/server-side decorations (titlebar, resize
      handles, move) are intact; maximize/fullscreen/close work; `decorationMode`
      reports `ssd`.
- [ ] **Wayland / Hyprland:** borderless CSD client window (`csd`); move with
      compositor shortcut (Super+drag), resize with compositor borders,
      maximize/fullscreen toggle works.
- [ ] **Wayland / KWin:** xdg-decoration negotiation yields CSD or SSD as
      configured in KWin; no double titlebar; resize/move/maximize work.
- [ ] App-id/class is `prism` so compositor window rules (blur, opacity,
      rounding) match; multi-window (`Ctrl+Shift+N`) windows all behave the
      same.

### Goldens
- [ ] `test_settings_ui` goldens (`tests/ui/golden/settings_*.png`) still
      match after window/theme changes (`PRISM_UPDATE_GOLDEN=1` only after an
      intentional visual change).
- [ ] Capture a Hyprland + KWin screenshot of a translucent, blurred,
      rounded Prism window for release notes/manual review.

## Accessibility (T6.4)

### Keyboard-only operation
- [ ] Start Prism with no mouse: `Ctrl+Shift+,` opens Settings; the current
      sidebar tab is focused with a visible accent border.
- [ ] Up/Down cycles sidebar focus (wrapping); Return/Enter/Space opens the
      focused page; Tab moves into the page controls; Shift+Tab returns.
- [ ] Escape closes Settings and typing immediately goes to the active
      terminal; repeat with the command palette (`Ctrl+Shift+P`) and search
      (`Ctrl+Shift+F`) open/close cycles.
- [ ] All bindings remain configurable via Settings → Keybindings with
      keyboard-only Set/Reset and conflict errors announced on screen.
- [ ] Tab bar operations (new/close/next/previous/rename), split/focus/zoom/
      close pane, prompt navigation, copy/paste and new window work without a
      mouse; theme editor fields are reachable and editable by Tab.

### High-contrast theme
- [ ] Apply Settings → Appearance → `prism-high-contrast`; terminal text is
      white on black, selection is black on yellow, all ANSI colors remain
      distinguishable on black.
- [ ] Settings/chrome/terminal remain legible in bright ambient light and at
      200% scaling; no information is conveyed by color alone (bell/prompt/
      focus indicators still visible).

### Screen reader (AT-SPI)
- [ ] With Orca (or Accerciser's AT-SPI tree) running, start Prism:
      - Tab bar exposes "Tabs" (page tab list), each tab as a page tab with
        title/active state/bell info, close buttons "Close tab <title>" and
        "New tab" button.
      - Terminal exposes role Terminal with name "Terminal" and a session
        description; pane/title text exposed.
      - `Ctrl+Shift+,` opens Settings announced as "Settings" dialog; sidebar
        entries appear as page tabs with selected state; Close button reads
        "Close settings"; every schema control has a descriptive name and
        appropriate role (slider, combo box, check box, text field).
      - Command palette announces dialog/input/list/items; search bar
        announces input and Previous/Next/Close match buttons.
- [ ] Known limitation: the terminal grid is announced as a Terminal object
      but does not yet expose a full accessible cell/text tree for
      character-by-character reading. Track for a follow-up; document the
      limitation in release notes.

## Terminal applications and visual QA (T7.4)

Run each scenario in a real desktop session (Wayland/Hyprland primary and X11
where available), at 100% and 200% scale, with the default theme and
`prism-high-contrast`.  Automated coverage already exercises the parser,
reflow, selection/search, shell integration and offscreen UI goldens; this
pass checks real applications and interaction feel.

### VT conformance and TUIs
- [ ] `vttest` (install it from the AUR or your distribution): run menu
      entries 1-8, cursor movement,
      scrolling regions, insert/delete, SGR, 80/132 columns and resize; no
      visual artifacts, cursor jumps or wrong colors.
- [ ] `tmux` with split panes, status bar colors, copy mode, mouse on, 256
      color/truecolor, resize window while panes active.
- [ ] `nvim`/`vim`: truecolor colorscheme, syntax highlighting from theme,
      statusline, splits, visual selection, ligatures on/off, cursor shape
      changes (block/underline/bar), bracketed paste.
- [ ] `htop` and `btop`: full-screen redraw, color graph bars, mouse clicks,
      resize storm, low CPU usage.
- [ ] `lazygit`: box drawing, Unicode borders, color palette, interactive
      keys, terminal resize.
- [ ] `fzf`: incremental typing, `--height` inline mode, alternating colors,
      Esc/Ctrl-C handling, large candidate lists.
- [ ] `mosh`/`ssh` to a remote host (install `mosh` if missing): login shell
      integration marks still work, remote colors, disconnect/reconnect and
      `tmux` over ssh.

### Unicode and rendering
- [ ] CJK text, combining marks, emoji (including ZWJ sequences/color
      emoji), RTL/Arabic shaping, box drawing, powerline/Nerd Font glyphs.
- [ ] Wide-character deletion/overwrite near right margin and resize/reflow.
- [ ] Bold/italic/underline/strikethrough/dim/reverse/blink attributes;
      underline styles (curly/double/dotted/dashed) where emitted.
- [ ] Hyperlinks hover underline + Ctrl+click open; OSC 8 IDs/links.
- [ ] Blinking cursor setting, cursor shapes from apps, alt screen restore.

### Input, clipboard and paste
- [ ] IME composition (preedit underline, commit, cancel) for CJK.
- [ ] Copy/paste: mouse selection, double-click word, Alt-drag block,
      Ctrl+Shift+C/V, middle-click primary selection, OSC 52 policy.
- [ ] Large paste (1 MB+): confirmation appears, paste completes without UI
      freeze, bracketed paste preserved when enabled; `read a; printf ...`
      round-trip.
- [ ] Paste with trailing newline/partial multiline; cancel leaves terminal
      untouched.
- [ ] Keyboard-only: Ctrl+Shift+Comma settings, Tab/arrow/Enter/Escape,
      command palette, search, tab rename, split/focus/zoom/close, prompt
      navigation, theme editor.

### Layout, tabs and resize storms
- [ ] Create 5+ tabs, rename/close/reorder; bell badge clears on activation.
- [ ] Nested splits (right/down), drag dividers repeatedly, zoom/unzoom, close
      pane then undo within grace period.
- [ ] Resize window rapidly for 30s while `htop`/`tmux`/`nvim` run: no crash,
      no lost scrollback, grid matches `stty size`, content reflows correctly.
- [ ] Maximize/restore/fullscreen, multi-window (`Ctrl+Shift+N`), detach tab
      to new window, session restore after quit (tabs/splits/titles/cwd).

### Themes, settings and animations
- [ ] Theme gallery switches all 16 bundled themes live; custom theme editor
      save/apply/reload; terminal palette + shell `LS_COLORS`/prompt update
      on next prompt without touching dotfiles.
- [ ] Settings controls map to prism.toml, invalid raw TOML rejected, unknown
      keys warn, external edit reloads live.
- [ ] Reduce motion disables/shortens animations (config, env, GTK/KDE
      system settings); animations feel smooth at 60/144 Hz with normal speed.
- [ ] Omarchy: enable `[omarchy] enabled = true` or `--omarchy`; switch
      Omarchy theme via its menu -> Prism palette and shell theme update live;
      run `omarchy font set` -> Prism monospace font updates live unless an
      explicit custom font is configured.

### CLI, packaging and diagnostics
- [ ] `prism --help`, `--version`, `prism doctor` (in a real Wayland session
      too) output sensible checks; exit codes 0/1/2 as documented.
- [ ] `prism msg new-tab`, `new-window`, `toggle-settings`, `show` control the
      running instance and fail cleanly with exit 1 when Prism is not running.
- [ ] `prism --profile work --working-directory ~/src` starts fresh in the
      right shell/dir; missing profile/dir exits 2.
- [ ] Arch: `tests/install/arch/run.sh` in a clean `archlinux` container
      passes (PKGBUILD build, install layout, `.desktop` validation, man page,
      binary smoke).
- [ ] Crash handling: send SIGSEGV to a scratch instance (or use a debugger);
      header + backtrace appear on stderr and in
      `~/.local/state/prism/crash.log`.

### Sign-off
- [ ] Record OS/compositor/GPU, Qt version, `prism --version`, theme and
      scale used; attach screenshots for 2x2 split + tab bar, each theme
      family, settings pages, and blur/opacity/rounded corners.
- [ ] Known gaps accepted for this release: full terminal cell accessibility
      tree, Wayland ext-background-effect blur request, collapsible command
      blocks (T4.3), cursor glide.
