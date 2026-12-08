#!/bin/bash
# Assemble and run every benchmark in both modes; writes output/*.txt (S4, S5, S6 evidence).
set -e
cd "$(dirname "$0")"
make -s
mkdir -p output
: > output/assemble.txt
declare -A EXTRA=(
  [b1_array_sum]="--set 0x01=15,15,15,15,15,15,15,15"
  [b2_multiply]="--set 0x0A=15,15"
  [b3_function_call]="--set 0x10=11,11,11,11"
  [b4_bit_reverse]="--set 0x18=0x80"
)
for p in b1_array_sum b2_multiply b3_function_call b4_bit_reverse; do
  ./misa8asm programs/$p.asm -o programs/$p.hex | tee -a output/assemble.txt
  n=${p%%_*}
  ./misa8sim programs/$p.hex --mode functional           > output/${n}_functional.txt
  ./misa8sim programs/$p.hex --mode pipeline             > output/${n}_pipeline.txt
  ./misa8sim programs/$p.hex --mode pipeline --trace     > output/${n}_trace.txt
  ./misa8sim programs/$p.hex --check                     > output/${n}_check.txt
  ./misa8sim programs/$p.hex --check ${EXTRA[$p]}        > output/${n}_extra_input_check.txt
  echo "$n: $(grep SELF-CHECK output/${n}_check.txt)  | extra input: $(grep SELF-CHECK output/${n}_extra_input_check.txt)"
done
./misa8asm examples/add12_16.asm -o examples/add12_16.hex >/dev/null
./misa8sim examples/add12_16.hex --check > output/example_add12_16_check.txt
# scorecard numbers: static from the assembler, dynamic/cycles from the simulator
{
  printf "%-4s %8s %8s %10s %8s %6s\n" bench static_i static_b dynamic_i cycles CPI
  for n in b1 b2 b3 b4; do
    p=$(ls programs/${n}_*.hex); a=$(grep -E "^[0-9A-F]{3} " $p | wc -l)
    cyc=$(grep "^Cycles" output/${n}_pipeline.txt | awk '{print $2}')
    ret=$(grep "^Instructions retired" output/${n}_pipeline.txt | awk '{print $3}')
    cpi=$(grep "^CPI" output/${n}_pipeline.txt | awk '{print $2}')
    printf "%-4s %8d %8d %10d %8d %6s\n" $n $a $((a*12)) $ret $cyc $cpi
  done
} | tee output/scorecard.txt
