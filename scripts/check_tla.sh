#!/bin/sh
# Run from the repository root. Keep the tools, TLC state and traces under BUILD.
set -eu
mkdir -p "$1"
out=$(cd "$1" && pwd)
version=1.8.0
sha256=649f217632db06cd5ae2f6e4fc82a0ea0872e6471f7b6b59fe19a3e02db5abdf
jar="$out/tla2tools-$version.jar"

verify() {
    printf '%s  %s\n' "$sha256" "$1" | shasum -a 256 -c -
}

if [ ! -f "$jar" ]; then
    curl -fsSL --retry 2 -o "$jar.part" \
        "https://github.com/tlaplus/tlaplus/releases/download/v$version/tla2tools.jar"
    verify "$jar.part"
    mv "$jar.part" "$jar"
else
    verify "$jar"
fi

cd formal
tlc() {
    java -XX:+UseParallelGC -Xmx768m -cp "$jar" tlc2.TLC -workers 1 \
        -noGenerateSpecTE -metadir "$out/states" "$@"
}

# A parser error, a different violation, or a mutant passing is a test failure.
expect_violation() {
    cfg="$out/$2.cfg"
    log="$out/$2.log"
    cp "$model.cfg" "$cfg"
    printf '\nCONSTANT %s <- %s\n' "$1" "$2" >> "$cfg"
    rc=0
    tlc -config "$cfg" "$faults" > "$log" 2>&1 || rc=$?
    if [ "$rc" -ne 12 ] || ! grep -Fq "Invariant $3 is violated" "$log"; then
        echo "Expected $2 to violate $3; TLC exited $rc. See $log" >&2
        tail -50 "$log" >&2
        exit 1
    fi
    echo "PASS: $2 detected by $3 ($log)"
}

shift
if [ "$#" -eq 0 ]; then set -- Kernel Memory Timer; fi
for model do
    echo "Checking $model"
    tlc "$model"
    faults="${model}Faults"
    case "$model" in
        Kernel)
            faults=Faults
            expect_violation Interruptible EarlyIRQ QueueOK
            expect_violation NextThread IgnoreExit QueueOK
            expect_violation FreeTCB LeakTCB Ownership
            expect_violation LoadCR3 StaleCR3 SpaceOK
            expect_violation LoadESP0 StaleESP0 StackOK
            ;;
        Memory)
            expect_violation Candidates UseReserved ReservedSafe
            expect_violation Clear SkipZero ZeroOnReuse
            expect_violation UndoPending LeakPending FrameAccounting
            ;;
        Timer)
            expect_violation AfterEOI MissEOI AckBeforeDispatch
            expect_violation PopFrame DropSuspended FrameOwnership
            ;;
    esac
done
