// Line icons for the device, as 8-bit alpha masks that LVGL tints with the image recolor colour.
//   node icons.mjs   -> ../app/assets/icons/icons_data.c + icons_data.h
//
// Sources, in order: the Field Kit icons from Figma (tools/icons/*.svg, white on transparent),
// then Lucide (the same family, read from the web app's lucide-react). Every app task-icon key
// (src/utils/taskIcon.tsx ICON_OPTIONS) maps to one of them, so any task the parent picks has a
// picture on the device.
import { Resvg } from '@resvg/resvg-js';
import path from 'path';
import fs from 'fs';
import { fileURLToPath } from 'url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, '../..');
const FK = path.join(HERE, 'icons');
const LUCIDE = path.join(ROOT, 'node_modules/lucide-react/dist/esm/icons');
const OUT = path.resolve(HERE, '../app/assets/icons');
const SIZES = [12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 48, 72];   // 36: the row icons (Schedule row, Chore row); 72: the younger child's picture rows

// Device icon name -> Lucide icon, for the ones the Figma kit doesn't draw.
const FROM_LUCIDE = {
  'star-line': 'star', list: 'list', volume: 'volume-2', sandwich: 'sandwich', cookie: 'cookie',
  water: 'glass-water', soap: 'hand', toilet: 'toilet', bath: 'bath', shower: 'shower-head', shoes: 'footprints',
  school: 'school', bus: 'bus', car: 'car', palette: 'palette', dumbbell: 'dumbbell', swim: 'waves', bike: 'bike',
  yoga: 'flower-2', game: 'gamepad-2', tablet: 'tablet', tv: 'tv', friends: 'users', broom: 'brush',
  laundry: 'washing-machine', trash: 'trash-2', plant: 'sprout', dog: 'dog', cat: 'cat', shopping: 'shopping-cart',
  medicine: 'pill', heart: 'heart', sparkles: 'sparkles', leaf: 'leaf', egg: 'egg-fried', home: 'house',
  close: 'x', chevron: 'chevron-right', bell: 'bell', zap: 'zap',
  ribbon: 'ribbon', snowflake: 'snowflake', glasses: 'glasses', 'circle-dot': 'circle-dot', wind: 'wind',
  medal: 'medal', shield: 'shield',
  // the new screens (Figma 609:2719 rows 01, 07, 08, 10)
  hand: 'hand', cloudmoon: 'cloud-moon', battery: 'battery-low', charging: 'battery-charging', link: 'link',
  // the motion games (Playtime page 2) and the Biscuit says cues
  move: 'move', megaphone: 'megaphone', layers: 'layers', 'chevron-left': 'chevron-left',
  'arrow-up': 'arrow-up', 'arrow-down': 'arrow-down', 'arrow-left': 'arrow-left', 'arrow-right': 'arrow-right',
  vibrate: 'vibrate', pointer: 'pointer',
  // the younger child's screens (Figma 1460:9008): a room to tidy is the sofa (the house means Chores)
  sofa: 'sofa',
};

// Iconly Pro (Light) icons, copied from the downloads in assets/icons into tools/icons/iconly/<device name>.svg.
// They replace the kit's and Lucide's drawing of the same name; the rest stay until Iconly has a match.
const ICONLY = path.join(FK, 'iconly');
// The reward icons (pages.c reward_icon) sit on the shelves at 64 and fill the big reward screens at 100 and 120.
const BIG = new Set(['gift', 'book', 'game', 'cookie', 'brick', 'friends', 'moon', 'kite', 'film', 'icecream', 'music']);
// The younger child's step circle draws a step's picture at 104 (Figma 105): the pictures mytoki.c's
// step_picture gives, and the task icons a step falls back to most.
const STEP = new Set(['toothbrush', 'toilet', 'soap', 'bath', 'shower', 'shoes', 'shirt', 'backpack', 'sandwich', 'apple',
  'water', 'book', 'bed', 'ball', 'meal', 'brick', 'sparkles', 'moon', 'check', 'star-line', 'house', 'sofa', 'pencil', 'music',
  'pants', 'sock']);
// The younger child's middle sizes: the shop's pictures and the worm's play at 56, the games at 64.
const MID = new Set(['gift', 'book', 'game', 'cookie', 'brick', 'friends', 'kite', 'film', 'icecream', 'music', 'pencil', 'tree',
  'puzzle', 'star-line', 'play', 'bed', 'game-bath', 'game-carrot', 'game-bubbles', 'game-roll', 'retry', 'go']);

// App task-icon keys (taskIcon.tsx ICON_OPTIONS) and the other names plans may use -> device icon.
const ALIASES = {
  sunrise: 'sun', bed: 'bed', moon: 'moon', clock: 'clock', coffee: 'meal', sandwich: 'sandwich', utensils: 'meal',
  cookie: 'cookie', apple: 'apple', carrot: 'carrot', droplet: 'water', smile: 'toothbrush', teeth: 'toothbrush',
  soap: 'soap', toilet: 'toilet', bath: 'bath', shower: 'shower', shirt: 'shirt', shoes: 'shoes', school: 'school',
  backpack: 'backpack', bus: 'bus', car: 'car', pencil: 'pencil', book: 'book', music: 'music', palette: 'palette',
  dumbbell: 'dumbbell', ball: 'ball', swim: 'swim', bike: 'bike', outside: 'tree', yoga: 'yoga', toys: 'brick',
  game: 'game', tablet: 'tablet', tv: 'tv', friends: 'friends', clean: 'house', dishes: 'droplets', laundry: 'laundry',
  trash: 'trash', plant: 'plant', pet: 'dog', cat: 'cat', shopping: 'shopping', medicine: 'medicine', heart: 'heart',
  sparkles: 'sparkles', free: 'kite', star: 'star-line', fish: 'fish', meal: 'meal', lego: 'brick', draw: 'pencil',
  read: 'book', dance: 'music', puzzle: 'puzzle', icecream: 'icecream', film: 'film', movie: 'film', gift: 'gift',
};

function lucideSvg(name) {
  const src = fs.readFileSync(path.join(LUCIDE, name + '.js'), 'utf8');
  const m = src.match(/createLucideIcon\("[^"]*", (\[[\s\S]*?\])\);/);
  if (!m) throw new Error('cannot read lucide ' + name);
  const nodes = Function('return ' + m[1])();
  const body = nodes.map(([tag, attrs]) => `<${tag} ${Object.entries(attrs).filter(([k]) => k !== 'key')
    .map(([k, v]) => `${k}="${v}"`).join(' ')}/>`).join('');
  return `<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${body}</svg>`;
}

const icons = new Map();
// The kit's star is filled (ratings); task icons use the outline "star-line".
// (some of the kit's files were exported in a dimmed state, stroke-opacity 0.35: music and tree came
// out faint on the wheel. An icon is always drawn solid; the app sets how bright it is.)
for (const f of fs.readdirSync(FK).filter(f => f.endsWith('.svg')))
  icons.set(f === 'star.svg' ? 'star-fill' : f.slice(0, -4), fs.readFileSync(path.join(FK, f), 'utf8').replace(/\s(stroke-|fill-)?opacity="[^"]*"/g, ''));
for (const [name, lucide] of Object.entries(FROM_LUCIDE)) if (!icons.has(name)) icons.set(name, lucideSvg(lucide));
// Iconly draws in black; only the alpha is kept, but white keeps them like the kit's.
for (const f of fs.readdirSync(ICONLY).filter(f => f.endsWith('.svg')))
  icons.set(f.slice(0, -4), fs.readFileSync(path.join(ICONLY, f), 'utf8').replace(/"black"/g, '"#FFFFFF"'));
for (const [k, v] of Object.entries(ALIASES)) if (!icons.has(v)) throw new Error(`alias ${k} -> missing icon ${v}`);

const cname = (n) => n.replace(/[^a-z0-9]/g, '_');
let c = `/* Generated by device/tools/icons.mjs. Do not edit. */\n#include "icons_data.h"\n\n`;
const table = [];
let bytes = 0;
for (const [name, svg] of [...icons].sort()) {
  const sizes = new Set(SIZES);
  if (BIG.has(name)) [64, 100, 120].forEach(z => sizes.add(z));
  if (STEP.has(name)) sizes.add(104);
  if (MID.has(name)) [56, 64].forEach(z => sizes.add(z));
  for (const size of [...sizes].sort((a, b) => a - b)) {
    const png = new Resvg(svg, { fitTo: { mode: 'width', value: size }, background: 'rgba(0,0,0,0)', font: { loadSystemFonts: false } }).render();
    const { width: w, height: h, pixels } = png;
    const a = new Uint8Array(w * h);
    for (let i = 0; i < w * h; i++) a[i] = pixels[i * 4 + 3];
    const id = `ic_${cname(name)}_${size}`;
    c += `static const uint8_t ${id}_map[${w * h}] = {${Array.from(a, (v, i) => (i % 32 ? '' : '\n    ') + v).join(',')}\n};\n`;
    c += `static const lv_image_dsc_t ${id} = { .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = ${w}, .h = ${h}, .stride = ${w} }, .data_size = ${w * h}, .data = ${id}_map };\n\n`;
    table.push(`    { "${name}", ${size}, &${id} },`);
    bytes += w * h;
  }
}
c += `const icon_entry_t icon_table[] = {\n${table.join('\n')}\n};\nconst int icon_table_count = ${table.length};\n\n`;
c += `const icon_alias_t icon_aliases[] = {\n${Object.entries(ALIASES).map(([k, v]) => `    { "${k}", "${v}" },`).join('\n')}\n};\nconst int icon_alias_count = ${Object.keys(ALIASES).length};\n`;
const h = `/* Generated by device/tools/icons.mjs. Do not edit. */
#pragma once
#include "lvgl.h"

typedef struct { const char *name; uint8_t size; const lv_image_dsc_t *img; } icon_entry_t;
typedef struct { const char *key; const char *name; } icon_alias_t;
extern const icon_entry_t icon_table[];
extern const int icon_table_count;
extern const icon_alias_t icon_aliases[];
extern const int icon_alias_count;
`;
fs.mkdirSync(OUT, { recursive: true });
fs.writeFileSync(path.join(OUT, 'icons_data.c'), c);
fs.writeFileSync(path.join(OUT, 'icons_data.h'), h);
console.log(`${icons.size} icons x ${SIZES.length} sizes, ${(bytes / 1024).toFixed(0)} KB of masks`);
