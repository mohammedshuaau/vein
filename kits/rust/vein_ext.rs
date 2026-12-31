//! Zero-dependency Rust kit for Vein interactive extensions (`EXT-29`, JSON-RPC 2.0 over stdin/stdout).

pub struct Action<'a> { pub title: &'a str, pub kind: &'a str, pub target: &'a str }
pub struct Item<'a> { pub id: &'a str, pub title: &'a str, pub subtitle: &'a str, pub icon: &'a str, pub actions: &'a [Action<'a>] }
pub struct Field<'a> { pub name: &'a str, pub title: &'a str, pub placeholder: &'a str, pub required: bool }

pub fn json_escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 2);
    out.push('"');
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 0x20 => out.push_str(&format!("\\u{:04x}", c as u32)),
            c => out.push(c),
        }
    }
    out.push('"');
    out
}

fn encode_items(items: &[Item]) -> String {
    let mut out = String::from("[");
    for (i, it) in items.iter().enumerate() {
        if i > 0 { out.push(','); }
        out.push_str(&format!(
            "{{\"id\":{},\"title\":{},\"subtitle\":{},\"icon\":{},\"actions\":[",
            json_escape(it.id), json_escape(it.title), json_escape(it.subtitle), json_escape(it.icon)
        ));
        for (j, a) in it.actions.iter().enumerate() {
            if j > 0 { out.push(','); }
            out.push_str(&format!("{{\"title\":{},\"do\":{},\"target\":{}}}", json_escape(a.title), json_escape(a.kind), json_escape(a.target)));
        }
        out.push_str("]}");
    }
    out.push(']');
    out
}

pub fn encode_list(id: u64, title: &str, items: &[Item], live: bool) -> String {
    format!("{{\"jsonrpc\":\"2.0\",\"id\":{},\"result\":{{\"view\":\"list\",\"title\":{},\"live\":{},\"items\":{}}}}}",
        id, json_escape(title), live, encode_items(items))
}

pub fn encode_grid(id: u64, title: &str, columns: u64, items: &[Item]) -> String {
    format!("{{\"jsonrpc\":\"2.0\",\"id\":{},\"result\":{{\"view\":\"grid\",\"title\":{},\"columns\":{},\"items\":{}}}}}",
        id, json_escape(title), columns.clamp(2, 4), encode_items(items))
}

/// `form` is a name for it, which comes back with what was filled in.
pub fn encode_form(id: u64, title: &str, submit_title: &str, fields: &[Field], form: &str) -> String {
    let mut fs = String::from("[");
    for (i, f) in fields.iter().enumerate() {
        if i > 0 { fs.push(','); }
        fs.push_str(&format!(
            "{{\"name\":{},\"title\":{},\"type\":\"text\",\"placeholder\":{},\"required\":{}}}",
            json_escape(f.name), json_escape(f.title), json_escape(f.placeholder), f.required
        ));
    }
    fs.push(']');
    format!("{{\"jsonrpc\":\"2.0\",\"id\":{},\"result\":{{\"view\":\"form\",\"title\":{},\"submit_title\":{},\"form\":{},\"fields\":{}}}}}",
        id, json_escape(title), json_escape(submit_title), json_escape(form), fs)
}

pub fn encode_done(id: u64, message: &str, close: bool, refresh: bool) -> String {
    format!("{{\"jsonrpc\":\"2.0\",\"id\":{},\"result\":{{\"message\":{},\"close\":{},\"refresh\":{}}}}}",
        id, json_escape(message), close, refresh)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn encodes_list_grid_form_and_done() {
        let acts = [Action { title: "Copy", kind: "copy", target: "val" }];
        let items = [Item { id: "1", title: "Item \"A\"", subtitle: "Sub", icon: "⚡", actions: &acts }];
        let l = encode_list(1, "Demo", &items, false);
        assert!(l.contains("\"view\":\"list\"") && l.contains("Item \\\"A\\\"") && l.contains("\"do\":\"copy\""));
        let g = encode_grid(2, "Grid", 3, &items);
        assert!(g.contains("\"view\":\"grid\"") && g.contains("\"columns\":3"));
        let f = encode_form(3, "Form", "Save", &[Field { name: "x", title: "X", placeholder: "Type", required: true }], "note");
        assert!(f.contains("\"form\":\"note\"") && f.contains("\"view\":\"form\"") && f.contains("\"submit_title\":\"Save\""));
        let d = encode_done(4, "OK", true, false);
        assert!(d.contains("\"message\":\"OK\"") && d.contains("\"close\":true"));
    }
}
