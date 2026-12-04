# run.sh <binary> <outdir> <script> <pdf> [ENV=VAL ...]
SP=/tmp/claude-0/-home-claude/248f114a-f74d-5e74-b083-8e0b6336cd39/scratchpad
bin=$1; out=$2; scr=$3; pdf=$4; shift 4; mkdir -p "$out"
envs=(-E LD_LIBRARY_PATH=$SP/fakesdl:$SP/devroot/lib -E FAKESDL_SCRIPT=$scr -E FAKESDL_OUT=$out)
for e in "$@"; do envs+=(-E "$e"); done
timeout 180 qemu-arm -L $SP/devroot "${envs[@]}" "$bin" "$pdf" >$out/log.txt 2>&1
for f in "$out"/*.ppm; do [ -e "$f" ] && convert "$f" "${f%.ppm}.png" && rm "$f"; done
