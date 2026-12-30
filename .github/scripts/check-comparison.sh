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
check_notes 'base bandwidth' 'TU_A810_BANDWIDTH=false'
check_notes 'base power' 'TU_KGSL_MAX_POWER=false'
check_notes 'base relaxed' 'TU_SYSMEM_RELAX_WFI=false'
check_notes 'base sample-gate' 'May ignore requested sample shading'
check_notes 'base waves' '32 resident waves'
check_notes 'base shared' '64 KiB'
check_notes 'base mesh' 'TU_MESH_EMULATION=false'
check_notes 'base multidraw' 'TU_MULTIDRAW_FIXED_VS=true'
check_notes 'base relaxed power' 'TU_KGSL_MAX_POWER=false'
grep -Fq 'TU_SYSMEM_RELAX_WFI=false' "$tmp/highlights"

sed 's/adb/fixture_transport/g' tests/a810/run.sh > "$tmp/run.sh"
cat > "$tmp/fixture_transport" <<'TRANSPORT'
#!/usr/bin/env bash
case "$*" in
    *thermalservice*) printf 'Thermal Status: 0\r\n' ;;
    'shell mktemp '*) echo /data/local/tmp/a810.test ;;
    *'timeout 90 ./check'*)
        echo "$*"
        for ((i=0; i<100; i++)); do echo 'bandwidth=single-8 1.250000ms PASS'; done
        echo 'bandwidth-complete cases=1' ;;
    *) echo "$*" ;;
esac
TRANSPORT
chmod +x "$tmp/fixture_transport"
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
grep -Fq 'TU_SKIP_STATIC_DYNAMIC_UPLOAD=false TU_SSBO_TEMPLATES=true A810_BANDWIDTH=0 A810_DRAW=1 A810_COMPARE=1 A810_GRAPHICS=1' "$tmp/draw"
if TU_SSBO_TEMPLATES=invalid bash "$tmp/run.sh" 2>/dev/null; then exit 1; fi

A810_BANDWIDTH=1 A810_GRAPHICS=0 TU_DEBUG=gmem TU_A810_BANDWIDTH=false \
    bash "$tmp/run.sh" > "$tmp/bw"
grep -Fq 'TU_A810_BANDWIDTH=false TU_DEBUG=gmem A810_BANDWIDTH=1 A810_DRAW=0 A810_COMPARE=1 A810_GRAPHICS=1' "$tmp/bw"
A810_ENGINE=DXVK A810_BANDWIDTH=1 bash "$tmp/run.sh" > "$tmp/dx"
grep -Fq 'A810_ENGINE=DXVK A810_BANDWIDTH=1' "$tmp/dx"
if A810_ENGINE=invalid A810_BANDWIDTH=1 bash "$tmp/run.sh" 2>/dev/null; then exit 1; fi
if A810_BANDWIDTH=1 A810_DRAW=1 bash "$tmp/run.sh" 2>/dev/null; then exit 1; fi
if TU_DEBUG='sysmem gmem' bash "$tmp/run.sh" 2>/dev/null; then exit 1; fi
if TU_AUTOTUNE_ALGO=invalid bash "$tmp/run.sh" 2>/dev/null; then exit 1; fi
if TU_A810_BANDWIDTH=invalid bash "$tmp/run.sh" 2>/dev/null; then exit 1; fi

{
    echo 'mock compare=1 bandwidth=1 power=default'
    for ((i=0; i<100; i++)); do echo 'bandwidth=single-8 1.250000ms PASS'; done
    echo 'bandwidth-complete cases=1'
} > "$tmp/sample"
python3 tests/a810/summarize.py "$tmp/sample" | grep -Fq 'bandwidth=single-8,1.2500,1.25,1.25'
sed -i '$d' "$tmp/sample"
if python3 tests/a810/summarize.py "$tmp/sample" >/dev/null 2>&1; then exit 1; fi

sed 's/adb/fixture_transport/g' tests/a810/compare-bandwidth.sh > "$tmp/compare-bandwidth.sh"
mkdir "$tmp/drivers"
touch "$tmp/drivers/libvulkan_freedreno.so"
(cd "$tmp/drivers"; zip -q control.zip libvulkan_freedreno.so; cp control.zip candidate.zip)
bash "$tmp/compare-bandwidth.sh" "$tmp/drivers/control.zip" "$tmp/drivers/candidate.zip" > "$tmp/matrix"
test "$(grep -c '^Round ' "$tmp/matrix")" = 27
test "$(grep -c 'TU_A810_BANDWIDTH=false.*timeout 90' "$tmp/matrix")" = 9
test "$(grep -c 'A810_ENGINE=DXVK.*timeout 90' "$tmp/matrix")" = 9
test "$(grep -c 'A810_ENGINE=vkd3d-proton.*timeout 90' "$tmp/matrix")" = 9

# C and T receive separate names, while R is the same T archive with only the
# blend recovery override changed. The fake transport keeps this fixture offline.
env TU_DEBUG=gmem TU_AUTOTUNE_ALGO=profiled TU_A810_BANDWIDTH=true \
    TU_A810_BLEND_RECOVERY=true TU_KGSL_MAX_POWER=true \
    TU_SKIP_STATIC_DYNAMIC_UPLOAD=false TU_SSBO_TEMPLATES=true \
    A810_DRAW=1 A810_ENGINE=DXVK A810_GRAPHICS=0 A810_BANDWIDTH=0 A810_COMPARE=0 \
    bash "$tmp/compare-bandwidth.sh" --recovery "$tmp/drivers/control.zip" \
        "$tmp/drivers/candidate.zip" > "$tmp/recovery"
test "$(grep -c '^Round .* profile=native driver=' "$tmp/recovery")" = 9
! grep -q 'A810_ENGINE=' "$tmp/recovery"
! grep -q 'TU_DEBUG=gmem\|TU_AUTOTUNE_ALGO=profiled\|TU_KGSL_MAX_POWER=true' "$tmp/recovery"
trace="$(sed -n 's/^Recovery trace: //p' "$tmp/recovery")"
test -n "$trace"
python3 tests/a810/summarize.py --recovery "$trace" > "$tmp/recovery.csv"
test "$(wc -l < "$tmp/recovery.csv")" = 10
test "$(grep -c ',C,power=default,bandwidth=single-8,' "$tmp/recovery.csv")" = 3
test "$(grep -c ',T,power=default,bandwidth=single-8,' "$tmp/recovery.csv")" = 3
test "$(grep -c ',R,power=default,bandwidth=single-8,' "$tmp/recovery.csv")" = 3

cp "$trace" "$tmp/incomplete.trace"
sed -i '$d' "$tmp/incomplete.trace"
if python3 tests/a810/summarize.py --recovery "$tmp/incomplete.trace" >/dev/null 2>&1; then exit 1; fi
cp "$trace" "$tmp/extra.trace"
echo 'round=4 row=C profile=native log=unused' >> "$tmp/extra.trace"
if python3 tests/a810/summarize.py --recovery "$tmp/extra.trace" >/dev/null 2>&1; then exit 1; fi
awk 'NR == 2 { first = $0 } NR == 10 { print first; next } { print }' \
    "$trace" > "$tmp/duplicate.trace"
if python3 tests/a810/summarize.py --recovery "$tmp/duplicate.trace" >/dev/null 2>&1; then exit 1; fi
