#!/usr/bin/env bash
# run.sh <log file> <command...> : runs the command, logs it, and on failure reports the last
# lines of the log as workflow annotations (readable without access to the raw logs).
log="$1"; shift
set +e
"$@" 2>&1 | tee "$log"
rc=${PIPESTATUS[0]}
if [ "$rc" -ne 0 ]; then
  echo "::error title=$log (exit $rc)::$*"
  tail -n 12 "$log" | while IFS= read -r l; do [ -n "$l" ] && echo "::error title=$log::$l"; done
fi
exit $rc
