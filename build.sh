#!/bin/sh
# build.sh: compiles Plumelet to build/.
#
#   build.sh         optimized: `plumelet`, `bench` and `nearest`
#   build.sh dev     with tcc, in some 30 ms, without the assembly and without
#                    making images smaller: `plumelet-dev`
#   build.sh check   with AddressSanitizer and UndefinedBehaviorSanitizer, and
#                    pages made both ways: `plumelet-check` and the programs of
#                    the tests: `unit`, `fuzz`, `minify-check`, `shrink`
#   build.sh package linux-x64
#                    the optimized one with its licences, to download:
#                    `plumelet-linux-x64.tar.gz`
set -e
cd "$(dirname "$0")"
mkdir -p build
markdown="src/markdown.c vendor/md4c/md4c.c vendor/md4c/md4c-html.c vendor/md4c/entity.c"
# The same sums on each machine: without this, ARM rounds them otherwise
same="-ffp-contract=off"
# Starts 0.5 ms sooner (macOS has no static programs)
static=$([ "$(uname)" = Linux ] && echo "-static -Wl,--wrap=__register_frame_info,--wrap=__deregister_frame_info" || true)

all() { for job; do wait "$job"; done; } # stops when one of these failed

# libwebp and libdeflate, compiled once for each kind of build: build/<name>.a
# again when the flags, the compiler or a file is another
libraries() { # name, flags…
  name=$1; shift
  key="$* $MACOSX_DEPLOYMENT_TARGET $(${CC:-cc} --version | head -1) $(cat build.sh $(find vendor/libwebp vendor/libdeflate -type f | LC_ALL=C sort) | cksum)"
  [ "$(cat "build/$name.key" 2>/dev/null)" = "$key" ] && [ -f "build/$name.a" ] && return
  rm -f "build/$name.key"
  rm -rf "build/$name" && mkdir -p "build/$name"
  x86=
  case "$(${CC:-cc} -dumpmachine)" in
    x86_64*) x86=1; set -- "$@" -DWEBP_HAVE_SSE41 -DWEBP_HAVE_AVX2 ;;
  esac
  for file in vendor/libwebp/sharpyuv/*.c vendor/libwebp/src/*/*.c vendor/libdeflate/lib/*.c vendor/libdeflate/lib/*/*.c; do
    own=
    case "$x86$file" in
      1*_sse41.c) own=-msse4.1 ;;
      1*_avx2.c) own=-mavx2 ;;
    esac
    echo "-w -DWEBP_USE_THREAD -Ivendor/libwebp $* $own -c $file -o build/$name/$(echo "$file" | tr / _).o"
  done | xargs -P 8 -L 1 ${CC:-cc}
  rm -f "build/$name.a"
  ar rcs "build/$name.a" "build/$name"/*.o
  echo "$key" > "build/$name.key"
}

# The files of `plumelet new`, in the program: build/starter.h
files_of() { # folder, name
  echo "static const StarterFile $2[] = {"
  find "$1" -type f ! -name ".*" ! -path "*/dist/*" ! -path "*/.plumelet/*" | LC_ALL=C sort | while read -r file; do
    echo "{\"${file#"$1"/}\", (const unsigned char[]){"
    od -An -v -tu1 "$file" | sed 's/[0-9][0-9]*/&,/g'
    echo "}, $(wc -c < "$file")},"
  done
  echo '{0}};'
}
{
  echo 'typedef struct { const char *path; const unsigned char *data; size_t size; } StarterFile;'
  files_of starter STARTER
  files_of starter-docs DOCS
} > build/starter.$$ # its own: two builds may run at once
mv build/starter.$$ build/starter.h

case "${1:-release}" in
  release | package)
    # clang, where it is: a documentation site of 76 pages takes 12 ms, and 15 with gcc 13
    CC=${CC:-$(command -v clang || echo cc)}
    [ "$1" != package ] || export MACOSX_DEPLOYMENT_TARGET=12.0
    libraries libraries -O3
    ${CC:-cc} -O3 $same $static $CFLAGS src/plumelet.c src/images.c $markdown src/*.S build/libraries.a -lpthread -lm -o build/plumelet & a=$!
    ${CC:-cc} -O3 $CFLAGS -Isrc test/bench.c $markdown src/*.S -o build/bench & b=$!
    ${CC:-cc} -O3 $same $CFLAGS -Isrc src/images.c test/nearest.c src/nearest-*.S build/libraries.a -lpthread -lm -o build/nearest & c=$!
    all $a $b $c
    if [ "$1" = package ]; then
      [ "$(uname)" != Linux ] || strip build/plumelet
      {
        cat LICENSE
        for file in vendor/md4c/LICENSE.md vendor/libwebp/COPYING vendor/libwebp/PATENTS vendor/libdeflate/COPYING; do
          printf '\n\n==== %s\n\n' "$file"
          cat "$file"
        done
      } > build/LICENSES
      tar czf "build/plumelet-${2:?its name}.tar.gz" -C build plumelet LICENSES
    fi
    ;;
  dev) ${TCC:-tcc} -DNO_ASSEMBLY -DNO_IMAGES src/plumelet.c $markdown -lpthread -o build/plumelet-dev ;;
  check)
    flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
    # gcc for ARM makes libwebp 50 times slower when it checks the stack too
    stack=
    case "$(uname) $(${CC:-cc} -dumpmachine)" in
      Linux\ aarch64*) stack="--param asan-stack=0" ;;
    esac
    libraries libraries-check $flags $stack
    flags="$flags $same -Isrc"
    ${CC:-cc} $flags -DCHECK_PLANS src/plumelet.c src/images.c $markdown src/*.S build/libraries-check.a -lpthread -lm -o build/plumelet-check & a=$!
    ${CC:-cc} $flags test/fuzz.c $markdown src/*.S -o build/fuzz & b=$!
    ${CC:-cc} -O2 -Isrc test/fuzz.c $markdown src/*.S -o build/fuzz-fast & e=$! # tries four times as many
    ${CC:-cc} $flags test/minify-check.c $markdown src/*.S -o build/minify-check & c=$!
    ${CC:-cc} $flags -w -Ibuild -DNO_IMAGES test/unit.c $markdown src/*.S -lpthread -lm -o build/unit & f=$!
    ${CC:-cc} $flags src/images.c test/shrink.c src/nearest-*.S build/libraries-check.a -lpthread -lm -o build/shrink & d=$!
    all $a $b $c $d $e $f
    ;;
  *) echo "usage: build.sh [release|dev|check|package <name>]" >&2; exit 2 ;;
esac
