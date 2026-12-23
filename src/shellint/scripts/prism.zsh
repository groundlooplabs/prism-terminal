# Prism shell integration for zsh (sourced from the ZDOTDIR/.zshrc wrapper).
if [[ -z "${PRISM_SESSION:-}" || "${PRISM_SHELL_INTEGRATION:-1}" == "0" ]]; then
  return 0
fi

typeset -g _PRISM_CMD_ACTIVE=""

_prism_reload_theme() {
  [[ -n "${PRISM_THEME_FILE:-}" && -r "${PRISM_THEME_FILE}" ]] || return 0
  if [[ ! -f "${PRISM_THEME_STAMP:-/nonexistent}" || "${PRISM_THEME_FILE}" -nt "${PRISM_THEME_STAMP}" ]]; then
    source "${PRISM_THEME_FILE}"
    : > "${PRISM_THEME_STAMP}" 2>/dev/null || true
  fi
}

# Percent-encode a path for OSC 7 so a directory name containing ESC/BEL/newline
# cannot inject terminal escape sequences.
_prism_urlencode() {
  emulate -L zsh
  local LC_ALL=C s="$1" c
  typeset -g _prism_encoded=""
  local i
  for (( i = 1; i <= ${#s}; i++ )); do
    c="${s[i]}"
    if [[ "$c" == [a-zA-Z0-9/._~-] ]]; then
      _prism_encoded+="$c"
    else
      _prism_encoded+=$(printf '%%%02X' "'$c")
    fi
  done
}

_prism_precmd() {
  local _prism_status=$?
  if [[ -n "${_PRISM_CMD_ACTIVE}" ]]; then
    printf '\033]133;D;%s\007' "${_prism_status}"
    _PRISM_CMD_ACTIVE=""
  fi
  _prism_reload_theme
  _prism_urlencode "${PWD}"
  printf '\033]7;file://%s%s\007' "${HOST:-localhost}" "${_prism_encoded}"
  printf '\033]133;A\007'
}

_prism_preexec() {
  _PRISM_CMD_ACTIVE=1
  printf '\033]133;C\007'
}

autoload -Uz add-zsh-hook 2>/dev/null || true
if (( ${+functions[add-zsh-hook]} )); then
  add-zsh-hook precmd _prism_precmd
  add-zsh-hook preexec _prism_preexec
else
  precmd_functions+=(_prism_precmd)
  preexec_functions+=(_prism_preexec)
fi

# Emit prompt end / input start after the prompt text.
PROMPT="${PROMPT:-%# }%{$(printf '\033]133;B\007')%}"

# Prism sends xterm-style modified cursor keys (ESC[1;5C/D). Stock zsh leaves
# them unbound, and zle mangles the sequence (the ESC[1 is swallowed and
# ";5D" is inserted literally at the cursor). Bind word motion for the
# Ctrl+arrow sequences only where the user has not bound them already.
if [[ $(bindkey '^[[1;5D' 2>/dev/null) == *'undefined-key'* ]]; then
  bindkey '^[[1;5D' backward-word
fi
if [[ $(bindkey '^[[1;5C' 2>/dev/null) == *'undefined-key'* ]]; then
  bindkey '^[[1;5C' forward-word
fi
if [[ $(bindkey '^[[5D' 2>/dev/null) == *'undefined-key'* ]]; then
  bindkey '^[[5D' backward-word
fi
if [[ $(bindkey '^[[5C' 2>/dev/null) == *'undefined-key'* ]]; then
  bindkey '^[[5C' forward-word
fi

_prism_reload_theme
