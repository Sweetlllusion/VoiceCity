'use strict';
// A QR code for a short text (the phone page's link): byte mode, error correction level M (15% of the code may be
// unreadable), versions 1 to 10, so up to 213 bytes. Plain Node, no packages; the page draws the rows on a canvas.
//
//   encode('https://pc.example.ts.net:8444/') -> { version, mask, size, rows: ['1111111010...', ...] }  ('1' dark), or null
//
// Follows ISO/IEC 18004: the data and its Reed-Solomon codewords in blocks, interleaved, laid in the zigzag around the fixed
// patterns, under the one of the eight masks that scores best by the standard's penalty rules.

// Level M, versions 1-10: error-correction codewords per block, and the number of blocks.
const ECC_PER_BLOCK = [0, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26];
const BLOCKS = [0, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5];
const MAX_VERSION = 10;
const LEVEL_M = 0;   // the level's two bits in the format information (L 1, M 0, Q 3, H 2)

// The modules a version leaves for data and error correction, in bits (all but the fixed patterns and the format and
// version information).
function rawDataBits(ver) {
  let n = (16 * ver + 128) * ver + 64;
  if (ver >= 2) {
    const align = Math.floor(ver / 7) + 2;
    n -= (25 * align - 10) * align - 55;
    if (ver >= 7) n -= 36;
  }
  return n;
}

function dataCodewords(ver) {
  return Math.floor(rawDataBits(ver) / 8) - ECC_PER_BLOCK[ver] * BLOCKS[ver];
}

// ---- Reed-Solomon over GF(256), polynomial x^8 + x^4 + x^3 + x^2 + 1 ----------------------------------------------------------------

function gfMul(x, y) {
  let z = 0;
  for (let i = 7; i >= 0; i--) {
    z = (z << 1) ^ ((z >>> 7) * 0x11d);
    z ^= ((y >>> i) & 1) * x;
  }
  return z;
}

// The generator polynomial of a degree, its leading 1 left out, highest power first.
function rsGenerator(degree) {
  const g = new Array(degree).fill(0);
  g[degree - 1] = 1;
  let root = 1;
  for (let i = 0; i < degree; i++) {
    for (let j = 0; j < degree; j++) {
      g[j] = gfMul(g[j], root);
      if (j + 1 < degree) g[j] ^= g[j + 1];
    }
    root = gfMul(root, 2);
  }
  return g;
}

function rsRemainder(data, gen) {
  const r = new Array(gen.length).fill(0);
  for (const b of data) {
    const factor = b ^ r.shift();
    r.push(0);
    for (let i = 0; i < gen.length; i++) r[i] ^= gfMul(gen[i], factor);
  }
  return r;
}

// ---- the codewords ------------------------------------------------------------------------------------------------------------------

// The data codewords: mode (byte), count, the bytes, the terminator, then the pad bytes 0xEC 0x11 to fill the version.
function dataStream(bytes, ver) {
  const bits = [];
  const put = (value, n) => { for (let i = n - 1; i >= 0; i--) bits.push((value >>> i) & 1); };
  const capacity = dataCodewords(ver) * 8;
  put(0b0100, 4);
  put(bytes.length, ver <= 9 ? 8 : 16);
  for (const b of bytes) put(b, 8);
  put(0, Math.min(4, capacity - bits.length));
  put(0, (8 - (bits.length % 8)) % 8);
  const out = [];
  for (let i = 0; i < bits.length; i += 8) out.push(bits.slice(i, i + 8).reduce((v, bit) => (v << 1) | bit, 0));
  for (let pad = 0xec; out.length < capacity / 8; pad ^= 0xec ^ 0x11) out.push(pad);
  return out;
}

// Split into blocks (the short ones first), add each block's error correction, and interleave: the data codewords column by
// column across the blocks, then the error-correction codewords the same way.
function codewords(data, ver) {
  const nBlocks = BLOCKS[ver];
  const eccLen = ECC_PER_BLOCK[ver];
  const total = Math.floor(rawDataBits(ver) / 8);
  const nShort = nBlocks - (total % nBlocks);
  const shortData = Math.floor(total / nBlocks) - eccLen;
  const gen = rsGenerator(eccLen);
  const dataBlocks = [];
  const eccBlocks = [];
  for (let i = 0, at = 0; i < nBlocks; i++) {
    const block = data.slice(at, at + shortData + (i < nShort ? 0 : 1));
    at += block.length;
    dataBlocks.push(block);
    eccBlocks.push(rsRemainder(block, gen));
  }
  const out = [];
  for (let i = 0; i <= shortData; i++) for (const b of dataBlocks) if (i < b.length) out.push(b[i]);
  for (let i = 0; i < eccLen; i++) for (const b of eccBlocks) out.push(b[i]);
  return out;
}

// ---- the matrix ---------------------------------------------------------------------------------------------------------------------

function alignmentCentres(ver) {
  if (ver === 1) return [];
  const n = Math.floor(ver / 7) + 2;
  const step = Math.ceil((ver * 4 + 4) / (n * 2 - 2)) * 2;
  const out = [6];
  for (let pos = ver * 4 + 10; out.length < n; pos -= step) out.splice(1, 0, pos);
  return out;
}

// 15 bits: the level and the mask, with their BCH code, masked by 0x5412.
function formatBits(mask) {
  const data = (LEVEL_M << 3) | mask;
  let rem = data;
  for (let i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >>> 9) * 0x537);
  return ((data << 10) | rem) ^ 0x5412;
}

// 18 bits for versions 7 and up: the version and its Golay code.
function versionBits(ver) {
  let rem = ver;
  for (let i = 0; i < 12; i++) rem = (rem << 1) ^ ((rem >>> 11) * 0x1f25);
  return (ver << 12) | rem;
}

const MASKS = [
  (x, y) => (x + y) % 2 === 0,
  (x, y) => y % 2 === 0,
  (x) => x % 3 === 0,
  (x, y) => (x + y) % 3 === 0,
  (x, y) => (Math.floor(x / 3) + Math.floor(y / 2)) % 2 === 0,
  (x, y) => ((x * y) % 2) + ((x * y) % 3) === 0,
  (x, y) => (((x * y) % 2) + ((x * y) % 3)) % 2 === 0,
  (x, y) => (((x + y) % 2) + ((x * y) % 3)) % 2 === 0,
];

// The fixed patterns, and which modules they hold (`fixed`): the data never goes there and the mask never changes them.
function functionPatterns(ver) {
  const size = ver * 4 + 17;
  const dark = Array.from({ length: size }, () => new Array(size).fill(false));
  const fixed = Array.from({ length: size }, () => new Array(size).fill(false));
  const set = (x, y, d) => { dark[y][x] = d; fixed[y][x] = true; };

  for (let i = 0; i < size; i++) { set(6, i, i % 2 === 0); set(i, 6, i % 2 === 0); }   // timing
  for (const [cx, cy] of [[3, 3], [size - 4, 3], [3, size - 4]]) {                       // finders, with their light border
    for (let dy = -4; dy <= 4; dy++) {
      for (let dx = -4; dx <= 4; dx++) {
        const x = cx + dx, y = cy + dy;
        if (x < 0 || y < 0 || x >= size || y >= size) continue;
        const d = Math.max(Math.abs(dx), Math.abs(dy));
        set(x, y, d !== 2 && d !== 4);
      }
    }
  }
  const centres = alignmentCentres(ver);
  const last = centres.length - 1;
  for (let i = 0; i < centres.length; i++) {
    for (let j = 0; j < centres.length; j++) {
      if ((i === 0 && j === 0) || (i === 0 && j === last) || (i === last && j === 0)) continue;   // the finders' corners
      for (let dy = -2; dy <= 2; dy++) for (let dx = -2; dx <= 2; dx++) set(centres[i] + dx, centres[j] + dy, Math.max(Math.abs(dx), Math.abs(dy)) !== 1);
    }
  }
  drawFormat(set, size, 0);                      // reserved now, written once the mask is chosen
  if (ver >= 7) {
    const v = versionBits(ver);
    for (let i = 0; i < 18; i++) {
      const bit = ((v >>> i) & 1) === 1;
      const a = size - 11 + (i % 3), b = Math.floor(i / 3);
      set(a, b, bit);
      set(b, a, bit);
    }
  }
  return { size, dark, fixed };
}

function drawFormat(set, size, mask) {
  const bits = formatBits(mask);
  const bit = (i) => ((bits >>> i) & 1) === 1;
  for (let i = 0; i <= 5; i++) set(8, i, bit(i));
  set(8, 7, bit(6));
  set(8, 8, bit(7));
  set(7, 8, bit(8));
  for (let i = 9; i < 15; i++) set(14 - i, 8, bit(i));
  for (let i = 0; i < 8; i++) set(size - 1 - i, 8, bit(i));
  for (let i = 8; i < 15; i++) set(8, size - 15 + i, bit(i));
  set(8, size - 8, true);                         // the dark module, always dark
}

// The codewords' bits in the zigzag: two columns at a time from the right, up then down, the timing column skipped.
function placeData(m, cw) {
  const { size, dark, fixed } = m;
  let i = 0;
  for (let right = size - 1; right >= 1; right -= 2) {
    if (right === 6) right = 5;
    const upward = ((right + 1) & 2) === 0;
    for (let v = 0; v < size; v++) {
      const y = upward ? size - 1 - v : v;
      for (let j = 0; j < 2; j++) {
        const x = right - j;
        if (fixed[y][x] || i >= cw.length * 8) continue;
        dark[y][x] = ((cw[i >>> 3] >>> (7 - (i & 7))) & 1) === 1;
        i++;
      }
    }
  }
}

// The standard's penalty: runs of five or more, 2x2 blocks, finder-like patterns, and a dark share far from half.
function penalty(dark) {
  const size = dark.length;
  let score = 0;
  const lines = [];
  for (let y = 0; y < size; y++) lines.push(dark[y]);
  for (let x = 0; x < size; x++) lines.push(dark.map((row) => row[x]));
  const finderLike = [/10111010000/g, /00001011101/g];
  for (const line of lines) {
    for (let i = 0, run = 0; i <= size; i++) {
      if (i < size && i > 0 && line[i] === line[i - 1]) { run++; continue; }
      if (run >= 5) score += run - 2;
      run = 1;
    }
    const s = line.map((d) => (d ? '1' : '0')).join('');
    for (const re of finderLike) score += 40 * (s.match(re) || []).length;
  }
  for (let y = 0; y + 1 < size; y++) {
    for (let x = 0; x + 1 < size; x++) {
      const c = dark[y][x];
      if (c === dark[y][x + 1] && c === dark[y + 1][x] && c === dark[y + 1][x + 1]) score += 3;
    }
  }
  const darkCount = dark.reduce((n, row) => n + row.filter(Boolean).length, 0);
  const total = size * size;
  score += 10 * (Math.ceil(Math.abs(darkCount * 20 - total * 10) / total) - 1);
  return score;
}

// The QR code of a text, or null when it is longer than 213 bytes. `forceMask` (0-7) is for the tests.
function encode(text, { forceMask } = {}) {
  const bytes = [...Buffer.from(String(text), 'utf8')];
  let ver = 1;
  while (ver <= MAX_VERSION && 4 + (ver <= 9 ? 8 : 16) + bytes.length * 8 > dataCodewords(ver) * 8) ver++;
  if (ver > MAX_VERSION) return null;
  const cw = codewords(dataStream(bytes, ver), ver);

  const base = functionPatterns(ver);
  placeData(base, cw);
  const masked = (mask) => {
    const dark = base.dark.map((row, y) => row.map((d, x) => (base.fixed[y][x] ? d : d !== MASKS[mask](x, y))));
    drawFormat((x, y, d) => { dark[y][x] = d; }, base.size, mask);
    return dark;
  };
  let best = null;
  for (let mask = 0; mask < 8; mask++) {
    if (forceMask !== undefined && mask !== forceMask) continue;
    const dark = masked(mask);
    const score = penalty(dark);
    if (!best || score < best.score) best = { mask, dark, score };
  }
  return {
    version: ver,
    mask: best.mask,
    size: base.size,
    rows: best.dark.map((row) => row.map((d) => (d ? '1' : '0')).join('')),
  };
}

module.exports = { encode };
