# Prism shell integration for fish (autoloaded via XDG_DATA_DIRS/vendor_conf.d).
if test -z "$PRISM_SESSION"; or test "$PRISM_SHELL_INTEGRATION" = 0
    return
end

function __prism_reload_theme --description 'Reload the Prism theme file when it changes'
    if not set -q PRISM_THEME_FILE; or not test -r "$PRISM_THEME_FILE"
        return
    end
    if not set -q PRISM_THEME_STAMP; or not test -f "$PRISM_THEME_STAMP"; or test "$PRISM_THEME_FILE" -nt "$PRISM_THEME_STAMP"
        source "$PRISM_THEME_FILE"
        command touch "$PRISM_THEME_STAMP" 2>/dev/null
    end
end

function __prism_preexec --on-event fish_preexec
    printf '\033]133;C\007'
end

function __prism_postexec --on-event fish_postexec
    set -l __prism_status $status
    printf '\033]133;D;%s\007' "$__prism_status"
end

function __prism_prompt --on-event fish_prompt
    __prism_reload_theme
    printf '\033]7;file://%s%s\007' "$hostname" (string escape --style=url -- "$PWD")
    printf '\033]133;A\007'
    printf '\033]133;B\007'
end

__prism_reload_theme
