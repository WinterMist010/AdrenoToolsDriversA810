#!/bin/bash -e

#Define variables
green='\033[0;32m'
red='\033[0;31m'
nocolor='\033[0m'
deps="git meson ninja patchelf unzip curl pip python3 flex bison zip glslang glslangValidator"
MESON_MIN_VER="1.7.0"

#Pinned, tested fork commit (new-a810, 26.3.0-devel).  Do not float on the
#branch tip for releases: override only for a deliberate test.
PINNED_FORK_REPO="https://github.com/WinterMist010/mist-mesa-unified.git"
PINNED_FORK_REF="65ea0568d4c3e497d85942dc30b5cfe4b214e1f2"

#Optional positional arguments: [workdir] [fork_ref] [patch_set] [release_tag]
workdir="${1:-$(pwd)/turnip_workdir}"
base_workdir="$(pwd)"
ndkver="android-ndk-r29"
ndk="$workdir/$ndkver/toolchains/llvm/prebuilt/linux-x86_64/bin"
sdkver="36"
mesasrc="${MESA_FORK_REPO:-$PINNED_FORK_REPO}"
srcfolder="mesa"
srcdir="$workdir/$srcfolder"

MESA_FORK_REF="${2:-${MESA_FORK_REF:-$PINNED_FORK_REF}}"
PATCH_SET="${3:-${PATCH_SET:-fork}}"
BUILD_VERSION="${BUILD_VERSION:-$(date +%Y%m%d)}"
RELEASE_TAG="${4:-${RELEASE_TAG:-$BUILD_VERSION}}"

vk_driver_version=""
mesaver=""
srcsha=""

ALLOW_FUZZY="${ALLOW_FUZZY:-0}"
PY_IDEMPOTENCY_CHECK="${PY_IDEMPOTENCY_CHECK:-0}"
PATCH_ONLY="${PATCH_ONLY:-0}"

#Patch layout: the fork branch carries the A8XX device configs in-tree.
#  patches/fork/*.patch - extra patches only for this fork builder
#  patches/fork/*.py    - python patches for this fork builder (after the patches)
patchdir="$base_workdir/patches"

clear

# Files copied into both patch sets must stay byte-identical, otherwise the
# two builders silently diverge.
check_fork_parity(){
	local f base
	for f in "$patchdir"/fork/*; do
		[ -e "$f" ] || continue
		base="$patchdir/base/$(basename "$f")"
		if [ -e "$base" ] && ! cmp -s "$f" "$base"; then
			echo -e "$red patches/fork/$(basename "$f") differs from patches/base; sync them first $nocolor"
			exit 1
		fi
	done
}

#There are 4 functions here, simply comment to disable.
run_all(){
	echo "====== Begin building TU V$BUILD_VERSION! ======"
	echo "Current directory: $base_workdir"
	if [ "$PATCH_ONLY" != "1" ]; then
		check_deps
	fi
	prepare_workdir
	if [ "$PATCH_ONLY" != "1" ]; then
		setup_toolchain
	fi
	check_fork_parity
	# $1 - variant id (build dir / install prefix), $2 - patch subdirs (space separated)
	# $3 - output zip name (without .zip), $4 - name in meta.json
	build_lib_for_android a810 "$PATCH_SET" "Turnip-A81X-V$BUILD_VERSION" "Turnip-New-A810-V$BUILD_VERSION"

}

check_deps(){
	echo "Checking system for required Dependencies ..."
		for deps_chk in $deps;
			do
				sleep 0.25
				if command -v "$deps_chk" >/dev/null 2>&1 ; then
					echo -e "$green - $deps_chk found $nocolor"
				else
					echo -e "$red - $deps_chk not found, can't countinue. $nocolor"
					deps_missing=1
				fi;
			done

		ensure_meson || exit 1

		if [ "$deps_missing" == "1" ]
			then echo "Please install missing dependencies" && exit 1
		fi

	echo "Installing python Mako dependency (if missing) ..." $'\n'
		pip install mako &> /dev/null
}

ensure_meson(){
	local installed lowest
	if command -v meson >/dev/null 2>&1; then
		installed="$(meson --version 2>/dev/null || echo 0.0.0)"
	else
		installed=""
	fi
	lowest="$(printf '%s\n%s\n' "${installed:-0.0.0}" "$MESON_MIN_VER" | sort -V | head -n1)" || true
	if [ "$lowest" = "$MESON_MIN_VER" ]; then
		return 0
	fi
	echo -e "$red - meson too old/missing (${installed:-none}), need >= $MESON_MIN_VER. Upgrading via pip... $nocolor"
	pip install --user --upgrade "meson>=$MESON_MIN_VER" 2>/dev/null \
		|| pip3 install --user --upgrade "meson>=$MESON_MIN_VER" 2>/dev/null \
		|| pip install --break-system-packages --upgrade "meson>=$MESON_MIN_VER" 2>/dev/null \
		|| pip3 install --break-system-packages --upgrade "meson>=$MESON_MIN_VER" 2>/dev/null \
		|| true
	export PATH="$HOME/.local/bin:$PATH"
	hash -r 2>/dev/null || true
	if command -v meson >/dev/null 2>&1; then
		installed="$(meson --version 2>/dev/null || echo 0.0.0)"
	else
		if python3 -m meson --version >/dev/null 2>&1; then
			installed="$(python3 -m meson --version 2>/dev/null || echo 0.0.0)"
		else
			installed="0.0.0"
		fi
	fi
	lowest="$(printf '%s\n%s\n' "$installed" "$MESON_MIN_VER" | sort -V | head -n1)" || true
	if [ "$lowest" = "$MESON_MIN_VER" ]; then
		echo -e "$green - meson $installed found $nocolor"
		return 0
	fi
	echo -e "$red - Failed to upgrade meson to >= $MESON_MIN_VER. $nocolor"
	return 1
}

prepare_workdir(){
	echo "Preparing work directory ..." $'\n'
		mkdir -p "$workdir" && cd "$workdir"

	if [ "$PATCH_ONLY" != "1" ]; then
		if [ ! -d "$ndkver" ]; then
			echo "Downloading android-ndk from google server ..." $'\n'
				curl https://dl.google.com/android/repository/"$ndkver"-linux.zip --output "$ndkver"-linux.zip &> /dev/null
			echo "Exracting android-ndk ..." $'\n'
				unzip "$ndkver"-linux.zip &> /dev/null
		else
			echo "Reusing existing $ndkver ..."
		fi
	fi

	if [ -d "$srcdir/.git" ]; then
		echo "Updating mesa fork ..." $'\n'
			git -C "$srcdir" fetch origin
	else
		echo "Downloading mesa fork ..." $'\n'
			#Blobless, full history: a SHA pin must be checkout-able.
			git clone --filter=blob:none --no-checkout "$mesasrc" "$srcdir"
	fi
	git -C "$srcdir" config user.name "turnip-build"
	git -C "$srcdir" config user.email "turnip-build@localhost"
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
			echo -e "$red - Requested Android API $sdkver exceeds $ndkver (max $max); using $max $nocolor"
			sdkver="$max"
		fi
	fi
	if [ ! -x "$ndk/aarch64-linux-android$sdkver-clang" ]; then
		echo -e "$red - Missing compiler wrapper $ndk/aarch64-linux-android$sdkver-clang; cannot build with $ndkver $nocolor"
		exit 1
	fi
}

setup_toolchain(){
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

apply_patch() {
	echo "Applying patch $1"
	if ! git apply --check "$1"; then
		echo -e "$red Failed to apply $1! $nocolor"
		if [ "$ALLOW_FUZZY" != "1" ]; then
			exit 1
		fi
		patch -p1 -N --fuzz=4 --no-backup-if-mismatch < "$1" || true
		return 0
	fi
	git apply "$1"
}

# $1 - python patch script. Executed from the mesa source tree.
apply_python_patch() {
	local p="$1"
	local out rc
	echo "Applying python patch $(basename "$p")"
	set +e
	out="$(python3 "$p" 2>&1)"
	rc=$?
	set -e
	printf '%s\n' "$out"
	if [ $rc -ne 0 ]; then
		echo -e "$red Python patch $(basename "$p") failed! $nocolor" && exit 1
	fi
	if [ "$ALLOW_FUZZY" != "1" ] && printf '%s\n' "$out" | grep -qiE '(^|[^a-z])(warning|skipped|not found|anchor matched|expected one)'; then
		echo -e "$red Python patch $(basename "$p") skipped an anchor; failing (set ALLOW_FUZZY=1 to ignore) $nocolor"
		exit 1
	fi
	if [ -n "$(git status --porcelain)" ]; then
		git add -A
		git commit -q -m "Apply $(basename "$p") (python)"
	fi
}

# $1 - subdir of patches/
# python patches are globbed last so they run after the regular patches in a subdir
apply_patch_dir() {
	local dir="$patchdir/$1"
	for p in "$dir"/*.patch "$dir"/*.diff "$dir"/*.py; do
		[ -e "$p" ] || continue
		local stem="${p%.*}"
		if [[ "$p" != *.py && ( -e "$stem.py" || -e "$stem.diff" ) ]]; then
			echo -e "$red Both ${stem}.patch and ${stem}.py/diff exist in patches/$1; refusing to double-apply $nocolor"
			exit 1
		fi
		if [[ "$p" == *.py ]]; then
			apply_python_patch "$p"
			if [ "$PY_IDEMPOTENCY_CHECK" = "1" ] && [ -z "$(git status --porcelain)" ]; then
				python3 "$p" >/dev/null || {
					echo -e "$red Python patch $(basename "$p") is not idempotent (non-zero exit) $nocolor"
					exit 1
				}
				if [ -n "$(git status --porcelain)" ]; then
					echo -e "$red Python patch $(basename "$p") is not idempotent (changed files on rerun) $nocolor"
					exit 1
				fi
			fi
		else
			apply_patch "$p"
		fi
	done
}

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
			echo "VULKAN=${vk_driver_version#Vulkan }"
		} >> "$GITHUB_ENV"
	fi
}

# $1 - variant id, $2 - patch subdirs under patches/ (space separated), $3 - output zip name (without .zip)
build_lib_for_android(){
	local variant="$1" patchsets="$2" zipname="$3"
	local ref
	echo "==== Building Mesa on $MESA_FORK_REF ===="
	cd "$srcdir"
	if git rev-parse --verify -q "origin/$MESA_FORK_REF" >/dev/null; then
		ref="origin/$MESA_FORK_REF"
	else
		ref="$MESA_FORK_REF"
	fi
	git checkout --force --detach "$ref"
	#Patches can add files, drop leftovers from the previous build (but keep the build dir)
	git clean -fdq -e build-android-aarch64

	derive_versions

	for pset in $patchsets; do
		apply_patch_dir "$pset"
	done

	if [ "$PATCH_ONLY" = "1" ]; then
		echo -e "$green Patch-only run complete; stopping before the build. $nocolor"
		return 0
	fi

	if [[ " $patchsets " == *" sync "* ]]; then
		meta_name="Turnip-New-A810-sync-V$BUILD_VERSION"
	else
		meta_name="Turnip-New-A810-V$BUILD_VERSION"
	fi
	echo "Pushing TU_VERSION..."
	echo "#define TUGEN8_DRV_VERSION \"v$BUILD_VERSION\"" > ./src/freedreno/vulkan/tu_version.h

	echo "Generating build files ..." $'\n'
		cat <<EOF >"android-aarch64.txt"
[binaries]
ar = '$ndk/llvm-ar'
c = ['ccache', '$ndk/aarch64-linux-android$sdkver-clang']
cpp = ['ccache', '$ndk/aarch64-linux-android$sdkver-clang++', '-fno-exceptions', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '--start-no-unused-arguments', '-static-libstdc++', '--end-no-unused-arguments']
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

		cat <<EOF >"native.txt"
[build_machine]
c = ['ccache', 'clang']
cpp = ['ccache', 'clang++']
ar = 'llvm-ar'
strip = 'llvm-strip'
c_ld = 'ld.lld'
cpp_ld = 'ld.lld'
system = 'linux'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
EOF

		meson setup build-android-aarch64 \
			--cross-file "android-aarch64.txt" \
			--native-file "native.txt" \
			--prefix "/tmp/turnip-$variant" \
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
			-Dplatform-sdk-version="$sdkver" \
			-Dandroid-libbacktrace=disabled \
			--reconfigure

	echo "Compiling build files ..." $'\n'
		ninja -C build-android-aarch64 install

	if ! [ -f "/tmp/turnip-$variant/lib/libvulkan_freedreno.so" ]; then
		echo -e "$red Build failed! $nocolor" && exit 1
	fi
	echo "Making the archive"
	cd "/tmp/turnip-$variant/lib"
	cat <<EOF >"meta.json"
{
  "schemaVersion": 1,
  "name": "$meta_name",
  "description": "Better A810/812 support. Built from the mist-mesa-unified fork at $MESA_FORK_REF (Mesa $mesaver, $srcsha).",
  "author": "whitebelyash, WinterMist010",
  "packageVersion": "1",
  "vendor": "Mesa",
  "driverVersion": "$vk_driver_version",
  "minApi": 28,
  "libraryName": "libvulkan_freedreno.so"
}
EOF
	rm -f "/tmp/$zipname.zip"
	zip "/tmp/$zipname.zip" libvulkan_freedreno.so meta.json
	cd - >/dev/null
	if ! [ -f "/tmp/$zipname.zip" ]; then
		echo -e "$red Failed to pack the archive! $nocolor" && exit 1
	fi
	echo -e "$green Done: /tmp/$zipname.zip $nocolor"
}

run_all
