#!/usr/bin/env bash
# Exercise comparison metadata and the Android command without a phone.
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
check_notes() {
    PATCH_SET="$1" VARIANT=upstream CHECK_CATALOGUE=1 RELEASE_CHANGES="" \
        bash .github/scripts/generate-release-notes.sh "$tmp/notes"
    sed -n '/^## Highlights/,/^## Patches applied/p' "$tmp/notes" > "$tmp/highlights"
    grep -Fq "$2" "$tmp/highlights"
    if [[ "$1" != base ]] && grep -Fq 'normal power management by default' "$tmp/highlights"; then
        exit 1
    fi
}
check_notes base 'normal power management by default'
check_notes 'base power' 'TU_KGSL_MAX_POWER=false'
check_notes 'base relaxed' 'TU_SYSMEM_RELAX_WFI=false'
check_notes 'base sample-gate' 'May ignore requested sample shading'
check_notes 'base waves' '32 resident waves'
check_notes 'base shared' '64 KiB'
check_notes 'base mesh' 'TU_MESH_EMULATION=false'
check_notes 'base multidraw' 'TU_MULTIDRAW_FIXED_VS=true'
check_notes 'base relaxed power' 'TU_KGSL_MAX_POWER=false'
grep -Fq 'TU_SYSMEM_RELAX_WFI=false' "$tmp/highlights"

cp tests/a810/run.sh "$tmp/"
cat > "$tmp/adb" <<'ADB'
#!/usr/bin/env bash
case "$*" in
    'shell mktemp '*) echo /data/local/tmp/a810.test ;;
    *'timeout 90 ./check'*) echo "$*" ;;
esac
ADB
chmod +x "$tmp/adb"
export PATH="$tmp:$PATH" A810_GRAPHICS=1 A810_COMPARE=1
unset TU_KGSL_MAX_POWER
bash "$tmp/run.sh" > "$tmp/default"
grep -q 'A810_COMPARE=1 A810_GRAPHICS=1 .*timeout 90 ./check' "$tmp/default"
if grep -q TU_KGSL_MAX_POWER "$tmp/default"; then exit 1; fi
for setting in true false; do
    TU_KGSL_MAX_POWER="$setting" bash "$tmp/run.sh" > "$tmp/log"
    grep -Fq "A810_GRAPHICS=1 TU_KGSL_MAX_POWER=$setting timeout 90 ./check" "$tmp/log"
done
if TU_KGSL_MAX_POWER=invalid bash "$tmp/run.sh" 2>/dev/null; then exit 1; fi

A810_DRAW=1 A810_GRAPHICS=0 TU_SKIP_STATIC_DYNAMIC_UPLOAD=false TU_SSBO_TEMPLATES=true \
    bash "$tmp/run.sh" > "$tmp/draw"
grep -Fq 'TU_SKIP_STATIC_DYNAMIC_UPLOAD=false TU_SSBO_TEMPLATES=true A810_DRAW=1 A810_COMPARE=1 A810_GRAPHICS=1' "$tmp/draw"
if TU_SSBO_TEMPLATES=invalid bash "$tmp/run.sh" 2>/dev/null; then exit 1; fi
