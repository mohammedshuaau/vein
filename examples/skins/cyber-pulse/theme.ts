/**
 * Dynamic Vein theme (TypeScript, zero dependencies, runs directly on Node 22.18+).
 * Rotates electric neon accents based on VEIN_HOUR and adapts cleanly to dark/light mode.
 */
import process from "node:process";

const hour = Number.parseInt(process.env.VEIN_HOUR ?? "0", 10) || 0;
const accents = ["#22D3EE", "#FF2E97", "#A3E635", "#FACC15", "#C084FC", "#FB7185"];
const lightAccents = ["#0891B2", "#DB2777", "#4D7C0F", "#CA8A04", "#7C3AED", "#E11D48"];
const idx = ((hour % accents.length) + accents.length) % accents.length;
const accent = accents[idx];
const lightAccent = lightAccents[idx];

const skin = {
  name: "Cyber Pulse",
  author: "Vein",
  glass: "none",
  layout: "grid",
  bar_position: "bottom",
  corners: "sharp",
  font: "mono",
  tile_style: "pills",
  footer: "minimal",
  gradient_angle: "horizontal",
  prompt: "⚡ ",
  accent_bar: true,
  border_w: 2.0,
  row_gap: 6,
  lines: true,
  width: 760,
  radius: 0,
  pick_radius: 0,
  dark: {
    solid: "#0B0F1A",
    solid_low: "#120B24",
    accent,
    pick: `${accent}24`,
    rim: `${accent}66`,
    line: `${accent}26`,
    chip: `${accent}22`,
  },
  light: {
    solid: "#F5F8FF",
    solid_low: "#EEF2FF",
    accent: lightAccent,
    pick: `${lightAccent}22`,
    rim: `${lightAccent}66`,
    line: `${lightAccent}24`,
    chip: `${lightAccent}20`,
  },
};

process.stdout.write(`${JSON.stringify(skin)}\n`);
