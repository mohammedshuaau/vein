#!/bin/sh
# Automated test for the POSIX shell extension kit (`EXT-31`).
set -eu
DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
. "$DIR/vein_ext.sh"

done_line="$(vein_reply_done 1 'Saved "ok"' true false)"
item_line="$(vein_item_copy a 'Hello "World"' 'Sub' 'val')"
list_line="$(vein_reply_list 2 'Demo' "$item_line")"
grid_line="$(vein_reply_grid 3 'Cards' 3 "$item_line")"
detail_line="$(vein_reply_detail 4 'Info' '# Title')"

python3 - "$done_line" "$list_line" "$grid_line" "$detail_line" "$(vein_reply_done 1 "$(printf 'a\033\001b\tc')")" <<'PY'
import json, sys
d = json.loads(sys.argv[1])
assert d["id"] == 1 and d["result"]["message"] == 'Saved "ok"' and d["result"]["close"] is True
l = json.loads(sys.argv[2])
assert l["result"]["view"] == "list" and l["result"]["items"][0]["title"] == 'Hello "World"'
g = json.loads(sys.argv[3])
assert g["result"]["view"] == "grid" and g["result"]["columns"] == 3
det = json.loads(sys.argv[4])
assert det["result"]["view"] == "detail" and det["result"]["markdown"] == "# Title"
assert json.loads(sys.argv[5])["result"]["message"] == "ab\tc"
print("shell kit ok")
PY
