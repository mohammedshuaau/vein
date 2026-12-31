# The Blood kit

Write a Vein extension in the language Vein is written in. One file, `vein_ext.blood`, for Blood 0.0.22. It turns lists, grids, forms and "done" into the lines that Vein reads. The loop around it is yours.

## Test
```sh
blood test
```

## Example
```blood
let line = reply_list(1, "Demo", [
    Item { id: "1", title: "Alpha", actions: [Action { title: "Copy", kind: "copy", target: "alpha" }] }
])
```
