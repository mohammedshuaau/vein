# The Swift kit

One file, `VeinExt.swift`, with nothing to install. It turns lists, grids, forms and "done" into the lines that Vein reads. For a page you send the JSON yourself.

## Test
```sh
swiftc -parse-as-library VeinExt.swift test_vein_ext.swift -o /tmp/vein_swift_kit_test
/tmp/vein_swift_kit_test
rm -f /tmp/vein_swift_kit_test
```

## Example
```swift
let reply = VeinKit.encodeGrid(id: 1, title: "Icons", columns: 3, items: [
    VeinItem(id: "star", title: "Star", icon: "⭐", actions: [
        VeinAction(title: "Copy", kind: "copy", target: "⭐")
    ])
])
VeinKit.send(reply)
```

Answer with `VeinKit.send`, not with `print`. Swift keeps back what `print` writes while the output goes to another program.
