#!/usr/bin/env bash
set -eo pipefail

PINNED_MESA_REF="8d2f221fb675f26970e3b22b6d65bec5a3ef4e1d"
variant=upstream
mesasrc="https://gitlab.freedesktop.org/mesa/mesa"
mesa_ref="${2:-${MESA_REF:-$PINNED_MESA_REF}}"
PATCH_SET="${3:-${PATCH_SET:-base}}"
author="WinterMist010"
source "$(dirname "${BASH_SOURCE[0]}")/scripts/build-turnip.sh"
