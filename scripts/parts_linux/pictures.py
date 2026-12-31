"""The pictures of apps. Part of scripts/test-parts-linux.py."""
import os
import random
import time

from desk import Probe, check, home, like, png


def pictures() -> None:
    data = home / "icons-data"
    themes = data / "icons"
    red, green, blue, white = (200, 0, 0, 255), (0, 200, 0, 255), (0, 0, 200, 128), (255, 255, 255, 255)

    def icon(theme: str, folder: str, name: str, body: bytes) -> None:
        at = themes / theme / folder
        at.mkdir(parents=True, exist_ok=True)
        (at / name).write_bytes(body)

    def theme(name: str, inherits: str, folders: dict[str, str]) -> None:
        (themes / name).mkdir(parents=True, exist_ok=True)
        (themes / name / "index.theme").write_text(f"[Icon Theme]\nName={name}\n{inherits}\nDirectories={','.join(folders)}\n\n" + "".join(f"[{k}]\n{v}\n\n" for k, v in folders.items()))

    svg = b'<svg xmlns="http://www.w3.org/2000/svg" width="10" height="20"><rect width="10" height="20" fill="#00c800" fill-opacity="0.5"/></svg>'
    theme("Mine", "Inherits=Parent,hicolor", {"32x32/apps": "Size=32\nType=Fixed", "64x64/apps": "Size=64\nType=Fixed", "../../outside": "Size=64"})
    theme("Parent", "Inherits=Mine", {"scalable/apps": "Size=48\nMinSize=8\nMaxSize=512\nType=Scalable"})
    theme("hicolor", "", {f"{s}x{s}/apps": f"Size={s}\nType=Threshold" for s in (16, 48, 128, 256)} | {"32x32@2/apps": "Size=32\nScale=2\nType=Fixed"})
    icon("Mine", "32x32/apps", "orchid.png", png(32, 32, red))
    icon("Mine", "64x64/apps", "orchid.png", png(64, 64, green))
    icon("Parent", "scalable/apps", "drawn.svg", svg)
    icon("hicolor", "16x16/apps", "small.png", png(16, 16, red))
    for size, colour in ((48, red), (128, green), (256, white)):
        icon("hicolor", f"{size}x{size}/apps", "many.png", png(size, size, colour))
    icon("hicolor", "32x32@2/apps", "twice.png", png(64, 64, green))
    icon("hicolor", "128x128/apps", "org.example.App.png", png(128, 128, green))
    (data / "outside").mkdir()
    (data / "outside/away.png").write_bytes(png(64, 64, red))
    (home / "wide.png").write_bytes(png(300, 100, blue))
    tools = home / "theme-tools"
    tools.mkdir()
    (tools / "gsettings").write_text("#!/bin/sh\n[ \"$2 $3\" = 'org.gnome.desktop.interface icon-theme' ] && echo \"'Mine'\"\n")
    (tools / "gsettings").chmod(0o755)
    env = {"XDG_DATA_HOME": str(data), "XDG_DATA_DIRS": str(home / "none"), "PATH": f"{tools}:{os.environ['PATH']}", "XDG_CURRENT_DESKTOP": "GNOME"}
    v = Probe(**env)

    def app(name: str, before: str = "") -> str:
        file = home / "app.desktop"
        file.write_text(f"{before}[Desktop Action New]\nIcon=wrong\n[Desktop Entry]\nName=X\nIcon[de]=falsch\nIcon = {name} \n")
        return str(file)

    for what, name, side, wanted in [
        ("the user's theme comes first", "orchid", 64, "64 64 00c800ff ff"), ("a small one is taken for a small place", "orchid", 24, "24 24 c80000ff ff"),
        ("the next larger one is made smaller", "orchid", 48, "48 48 00c800ff ff"), ("none is made larger", "orchid", 200, "64 64 00c800ff ff"),
        ("a theme that it builds on, drawn from lines", "drawn", 64, "32 64 00c80080 80"), ("hicolor is the last", "many", 100, "100 100 00c800ff ff"),
        ("exactly the size that is there", "many", 48, "48 48 c80000ff ff"), ("a small one is better than none", "small", 64, "16 16 c80000ff ff"),
        ("a folder for sharp displays", "twice", 64, "64 64 00c800ff ff"), ("a name with an ending", "orchid.png", 64, "64 64 00c800ff ff"),
        ("a name with points", "org.example.App", 128, "128 128 00c800ff ff"), ("a full path", str(home / "wide.png"), 60, "60 20 0000c880 80"),
        ("a name that nobody has", "nobody", 64, "0"), ("a name that leads away", "../../../wide", 64, "0"), ("a folder that leads out of the theme", "away", 64, "0")]:
        said = v.ask("picture", app(name), side)
        check(f"picture: {what}", like(said, wanted), said)
    check("picture: a file is its own", like(v.ask("picture", home / "wide.png", 30), "30 10 0000c880 80"))
    face, box = v.ask("picture", "emoji:\U0001F600", 32), v.ask("picture", "emoji:x", 32)
    # Without the font of the desktop, or without Pango, there is none.
    check("picture: an emoji in colour, and a letter is none", (face == "0" or face.startswith("32 32 ")) and box == "0", (face, box))
    check("picture: many emoji", all(v.ask("picture", f"emoji:{e}", 24) for e in ("\u2764\ufe0f", "\U0001F468\u200d\U0001F469\u200d\U0001F467", "\U0001F1F2\U0001F1FB", "")))
    check("picture: too little room", v.ask("picture", home / "wide.png", 30, 1199) == "0" and v.ask("picture", home / "wide.png", 30, 1200) != "0")
    began = time.time()
    for _ in range(200):
        v.ask("picture", app("many"), 64)
    print(f"     200 pictures of apps from this theme took {(time.time() - began) * 1000:.0f} ms", flush=True)

    # Everything that is broken: cut, with wrong bytes, with sizes that lie, and things that are no files.
    dice, bad = random.Random(5), home / "bad"
    bad.mkdir()
    fine = {"p.png": png(40, 40, blue), "s.svg": svg, "a.desktop": (home / "app.desktop").read_bytes()}
    answers = 0
    for i in range(1500):
        name = list(fine)[i % 3]
        body = bytearray(fine[name])
        for _ in range(dice.randint(1, 8)):
            body[dice.randrange(len(body))] = dice.randrange(256)
        (bad / name).write_bytes(bytes(body[: dice.randint(0, len(body))] if i % 2 else body))
        answers += v.ask("picture", bad / name, 32) != "0"
    huge = bytearray(png(4, 4, red))
    huge[16:24] = b"\x7f\xff\xff\xff\x7f\xff\xff\xff"
    (bad / "huge.png").write_bytes(huge)
    (bad / "wide.svg").write_bytes(b'<svg xmlns="http://www.w3.org/2000/svg" width="1e9" height="1"/>')
    (bad / "nan.svg").write_bytes(b'<svg xmlns="http://www.w3.org/2000/svg" width="0" height="0"/>')
    (bad / "outside.svg").write_bytes(('<svg xmlns="http://www.w3.org/2000/svg" '
                                      f'xmlns:xlink="http://www.w3.org/1999/xlink" width="9" height="9"><image width="9" height="9" xlink:href="file://{home}/wide.png"/></svg>').encode())
    os.mkfifo(bad / "pipe.png")
    os.mkfifo(bad / "pipe.desktop")
    said = [v.ask("picture", p, 32) for p in [bad / "huge.png", bad / "wide.svg", bad / "nan.svg", bad / "pipe.png", bad / "pipe.desktop", bad, "/dev/zero.png", "wide.png", ""]]
    check(f"picture: 1500 broken files do no harm, {answers} of them could still be drawn", v.run.poll() is None)
    check("picture: lies about sizes, pipes and folders give none", said == ["0"] * 9, said)
    check("picture: a drawing cannot fetch other files", v.ask("picture", bad / "outside.svg", 9) == "9 9 00000000 00", v.ask("picture", bad / "outside.svg", 9))
    v.end()
    (home / "kde").mkdir()
    (home / "kde/kdeglobals").write_text("[General]\nTheme=no\n[Icons]\nTheme=Parent\n")
    v = Probe(**env | {"XDG_CURRENT_DESKTOP": "KDE", "XDG_CONFIG_HOME": str(home / "kde")})
    check("picture: the theme of KDE", like(v.ask("picture", app("drawn"), 20), "10 20 00c80080 80") and v.ask("picture", app("orchid"), 32) == "32 32 c80000ff ff")
    v.end()
