#!/bin/sh
# build.sh: compiles Plumelet to build/.
#
#   build.sh         optimized: `plumelet`, and `bench`
#   build.sh dev     with tcc, in some 30 ms, without the assembly: `plumelet-dev`
#   build.sh check   with AddressSanitizer and UndefinedBehaviorSanitizer, and
#                    pages made both ways: `plumelet-check`, `fuzz`, `minify-check`
set -e
cd "$(dirname "$0")"
mkdir -p build
markdown="src/markdown.c vendor/md4c/md4c.c vendor/md4c/md4c-html.c vendor/md4c/entity.c"
# Starts 0.5 ms sooner (macOS has no static programs)
static=$([ "$(uname)" = Linux ] && echo -static || true)
case "${1:-release}" in
  release)
    ${CC:-cc} -O3 $static $CFLAGS src/plumelet.c $markdown src/*.S -lpthread -o build/plumelet
    ${CC:-cc} -O3 $CFLAGS -Isrc test/bench.c $markdown src/*.S -o build/bench
    ;;
  dev) ${TCC:-tcc} -DNO_ASSEMBLY src/plumelet.c $markdown -lpthread -o build/plumelet-dev ;;
  check)
    flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc"
    ${CC:-cc} $flags -DCHECK_PLANS src/plumelet.c $markdown src/*.S -lpthread -o build/plumelet-check
    ${CC:-cc} $flags test/fuzz.c $markdown src/*.S -o build/fuzz
    ${CC:-cc} $flags test/minify-check.c -o build/minify-check
    ;;
  *) echo "usage: build.sh [release|dev|check]" >&2; exit 2 ;;
esac
