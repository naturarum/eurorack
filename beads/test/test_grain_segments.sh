#!/bin/sh
# Checks that rendering the grains a stretch of samples at a time gives the
# same output as the stock sample-by-sample loop, and compares their speed
# on this computer.
# Output goes to build/grain_segment_test/.
set -e
cd "$(dirname "$0")/../.."
OUT=build/grain_segment_test
mkdir -p "$OUT"
build() {
  # No fused multiply-add: the two builds must round the same way.
  c++ -std=c++14 -DTEST -O2 -ffp-contract=off -Wall \
    -Wno-unused-local-typedef -Wno-vla-cxx-extension -I. $2 \
    -DBEADS_TOP_QUALITY_VOICES=32 \
    beads/test/grain_segment_test.cc \
    beads/dsp/processor.cc \
    beads/dsp/mu_law.cc \
    beads/dsp/delay_clock.cc \
    beads/dsp/delay_controller.cc \
    beads/dsp/trigger_generator.cc \
    beads/resources.cc \
    stmlib/utils/random.cc \
    stmlib/dsp/units.cc \
    -o "$OUT/$1"
}
build stock -DBEADS_SAMPLE_MAJOR_GRAINS &
STOCK=$!
build segments -DBEADS_STOCK_ENVELOPE_DRIFT &
SEGMENTS=$!
wait $STOCK
wait $SEGMENTS
"$OUT/stock" "$OUT/stock.raw" > "$OUT/stock.txt" &
STOCK=$!
"$OUT/segments" "$OUT/segments.raw" > "$OUT/segments.txt" &
SEGMENTS=$!
wait $STOCK
wait $SEGMENTS
echo "--- stock loop"
tail -1 "$OUT/stock.txt"
echo "--- segments"
tail -1 "$OUT/segments.txt"
"$OUT/segments" --compare "$OUT/stock.raw" "$OUT/segments.raw"
