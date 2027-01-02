#!/bin/sh
# Build the scale simulation (100 private copies of net.cpp) and run it.
#   ./run_scale.sh                      build only
#   ./run_scale.sh 50 3 [scenario]      50 nodes, seed 3 (see sim_scale.cpp)
# Environment: SIM_LOSS (base % lost per link, 5), SIM_SPREAD (extra 0..n % per
# link, 15), SIM_STAGGER (power-up spread, 90 s), SIM_LOG=1 (print node events).
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${SIM_BUILD:-$here/build_scale}
mkdir -p "$out"
cd "$out"
count=100
tbl=nodes_table.cpp
if [ ! -f "$tbl" ]; then
  {
    echo '#include "simapi.h"'
    echo '#include "simscale.h"'
    i=0; while [ $i -lt $count ]; do echo "extern NodeApi api_n$i; extern ScaleApi xapi_n$i;"; i=$((i+1)); done
    printf 'NodeApi* g_apis[] = {'; i=0; while [ $i -lt $count ]; do printf '&api_n%d,' $i; i=$((i+1)); done; echo '};'
    printf 'ScaleApi* g_xapis[] = {'; i=0; while [ $i -lt $count ]; do printf '&xapi_n%d,' $i; i=$((i+1)); done; echo '};'
    echo "extern const int g_apiCount = $count;"
  } > $tbl
  i=0; while [ $i -lt $count ]; do printf '#define NODE n%d\n#include "node_scale.inc"\n' $i > node_n$i.cpp; i=$((i+1)); done
fi
CXX=${CXX:-g++}
FLAGS="-O2 -std=gnu++17 -w -I$here -I$here/../../../include"
srcs="$(ls node_n*.cpp) $tbl $here/sim_scale.cpp $here/../../../src/packet.cpp"
jobs=$(nproc 2>/dev/null || echo 4)
newest=$(ls -t "$here/node_scale.inc" "$here/sim_scale.cpp" "$here/../../../src/net.cpp" "$here/../../../src/net.h" | head -1)
for f in $srcs; do
  o=$(basename "$f" .cpp).o
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ "$newest" -nt "$o" ]; then echo "$f"; fi
done | xargs -r -P "$jobs" -I{} sh -c 'f={}; '"$CXX $FLAGS"' -c "$f" -o "$(basename "$f" .cpp).o"'
$CXX *.o -o sim_scale
[ $# -gt 0 ] && ./sim_scale "$@"
exit 0
