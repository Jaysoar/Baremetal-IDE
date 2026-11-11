#!/usr/bin/env bash
# Relink unchanged Baremetal-IDE Saturn benchmark objects with shmoo.c.
#   BAREMETAL_IDE_BUILD=<Baremetal-IDE build dir> build.sh <out-dir> <cycles-default> <bench>...
# The build dir is a CHIP=penguin26 LINKER=scratchpad RVV_TYPE=2 build with saturn-bmarks built
# (see ../SOURCES.txt); riscv64-unknown-elf-gcc must be on PATH.
set -euo pipefail
OUT=$1; CYC=$2; shift 2
HERE=$(cd "$(dirname "$0")" && pwd)
BI=${BAREMETAL_IDE_BUILD:?set BAREMETAL_IDE_BUILD to the Baremetal-IDE build directory}
P_=riscv64-unknown-elf-
mkdir -p "$OUT"
REN=(--redefine-sym main=bench_main --redefine-sym printf=shmoo_printf --redefine-sym puts=shmoo_puts
     --redefine-sym putchar=shmoo_putchar --redefine-sym exit=shmoo_exit)
for b in "$@"; do
  W=$OUT/work-$b; rm -rf "$W"; mkdir -p "$W"
  D=$BI/penguin26-bmarks/$b
  # benchmark objects, renamed
  i=0; objs=()
  while IFS= read -r o; do
    i=$((i+1)); ${P_}objcopy "${REN[@]}" "$D/$o" "$W/b$i.o"; objs+=("$W/b$i.o")
  done < <(tr ' ' '\n' < "$D/CMakeFiles/$b.dir/link.txt" | grep '\.obj"\?$' | tr -d '"')
  # saturn-compat: its trap handler's _exit(1337) and its printf go through the shmoo shims
  ${P_}objcopy --redefine-sym _exit=shmoo_exit --redefine-sym printf=shmoo_printf \
    "$BI/penguin26-bmarks/libpenguin26-saturn-compat.a" "$W/libcompat.a"
  ${P_}gcc -O2 -march=rv64gcv_zfh_zvfh -mabi=lp64d -mcmodel=medany -DSHMOO_NAME="\"$b\"" \
    -DSHMOO_CYCLES_DEFAULT=${CYC}UL ${SHMOO_CFLAGS:-} -c "$HERE/shmoo.c" -o "$W/shmoo.o"
  # same link line as the benchmark, with our objects and the renamed compat lib
  link=$(cat "$D/CMakeFiles/$b.dir/link.txt")
  pre=${link%%\"CMakeFiles*}            # compiler + flags up to the first object
  post=${link#*-o $b.elf}               # libraries after -o
  post=${post//..\/libpenguin26-saturn-compat.a/$W/libcompat.a}
  (cd "$D" && eval "$pre $W/shmoo.o ${objs[*]} -o $OUT/shmoo-$b.elf $post")
  ${P_}size "$OUT/shmoo-$b.elf" | awk -v n="$b" 'NR==2{print n, $4}'
done
