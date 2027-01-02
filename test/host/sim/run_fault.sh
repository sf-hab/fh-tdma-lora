#!/bin/sh
# Build the failure-injection simulation (sim_fault.cpp): 24 private copies of
# the time and net code, one per simulated board, then run it.
#   ./run_fault.sh                 build, run every scenario except the long `soak`
#   ./run_fault.sh list            list the scenarios
#   ./run_fault.sh loss25 gps1s    run some
#   SIM_HOURS=72 ./run_fault.sh soak
# Environment: SIM_SEED, SIM_LOG=1 (every node event), SIM_EVENTS=1 (events
# after each scenario), SIM_CSV=file (one row per scenario).
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${SIM_BUILD:-$here/build_fault}
mkdir -p "$out"
cd "$out"
count=24
tbl=fnodes_table.cpp
if [ ! -f "$tbl" ]; then
  {
    echo '#include "simfault.h"'
    i=0; while [ $i -lt $count ]; do echo "extern FaultApi fapi_n$i;"; i=$((i+1)); done
    printf 'FaultApi* g_fapis[] = {'; i=0; while [ $i -lt $count ]; do printf '&fapi_n%d,' $i; i=$((i+1)); done; echo '};'
    echo "extern const int g_fapiCount = $count;"
  } > $tbl
  i=0; while [ $i -lt $count ]; do printf '#define NODE n%d\n#include "node_fault.inc"\n' $i > fnode_n$i.cpp; i=$((i+1)); done
fi
CXX=${CXX:-g++}
FLAGS="-O2 -std=gnu++17 -w -I$here -I$here/../tb -I$here/.. -I$here/../../../include -I$here/../../../src"
srcs="$(ls fnode_n*.cpp) $tbl $here/sim_fault.cpp $here/../../../src/packet.cpp $here/../../../src/timing.cpp"
jobs=$(nproc 2>/dev/null || echo 4)
newest=$(ls -t "$here/node_fault.inc" "$here/simfault.h" "$here/sim_fault.cpp" "$here"/../../../src/net.cpp "$here"/../../../src/timesrc.cpp \
  "$here"/../../../src/timebase.cpp "$here"/../../../src/hopseq.cpp "$here"/../../../src/*.h "$here"/../../../include/config.h | head -1)
for f in $srcs; do
  o=$(basename "$f" .cpp).o
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ "$newest" -nt "$o" ]; then echo "$f"; fi
done | xargs -r -P "$jobs" -I{} sh -c 'f={}; '"$CXX $FLAGS"' -c "$f" -o "$(basename "$f" .cpp).o"'
$CXX fnode_n*.o fnodes_table.o sim_fault.o packet.o timing.o -o sim_fault -lcrypto
[ "$1" = "build" ] && exit 0
exec ./sim_fault "$@"
