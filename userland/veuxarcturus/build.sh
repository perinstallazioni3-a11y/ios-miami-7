#!/bin/bash
# Builds veux-arcturus-cp for iOS 16 arm64: HakiOS's Arcturus engine (MIT, github.com/oosexgang/hakios-xnu-kernel,
# graphics/arcturus at the commit below, fetched into out/, never committed) with a619.patch (its A635 tables changed
# to the Adreno 619's, Mesa 25.0.7's freedreno_devices.py entry for 619: one CCU, gen1's instruction cache and
# fibers, the 619's magic registers, 32-row tiles, no LPAC copies) and our probe-cp.cpp.
# SDK=path to iPhoneOS16.x.sdk (github.com/theos/sdks), never committed.
set -euo pipefail
cd "$(dirname "$0")"
SDK=${SDK:-$HOME/ios-veux/sdk/iPhoneOS16.5.sdk}
COMMIT=f6255b626910bede2f147b91f763af359119fd9f
SRC=out/hakios
if [[ ! -d $SRC/graphics/arcturus ]]; then
	rm -rf "$SRC"
	git clone -q --filter=blob:none --no-checkout https://github.com/oosexgang/hakios-xnu-kernel.git "$SRC"
	git -C "$SRC" sparse-checkout set graphics/arcturus
	git -C "$SRC" checkout -q "$COMMIT"
fi
[[ $(git -C "$SRC" rev-parse HEAD) == "$COMMIT" ]] || { echo "out/hakios is not at $COMMIT" >&2; exit 1; }
git -C "$SRC" checkout -q -- graphics/arcturus
git -C "$SRC/graphics/arcturus" apply "$PWD/a619.patch"
# (git apply in a subdirectory skips, silently, every file of the patch outside it: on 11/12/2026 a patch with paths
# relative to graphics/arcturus built Arcturus with none of the 619's tables. Check that it took.)
grep -q "kChipId = 0x06010900" "$SRC/graphics/arcturus/include/arcturus-engine/a6xx.hpp" &&
	grep -q "kMemcpyMax = 32 \* 1024" "$SRC/graphics/arcturus/src/command.cpp" &&
	! grep -q "cb->stream_.waitForMe();" "$SRC/graphics/arcturus/src/command.cpp" ||
	{ echo "a619.patch did not apply" >&2; exit 1; }
A=$SRC/graphics/arcturus
# The kernels the probes run (validation/fixtures) are compiled by Mesa's ir3 for a chip: upstream's are for the A635.
# Some of those hang the 619 (12/12/2026: chain160_air, tex_sample_gid), so they are compiled again here for chip
# 0x06010900, with a host build of Mesa 25.0.7 and the AIR front end (Arcturus's tools/mk-mesa-host.sh: needs meson,
# ninja, bison, flex and libdrm-devel; XNUDEPS is where it builds, default ~/ios-veux/work/xnudeps). FIXTURES=0 skips
# it and keeps the A635 fixtures (the compute and draw probes then hang the GPU).
if [[ ${FIXTURES:-1} != 0 ]]; then
	export XNUDEPS=${XNUDEPS:-$HOME/ios-veux/work/xnudeps}
	mkdir -p "$XNUDEPS"
	# (only the fixtures upstream has: some kernels, as clz_id, are compiled on the phone from their bitcode and have none)
	(cd "$A" && bash tools/mk-mesa-host.sh >/dev/null && rm -f out/host/ir3_compiler &&
		make -s out/host/ir3-kernel out/host/ir3_compiler && touch tools/kernels/*.asm tools/kernels/*.ll &&
		make -s CHIP_ID=0x06010900 $(ls validation/fixtures/*.hpp | grep -v '_bc.hpp$') >/dev/null)
	if grep -l "chip id 0x6030500" "$A"/validation/fixtures/*.hpp; then
		echo "fixtures above still compiled for the A635" >&2
		exit 1
	fi
fi
# Mesa's shader compiler (the AIR front end and ir3) cross-built for iOS arm64 by Arcturus's tools/mk-mesa.sh, linked
# into everything below so that Metal pipelines can be compiled on the phone. It wants $XNUDEPS/host/bin/xnu-clang (HakiOS's
# kernel toolchain): here a wrapper of clang for arm64-apple-ios16.0. MESA=0 builds without it (pipelines refused).
MESAFLAGS=() MESALIBS=()
if [[ ${MESA:-1} != 0 ]]; then
	export XNUDEPS=${XNUDEPS:-$HOME/ios-veux/work/xnudeps}
	mkdir -p "$XNUDEPS/host/bin"
	for c in clang clang++; do
		printf '#!/bin/sh\nexec %s -target arm64-apple-ios16.0 -fuse-ld=lld -Qunused-arguments "$@"\n' $c >"$XNUDEPS/host/bin/xnu-$c"
		chmod +x "$XNUDEPS/host/bin/xnu-$c"
	done
	(cd "$A" && THEOS=/nonexistent DARWIN_SDK="$SDK" IOS_ARCH=arm64 bash tools/mk-mesa.sh >/dev/null)
	printf 'include tools/compiler.mk\np:\n\t@echo $(ARCTURUS_ENGINE_IOS_MESA_CXXFLAGS)\n\t@echo $(ARCTURUS_ENGINE_IOS_MESA_LIBS)\n' >out/mesa.mk
	mapfile -t m < <(cd "$A" && IOS_ARCH=arm64 make -s -f "$OLDPWD/out/mesa.mk" p)
	read -ra MESAFLAGS <<<"-DARCTURUS_ENGINE_MESA ${m[0]}"
	read -ra MESALIBS <<<"${m[1]}"
fi
CXX=(clang++ -target arm64-apple-ios16.0 -isysroot "$SDK" -std=c++17 -O2 -Wall -Wextra -I"$A/include" -I"$A")
mkdir -p out/obj
for f in pm4 gpu command compute texture render link compiler metallib c_api fake_gpu iokit_transport; do
	"${CXX[@]}" "${MESAFLAGS[@]}" -c "$A/src/$f.cpp" -o "out/obj/$f.o"
done
"${CXX[@]}" -fuse-ld=lld -Wl,-adhoc_codesign -o out/veux-arcturus-cp probe-cp.cpp out/obj/*.o \
	-framework IOKit -framework CoreFoundation -framework IOSurface "${MESALIBS[@]}"
# Arcturus's own hardware probe (tools/probe.cpp): compute, textures, draws, GMEM, each checked against its rule
"${CXX[@]}" -I"$A/validation" -fuse-ld=lld -Wl,-adhoc_codesign -o out/veux-arcturus-probe "$A/tools/probe.cpp" out/obj/*.o \
	-framework IOKit -framework CoreFoundation -framework IOSurface "${MESALIBS[@]}" "${MESALIBS[@]}"
# The Metal plug-in (runtime/ArcturusEngineCA.m, the one that serves CoreAnimation; no Mesa yet, so no shaders), as
# Metal opens it: /System/Library/Extensions/ArcturusEngine.bundle (kernel boot-arg veuxmetal=1 names it; its device is
# shown to the processes boot-arg metal_procs= names). Not ARC: the file retains and releases by hand.
B=out/ArcturusEngine.bundle
mkdir -p "$B" out/rtobj
for f in ArcturusEngineCA.m ca_paths.c hakios_metallib.c; do
	clang -target arm64-apple-ios16.0 -isysroot "$SDK" -fno-objc-arc -O2 -I"$A/include" -I"$A" -I"$A/runtime" \
		-c "$A/runtime/$f" -o "out/rtobj/${f%.*}.o"
done
"${CXX[@]}" -fuse-ld=lld -bundle -Wl,-adhoc_codesign -o "$B/ArcturusEngine" out/rtobj/*.o \
	out/obj/*.o -framework Foundation -framework Metal -framework IOKit -framework IOSurface \
	-framework CoreFoundation -framework QuartzCore -lobjc "${MESALIBS[@]}"
cp "$A/runtime/ArcturusEngine.plist" "$B/Info.plist"
# and the program that asks Metal for that device (userland/veuxmtl)
clang -target arm64-apple-ios16.0 -isysroot "$SDK" -fno-objc-arc -O2 -Wall -fuse-ld=lld -Wl,-adhoc_codesign \
	-o out/veuxmtl ../veuxmtl/veuxmtl.m -framework Foundation -framework Metal
# and CoreAnimation's Metal renderer off the screen, a CARenderer into a texture (userland/veuxca)
clang -target arm64-apple-ios16.0 -isysroot "$SDK" -fobjc-arc -O2 -Wall -fuse-ld=lld -Wl,-adhoc_codesign \
	-o out/veuxca ../veuxca/veuxca.m -framework Foundation -framework Metal -framework QuartzCore -framework CoreGraphics
echo out/veux-arcturus-cp out/veux-arcturus-probe "$B" out/veuxmtl out/veuxca
