#!/usr/bin/env bash
#
# Every check on one design: the flow with Magic DRC (scripts/drc.sh), LVS
# (scripts/lvs.sh), and the KLayout decks the wafer.space precheck gates on
# (scripts/klayout_drc.sh). Arguments go to drc.sh. Stops if drc.sh fails;
# otherwise runs both later checks and exits nonzero if either fails.
#
#   scripts/signoff.sh [DESIGN|SAMPLE]
set -uo pipefail
scripts/drc.sh "$@" || exit $?
scripts/lvs.sh; LVS=$?
scripts/klayout_drc.sh; KL=$?
echo "signoff lvs_exit $LVS klayout_exit $KL"
[ "$LVS" -eq 0 ] && [ "$KL" -eq 0 ]
