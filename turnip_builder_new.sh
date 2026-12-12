#!/usr/bin/env bash
set -eo pipefail

PINNED_MESA_FORK_REF="65ea0568d4c3e497d85942dc30b5cfe4b214e1f2"
variant=fork
mesasrc="${MESA_FORK_REPO:-https://github.com/WinterMist010/mist-mesa-unified.git}"
mesa_ref="${2:-${MESA_FORK_REF:-$PINNED_MESA_FORK_REF}}"
PATCH_SET="${3:-${PATCH_SET:-fork}}"
author="whitebelyash, WinterMist010"
source "$(dirname "${BASH_SOURCE[0]}")/scripts/build-turnip.sh"
