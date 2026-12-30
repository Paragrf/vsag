#!/usr/bin/env bash
set -euo pipefail
repo=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
out=$(mktemp -d "${TMPDIR:-/tmp}/vsag-alignment.XXXXXXXX")
echo "Results in $out"
src="$out/src"
mkdir "$src"
git -C "$repo" rev-parse HEAD > "$out/revision.txt"
git -C "$repo" archive HEAD | tar -xf - -C "$src"
touch "$src/.alignment-export"
python3 "$src/benchs/alignment/instrument.py" "$src"
cmake -S "$src" -B "$out/build" -DCMAKE_BUILD_TYPE=Release -DENABLE_TESTS=OFF \
    -DENABLE_EXAMPLES=OFF -DENABLE_PYBINDS=OFF -DENABLE_WERROR=OFF "$@"
cmake --build "$out/build" --target alignment_bench -j "${JOBS:-4}"
cd "$out"
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1
./build/alignment_bench 16384 2 smoke.csv 2> smoke.log
./build/alignment_bench 2000000 160 result.csv 2> run.log
python3 "$src/benchs/alignment/report.py"
echo "Results in $out"
