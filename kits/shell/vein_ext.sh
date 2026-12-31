#!/bin/sh
# POSIX shell helper library for Vein scripts & extensions (`EXT-31`).
# Source from any sh/bash/zsh script: `. /path/to/kits/shell/vein_ext.sh`

vein_json_escape() {
    printf '%s' "$1" | awk '
        BEGIN { ORS = "" }
        {
            gsub(/\\/, "\\\\")
            gsub(/"/, "\\\"")
            gsub(/\t/, "\\t")
            gsub(/\r/, "\\r")
            # The other control characters are not allowed in JSON and mean nothing in a list.
            gsub(/[\001-\010\013\014\016-\037]/, "")
            if (NR > 1) printf "\\n"
            printf "%s", $0
        }
    '
}

vein_reply_done() {
    id="${1:-1}"
    msg="$(vein_json_escape "${2:-Done}")"
    close="${3:-false}"
    refresh="${4:-false}"
    printf '{"jsonrpc":"2.0","id":%s,"result":{"message":"%s","close":%s,"refresh":%s}}\n' "$id" "$msg" "$close" "$refresh"
}

vein_reply_detail() {
    id="${1:-1}"
    title="$(vein_json_escape "${2:-Details}")"
    md="$(vein_json_escape "${3:-}")"
    printf '{"jsonrpc":"2.0","id":%s,"result":{"view":"detail","title":"%s","markdown":"%s","actions":[]}}\n' "$id" "$title" "$md"
}

vein_item_copy() {
    id="$(vein_json_escape "${1:-1}")"
    title="$(vein_json_escape "${2:-Item}")"
    sub="$(vein_json_escape "${3:-}")"
    val="$(vein_json_escape "${4:-$2}")"
    printf '{"id":"%s","title":"%s","subtitle":"%s","actions":[{"title":"Copy","do":"copy","target":"%s"}]}' "$id" "$title" "$sub" "$val"
}

vein_reply_list() {
    id="${1:-1}"
    title="$(vein_json_escape "${2:-List}")"
    items_json="${3:-}"
    printf '{"jsonrpc":"2.0","id":%s,"result":{"view":"list","title":"%s","items":[%s]}}\n' "$id" "$title" "$items_json"
}

vein_reply_grid() {
    id="${1:-1}"
    title="$(vein_json_escape "${2:-Grid}")"
    cols="${3:-3}"
    items_json="${4:-}"
    printf '{"jsonrpc":"2.0","id":%s,"result":{"view":"grid","title":"%s","columns":%s,"items":[%s]}}\n' "$id" "$title" "$cols" "$items_json"
}
