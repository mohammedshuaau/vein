#!/bin/sh
# What authors use without the app: --check-extension and --check-index. And whether Vein answers Git only for the right server.
set -eu
cd "$(dirname "$0")/.."
vein="$PWD/build/vein"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vein-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
count=0
ok() { count=$((count + 1)); }
bad() { echo "FAIL $1"; exit 1; }
mkdir -p "$tmp/index/echo"
printf '{"name":"echo","title":"Echo","version":"1.0","protocol":1,"run":["python3","main.py"],"commands":[{"name":"go"}]}' > "$tmp/index/echo/vein.json"
"$vein" --check-extension "$tmp/index/echo" > "$tmp/entry" 2> "$tmp/why" && bad "a missing program is noticed" || ok
grep -q "main.py" "$tmp/why" || bad "it says which file is missing"
echo 'print(1)' > "$tmp/index/echo/main.py"
"$vein" --check-extension "$tmp/index/echo" > "$tmp/entry" && ok || bad "a whole extension passes"
python3 - "$tmp" <<'P'
import json, sys
t = sys.argv[1]
entry = json.load(open(f"{t}/entry")) | {"path": "echo"}
json.dump({"format": "vein-index-v1", "name": "Test", "extensions": [entry]}, open(f"{t}/index/index.json", "w"))
P
printf 'x' > "$tmp/index/echo/.gitignore"
"$vein" --check-index "$tmp/index" > "$tmp/said" && ok || bad "an index with right entries passes, also with hidden files that are never installed"
echo 'print(2)' > "$tmp/index/echo/main.py"
"$vein" --check-index "$tmp/index" > "$tmp/said" 2>&1 && bad "changed files are noticed" || ok
printf '{"name":"Mint","width":700}' > "$tmp/index/mint.json"
mkdir -p "$tmp/index/tide"
printf '{"name":"Tide","version":"1.0","protocol":1,"run":["python3","theme.py"]}' > "$tmp/index/tide/theme.json"
"$vein" --check-skin "$tmp/index/tide" > "$tmp/entry" 2> "$tmp/why" && bad "a theme without its program is noticed" || ok
echo 'print(1)' > "$tmp/index/tide/theme.py"
echo 'print(1)' > "$tmp/index/echo/main.py"
python3 scripts/make-index.py "$tmp/index" Test > "$tmp/said" && grep -q "1 extensions, 2 skins" "$tmp/said" && ok || bad "an index is made from a folder"
"$vein" --check-index "$tmp/index" > "$tmp/said" && ok || bad "and passes its own check"
printf '{"name":"Mint","width":701}' > "$tmp/index/mint.json"
"$vein" --check-index "$tmp/index" > "$tmp/said" 2>&1 && bad "a changed skin is noticed" || ok
grep -q "^Mint:" "$tmp/said" || bad "it says which skin"
"$vein" --check-index examples > "$tmp/said" 2>&1 && ok || { cat "$tmp/said"; bad "examples/index.json is not up to date: run scripts/make-index.py examples \"Vein Examples\" \"What comes with Vein's source\""; }
printf 'the-token' > "$tmp/secret"
ask() { VEIN_ASK_FILE="$tmp/secret" VEIN_ASK_KIND=git VEIN_ASK_WHO=git@git.example.org "$vein" "$1"; }
[ "$(ask "Username for 'https://git.example.org': ")" = git ] && ok || bad "Git gets the name"
[ "$(ask "Password for 'https://git@git.example.org': ")" = the-token ] && ok || bad "and the token"
[ -z "$(ask "Password for 'https://git@evil.example': " || true)" ] && ok || bad "another server gets nothing"
echo "Index passed: $count checks"
