// Zero-dependency Swift kit for Vein interactive extensions (`EXT-28`, JSON-RPC 2.0 over stdin/stdout).
import Foundation

public struct VeinAction: Codable, Equatable {
    public let title: String
    public let kind: String
    public let target: String
    public let icon: String
    enum CodingKeys: String, CodingKey { case title; case kind = "do"; case target; case icon }
    public init(title: String, kind: String, target: String = "", icon: String = "") {
        self.title = title; self.kind = kind; self.target = target; self.icon = icon
    }
}

public struct VeinItem: Codable, Equatable {
    public let id: String
    public let title: String
    public let subtitle: String
    public let icon: String
    public let accessory: String
    public let markdown: String
    public let actions: [VeinAction]
    public init(id: String, title: String, subtitle: String = "", icon: String = "", accessory: String = "", markdown: String = "", actions: [VeinAction] = []) {
        self.id = id; self.title = title; self.subtitle = subtitle; self.icon = icon
        self.accessory = accessory; self.markdown = markdown; self.actions = actions
    }
}

public struct VeinField: Codable, Equatable {
    public let name: String
    public let title: String
    public let type: String
    public let value: String
    public let placeholder: String
    public let required: Bool
    public init(name: String, title: String, type: String = "text", value: String = "", placeholder: String = "", required: Bool = false) {
        self.name = name; self.title = title; self.type = type; self.value = value; self.placeholder = placeholder; self.required = required
    }
}

public struct VeinKv: Codable, Equatable { public let key: String; public let value: String }

public struct VeinReply: Codable {
    public let jsonrpc: String
    public let id: UInt64
    public let result: ResultBody
    public struct ResultBody: Codable {
        public let view: String?
        public let title: String?
        public let placeholder: String?
        public let empty: String?
        public let columns: UInt64?
        public let live: Bool?
        public let items: [VeinItem]?
        public let markdown: String?
        public let actions: [VeinAction]?
        public let submit_title: String?
        public let fields: [VeinField]?
        public let message: String?
        public let close: Bool?
        public let refresh: Bool?
        public let storage_set: [VeinKv]?
        /// The name of a form, which comes back with what was filled in.
        public var form: String? = nil
    }
}

public enum VeinKit {
    /// Sends one line to Vein. A plain `print` keeps it back while the output goes to another program, and Vein would wait in vain.
    public static func send(_ line: String) {
        print(line)
        fflush(stdout)
    }
    public static func encodeList(id: UInt64, title: String, items: [VeinItem], live: Bool = false) -> String {
        encode(VeinReply(jsonrpc: "2.0", id: id, result: .init(
            view: "list", title: title, placeholder: nil, empty: nil, columns: nil, live: live,
            items: items, markdown: nil, actions: nil, submit_title: nil, fields: nil, message: nil, close: nil, refresh: nil, storage_set: nil)))
    }
    public static func encodeGrid(id: UInt64, title: String, columns: UInt64 = 3, items: [VeinItem]) -> String {
        encode(VeinReply(jsonrpc: "2.0", id: id, result: .init(
            view: "grid", title: title, placeholder: nil, empty: nil, columns: columns, live: false,
            items: items, markdown: nil, actions: nil, submit_title: nil, fields: nil, message: nil, close: nil, refresh: nil, storage_set: nil)))
    }
    public static func encodeForm(id: UInt64, title: String, submitTitle: String = "Submit", fields: [VeinField], form: String? = nil) -> String {
        encode(VeinReply(jsonrpc: "2.0", id: id, result: .init(
            view: "form", title: title, placeholder: nil, empty: nil, columns: nil, live: nil,
            items: nil, markdown: nil, actions: nil, submit_title: submitTitle, fields: fields, message: nil, close: nil, refresh: nil, storage_set: nil, form: form)))
    }
    public static func encodeDone(id: UInt64, message: String, close: Bool = false, refresh: Bool = false) -> String {
        encode(VeinReply(jsonrpc: "2.0", id: id, result: .init(
            view: "", title: nil, placeholder: nil, empty: nil, columns: nil, live: nil,
            items: nil, markdown: nil, actions: nil, submit_title: nil, fields: nil, message: message, close: close, refresh: refresh, storage_set: nil)))
    }
    private static func encode(_ r: VeinReply) -> String {
        let enc = JSONEncoder()
        guard let d = try? enc.encode(r), let s = String(data: d, encoding: .utf8) else { return "{}" }
        return s
    }
}
