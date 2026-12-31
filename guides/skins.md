# Making a skin

A skin is one small JSON file. You write only what should be different, and Vein takes the rest from its default look. No code needed.

## Your first skin

1. In Vein, search for **Open Skins Folder**. It is here:
   - Mac: `~/Library/Application Support/Vein/skins/`
   - Windows: `%LOCALAPPDATA%\Vein\skins\`
   - Linux: `~/.local/share/vein/skins/`
2. Save this there as `ocean.json`:

```json
{
  "name": "Ocean",
  "author": "You",
  "description": "Calm and blue",
  "radius": 22,
  "dark": {
    "solid": "#10233AF7",
    "solid_low": "#0A1728F7",
    "accent": "#38BDF8",
    "pick": "#38BDF826"
  },
  "light": {
    "solid": "#F3FAFFFA",
    "solid_low": "#E2F2FDFA",
    "accent": "#0369A1",
    "pick": "#0369A120"
  }
}
```

3. Type `skin:` in Vein and move to **Ocean**. Vein wears it right away. Return keeps it, Escape takes it off

To change it later, press Cmd-K (Ctrl-K on Windows and Linux) on your skin and edit it. There are more to start from in [`examples/skins`](../examples/skins).

## Colours

Give them for `dark` and for `light`, as `#RRGGBB`, or `#RRGGBBAA` with transparency. A colour that cannot be read shows up in bright pink, so you notice.

| Name | Colours |
|---|---|
| `solid`, `solid_low` | The background, from top to bottom |
| `fill` | A tint over the glass on a Mac |
| `text`, `soft`, `faint` | Titles, details, and hints |
| `accent` | The cursor, highlights and switches |
| `pick`, `hover` | The selected line, and the one under the pointer |
| `chip` | Keys and small labels |
| `rim`, `line` | The edge of the window, and thin lines |

## Shape

| Name | Default | You can write |
|---|---|---|
| `layout` | `"list"` | `"list"`, `"grid"`, `"floating"`, `"compact"` |
| `bar_position` | `"top"` | `"top"`, `"bottom"` |
| `glass` | `"regular"` | `"regular"`, `"clear"`, `"none"` |
| `corners` | `"rounded"` | `"rounded"`, `"squircle"`, `"sharp"`, `"pill"` |
| `font` | `"sans"` | `"sans"`, `"mono"` |
| `tile_style` | `"cards"` | `"cards"`, `"pills"`, `"hidden"` |
| `footer` | `"full"` | `"full"`, `"minimal"`, `"hidden"` |
| `prompt` | none | Up to 12 characters in place of the search icon, such as `"> "` |
| `icons` | `true` | `false` hides the icons beside results |
| `accent_bar` | `false` | `true` draws a stripe beside the selected line |
| `kinds` | `false` | `true` says on the right what each result is |
| `lines` | `false` | `true` draws thin lines between the parts |
| `bar_first` | `false` | `true` opens as a search bar that grows |
| `fit` | `true` | `false` keeps the window at its full height |
| `gradient_angle` | `"vertical"` | `"vertical"`, `"horizontal"`, for skins without glass |

## Sizes

| Name | Default | |
|---|---|---|
| `width` | `680` | Of the window |
| `list` | `376` | The most height that results take |
| `head`, `row`, `foot` | `60`, `48`, `44` | Heights of the search field, a result, and the footer |
| `radius`, `pick_radius` | `30`, `16` | Corners of the window, and of the selected line |
| `query`, `title`, `icon` | `22`, `14.5`, `32` | Sizes of what you type, titles, and icons |
| `border_w` | `1` | The edge, from 0 to 6 |
| `row_gap` | `0` | Space between results, from 0 to 16 |

Sizes that would make Vein unusable are brought back into a sensible range.

## A skin that changes by itself

A skin can also be a program, for example one that follows the time of day. Make a folder in `skins/` with a `theme.json`:

```json
{
  "name": "Time of Day",
  "author": "You",
  "version": "1.0.0",
  "protocol": 1,
  "description": "Shifts its colours through the day",
  "run": ["python3", "theme.py"],
  "preview": { "glass": "none", "dark": { "accent": "#F59E0B" } }
}
```

The program prints one skin as JSON. It can read `VEIN_DARK`, `VEIN_HOUR`, `VEIN_MINUTE` and `VEIN_OS`, and has two seconds. Vein asks before it runs, and again when its files change. The [whole example](../examples/skins/time-of-day) is ready to copy.

## Before you share it

- Look at it in dark **and** light, and with a long list
- Check that `soft` and `faint` text is easy to read on your background
- Do not use the name of a built-in skin: Liquid, Classic, Terminal, Brutalist, Bottom Deck or Arcade
- Let Vein check the file:

```sh
build/vein --check-skin path/to/ocean.json
```
