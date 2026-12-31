# The shell kit

For extensions in `sh`, `bash` or `zsh`. One file, `vein_ext.sh`, with functions for lists, grids, pages and "done".

Most shell scripts do not need it: a [plain script](../../README.md#make-it-yours) is a command already.

## Test
```sh
sh test_vein_ext.sh
```

## Example
```sh
. ./vein_ext.sh
item="$(vein_item_copy 1 "Hello" "Subtitle" "hello")"
vein_reply_list 1 "Demo" "$item"
```
