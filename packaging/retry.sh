# shellcheck shell=bash
# Sourced by the container scripts: distribution mirrors time out now and then.

# retry <command...>: run a command up to 4 times, waiting longer each time.
retry() {
  local attempt
  for attempt in 1 2 3; do
    "$@" && return 0
    echo "attempt $attempt failed: $*" >&2
    sleep "$((attempt * ${RETRY_DELAY:-20}))"
  done
  "$@"
}
