/* essais_woff2.mjs POLICE.ttf SORTIE.h : une police WOFF 2 pour tests/coeur, faite d'une police TrueType (celle des lettres lissées), avec les
   tables glyf, loca et hmtx transformées ; et un texte Brotli qui emploie le dictionnaire du format. */
import zlib from "node:zlib";
import { readFileSync, writeFileSync } from "node:fs";
const [entree, sortie] = process.argv.slice(2), d = readFileSync(entree), T = {}, nb = d.readUInt16BE(4);
for (let k = 0; k < nb; k++) { const e = 12 + 16 * k; T[d.toString("latin1", e, e + 4)] = d.subarray(d.readUInt32BE(e + 8), d.readUInt32BE(e + 8) + d.readUInt32BE(e + 12)); }
const u16 = (v) => [v >> 8 & 255, v & 255], u32 = (v) => [...u16(v >>> 16), ...u16(v & 65535)];
const court = (v) => (v < 253 ? [v] : v < 506 ? [255, v - 253] : v < 762 ? [254, v - 506] : [253, ...u16(v)]);
const b128 = (v) => { const r = [v & 127]; while ((v >>= 7)) r.unshift(v & 127 | 128); return r; };
const n = T.maxp.readUInt16BE(4), long = T.head.readUInt16BE(50), ou = (g) => (long ? T.loca.readUInt32BE(4 * g) : 2 * T.loca.readUInt16BE(2 * g));
const F = { contours: [], points: [], drapeaux: [], glyphes: [], composes: [], boites: [], instructions: [] }, bits = new Uint8Array(4 * ((n + 31) >> 5));
function triplet(dx, dy, sur) {
  const s = sur ? 0 : 128, x = Math.abs(dx), y = Math.abs(dy), sx = dx < 0 ? 0 : 1, sy = dy < 0 ? 0 : 1, sxy = sx + 2 * sy;
  if (!dx && y < 1280) return [[s + ((y & 0xf00) >> 7) + sy], [y & 255]];
  if (!dy && x < 1280) return [[s + 10 + ((x & 0xf00) >> 7) + sx], [x & 255]];
  if (x < 65 && y < 65) return [[s + 20 + ((x - 1) & 0x30) + (((y - 1) & 0x30) >> 2) + sxy], [((x - 1) & 15) << 4 | (y - 1) & 15]];
  if (x < 769 && y < 769) return [[s + 84 + 12 * (((x - 1) & 0x300) >> 8) + (((y - 1) & 0x300) >> 6) + sxy], [(x - 1) & 255, (y - 1) & 255]];
  if (x < 4096 && y < 4096) return [[s + 120 + sxy], [x >> 4, (x & 15) << 4 | y >> 8, y & 255]];
  return [[s + 124 + sxy], [...u16(x), ...u16(y)]];
}
for (let g = 0; g < n; g++) {
  const o = T.glyf.subarray(ou(g), ou(g + 1));
  if (!o.length) { F.contours.push(0, 0); continue; }
  const nc = o.readInt16BE(0);
  F.contours.push(...u16(nc & 65535));
  if (nc < 0) {
    let p = 10, f;
    do { f = o.readUInt16BE(p); const t = 4 + (f & 1 ? 4 : 2) + (f & 8 ? 2 : f & 64 ? 4 : f & 128 ? 8 : 0); F.composes.push(...o.subarray(p, p + t)); p += t; } while (f & 32);
    if (f & 256) F.glyphes.push(...court(0));
    bits[g >> 3] |= 128 >> (g & 7); F.boites.push(...o.subarray(2, 10));
    continue;
  }
  const fins = []; let p = 10, avant = -1;
  for (let k = 0; k < nc; k++, p += 2) { fins.push(o.readUInt16BE(p)); F.points.push(...court(fins[k] - avant)); avant = fins[k]; }
  p += 2 + o.readUInt16BE(p);
  const np = fins[nc - 1] + 1, fl = [], X = [], Y = [];
  while (fl.length < np) { const f = o[p++]; let r = f & 8 ? o[p++] : 0; fl.push(f); while (r--) fl.push(f); }
  for (const [A, c, m] of [[X, 2, 16], [Y, 4, 32]]) for (const f of fl) { if (f & c) A.push(f & m ? o[p] : -o[p]), p++; else if (f & m) A.push(0); else A.push(o.readInt16BE(p)), p += 2; }
  let x = 0, y = 0; const bo = [1e9, 1e9, -1e9, -1e9];
  for (let k = 0; k < np; k++) { const [f, q] = triplet(X[k], Y[k], fl[k] & 1); F.drapeaux.push(...f); F.glyphes.push(...q); x += X[k]; y += Y[k]; bo[0] = Math.min(bo[0], x); bo[1] = Math.min(bo[1], y); bo[2] = Math.max(bo[2], x); bo[3] = Math.max(bo[3], y); }
  F.glyphes.push(...court(0));
  if ([0, 1, 2, 3].some((k) => o.readInt16BE(2 + 2 * k) !== bo[k])) bits[g >> 3] |= 128 >> (g & 7), F.boites.push(...o.subarray(2, 10));
}
const S = [F.contours, F.points, F.drapeaux, F.glyphes, F.composes, [...bits, ...F.boites], F.instructions];
const glyf = Buffer.from([0, 0, 0, 0, ...u16(n), ...u16(long), ...S.flatMap((s) => u32(s.length)), ...S.flat()]);
const nh = T.hhea.readUInt16BE(34), hmtx = Buffer.from([3, ...Array.from({ length: nh }, (_, k) => [...T.hmtx.subarray(4 * k, 4 * k + 2)]).flat()]);
const noms = ["cmap", "head", "hhea", "hmtx", "maxp", "name", "OS/2", "post", "cvt ", "fpgm", "glyf", "loca", "prep", "CFF ", "VORG", "EBDT", "EBLC", "gasp", "hdmx", "kern"];
const rep = [], corps = [];
for (const t of ["cmap", "glyf", "loca", "head", "hhea", "hmtx", "kern", "maxp"].filter((t) => T[t])) {
  const c = t === "glyf" ? glyf : t === "loca" ? Buffer.alloc(0) : t === "hmtx" ? hmtx : T[t];
  rep.push(noms.indexOf(t) | (t === "hmtx" ? 64 : 0), ...b128(T[t].length), ...(c === T[t] ? [] : b128(c.length)));
  corps.push(c);
}
const comprime = zlib.brotliCompressSync(Buffer.concat(corps), { params: { [zlib.constants.BROTLI_PARAM_MODE]: 2 } });
const w = Buffer.concat([Buffer.from([...Buffer.from("wOF2"), 0, 1, 0, 0, ...u32(48 + rep.length + comprime.length), ...u16(corps.length), 0, 0, ...u32(d.length), ...u32(comprime.length), ...Array(24).fill(0), ...rep]), comprime]);
const clair = "Le navigateur : information, development and other time of the Government. This is not available";
const texte = zlib.brotliCompressSync(Buffer.from(clair));
const c = (nom, b) => `static const unsigned char ${nom}[${b.length}] = {\n${[...b].map((v, k) => (k % 32 ? "" : "    ") + v + (k + 1 < b.length ? "," : "") + (k % 32 === 31 ? "\n" : "")).join("")}\n};\n`;
writeFileSync(sortie, `/* woff2_essais.h : fait par outils/essais_woff2.mjs. */\n${c("police_woff2", w)}static const char texte_clair[] = ${JSON.stringify(clair)};\n${c("texte_brotli", texte)}`);
console.log(`${d.length} octets, ${w.length} en WOFF 2, glyf ${T.glyf.length} -> ${glyf.length}`);
