# Prism shell integration for bash. Sourced by prism-bashrc after ~/.bashrc.
if [ -z "${PRISM_SESSION:-}" ] || [ "${PRISM_SHELL_INTEGRATION:-1}" = "0" ]; then
  return 0 2>/dev/null || true
fi

_prism_reload_theme() {
  [ -n "${PRISM_THEME_FILE:-}" ] && [ -r "${PRISM_THEME_FILE}" ] || return 0
  if [ ! -f "${PRISM_THEME_STAMP:-/nonexistent}" ] || [ "${PRISM_THEME_FILE}" -nt "${PRISM_THEME_STAMP}" ]; then
    # shellcheck disable=SC1090
    . "${PRISM_THEME_FILE}"
    : > "${PRISM_THEME_STAMP}" 2>/dev/null || true
  fi
}

# Percent-encode a path for OSC 7 so a directory name containing ESC/BEL/newline
# cannot inject terminal escape sequences.
_prism_urlencode() {
  case "$1" in
    *[!a-zA-Z0-9/._~-]*) ;;
    *) _prism_encoded="$1"; return 0 ;;
  esac
  local LC_ALL=C s="$1" i c
  _prism_encoded=""
  for ((i = 0; i < ${#s}; i++)); do
    c="${s:i:1}"
    case "$c" in
      [a-zA-Z0-9/._~-]) _prism_encoded+="$c" ;;
      *) printf -v c '%%%02X' "'$c"; _prism_encoded+="$c" ;;
    esac
  done
}

_prism_prompt_command() {
  local _prism_status=$?
  printf '\033]133;D;%s\007' "${_prism_status}"
  _prism_reload_theme
  _prism_urlencode "${PWD}"
  printf '\033]7;file://%s%s\007' "${HOSTNAME:-localhost}" "${_prism_encoded}"
  printf '\033]133;A\007'
}

case "$(declare -p PROMPT_COMMAND 2>/dev/null)" in
  "declare -a"*) PROMPT_COMMAND+=(_prism_prompt_command) ;;
  *) PROMPT_COMMAND="${PROMPT_COMMAND:+${PROMPT_COMMAND}$'\n'}_prism_prompt_command" ;;
esac

# PS0 is expanded after a command line is read and before it executes (bash >= 4.4).
PS0="${PS0:-}\[\033]133;C\007\]"
if [ -n "${PS1+x}" ]; then
  PS1="${PS1}\[\033]133;B\007\]"
else
  PS1='\[\033]133;B\007\]\s-\v\$ '
fi

_prism_reload_theme
