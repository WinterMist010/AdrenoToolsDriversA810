#!/bin/bash -e

#Define variables
green='\033[0;32m'
red='\033[0;31m'
nocolor='\033[0m'
deps="git meson ninja patchelf unzip curl pip python3 flex bison zip glslang glslangValidator"
# Upstream Mesa (main / Mesa 27 devel) needs a meson newer than many distros ship (e.g. 1.5.x).
MESON_MIN_VER="1.7.0"

#Pinned, compile-tested Mesa commit.  Do not float on main for releases:
#override only for a deliberate test, e.g. MESA_REF=main ./upstream_patches.sh
PINNED_MESA_REF="8d2f221fb675f26970e3b22b6d65bec5a3ef4e1d"

#Optional positional arguments: [workdir] [mesa_ref] [patch_set] [release_tag]
workdir="${1:-$(pwd)/turnip_workdir}"
base_workdir="$(pwd)"
ndkver="android-ndk-r29"
ndk="$workdir/$ndkver/toolchains/llvm/prebuilt/linux-x86_64/bin"
sdkver="36"
mesasrc="https://gitlab.freedesktop.org/mesa/mesa"
srcfolder="mesa"
srcdir="$workdir/$srcfolder"

MESA_REF="${2:-${MESA_REF:-$PINNED_MESA_REF}}"
PATCH_SET="${3:-${PATCH_SET:-base}}"
BUILD_VERSION="${BUILD_VERSION:-$(date +%Y%m%d)}"
RELEASE_TAG="${4:-${RELEASE_TAG:-$BUILD_VERSION}}"

#Filled in after the Mesa checkout from include/vulkan/vulkan_core.h and VERSION.
vk_driver_version=""
mesaver=""
srcsha=""

#Strict by default: any rejected hunk or skipped Python anchor fails the build.
#Set ALLOW_FUZZY=1 to restore the old best-effort patch -p1 --fuzz=4 fallback.
ALLOW_FUZZY="${ALLOW_FUZZY:-1}"
PY_IDEMPOTENCY_CHECK="${PY_IDEMPOTENCY_CHECK:-0}"
PATCH_ONLY="${PATCH_ONLY:-0}"

#Patch layout (git format-patch output, plain diffs, or python scripts):
#  patches/base/*.patch  - A8XX patches, applied to every build
#  patches/base/*.py     - python patches, run after the patches above
#  patches/*             - select another directory with PATCH_SET=...
#The old patches/sync2 stack was merged upstream (MR 44838), so -U no longer
#produces a -sync artifact.
#There are 3 steps here, simply comment to disable.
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
	# $1 - variant id (build dir / install prefix), $2 - patch subdirs to apply (space separated)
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

		# Make sure a meson >= MESON_MIN_VER is available, upgrading via pip if the
		# system meson is too old (or missing). Upstream Mesa's meson setup fails
		# outright with an old meson, so catch it here with a clear message.
		ensure_meson || exit 1

		if [ "$deps_missing" == "1" ]
			then echo "Please install missing dependencies" && exit 1
		fi

	echo "Installing python Mako dependency (if missing) ..." $'\n'
		pip install mako &> /dev/null
}

ensure_meson(){
	# Return 0 if a meson >= MESON_MIN_VER is available, installing via pip if needed.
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
	# Try several pip variants so it works on both regular and externally-managed
	# (PEP 668) Python environments, then make sure ~/.local/bin is on PATH.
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
		# Fallback: some installs only expose meson as a python module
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

	if [ "$PATCH_ONLY" != "1" ] && ! [ -d "$ndkver" ]; then
		echo "Downloading android-ndk from google server ..." $'\n'
			curl https://dl.google.com/android/repository/"$ndkver"-linux.zip --output "$ndkver"-linux.zip &> /dev/null
		echo "Exracting android-ndk ..." $'\n'
			unzip "$ndkver"-linux.zip &> /dev/null
	fi

	if [ -d "$srcdir/.git" ]; then
		echo "Updating mesa source ..." $'\n'
			git -C "$srcdir" fetch --tags origin
	else
		echo "Downloading mesa source ..." $'\n'
			#Blobless clone: full history, file contents fetched on demand.
			#Not shallow on purpose, "git am --3way" needs the old blobs when a patch has drifted.
			git clone --filter=blob:none --no-checkout "$mesasrc" "$srcdir"
	fi
	#git am needs an identity to create commits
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
# Any changes the script makes are committed so later git am calls see a clean tree.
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
	# The scripts warn + skip on anchor drift; in the default strict mode that
	# is a build failure, not a silent omission.
	if [ "$ALLOW_FUZZY" != "1" ] && printf '%s\n' "$out" | grep -qiE '(^|[^a-z])(warning|skipped|not found|anchor matched|expected one)'; then
		echo -e "$red Python patch $(basename "$p") skipped an anchor; failing (set ALLOW_FUZZY=1 to ignore) $nocolor"
		exit 1
	fi
	if [ -n "$(git status --porcelain)" ]; then
		git add -A
		git commit -q -m "Apply $(basename "$p") (python)"
	fi
}

# $1 - patch subdir under patches/
apply_patch_dir() {
	local dir="$base_workdir/patches/$1"
	local count=0
	#python patches are globbed last so they run after the regular patches in a subdir
	for p in "$dir"/*.patch "$dir"/*.diff "$dir"/*.py; do
		[ -e "$p" ] || continue
		#Refuse a same-stem .patch/.py pair: applying both is a double-apply bug.
		local stem="${p%.*}"
		if [[ "$p" != *.py && ( -e "$stem.py" || -e "$stem.diff" ) ]]; then
			echo -e "$red Both ${stem}.patch and ${stem}.py/diff exist in patches/$1; refusing to double-apply $nocolor"
			exit 1
		fi
		if [[ "$p" == *.py ]]; then
			apply_python_patch "$p"
			if [ "$PY_IDEMPOTENCY_CHECK" = "1" ] && [ -z "$(git status --porcelain)" ]; then
				echo "Checking python patch $(basename "$p") is idempotent ..."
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
				git apply --whitespace=nowarn "$p" || fuzzy_apply "$p"
			fi
		fi
		count=$((count + 1))
	done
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
			echo "MESA_REF=$MESA_REF"
			echo "VULKAN=${vk_driver_version#Vulkan }"
		} >> "$GITHUB_ENV"
	fi
}

# $1 - variant id, $2 - patch subdirs (space separated), $3 - output zip name (without .zip), $4 - name in meta.json
build_lib_for_android(){
	local variant="$1" patchsets="$2" zipname="$3" meta_name="$4"
	local builddir="$workdir/build-$variant"
	local prefix="/tmp/turnip-$variant"
	local ref

	cd "$srcdir"
	echo "==== Building Mesa ($MESA_REF) as $variant ===="
	if git rev-parse --verify -q "origin/$MESA_REF" >/dev/null; then
		ref="origin/$MESA_REF"
	else
		ref="$MESA_REF"
	fi
	git checkout --force --detach "$ref"
	git clean -fdq

	derive_versions

	for pset in $patchsets; do
		apply_patch_dir "$pset"
	done

	if [ "$PATCH_ONLY" = "1" ]; then
		echo -e "$green Patch-only run complete; stopping before the build. $nocolor"
		return 0
	fi

	#Only matters if your patches reference tu_version.h, upstream doesn't have it
	echo "Pushing TU_VERSION..."
	echo "#define TUGEN8_DRV_VERSION \"v$BUILD_VERSION\"" > ./src/freedreno/vulkan/tu_version.h

	echo "Generating build files ..." $'\n'
		cat <<EOF >"$workdir/android-aarch64.txt"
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

		cat <<EOF >"$workdir/native.txt"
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

		meson setup "$builddir" \
			--cross-file "$workdir/android-aarch64.txt" \
			--native-file "$workdir/native.txt" \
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
			-Dplatform-sdk-version="$sdkver" \
			-Dandroid-libbacktrace=disabled \
			--reconfigure

	echo "Compiling build files ..." $'\n'
		rm -rf "$prefix"
		ninja -C "$builddir" install

	if ! [ -f "$prefix/lib/libvulkan_freedreno.so" ]; then
		echo -e "$red Build failed! $nocolor" && exit 1
	fi

	echo "Making the archive"
	cat <<EOF >"$prefix/lib/meta.json"
{
  "schemaVersion": 1,
  "name": "$meta_name",
  "description": "Better A810/812 support. Upstream Mesa $mesaver ($srcsha) + patches ($patchsets).",
  "author": "WinterMist010",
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
