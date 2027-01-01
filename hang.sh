FILES=$(find node_modules/vite-ssr-i18n-basic/plugins node_modules/vite/dist -name "*.js" -size -100k)
node -e 'const fs=require("fs");fs.writeFileSync("in.bin",process.argv.slice(1).map(f=>fs.readFileSync(f,"utf8")+"\0").join(""))' $FILES
ls -l in.bin; echo $FILES | wc -w
cat > plain.mjs <<'X'
import { spawnSync } from "node:child_process"; import { readFileSync } from "node:fs";
const r = spawnSync("build/minify-check", ["js"], { input: readFileSync("in.bin"), maxBuffer: 1e9, timeout: 20000 });
if (r.status !== 0) { console.log("hung", r.signal, r.stdout.length); process.exit(1); }
X
look() { # name, tries, command…
  name=$1; tries=$2; shift 2; hung=0; end=$((SECONDS + 100)); n=0
  while [ $n -lt $tries ] && [ $SECONDS -lt $end ]; do
    n=$((n+1)); "$@" > out.txt 2>&1 & job=$!
    for i in $(seq 100); do kill -0 $job 2>/dev/null || break; sleep 0.1; done
    if kill -0 $job 2>/dev/null; then
      hung=$((hung+1)); pid=$(pgrep -x "minify-check|fuzz" | head -1); echo "== $name hung at $n; child $pid, parent $job"; ps -o pid,stat,time,wchan,command -p $pid,$job | cut -c1-150
      if [ $hung -le 2 ]; then sudo sample $pid 1 2>/dev/null | sed -n '/Call graph/,/Binary Images/p' | head -60; lsof -p $pid | tail -8; echo "-- parent"; sudo sample $job 1 2>/dev/null | sed -n '/Call graph/,/Total number/p' | head -40; lsof -p $job | grep -i "unix\|pipe" | head; fi
      pkill -x "minify-check|fuzz"; wait $job
    fi
  done
  echo "$name: $hung of $n hung"
}
look "js by file" 200 node test/minify-js-check.mjs build/minify-check $FILES
look "html and css by file" 100 node test/minify-check.mjs build/minify-check 20000
look "markdown by file" 100 node test/compare.mjs build/fuzz 2000
