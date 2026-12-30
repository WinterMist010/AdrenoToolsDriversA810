#!/usr/bin/env bash
set -eo pipefail

PINNED_MESA_REF="cad5ef5553b83009f6e5c805011b653bd72a46db"
variant=upstream
mesasrc="https://gitlab.freedesktop.org/mesa/mesa"
mesa_ref="${2:-${MESA_REF:-$PINNED_MESA_REF}}"
PATCH_SET="${3:-${PATCH_SET:-base}}"
author="WinterMist010"
source "$(dirname "${BASH_SOURCE[0]}")/scripts/build-turnip.sh"
