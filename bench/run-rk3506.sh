#!/bin/sh
# Run inside a new writable directory containing the four ARM binaries.
set -eu
rounds=${1:-11}
cycles=${2:-16}
run_pair() {
    a=$1 b=$2
    mkdir "$a-frames" "$b-frames"
    i=1
    while [ "$i" -le "$rounds" ]; do
        if [ $((i%2)) -eq 1 ]; then order="$a $b"; else order="$b $a"; fi
        for v in $order; do
            taskset -c 2 "./$v" "$v-frames" "$cycles" > "$v-$i.csv"
            test "$(wc -l < "$v-$i.csv")" -eq 62
            sha256sum "$v-frames"/*.bin > "$v-$i.sha"
            cmp "$v-1.sha" "$v-$i.sha"
        done
        echo "$i $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq) $(cat /proc/loadavg)" |tee -a "$3"
        i=$((i+1))
    done
}
if [ -x ./cpuroman ] && [ -x ./cpucairo ]; then
    run_pair cpuroman cpucairo cpuload.log
fi
run_pair roman cairo load.log
run_pair fastcairo fastroman fastload.log
