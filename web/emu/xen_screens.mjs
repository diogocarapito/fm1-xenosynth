// SPDX-License-Identifier: GPL-3.0-only
// FM-1 Xenosynth: the virtual FM-1 (build/emu/felucca.wasm) in Node, as the page runs it: it boots onto track 1 = XEN
// with the dissonance graph on HOME, the graph follows PRESETS and KNOB 3, and a chord sounds. Writes the reference
// screenshots (240 x 240 PNG, the panel's frame buffer) the README and docs/XEN.md show.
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
turn(EN.K3, 16);                                              // S 2.000 -> 2.095 (+80 cents)
const k3 = shot("home_knob3_stretched");
check("KNOB 3 (S) turned: the graph follows", graphDiff(home, k3) > 500);
peak = 0;
ex.web_keys((1 << 7) | (1 << 11) | (1 << 14));                // C4 E4 G4 (steps 7, 11, 14 from F3)
render(400);
ex.web_keys(0);
render(300);
check(`a chord sounds (peak ${peak.toFixed(3)})`, peak > 0.01);
console.log(fails ? `xen: ${fails} FAILED` : `xen: all ok (screens in ${out})`);
process.exit(fails ? 1 : 0);
