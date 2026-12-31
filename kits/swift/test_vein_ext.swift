// Self-test for the Swift Vein extension kit (`EXT-28`).
import Foundation

@main
struct VeinExtKitTest {
    static func main() {
        let listJson = VeinKit.encodeList(id: 1, title: "Demo", items: [
            VeinItem(id: "a", title: "Alpha", subtitle: "First", actions: [VeinAction(title: "Copy", kind: "copy", target: "alpha")])
        ])
        precondition(listJson.contains("\"jsonrpc\":\"2.0\"") && listJson.contains("\"view\":\"list\"") && listJson.contains("\"do\":\"copy\""))
        let gridJson = VeinKit.encodeGrid(id: 2, title: "Icons", columns: 3, items: [VeinItem(id: "g", title: "Star", icon: "⭐")])
        precondition(gridJson.contains("\"view\":\"grid\"") && gridJson.contains("\"columns\":3"))
        let formJson = VeinKit.encodeForm(id: 3, title: "New Note", fields: [VeinField(name: "body", title: "Body", required: true)], form: "note")
        precondition(formJson.contains("\"view\":\"form\"") && formJson.contains("\"submit_title\":\"Submit\"") && formJson.contains("\"form\":\"note\""))
        let doneJson = VeinKit.encodeDone(id: 4, message: "Saved", close: true, refresh: false)
        precondition(doneJson.contains("\"message\":\"Saved\"") && doneJson.contains("\"close\":true"))
        print("swift kit ok")
    }
}
