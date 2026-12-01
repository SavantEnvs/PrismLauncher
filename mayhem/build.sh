#!/usr/bin/env bash
#
# mayhem/build.sh — PrismLauncher fuzz harnesses + upstream unit tests.
#
# The launcher's logic library (Launcher_logic) is one CMake target spanning the whole Qt Widgets UI,
# NetworkAuth and the Java launcher jars. The harnesses here compile only the self-contained parser
# translation units they reach, straight from launcher/ (no upstream file is modified), plus the
# libnbt++ NBT library (the upstream submodule at its pinned commit, cached in the image at
# /opt/toolchains/deps/libnbtplusplus-3538933/src because CI checkouts may lack the submodule).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${NBT_SRC:=/opt/toolchains/deps/libnbtplusplus-3538933/src}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
B="$SRC/mayhem/build"          # gitignored by upstream's `build` pattern
OUT="$B/bin"
mkdir -p "$B/fuzz" "$B/test" "$OUT"

QT_CFLAGS="$(pkg-config --cflags Qt6Core Qt6Test) -fPIC"
QT_LIBS="$(pkg-config --libs Qt6Core)"
QT_TEST_LIBS="$(pkg-config --libs Qt6Core Qt6Test)"
MOC=/usr/lib/qt6/libexec/moc
CXXSTD="-std=c++23"
LAUNCHER_SRCS=(logs/LogParser.cpp MessageLevel.cpp GZip.cpp Version.cpp Commandline.cpp)

# 1) The parser TUs, sanitized + DWARF 3 (fuzzed code is instrumented).
FUZZ_CXXFLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link -O1 $CXXSTD $QT_CFLAGS -I$SRC/launcher"
objs=()
for s in "${LAUNCHER_SRCS[@]}"; do
  o="$B/fuzz/$(echo "$s" | tr / _).o"
  $CXX $FUZZ_CXXFLAGS -c "launcher/$s" -o "$o"
  objs+=("$o")
done
rm -f "$B/fuzz/liblauncher_parsers.a"
ar rcs "$B/fuzz/liblauncher_parsers.a" "${objs[@]}"

# libnbt++ (the upstream submodule), sanitized, out of tree.
cmake -S "$NBT_SRC" -B "$B/nbt" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DNBT_BUILD_SHARED=OFF -DNBT_USE_ZLIB=OFF -DNBT_BUILD_TESTS=OFF \
  -DCMAKE_CXX_FLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link" >/dev/null
cmake --build "$B/nbt" -j"$MAYHEM_JOBS"
NBT_INC="-I$NBT_SRC/include -I$B/nbt"

$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$B/standalone_main.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$B/lsan_off.o"

link() { # name src extra-includes libs...
  local name=$1 src=$2 inc=$3; shift 3
  $CXX $FUZZ_CXXFLAGS $inc -c "$src" -o "$B/fuzz/$name.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$B/fuzz/$name.o" "$B/lsan_off.o" "$@" -o "$OUT/$name"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "$B/fuzz/$name.o" "$B/standalone_main.o" "$B/lsan_off.o" "$@" -o "$OUT/$name-standalone"
}
link fuzz_nbt mayhem/harnesses/fuzz_nbt.cpp "$NBT_INC" "$B/nbt/libnbt++.a"
link fuzz_log_parser mayhem/harnesses/fuzz_log_parser.cpp "" "$B/fuzz/liblauncher_parsers.a" $QT_LIBS
link fuzz_gzip mayhem/harnesses/fuzz_gzip.cpp "" "$B/fuzz/liblauncher_parsers.a" $QT_LIBS -lz
link fuzz_version_cmdline mayhem/harnesses/fuzz_version_cmdline.cpp "" "$B/fuzz/liblauncher_parsers.a" $QT_LIBS

# Mod-jar metadata readers (ModUtils::Read* in minecraft/mod/tasks/LocalModParseTask.cpp). That TU
# also holds processZIP/the Task class, which reach Mod -> Resource -> MinecraftInstance (most of
# Launcher_logic). Those functions are never called by the harness, so the reader TUs are compiled
# with one section per function and linked with lld --gc-sections: only the readers and what they
# call (Json, INIFile, qdcss, toml++, QtCore) stay live and must resolve. No upstream file changes.
MOD_SRCS=(launcher/minecraft/mod/tasks/LocalModParseTask.cpp launcher/settings/INIFile.cpp launcher/Json.cpp
          libraries/qdcss/src/qdcss.cpp)
MOD_INC="$(pkg-config --cflags Qt6Gui Qt6Network tomlplusplus) -I$SRC/libraries/qdcss/include"
GC_CFLAGS="-ffunction-sections -fdata-sections"
mobjs=()
for s in "${MOD_SRCS[@]}"; do
  o="$B/fuzz/mod_$(basename "$s" .cpp).o"
  $CXX $FUZZ_CXXFLAGS $GC_CFLAGS $MOD_INC -c "$s" -o "$o"
  mobjs+=("$o")
done
$CXX $FUZZ_CXXFLAGS $GC_CFLAGS $MOD_INC -c mayhem/harnesses/fuzz_mod_info.cpp -o "$B/fuzz/fuzz_mod_info.o"
MOD_LDFLAGS="-fuse-ld=lld -Wl,--gc-sections"
MOD_LIBS="$(pkg-config --libs tomlplusplus) $QT_LIBS"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE $MOD_LDFLAGS "$B/fuzz/fuzz_mod_info.o" "${mobjs[@]}" \
  "$B/lsan_off.o" $MOD_LIBS -o "$OUT/fuzz_mod_info"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS $MOD_LDFLAGS "$B/fuzz/fuzz_mod_info.o" "${mobjs[@]}" "$B/standalone_main.o" \
  "$B/lsan_off.o" $MOD_LIBS -o "$OUT/fuzz_mod_info-standalone"

# 2) Upstream's own QtTest suites for these TUs, NORMAL flags (independent of the fuzz build).
TEST_CXXFLAGS="-O1 $CXXSTD $QT_CFLAGS -I$SRC/launcher -I$B/test $COVERAGE_FLAGS"
tobjs=()
for s in "${LAUNCHER_SRCS[@]}"; do
  o="$B/test/$(echo "$s" | tr / _).o"
  $CXX $TEST_CXXFLAGS -c "launcher/$s" -o "$o"
  tobjs+=("$o")
done
for t in GZip_test Version_test Commandline_test; do
  $MOC "tests/$t.cpp" -o "$B/test/$t.moc"
  $CXX $TEST_CXXFLAGS "tests/$t.cpp" "${tobjs[@]}" $QT_TEST_LIBS -lz $COVERAGE_FLAGS -o "$OUT/$t"
done
echo "build.sh: done"; ls "$OUT"
