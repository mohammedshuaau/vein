"""Unit tests for the Python Vein extension kit."""
import io
import json
import os
from pathlib import Path
import tempfile
import unittest

import vein_ext


class VeinExtTests(unittest.TestCase):
    def make_app(self) -> tuple[vein_ext.App, list[str]]:
        app = vein_ext.App()
        closed: list[str] = []

        @app.command("notes")
        def open_notes() -> vein_ext.ListView:
            return vein_ext.ListView(
                title="Notes",
                placeholder="Search notes",
                live=True,
                items=[
                    vein_ext.Item(
                        id="n1",
                        title="Buy milk",
                        subtitle="Today",
                        icon="📝",
                        accessory="Pinned",
                        actions=[
                            vein_ext.push_view("Read", "read:n1"),
                            vein_ext.copy_text("Copy", "Buy milk"),
                            vein_ext.run_action("Done", "done:n1"),
                        ],
                    )
                ],
            )

        @app.query("notes")
        def search_notes(text: str) -> vein_ext.ListView:
            items = [vein_ext.Item(id="n1", title=f"Match: {text}")] if text else []
            return vein_ext.ListView(title="Notes", live=True, items=items)

        @app.action("notes")
        def on_action(ctx: vein_ext.ActionContext) -> vein_ext.Reply:
            if ctx.target == "read:n1":
                return vein_ext.DetailView(
                    title="Buy milk",
                    markdown="# Buy milk\n\n- 2 litres",
                    actions=[vein_ext.copy_text("Copy", "Buy milk")],
                )
            if ctx.target == "done:n1":
                return vein_ext.ActionResult(message="Marked done", refresh=True)
            raise RuntimeError("Unknown target")

        @app.on_close
        def handle_close(cmd: str) -> None:
            closed.append(cmd)

        return app, closed

    def test_open_query_detail_action_and_close(self) -> None:
        app, closed = self.make_app()
        err = io.StringIO()

        r1 = json.loads(app.handle_line('{"jsonrpc":"2.0","id":1,"method":"open","params":{"command":"notes"}}', err) or "")
        self.assertEqual(r1["id"], 1)
        self.assertEqual(r1["result"]["view"], "list")
        self.assertTrue(r1["result"]["live"])
        self.assertEqual(r1["result"]["items"][0]["actions"][0]["do"], "push")

        r2 = json.loads(app.handle_line('{"jsonrpc":"2.0","id":2,"method":"query","params":{"command":"notes","text":"milk"}}', err) or "")
        self.assertEqual(r2["result"]["items"][0]["title"], "Match: milk")

        r3 = json.loads(
            app.handle_line(
                '{"jsonrpc":"2.0","id":3,"method":"action","params":{"command":"notes","id":"n1","action":"Read","target":"read:n1"}}',
                err,
            )
            or ""
        )
        self.assertEqual(r3["result"]["view"], "detail")
        self.assertIn("# Buy milk", r3["result"]["markdown"])

        r4 = json.loads(
            app.handle_line(
                '{"jsonrpc":"2.0","id":4,"method":"action","params":{"command":"notes","id":"n1","action":"Done","target":"done:n1"}}',
                err,
            )
            or ""
        )
        self.assertEqual(r4["result"], {"message": "Marked done", "close": False, "refresh": True})

        self.assertIsNone(app.handle_line('{"jsonrpc":"2.0","method":"close","params":{"command":"notes"}}', err))
        self.assertEqual(closed, ["notes"])
        self.assertEqual(err.getvalue(), "")

    def test_errors_are_returned_as_jsonrpc_errors_and_logged(self) -> None:
        app, _ = self.make_app()
        err = io.StringIO()
        r = json.loads(app.handle_line('{"jsonrpc":"2.0","id":9,"method":"open","params":{"command":"missing"}}', err) or "")
        self.assertEqual(r["id"], 9)
        self.assertIn("Unknown command", r["error"]["message"])
        self.assertIn("Unknown command", err.getvalue())

        self.assertIsNone(app.handle_line("not valid json", err))
        self.assertIsNone(app.handle_line("   ", err))

    def test_serve_streams_multiple_lines(self) -> None:
        app, closed = self.make_app()
        inp = io.StringIO(
            '{"jsonrpc":"2.0","id":1,"method":"open","params":{"command":"notes"}}\n'
            '{"jsonrpc":"2.0","method":"close","params":{"command":"notes"}}\n'
        )
        out = io.StringIO()
        err = io.StringIO()
        app.serve(stdin=inp, stdout=out, stderr=err)
        lines = out.getvalue().strip().splitlines()
        self.assertEqual(len(lines), 1)
        self.assertEqual(json.loads(lines[0])["id"], 1)
        self.assertEqual(closed, ["notes"])

    def test_env_helpers_and_action_builders(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            old = os.environ.get("VEIN_DATA")
            os.environ["VEIN_DATA"] = os.path.join(tmp, "sub")
            try:
                p = vein_ext.data_dir()
                self.assertTrue(p.is_dir())
            finally:
                if old is None:
                    os.environ.pop("VEIN_DATA", None)
                else:
                    os.environ["VEIN_DATA"] = old

        self.assertEqual(vein_ext.open_url("Open", "https://example.com").to_dict()["do"], "open")
        self.assertEqual(vein_ext.reveal("Show", "/tmp").to_dict()["do"], "reveal")
        self.assertEqual(vein_ext.paste_text("Paste", "hi").to_dict()["do"], "paste")

    def test_grid_form_submit_prefs_and_storage(self) -> None:
        app = vein_ext.App()

        @app.command("grid")
        def open_grid() -> vein_ext.GridView:
            return vein_ext.GridView(
                title=f"Cards ({app.prefs.get('env', 'dev')})",
                columns=9,
                items=[vein_ext.Item(id="1", title=app.storage.get("last", "none"))],
                storage_set={"seen": "yes"},
                storage_del=["old"],
            )

        @app.command("form")
        def open_form() -> vein_ext.FormView:
            return vein_ext.FormView(
                title="Create",
                submit_title="Save",
                fields=[
                    vein_ext.FormField(
                        name="method",
                        title="Method",
                        kind="dropdown",
                        value="GET",
                        options=[vein_ext.Choice("GET", "GET"), vein_ext.Choice("POST", "POST")],
                    ),
                    vein_ext.FormField(name="url", title="URL", required=True),
                ],
            )

        @app.submit("form")
        def on_submit(ctx: vein_ext.SubmitContext) -> vein_ext.ActionResult:
            return vein_ext.ActionResult(
                message=f"{ctx.values.get('method')} {ctx.values.get('url')}",
                storage_set={"last": ctx.values.get("url", "")},
            )

        err = io.StringIO()
        rg = json.loads(
            app.handle_line(
                '{"jsonrpc":"2.0","id":1,"method":"open","params":{"command":"grid","prefs":{"env":"prod"},"storage":{"last":"ok"}}}',
                err,
            )
            or ""
        )
        self.assertEqual(rg["result"]["view"], "grid")
        self.assertEqual(rg["result"]["columns"], 4)
        self.assertEqual(rg["result"]["title"], "Cards (prod)")
        self.assertEqual(rg["result"]["items"][0]["title"], "ok")
        self.assertEqual(rg["result"]["storage_set"], [{"key": "seen", "value": "yes"}])
        self.assertEqual(rg["result"]["storage_del"], ["old"])

        rf = json.loads(app.handle_line('{"jsonrpc":"2.0","id":2,"method":"open","params":{"command":"form"}}', err) or "")
        self.assertEqual(rf["result"]["view"], "form")
        self.assertEqual(rf["result"]["fields"][0]["type"], "dropdown")
        self.assertEqual(rf["result"]["fields"][0]["options"][1], {"title": "POST", "value": "POST"})

        rs = json.loads(
            app.handle_line(
                '{"jsonrpc":"2.0","id":3,"method":"submit","params":{"command":"form","values":{"method":"POST","url":"https://example.com"}}}',
                err,
            )
            or ""
        )
        self.assertEqual(rs["result"]["message"], "POST https://example.com")
        self.assertEqual(rs["result"]["storage_set"], [{"key": "last", "value": "https://example.com"}])
        self.assertEqual(err.getvalue(), "")


class BackgroundTests(unittest.TestCase):
    def test_background_tokens_and_menu(self) -> None:
        app = vein_ext.App()

        @app.background("check")
        def check() -> vein_ext.BackgroundResult:
            line = vein_ext.MenuLine("First", "open", "https://example.org/1")
            return vein_ext.BackgroundResult(message=app.tokens.get("hub", "none"), menu_text="1", menu=[line, vein_ext.MenuLine("Words")], storage_set={"seen": "1"})

        err = io.StringIO()
        ask = '{"jsonrpc":"2.0","id":7,"method":"background","params":{"command":"check","tokens":{"hub":"t"}}}'
        said = json.loads(app.handle_line(ask, err) or "")["result"]
        self.assertEqual(said["message"], "t")
        self.assertEqual(said["menu"], {"text": "1", "items": [{"title": "First", "do": "open", "target": "https://example.org/1"}, {"title": "Words"}]})
        self.assertEqual(said["storage_set"], [{"key": "seen", "value": "1"}])
        # A token that was taken away is not remembered.
        again = json.loads(app.handle_line(ask.replace(',"tokens":{"hub":"t"}', ""), err) or "")["result"]
        self.assertEqual(again["message"], "none")
        self.assertNotIn("menu", vein_ext.BackgroundResult(message="x").to_dict())
        self.assertIn("error", json.loads(app.handle_line(ask.replace('"check"', '"other"'), io.StringIO()) or ""))

    def test_a_form_brings_its_name_back(self) -> None:
        app = vein_ext.App()
        app.command("new")(lambda: vein_ext.FormView(fields=[], form="edit:7"))
        app.submit()(lambda ctx: vein_ext.ActionResult(message=ctx.form))
        self.assertEqual(app.handle_request({"method": "open", "params": {"command": "new"}})["form"], "edit:7")
        self.assertEqual(app.handle_request({"method": "submit", "params": {"command": "new", "form": "edit:7"}})["message"], "edit:7")
        self.assertNotIn("form", vein_ext.FormView(fields=[]).to_dict())

    def test_what_was_deleted_is_not_remembered(self) -> None:
        app = vein_ext.App()
        app.command("go")(lambda: None)
        app.handle_request({"method": "open", "params": {"command": "go", "storage": {"a": "1"}, "prefs": {"b": "2"}}})
        self.assertEqual((app.storage, app.prefs), ({"a": "1"}, {"b": "2"}))
        app.handle_request({"method": "open", "params": {"command": "go"}})
        self.assertEqual((app.storage, app.prefs), ({}, {}))

    def test_needed_folder(self) -> None:
        old = os.environ.get("VEIN_NEEDS")
        os.environ["VEIN_NEEDS"] = '{"lib": "/x/lib"}'
        try:
            self.assertEqual(vein_ext.needed_folder("lib"), Path("/x/lib"))
        finally:
            os.environ.pop("VEIN_NEEDS") if old is None else os.environ.update(VEIN_NEEDS=old)


if __name__ == "__main__":
    unittest.main()
