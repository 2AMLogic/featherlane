#!/usr/bin/env bash
#
# Run the flow with Magic DRC (scripts/drc.sh), then LVS (scripts/lvs.sh),
# on one design. Arguments go to drc.sh. Exits with drc.sh's status if it
# fails, else with lvs.sh's.
#
#   scripts/signoff.sh [DESIGN|SAMPLE]
set -uo pipefail
scripts/drc.sh "$@" || exit $?
scripts/lvs.sh
