# Shared by upstream_patches.sh and turnip_builder_new.sh.
# Use the same patch ordering on developer machines and GitHub runners.
export LC_ALL=C
export PYTHONUTF8=1
base_workdir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
patchdir="$base_workdir/patches"
workdir="$(realpath -m "${1:-$base_workdir/turnip_workdir}")"
srcdir="$workdir/mesa-$variant"
ndkver=android-ndk-r29
ndk="$workdir/$ndkver/toolchains/llvm/prebuilt/linux-x86_64/bin"
# Mesa uses the platform SDK to filter Vulkan extensions under ANDROID_STRICT.
# Only the compiler target needs to fit the wrappers shipped by the NDK.
mesa_platform_sdk=36
sdkver="$mesa_platform_sdk"
BUILD_VERSION="${BUILD_VERSION:-$(date +%Y%m%d)}"
ALLOW_FUZZY="${ALLOW_FUZZY:-0}"
PY_IDEMPOTENCY_CHECK="${PY_IDEMPOTENCY_CHECK:-0}"
PATCH_ONLY="${PATCH_ONLY:-0}"
MESON_MIN_VER=1.7.0
green='\033[0;32m'
red='\033[0;31m'
nocolor='\033[0m'
# Files copied into both patch sets must stay byte-identical, otherwise the
# two builders silently diverge.
check_fork_parity(){
    local f base
    for f in "$patchdir"/fork/*; do
        [ -f "$f" ] || continue
        base="$patchdir/base/$(basename "$f")"
        if [ -e "$base" ] && ! cmp -s "$f" "$base"; then
            echo -e "$red patches/fork/$(basename "$f") differs from patches/base; sync them first $nocolor"
            exit 1
        fi
    done
}


run_all() {
    [[ "$BUILD_VERSION" =~ ^[a-zA-Z0-9][a-zA-Z0-9._+-]*$ ]] || { echo "Invalid BUILD_VERSION" >&2; exit 1; }
    [[ "$PATCH_SET" =~ ^[a-zA-Z0-9_-]+(\ +[a-zA-Z0-9_-]+)*$ ]] || { echo "Invalid PATCH_SET" >&2; exit 1; }
    if [[ "$variant" == fork ]]; then check_fork_parity; fi
    if [[ "$PATCH_ONLY" != 1 ]]; then check_deps; fi
    prepare_workdir
    build_lib_for_android "$variant" "$PATCH_SET" "Turnip-A81X-V$BUILD_VERSION" "Turnip-New-A810-V$BUILD_VERSION"
}

check_deps() {
    local dep
    for dep in git ninja unzip curl python3 flex bison zip pkg-config glslangValidator; do
        command -v "$dep" >/dev/null || { echo "Missing dependency: $dep" >&2; exit 1; }
    done
    if [[ -x "$workdir/venv/bin/meson" ]]; then
        export PATH="$workdir/venv/bin:$PATH"
    fi
    local installed
    installed="$(meson --version 2>/dev/null || echo 0)"
    if ! printf '%s\n%s\n' "$MESON_MIN_VER" "$installed" | sort -VC ||
       ! python3 -c 'import mako, yaml, packaging' 2>/dev/null; then
        python3 -m venv "$workdir/venv"
        export PATH="$workdir/venv/bin:$PATH"
        python3 -m pip install "meson>=$MESON_MIN_VER" mako pyyaml packaging
    fi
}

prepare_workdir() {
    local ref
    mkdir -p "$workdir"
    if [[ ! -d "$srcdir/.git" ]]; then
        if [[ -e "$srcdir" && ( ! -d "$srcdir" || -n "$(ls -A "$srcdir")" ) ]]; then
            echo "Refusing to initialize a nonempty directory: $srcdir" >&2
            exit 1
        fi
        git init -q "$srcdir"
        git -C "$srcdir" remote add origin "$mesasrc"
    fi
    if [[ "$(git -C "$srcdir" remote get-url origin)" != "$mesasrc" ]]; then
        echo "Different Mesa remote in $srcdir. Use a separate workdir for this repository." >&2
        exit 1
    fi
    cd "$srcdir"
    # Reuse immutable pins offline. Refresh branches and tags on each run.
    if [[ "$mesa_ref" =~ ^[0-9a-fA-F]{40}$ ]] && git cat-file -e "$mesa_ref^{commit}" 2>/dev/null; then
        ref="$mesa_ref"
    else
        git fetch --no-tags --depth=1 origin "$mesa_ref"
        ref=FETCH_HEAD
    fi
    git config user.name turnip-build
    git config user.email turnip-build@localhost
    git checkout --force --detach "$ref"
    git clean -fdq
}

prepare_ndk() {
    if [[ ! -d "$workdir/$ndkver" ]]; then
        local archive="$workdir/$ndkver-linux.zip"
        curl -fL --retry 3 "https://dl.google.com/android/repository/$ndkver-linux.zip" -o "$archive"
        unzip -qo "$archive" -d "$workdir"
    fi
    setup_toolchain
}

# The requested API level (sdkver) may be newer than the pinned NDK ships
# compiler wrappers for: NDK r29 tops out at API 35, so aarch64-linux-android36-clang
# does not exist and meson fails with "Unknown compiler(s)". Clamp to the NDK's
# reported maximum and verify the wrapper really exists.
resolve_sdkver(){
    local max platforms="$workdir/$ndkver/meta/platforms.json"
    if [ -f "$platforms" ]; then
        max="$(sed -n 's/.*"max"[[:space:]]*:[[:space:]]*\([0-9][0-9]*\).*/\1/p' "$platforms" | head -n1)"
        if [ -n "$max" ] && [ "$sdkver" -gt "$max" ] 2>/dev/null; then
            echo "Using $ndkver compiler API $max, keeping Mesa platform SDK $mesa_platform_sdk"
            sdkver="$max"
        fi
    fi
    if [ ! -x "$ndk/aarch64-linux-android$sdkver-clang" ]; then
        echo -e "$red - Missing compiler wrapper $ndk/aarch64-linux-android$sdkver-clang; cannot build with $ndkver $nocolor"
        exit 1
    fi
}

setup_toolchain(){
    #Workaround for using Clang as c compiler instead of GCC
    resolve_sdkver
    mkdir -p "$workdir/bin"
    ln -sf "$ndk/clang" "$workdir/bin/cc"
    ln -sf "$ndk/clang++" "$workdir/bin/c++"
    export PATH="$workdir/bin:$ndk:$PATH"
    export CC=clang
    export CXX=clang++
    export AR=llvm-ar
    export RANLIB=llvm-ranlib
    export STRIP=llvm-strip
    export OBJDUMP=llvm-objdump
    export OBJCOPY=llvm-objcopy
    export LDFLAGS="-fuse-ld=lld"
}

# $1 - patch file. Strict: a rejected hunk aborts the build.  ALLOW_FUZZY=1
# keeps the old best-effort behavior (fuzz, list and delete rejects).
fuzzy_apply() {
    local p="$1"
    if [ "$ALLOW_FUZZY" != "1" ]; then
        echo -e "$red Strict patch apply failed for $(basename "$p"). $nocolor"
        echo -e "$red Rebase the patch (or rerun with ALLOW_FUZZY=1 for a best-effort build). $nocolor"
        return 1
    fi
    echo -e "$red WARNING applying $(basename "$p") with fuzz; hunks may be silently skipped $nocolor"
    patch -p1 -N --fuzz=4 --no-backup-if-mismatch < "$p" || true
    if [ -n "$(find . -name '*.rej' -not -path './.git/*')" ]; then
        echo -e "$red Rejected hunks from $(basename "$p"):$nocolor"
        find . -name '*.rej' -not -path './.git/*'
        find . -name '*.rej' -not -path './.git/*' -delete
    fi
    if [ -n "$(git status --porcelain)" ]; then
        git add -A
        git commit -q -m "Apply $(basename "$p") (fuzzy)"
    fi
}

# $1 - python patch script. Executed from the mesa source tree.
# The caller commits Python changes once per directory.
apply_python_patch() {
    local p="$1"
    local out rc=0
    echo "Applying python patch $(basename "$p")"
    out="$(python3 "$p" 2>&1)" || rc=$?
    printf '%s\n' "$out"
    if [ $rc -ne 0 ]; then
        echo -e "$red Python patch $(basename "$p") failed! $nocolor" && exit 1
    fi
    # The scripts warn + skip on anchor drift; in the default strict mode that
    # is a build failure, not a silent omission.
    if [ "$ALLOW_FUZZY" != "1" ] && grep -qiE '(^|[^a-z])(warning|skipped|not found|anchor matched|expected one)' <<< "$out"; then
        echo -e "$red Python patch $(basename "$p") skipped an anchor; failing (set ALLOW_FUZZY=1 to ignore) $nocolor"
        exit 1
    fi
    if [[ "$PY_IDEMPOTENCY_CHECK" == 1 ]]; then
        git add -A
        python3 "$p" >/dev/null
        if ! git diff --quiet || [[ -n "$(git ls-files --others --exclude-standard)" ]]; then
            echo "$p changed files on rerun" >&2
            exit 1
        fi
    fi
}

# $1 - patch subdir under patches/
apply_patch_dir() {
    local dir="$base_workdir/patches/$1"
    local count=0 p
    #python patches are globbed last so they run after the regular patches in a subdir
    for p in "$dir"/*.patch "$dir"/*.diff "$dir"/*.py; do
        [ -e "$p" ] || continue
        # Reject duplicate stems across extensions.
        local stem="${p%.*}" ext
        for ext in patch diff py; do
            if [[ "$stem.$ext" != "$p" && -f "$stem.$ext" ]]; then
                echo "Duplicate patch stem: $stem" >&2
                exit 1
            fi
        done
        if [[ "$p" == *.py ]]; then
            apply_python_patch "$p"
        else
            echo "Applying $1/$(basename "$p")"
            if head -n1 "$p" | grep -qE '^From[ :]'; then
                #format-patch output, keeps authorship when it applies cleanly
                local am_args=(--quiet)
                # 3-way merge is a best-effort fallback and only opt-in.
                if [ "$ALLOW_FUZZY" = "1" ]; then
                    echo -e "$red WARNING using git am --3way for $(basename "$p") $nocolor"
                    am_args+=(--3way)
                fi
                if ! git am "${am_args[@]}" "$p"; then
                    git am --abort || true
                    echo -e "$red git am failed for $p $nocolor"
                    fuzzy_apply "$p"
                fi
            else
                #plain diff
                if git apply --index --whitespace=nowarn "$p"; then
                    git commit -qm "Apply ${p##*/}"
                else
                    fuzzy_apply "$p"
                fi
            fi
        fi
        count=$((count + 1))
    done
    if (( count == 0 )); then
        echo "No patches in $dir" >&2
        exit 1
    fi
    # Batch Python edits, keeping a clean index for the next patch directory.
    git add -A
    if ! git diff --cached --quiet; then
        git commit -qm "Apply patches/$1 Python scripts"
    fi
    echo "Applied $count patch(es) from patches/$1"
}

# Derive the Vulkan and Mesa version strings from the checked out tree so
# meta.json and the release notes cannot drift from the actual source.
derive_versions() {
    local complete major minor patch
    mesaver="$(cat VERSION 2>/dev/null || echo unknown)"
    srcsha="$(git rev-parse --short HEAD)"
    patch="$(sed -n 's/^#define VK_HEADER_VERSION \([0-9][0-9]*\).*/\1/p' include/vulkan/vulkan_core.h | head -n1)"
    complete="$(grep -m1 '^#define VK_HEADER_VERSION_COMPLETE' include/vulkan/vulkan_core.h || true)"
    major="$(printf '%s' "$complete" | sed -E 's/.*VK_MAKE_API_VERSION\([^,]+, ([0-9]+), ([0-9]+),.*/\1/')"
    minor="$(printf '%s' "$complete" | sed -E 's/.*VK_MAKE_API_VERSION\([^,]+, ([0-9]+), ([0-9]+),.*/\2/')"
    if [ -z "$major" ] || [ -z "$minor" ] || [ -z "$patch" ]; then
        echo -e "$red Cannot derive the Vulkan version from include/vulkan/vulkan_core.h $nocolor"
        exit 1
    fi
    vk_driver_version="Vulkan $major.$minor.$patch"
    echo "Mesa $mesaver @ $srcsha, $vk_driver_version"
    if [ -n "${GITHUB_ENV:-}" ]; then
        {
            echo "MESA_VERSION=$mesaver"
            echo "MESA_COMMIT=$srcsha"
            echo "PATCH_SET=$PATCH_SET"
            echo "VULKAN=${vk_driver_version#Vulkan }"
        } >> "$GITHUB_ENV"
    fi
}

# $1 - variant id, $2 - patch subdirs (space separated), $3 - output zip name (without .zip), $4 - name in meta.json
build_lib_for_android(){
    local variant="$1" patchsets="$2" zipname="$3" meta_name="$4"
    local builddir="$workdir/build-$variant"
    local prefix="$workdir/install-$variant"
    local cache="" pset
    derive_versions

    local description="Better A810/812 support. Mesa $variant $mesaver ($srcsha) + patches ($patchsets)."
    if [[ "$variant" == upstream && "$patchsets" == pristine ]]; then
        description="Unpatched Mesa $mesaver ($srcsha), KGSL comparison build."
    else
        for pset in $patchsets; do
            apply_patch_dir "$pset"
        done
    fi

    if [ "$PATCH_ONLY" = "1" ]; then
        echo -e "$green Patch-only run complete; stopping before the build. $nocolor"
        return 0
    fi

    prepare_ndk
    if command -v ccache >/dev/null; then cache="'ccache', "; fi

    echo "#define TUGEN8_DRV_VERSION \"v$BUILD_VERSION\"" > ./src/freedreno/vulkan/tu_version.h

    echo "Generating build files ..."
    cat <<EOF >"$workdir/android-$variant.txt"
[binaries]
ar = '$ndk/llvm-ar'
c = [${cache}'$ndk/aarch64-linux-android$sdkver-clang']
cpp = [${cache}'$ndk/aarch64-linux-android$sdkver-clang++', '-fno-exceptions', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '--start-no-unused-arguments', '-static-libstdc++', '--end-no-unused-arguments']
c_ld = '$ndk/ld.lld'
cpp_ld = '$ndk/ld.lld'
strip = '$ndk/llvm-strip'
pkg-config = ['env', 'PKG_CONFIG_LIBDIR=$ndk/pkg-config', '/usr/bin/pkg-config']

[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'armv8'
endian = 'little'
EOF

    cat <<EOF >"$workdir/native-$variant.txt"
[build_machine]
c = [${cache}'clang']
cpp = [${cache}'clang++']
ar = 'llvm-ar'
strip = 'llvm-strip'
c_ld = 'ld.lld'
cpp_ld = 'ld.lld'
system = 'linux'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
EOF

    meson setup "$builddir" \
            --cross-file "$workdir/android-$variant.txt" \
            --native-file "$workdir/native-$variant.txt" \
            --wrap-mode=nofallback \
            --prefix "$prefix" \
            -Dbuildtype=release \
            -Dstrip=true \
            -Dplatforms=android \
            -Dvideo-codecs= \
            -Dandroid-stub=true \
            -Dgallium-drivers= \
            -Dvulkan-drivers=freedreno \
            -Dvulkan-beta=true \
            -Dfreedreno-kmds=kgsl \
            -Degl=disabled \
            -Dplatform-sdk-version="$mesa_platform_sdk" \
            -Dandroid-libbacktrace=disabled \
            --reconfigure

    echo "Compiling build files ..." $'\n'
    rm -f "$prefix/lib/libvulkan_freedreno.so"
    ninja -C "$builddir" ${JOBS:+-j"$JOBS"} install

    if ! [ -f "$prefix/lib/libvulkan_freedreno.so" ]; then
        echo -e "$red Build failed! $nocolor" && exit 1
    fi

    echo "Making the archive"
    cat <<EOF >"$prefix/lib/meta.json"
{
  "schemaVersion": 1,
  "name": "$meta_name",
  "description": "$description",
  "author": "$author",
  "packageVersion": "1",
  "vendor": "Mesa",
  "driverVersion": "$vk_driver_version",
  "minApi": 28,
  "libraryName": "libvulkan_freedreno.so"
}
EOF
    rm -f "/tmp/$zipname.zip"
    (cd "$prefix/lib" && zip "/tmp/$zipname.zip" libvulkan_freedreno.so meta.json)
    if ! [ -f "/tmp/$zipname.zip" ]; then
        echo -e "$red Failed to pack the archive! $nocolor" && exit 1
    fi
    echo -e "$green Done: /tmp/$zipname.zip $nocolor"
}

run_all
