// Fixed 70-colour palette (7 columns x 10 rows), reflowed from the supplied
// 14 columns x 5 rows swatch table by stacking all left halves (cols 1-7 of
// rows 1-5) above all right halves (cols 8-14 of rows 1-5).
export const DEFAULT_TRACK_COLOR = '#FF3636';

export const PALETTE_70: readonly string[] = [
  // Left halves (cols 1-7 of source rows 1-5)
  '#FF94A6', '#FFA529', '#CC9927', '#F7F47C', '#BFFB00', '#1AFF2F', '#25FFA8',
  '#FF3636', '#F66C03', '#99724B', '#FFF034', '#87FF67', '#3DC300', '#00BFAF',
  '#E2675A', '#FFA374', '#D3AD71', '#EDFFAE', '#D2E498', '#BAD074', '#9BC48D',
  '#C6928B', '#B78256', '#99836A', '#BFBA69', '#A6BE00', '#7DB04D', '#88C2BA',
  '#AF3333', '#A95131', '#724F41', '#DBC300', '#85961F', '#539F31', '#0A9C8E',
  // Right halves (cols 8-14 of source rows 1-5)
  '#5CFFE8', '#8BC5FF', '#5480E4', '#92A7FF', '#D86CE4', '#E553A0', '#FFFFFF',
  '#19E9FF', '#10A4EE', '#007DC0', '#886CE4', '#B677C6', '#FF39D4', '#D0D0D0',
  '#D4FDE1', '#CDF1F8', '#B9C1E3', '#CDBBE4', '#AE98E5', '#E5DCE1', '#A9A9A9',
  '#9BB3C4', '#85A5C2', '#8393CC', '#A595B5', '#BF9FBE', '#BC7196', '#7B7B7B',
  '#236384', '#1A2F96', '#2F52A2', '#624BAD', '#A34BAD', '#CC2E6E', '#3C3C3C',
];

function parseHex(hex: string): [number, number, number] {
  const clean = /^#[0-9a-fA-F]{6}$/.test(hex) ? hex : DEFAULT_TRACK_COLOR;
  return [
    parseInt(clean.slice(1, 3), 16),
    parseInt(clean.slice(3, 5), 16),
    parseInt(clean.slice(5, 7), 16),
  ];
}

// Linear brightness gradient matching device song_overlay.cpp exactly:
// Track 1 = 100% (1.00), Track 16 = 55% (0.55), equal steps (3% per track).
export function trackBrightnessFactor(trackId: number): number {
  const tid = Math.max(1, Math.min(16, Math.round(trackId)));
  return 1.0 - 0.03 * (tid - 1);
}

export function trackGradientColor(baseHex: string | undefined, trackId: number): string {
  const [r, g, b] = parseHex(baseHex && baseHex.length === 7 ? baseHex : DEFAULT_TRACK_COLOR);
  const f = trackBrightnessFactor(trackId);
  const rr = Math.max(0, Math.min(255, Math.round(r * f)));
  const gg = Math.max(0, Math.min(255, Math.round(g * f)));
  const bb = Math.max(0, Math.min(255, Math.round(b * f)));
  return `rgb(${rr}, ${gg}, ${bb})`;
}

// High-contrast label text (black or white) readable on every one of the 70 swatches.
export function contrastTextColor(hex: string | undefined): '#111214' | '#FFFFFF' {
  const [r, g, b] = parseHex(hex && hex.length === 7 ? hex : DEFAULT_TRACK_COLOR);
  const lum = (r * 299 + g * 587 + b * 114) / 1000;
  return lum > 150 ? '#111214' : '#FFFFFF';
}
