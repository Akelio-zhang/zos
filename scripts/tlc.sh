#!/bin/sh
# Can be called from formal/ or from the directory holding a captured trace.
set -eu
mkdir -p "$1"
out=$(cd "$1" && pwd)
version=1.8.0
original=649f217632db06cd5ae2f6e4fc82a0ea0872e6471f7b6b59fe19a3e02db5abdf
# GitHub release asset 978605354 replaced the earlier v1.8.0 build.
reissued=31fe0a81bb10c68f42b1a3fbfb9b3134122e866bfe6191869291b4d41a55191c
jar="$out/tla2tools-$version.jar"

verify() {
    digest=$(shasum -a 256 < "$1")
    case "${digest%% *}" in
        "$original"|"$reissued") return 0 ;;
        *) echo "Unexpected TLA+ tools checksum: $1" >&2; exit 1 ;;
    esac
}

if [ ! -f "$jar" ]; then
    # Parallel model and trace checks may both need the jar on a clean build.
    part=$(mktemp "$jar.XXXXXX")
    curl -fsSL --retry 2 -o "$part" \
        "https://github.com/tlaplus/tlaplus/releases/download/v$version/tla2tools.jar"
    verify "$part"
    mv "$part" "$jar"
else
    verify "$jar"
fi

formal=$(cd "$(dirname "$0")/../formal" && pwd)
shift
exec java -XX:+UseParallelGC -Xmx768m -DTLA-Library="$formal" -cp "$jar" \
    tlc2.TLC -workers 1 -noGenerateSpecTE -metadir "$out/states" "$@"
