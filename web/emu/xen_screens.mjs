// SPDX-License-Identifier: GPL-3.0-only
// FM-1 Xenosynth: the virtual FM-1 (build/emu/felucca.wasm) in Node, as the page runs it: it boots onto track 1 = XEN
// with the dissonance graph on HOME, the graph follows PRESETS and KNOB 3, and a chord sounds; HOME on HOME steps the
// views (OVERTONES, SCOPE, SPECTRUM, SPECTROGRAM) with 19 BELL playing; HOME page 2's ALT moves the OVERTONES' even
// partials and SKEW bends the SCOPE's sine; page 3 holds DICE. Writes the reference screenshots (240 x 240 PNG, the
// panel's frame buffer) the README and docs/XEN.md show.
//   node web/emu/xen_screens.mjs build/emu/felucca.wasm [OUTDIR]     (OUTDIR: docs/xenosynth/screens)
import fs from "fs";
import path from "path";
import zlib from "zlib";

const wasmPath = process.argv[2] || "build/emu/felucca.wasm", out = process.argv[3] || "docs/xenosynth/screens";
const bytes = fs.readFileSync(wasmPath);
const EN = { SELECT: 0, ALGO: 1, PRESETS: 2, K1: 3, K2: 4, K3: 5, K4: 6 };
let fails = 0;
const check = (what, ok) => { console.log(`xen: ${what.padEnd(76)} ${ok ? "ok" : "FAIL"}`); if (!ok) fails++; };

const { instance } = await WebAssembly.instantiate(bytes, {});
const ex = instance.exports, mem = ex.memory;
ex._initialize();
ex.web_nor_erase();                                           // a first visit: nothing saved in the browser
ex.web_boot();
let peak = 0;
const render = (ms) => {
  const n = Math.round(ms * 44.1);
  for (let k = 0; k < n; k += 128) {
    const m = Math.min(128, n - k);
    ex.web_render(m);
    const l = new Float32Array(mem.buffer, ex.web_out_l(), m), r = new Float32Array(mem.buffer, ex.web_out_r(), m);
    for (let i = 0; i < m; i++) peak = Math.max(peak, Math.abs(l[i]), Math.abs(r[i]));
  }
};
const turn = (role, n) => { for (let i = 0; i < Math.abs(n); i++) { ex.web_enc(role, Math.sign(n)); render(40); } };

// the frame buffer (RGB565, high byte first) as an RGB PNG
const crcTable = new Int32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c; });
const crc32 = (b) => { let c = -1; for (const x of b) c = crcTable[(c ^ x) & 255] ^ (c >>> 8); return (c ^ -1) >>> 0; };
const chunk = (type, data) => {
  const t = Buffer.from(type, "ascii"), len = Buffer.alloc(4), crc = Buffer.alloc(4);
  len.writeUInt32BE(data.length);
  crc.writeUInt32BE(crc32(Buffer.concat([t, data])));
  return Buffer.concat([len, t, data, crc]);
};
function screen() {
  const fb = new Uint8Array(mem.buffer, ex.web_screen(), 240 * 240 * 2).slice();
  const raw = Buffer.alloc(240 * (1 + 240 * 3));
  for (let y = 0; y < 240; y++) {
    raw[y * (1 + 720)] = 0;
    for (let x = 0; x < 240; x++) {
      const i = (y * 240 + x) * 2, v = (fb[i] << 8) | fb[i + 1], o = y * 721 + 1 + x * 3;
      raw[o] = ((v >> 11) & 31) * 255 / 31; raw[o + 1] = ((v >> 5) & 63) * 255 / 63; raw[o + 2] = (v & 31) * 255 / 31;
    }
  }
  return { fb, raw };
}
function png(raw) {
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(240, 0); ihdr.writeUInt32BE(240, 4);
  ihdr[8] = 8; ihdr[9] = 2;                                   // 8 bits, RGB
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", ihdr),
                        chunk("IDAT", zlib.deflateSync(raw, { level: 9 })), chunk("IEND", Buffer.alloc(0))]);
}
fs.mkdirSync(out, { recursive: true });
const shots = {};
const shot = (name) => {
  render(2500);                                               // (the LOADED message gone, the curve done)
  const s = screen();
  fs.writeFileSync(path.join(out, `${name}.png`), png(s.raw));
  shots[name] = s.fb;
  return s.fb;
};
// the graph's rows (the panel: y 76 .. 197) against another screen's: how many pixels differ
const graphDiff = (a, b) => { let n = 0; for (let i = 76 * 480; i < 198 * 480; i++) n += a[i] !== b[i]; return n; };

render(1500);
const home = shot("home_harmonic12");
check("boots onto HOME (the graph's panel drawn)", new Set(home).size > 8 && ex.web_lit_buttons() >> 6 & 1);
turn(EN.PRESETS, 3);                                          // HARMONIC 12 -> STRETCH 12 -> 10 OF 2.10 -> BOHLEN PIERCE
const bp = shot("home_bohlen_pierce");
turn(EN.PRESETS, 1);
const bell = shot("home_19_bell");
check("PRESETS: BOHLEN PIERCE and 19 BELL draw other curves", graphDiff(home, bp) > 500 && graphDiff(bp, bell) > 500);
turn(EN.PRESETS, -4);                                         // back to HARMONIC 12
const again = shot("home_back");
fs.unlinkSync(path.join(out, "home_back.png"));
check("back to HARMONIC 12: the same graph", graphDiff(home, again) === 0);
ex.web_keys(1 << 7);                                          // C E G struck one after another: a cursor each,
render(200);                                                  // its ratio to C at its top, each a row lower
ex.web_keys(1 << 7 | 1 << 11);
render(200);
ex.web_keys(1 << 7 | 1 << 11 | 1 << 14);
render(400);
{
  const s = screen();
  fs.writeFileSync(path.join(out, "home_harmonic12_chord.png"), png(s.raw));
  // the cursors' tops step down: E's (4 steps) from row 1 (y 87), G's (7 steps) from row 2 (y 98); x 8 + d 223 / 12
  const px = (x, y) => (s.fb[(y * 240 + x) * 2] << 8) | s.fb[(y * 240 + x) * 2 + 1];
  const cur = px(8 + 7 * 223 / 12 | 0, 120), e = 8 + 4 * 223 / 12 | 0, g = 8 + 7 * 223 / 12 | 0;
  check("DISSONANCE: C E G struck in turn, the cursors' tops a staircase (the ratio labels)",
        graphDiff(home, s.fb) > 300 && px(e, 88) === cur && px(e, 80) !== cur &&
        px(g, 99) === cur && px(g, 91) !== cur);
}
ex.web_keys(0);
render(300);
turn(EN.K3, 16);                                              // S 2.000 -> 2.095 (+80 cents)
const k3 = shot("home_knob3_stretched");
check("KNOB 3 (S) turned: the graph follows", graphDiff(home, k3) > 500);
peak = 0;
ex.web_keys((1 << 7) | (1 << 11) | (1 << 14));                // C4 E4 G4 (steps 7, 11, 14 from F3)
render(400);
ex.web_keys(0);
render(300);
check(`a chord sounds (peak ${peak.toFixed(3)})`, peak > 0.01);

// HOME pressed on HOME steps the graph's views: DISSONANCE > OVERTONES > SCOPE > SPECTRUM > SPECTROGRAM. 19 BELL (S 2.351): its
// partials stretched, so the SPECTRUM's peaks sit off the harmonic places (the ratio bars above show where XEN put them
// and their ratios to the lowest note held)
const HOME = 6;
const tap = (b) => { ex.web_buttons(1 << b); render(60); ex.web_buttons(0); render(120); };
const now = (name) => { const s = screen(); fs.writeFileSync(path.join(out, `${name}.png`), png(s.raw)); return s.fb; };
// the SPECTRUM's peaks: each column's curve height (its topmost pixel with another below it: not a peak dot, not the
// grid lines) under the ratio bars' rows (y 76 .. 119), then the rises of 8 px or more out of a valley of 8 px or more
const specPeaks = (fb) => {
  const px = (x, y) => (fb[(y * 240 + x) * 2] << 8) | fb[(y * 240 + x) * 2 + 1];
  const bg = px(120, 82), grid = new Set([51, 133, 214]), h = [];
  for (let x = 8; x < 232; x++) {
    let top = 176;
    if (!grid.has(x))
      for (let y = 120; y < 176; y++) if (px(x, y) !== bg && px(x, y + 1) !== bg) { top = y; break; }
    h.push(grid.has(x) && h.length ? h[h.length - 1] : 176 - top);
  }
  let peaks = 0, lo = h[0], hi = -1;
  for (const v of h) {
    if (hi < 0) { lo = Math.min(lo, v); if (v - lo >= 8) { peaks++; hi = v; } }
    else { hi = Math.max(hi, v); if (hi - v >= 8) { hi = -1; lo = v; } }
  }
  return peaks;
};
turn(EN.K3, -16);                                             // S back to 2.000
render(1500);
// OVERTONES (after DISSONANCE): the 16 partials as bars on a log ratio axis, their ratios at the top; with a key held
// the levels fall with DECAY under their starting levels (faint)
tap(HOME);
render(2500);                                                 // (the view's name gone from the header)
const ovt = now("home_overtones_harmonic12");
check("HOME on HOME: OVERTONES of HARMONIC 12 (the graph replaced)", graphDiff(home, ovt) > 500);
turn(EN.SELECT, 1);                                           // HOME 2/3: TILT LOCK ALT SKEW
turn(EN.K3, 20);                                              // ALT +40 %: the gaps short-long (partial 2 at 1.6)
render(2500);
const ovtAlt = now("home_overtones_alt");
turn(EN.K3, -20);
turn(EN.SELECT, 1);                                           // HOME 3/3: DICE
render(2500);
now("home_page3_dice");
turn(EN.SELECT, -2);
render(2500);
check("page 2 KNOB 3 (ALT +40 %): the even partials move, OVERTONES follows; back to 0 as before",
      graphDiff(ovt, ovtAlt) > 100 && graphDiff(ovt, screen().fb) === 0);
turn(EN.PRESETS, 4);                                          // HARMONIC 12 -> 19 BELL
render(2500);
const ovtBell = now("home_overtones_19_bell");
check("PRESETS: 19 BELL's overtones, stretched (other bars, other labels)", graphDiff(ovt, ovtBell) > 300);
ex.web_keys(1 << 7);                                          // a key held 0.25 s: the upper partials decaying
render(250);
const ovtLive = now("home_overtones_19_bell_decay");
ex.web_keys(0);
render(600);
const ovtBack = screen().fb;
check("  a key held: the bars fall (DECAY); let go: the starting levels again",
      graphDiff(ovtBell, ovtLive) > 100 && graphDiff(ovtBell, ovtBack) === 0);
tap(HOME);
const scope = screen().fb;
check("HOME on HOME: the SCOPE (the graph replaced)", graphDiff(bell, scope) > 500);
// SKEW on the SCOPE: ORGAN 31 with TILT 4.00 (the fundamental nearly alone), a key held; SKEW +60 %: the up half short
// and tall, the down half long and shallow
turn(EN.PRESETS, 3);                                          // 19 BELL -> ORGAN 31
turn(EN.SELECT, 1);
turn(EN.K1, 52);                                              // TILT 1.40 -> 4.00
ex.web_keys(1 << 7);
render(600);
const plain = screen().fb;
turn(EN.K4, 30);                                              // SKEW +60 %
render(600);
const skew = now("home_scope_skew");
ex.web_keys(0);
turn(EN.K4, -30);
turn(EN.K1, -52);
turn(EN.SELECT, -1);
turn(EN.PRESETS, -3);                                         // back to 19 BELL
render(1500);
check("page 2 KNOB 4 (SKEW +60 %): the SCOPE's wave changes shape", graphDiff(plain, skew) > 200);
tap(HOME);
ex.web_keys(1 << 7);                                          // key 7 held (7 steps over C4): the partial marks
render(700);
const spec = now("home_spectrum_19_bell");
{
  const peaks = specPeaks(spec);
  check(`SPECTRUM of 19 BELL, a key held: the partials as separate peaks (${peaks})`, graphDiff(scope, spec) > 500 && peaks >= 8);
}
ex.web_keys(1 << 7 | 1 << 13);                                // a chord struck a key after another: 6 and 11 steps up
render(250);
ex.web_keys(1 << 7 | 1 << 13 | 1 << 18);
render(450);
const chord = now("home_spectrum_19_bell_chord");
{   // the ratio bars' rows (y 76 .. 119, 11 px each): a staircase, the bars of a note from its row down, the first on
    // top; a bar: a 1 px line through its row's first 5 px with nothing beside it
  const px = (fb, x, y) => (fb[(y * 240 + x) * 2] << 8) | fb[(y * 240 + x) * 2 + 1];
  const bg = px(chord, 120, 82);
  const bars = (fb, y) => {
    let n = 0;
    for (let x = 9; x < 231; x++) {
      let line = true;
      for (let d = 0; d < 5 && line; d++)
        line = px(fb, x, y + d) !== bg && px(fb, x - 1, y + d) === bg && px(fb, x + 1, y + d) === bg;
      n += line;
    }
    return n;
  };
  const lit = [76, 87, 98].map((y) => bars(chord, y)), one = [76, 87, 98].map((y) => bars(spec, y));
  check(`  3 notes struck in turn: a row of bars more for each (${lit.join(" ")}; 1 note: ${one.join(" ")})`,
        lit[0] >= 10 && lit[1] >= one[1] + 8 && lit[2] >= one[2] + 8);
}
ex.web_keys(0);
render(400);
tap(HOME);                                                    // SPECTROGRAM: an arpeggio, key 7 and 6, 11, 19 steps up
for (const k of [7, 13, 18, 26, 18, 13]) { ex.web_keys(1 << k); render(330); ex.web_keys(0); render(40); }
ex.web_keys(1 << 7);                                          // .. and the chord, struck one after another
render(200);
ex.web_keys(1 << 7 | 1 << 13);
render(200);
ex.web_keys(1 << 7 | 1 << 13 | 1 << 18);
render(400);
const sgram = now("home_spectrogram_19_bell");
ex.web_keys(0);
{
  let rowsLit = 0;
  const bg = (sgram[(178 * 240 + 120) * 2] << 8) | sgram[(178 * 240 + 120) * 2 + 1];
  for (let y = 82; y < 176; y += 2) {
    let lit = false;
    for (let x = 8; x < 232 && !lit; x++) { const i = (y * 240 + x) * 2; lit = ((sgram[i] << 8) | sgram[i + 1]) !== bg && x !== 51 && x !== 133 && x !== 214; }
    rowsLit += lit;
  }
  check(`SPECTROGRAM: the waterfall fills in (${rowsLit} of 47 rows lit)`, graphDiff(spec, sgram) > 500 && rowsLit >= 30);
}
tap(HOME);
render(300);
const back = screen().fb;
check("HOME again: DISSONANCE (19 BELL's graph back)", graphDiff(bell, back) < 400);
console.log(fails ? `xen: ${fails} FAILED` : `xen: all ok (screens in ${out})`);
process.exit(fails ? 1 : 0);
