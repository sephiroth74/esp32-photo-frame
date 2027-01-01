// Sample photos for the draft, drawn so that no real photo ends up in the repository.
// Landscape ones are drawn in a space of 400 x 300, the others in 300 x 400.
const Scenes = (() => {
  const fill = (c, paint, draw) => { c.beginPath(); draw(c); c.fillStyle = paint; c.fill(); };
  const shade = (c, y0, y1, ...colors) => {
    const g = c.createLinearGradient(0, y0, 0, y1);
    colors.forEach((color, i) => g.addColorStop(i / (colors.length - 1), color));
    return g;
  };
  const box = (c, paint, x, y, w, h) => { c.fillStyle = paint; c.fillRect(x, y, w, h); };
  const disc = (c, paint, x, y, rx, ry = rx, turn = 0) => fill(c, paint, () => c.ellipse(x, y, rx, ry, turn, 0, 7));
  // A ridge through the points, closed at the bottom.
  const land = (c, paint, bottom, ...points) => fill(c, paint, () => {
    c.moveTo(-5, bottom);
    c.lineTo(points[0][0], points[0][1]);
    for (let i = 1; i < points.length; i++) {
      const [x, y] = points[i], [px, py] = points[i - 1];
      c.bezierCurveTo((px + x) / 2, py, (px + x) / 2, y, x, y);
    }
    c.lineTo(points.at(-1)[0], bottom);
  });
  const peak = (c, paint, ...points) => fill(c, paint, () => points.forEach(([x, y]) => c.lineTo(x, y)));
  const house = (c, x, y, w, h, wall, roof, shutter) => {
    box(c, wall, x, y, w, h);
    peak(c, roof, [x - 3, y], [x + w / 2, y - 13], [x + w + 3, y]);
    for (let row = y + 12; row < y + h - 22; row += 26)
      for (let column = x + w * .2; column < x + w * .8; column += w * .34) {
        box(c, shutter, column - 2, row, w * .2 + 4, 13);
        box(c, "#2b2f3c", column + 2, row, w * .2 - 4, 13);
      }
  };
  const balloon = (c, x, y, r, one, two) => {
    disc(c, one, x, y, r, r * 1.1);
    disc(c, two, x, y, r * .55, r * 1.1);
    disc(c, one, x, y, r * .2, r * 1.1);
    peak(c, one, [x - r * .7, y + r * .75], [x + r * .7, y + r * .75], [x + r * .16, y + r * 1.5], [x - r * .16, y + r * 1.5]);
    box(c, "#4a3020", x - r * .16, y + r * 1.66, r * .32, r * .26);
  };
  const cypress = (c, x, y, h) => disc(c, "#1f3a22", x, y - h / 2, h * .13, h / 2);

  return [
    ["Camogli", "2026-07-18", 300, 400, c => {
      box(c, shade(c, 0, 230, "#2f7fd0", "#a9d4ee"), 0, 0, 300, 400);
      land(c, "#4d7a45", 400, [0, 120], [110, 70], [220, 110], [300, 60]);
      [["#e8b04a", 96, 176], ["#d9663f", 78, 194], ["#f0d9a0", 110, 162], ["#c8483a", 90, 182], ["#eec25e", 104, 168]].forEach(([wall, y, h], i) => house(c, i * 62 - 6, y + 20, 58, h, wall, "#8c3d2a", i % 2 ? "#2f6e4c" : "#37618f"));
      box(c, shade(c, 280, 400, "#2b7c98", "#0d3e5e"), 0, 288, 300, 112);
      ["#e8b04a", "#d9663f", "#f0d9a0", "#c8483a", "#eec25e"].forEach((color, i) => { c.globalAlpha = .4; for (let y = 292; y < 360; y += 7) box(c, color, i * 62 + (y * 7 % 13), y, 40 - (y - 290) / 3, 3); c.globalAlpha = 1; });
      peak(c, "#f4f1e8", [96, 340], [206, 340], [188, 364], [114, 364]); box(c, "#b8352c", 98, 340, 106, 7);
    }],
    ["Braies", "2026-06-02", 400, 300, c => {
      box(c, shade(c, 0, 160, "#3d8ad6", "#cfe6f2"), 0, 0, 400, 300);
      const range = () => {
        peak(c, "#8d8f9e", [-5, 160], [60, 62], [104, 104], [170, 26], [236, 92], [292, 48], [405, 150], [405, 162], [-5, 162]);
        peak(c, "#f2f4f6", [60, 62], [82, 84], [62, 92], [44, 86]); peak(c, "#f2f4f6", [170, 26], [204, 60], [178, 74], [160, 62], [138, 60]); peak(c, "#f2f4f6", [292, 48], [322, 72], [294, 78], [268, 68]);
        land(c, "#27512f", 162, [0, 120], [90, 138], [200, 148], [320, 128], [400, 104]);
      };
      range();
      c.save(); c.translate(0, 322); c.scale(1, -1); range(); c.restore();
      box(c, "rgba(20,120,130,.5)", 0, 161, 400, 139);
      peak(c, "#8a4a22", [214, 238], [318, 232], [300, 254], [232, 258]); peak(c, "#c98443", [222, 240], [308, 236], [300, 242], [232, 246]);
    }],
    ["Val d'Orcia", "2025-05-11", 400, 300, c => {
      box(c, shade(c, 0, 150, "#f2a24e", "#fbe3a6"), 0, 0, 400, 300); disc(c, "#fff3c4", 300, 84, 24);
      land(c, "#9aa468", 300, [0, 130], [120, 104], [260, 140], [400, 108]);
      land(c, "#b9a13c", 300, [0, 166], [150, 150], [290, 128], [400, 160]);
      land(c, "#6d8a34", 300, [0, 200], [120, 214], [250, 176], [400, 206]);
      land(c, "#47651f", 300, [0, 260], [170, 226], [400, 262]);
      box(c, "#d8b184", 262, 114, 40, 26); peak(c, "#9a4630", [256, 115], [282, 100], [308, 115]);
      [[244, 142, 44], [318, 146, 50], [332, 148, 40], [80, 214, 56], [100, 216, 66], [122, 215, 50]].forEach(a => cypress(c, ...a));
    }],
    ["Stromboli", "2024-08-27", 300, 400, c => {
      box(c, shade(c, 0, 270, "#27265c", "#b53a55", "#f79a3a"), 0, 0, 300, 400); disc(c, "#ffe27a", 226, 226, 22);
      box(c, shade(c, 262, 400, "#b5563f", "#1b2148"), 0, 262, 300, 138);
      land(c, "#1d1730", 264, [-10, 262], [70, 190], [128, 112], [146, 112], [200, 196], [290, 262]);
      disc(c, "#d9574a", 138, 92, 13, 20); disc(c, "#f2a04c", 137, 104, 6, 13); disc(c, "#6d4a68", 152, 62, 24, 15); disc(c, "#5b426a", 178, 42, 30, 14);
      for (let y = 270; y < 392; y += 9) box(c, "#ffc45c", 226 - (y - 250) / 5 + y * 5 % 11, y, (y - 240) / 3.4, 3);
    }],
    ["Amalfi", "2026-07-21", 300, 400, c => {
      box(c, shade(c, 0, 400, "#3767b5", "#24498f"), 0, 0, 300, 400);
      for (let y = 20; y < 400; y += 50) for (let x = y % 100 ? 0 : 25; x < 320; x += 50) { disc(c, "#e9eef6", x, y, 8); disc(c, "#2f5cab", x, y, 4); }
      disc(c, "#f4f2ea", 150, 226, 128, 120); disc(c, "#dfe3e6", 150, 226, 98, 91);
      [[106, 190, .4], [190, 196, -.5], [146, 262, .1]].forEach(([x, y, turn]) => { disc(c, "#3c7a34", x + 32, y - 40, 32, 12, turn - .7); disc(c, "#e8b81c", x + 2, y + 4, 52, 38, turn); disc(c, "#f8d935", x, y, 48, 34, turn); disc(c, "#fdf0a0", x - 14, y - 12, 15, 8, turn); });
    }],
    ["Cappadocia", "2025-09-30", 300, 400, c => {
      box(c, shade(c, 0, 320, "#4f9be0", "#f8dcb4"), 0, 0, 300, 400);
      land(c, "#c98f63", 400, [0, 320], [90, 292], [180, 318], [300, 286]); land(c, "#8c5537", 400, [0, 356], [120, 338], [300, 366]);
      [[46, 352, 50], [74, 354, 34], [250, 364, 54]].forEach(([x, y, h]) => peak(c, "#a96b45", [x - 15, y], [x, y - h], [x + 15, y]));
      balloon(c, 108, 128, 62, "#cf3a2c", "#f6cf3a"); balloon(c, 232, 78, 32, "#2d5cab", "#f4f0e6"); balloon(c, 226, 224, 24, "#2f7d4a", "#f6cf3a"); balloon(c, 40, 244, 15, "#d9663f", "#f4f0e6");
    }],
    ["Tromsø", "2025-01-14", 400, 300, c => {
      box(c, shade(c, 0, 220, "#0c1440", "#1d3d6e"), 0, 0, 400, 300);
      for (let i = 0; i < 46; i++) box(c, "#fff", i * 97 % 400, i * 53 % 150, 2, 2);
      [[70, .5], [150, .7], [236, .55], [310, .4]].forEach(([x, alpha], i) => { c.globalAlpha = alpha; peak(c, shade(c, 10, 190, "rgba(70,230,140,0)", "#4fe08c", "rgba(70,230,140,0)"), [x, 0], [x + 62, 8], [x + 30 - i * 14, 190], [x - 30 - i * 10, 190]); }); c.globalAlpha = 1;
      peak(c, "#35487e", [-5, 214], [80, 142], [150, 196], [250, 128], [340, 190], [405, 160], [405, 230], [-5, 230]); peak(c, "#e5ecf6", [80, 142], [108, 164], [78, 172], [58, 162]); peak(c, "#e5ecf6", [250, 128], [286, 154], [250, 164], [224, 148]);
      land(c, "#dfe8f4", 300, [0, 222], [160, 240], [400, 216]);
      box(c, "#9c2d26", 226, 206, 54, 32); peak(c, "#f4f7fb", [218, 208], [253, 184], [288, 208]); box(c, "#ffdc5a", 236, 216, 12, 12); box(c, "#ffdc5a", 260, 216, 12, 12);
    }],
    ["Keukenhof", "2025-04-19", 400, 300, c => {
      box(c, shade(c, 0, 130, "#5aa6e4", "#dcedf6"), 0, 0, 400, 300); disc(c, "#fff", 90, 44, 40, 13); disc(c, "#fff", 118, 36, 28, 13); disc(c, "#fff", 300, 66, 46, 11);
      const rows = ["#c62f2c", "#f3c92e", "#cf4a86", "#f4efe4", "#e2742e", "#7a3f96", "#c62f2c", "#f3c92e"];
      box(c, "#3f6b2c", 0, 128, 400, 172);
      rows.forEach((color, i) => { const a = i - 4; peak(c, color, [206 + a * 20, 130], [221 + a * 20, 130], [250 + a * 108, 300], [172 + a * 108, 300]); });
      box(c, "#7a4a30", 300, 74, 24, 56); disc(c, "#5c3422", 312, 74, 13, 9);
      c.save(); c.translate(312, 74); c.rotate(.4); for (let i = 0; i < 4; i++) { c.rotate(Math.PI / 2); box(c, "#f4efe4", 2, -5, 46, 10); } c.restore();
    }],
    ["Porto Cervo", "2026-08-05", 300, 400, c => {
      box(c, shade(c, 0, 250, "#1f74cc", "#bfe0f2"), 0, 0, 300, 400); land(c, "#8b8f6a", 260, [0, 236], [90, 214], [190, 240], [300, 222]);
      box(c, shade(c, 250, 400, "#22a0b4", "#0b4f83"), 0, 250, 300, 150);
      peak(c, "#fbfbf7", [150, 52], [150, 296], [54, 296]); peak(c, "#d33d31", [158, 84], [158, 296], [232, 296]); box(c, "#5b3a26", 151, 40, 5, 272);
      peak(c, "#17355f", [64, 308], [246, 308], [218, 338], [92, 338]); box(c, "#f3c92e", 66, 308, 178, 6);
      for (let i = 0; i < 26; i++) box(c, "#d9f1f5", i * 71 % 300, 268 + i * 37 % 124, 20, 2);
    }],
    ["Merzouga", "2024-03-22", 400, 300, c => {
      box(c, shade(c, 0, 190, "#3a7cc4", "#f3dcb8"), 0, 0, 400, 300);
      land(c, "#e0984a", 300, [0, 176], [110, 120], [230, 186], [400, 140]); land(c, "#b4622a", 300, [0, 226], [130, 226], [262, 138], [400, 236]); peak(c, "#f0b25c", [262, 138], [250, 300], [-5, 300], [-5, 236], [130, 228]);
      [[120, 236], [158, 232], [196, 226]].forEach(([x, y]) => { disc(c, "#4a2a1a", x, y - 15, 11, 7); disc(c, "#4a2a1a", x, y - 22, 5, 6); box(c, "#4a2a1a", x - 8, y - 12, 3, 13); box(c, "#4a2a1a", x + 6, y - 12, 3, 13); box(c, "#4a2a1a", x + 10, y - 28, 3, 15); disc(c, "#4a2a1a", x + 14, y - 28, 5, 3); });
    }],
    ["Miyajima", "2024-11-08", 300, 400, c => {
      box(c, shade(c, 0, 270, "#f4c6a4", "#f6e7d2"), 0, 0, 300, 400); disc(c, "#e0483a", 150, 128, 44); land(c, "#6f8f9a", 290, [0, 232], [100, 176], [210, 222], [300, 190]); land(c, "#35586a", 290, [0, 262], [150, 240], [300, 256]);
      box(c, shade(c, 280, 400, "#a8bcb8", "#4c7484"), 0, 280, 300, 120);
      const gate = () => { box(c, "#c8321f", 84, 172, 15, 130); box(c, "#c8321f", 201, 172, 15, 130); box(c, "#c8321f", 64, 198, 172, 11); peak(c, "#9c2415", [42, 158], [258, 158], [242, 178], [58, 178]); peak(c, "#2c2430", [36, 150], [264, 150], [258, 160], [42, 160]); box(c, "#9c2415", 144, 176, 12, 24); };
      gate(); c.save(); c.globalAlpha = .35; c.translate(0, 604); c.scale(1, -1); gate(); c.restore();
    }],
    ["Burano", "2025-10-12", 400, 300, c => {
      box(c, shade(c, 0, 110, "#4b9be0", "#d4eaf6"), 0, 0, 400, 300);
      ["#3a7cc4", "#e8b02e", "#c9412f", "#3f9a5c", "#e57aa4", "#e2742e"].forEach((wall, i) => house(c, i * 68 - 4, 74 + i * 29 % 23, 66, 132, wall, "#8c3d2a", i % 2 ? "#f4efe4" : "#2c4a5c"));
      box(c, "#b9a88c", 0, 200, 400, 14); box(c, shade(c, 214, 300, "#3e8a86", "#17505c"), 0, 214, 400, 86);
      ["#3a7cc4", "#e8b02e", "#c9412f", "#3f9a5c", "#e57aa4", "#e2742e"].forEach((color, i) => { c.globalAlpha = .45; for (let y = 218; y < 284; y += 7) box(c, color, i * 68 + y * 5 % 11, y, 46, 3); c.globalAlpha = 1; });
      peak(c, "#1f3f86", [70, 236], [196, 236], [176, 258], [88, 258]); box(c, "#f4efe4", 72, 236, 122, 5);
    }],
  ].map(([name, taken, w, h, draw], index) => {
    const source = document.createElement("canvas");
    source.width = w * 3; source.height = h * 3;
    const c = source.getContext("2d", { willReadFrequently: true });
    c.scale(3, 3);
    draw(c);
    return { id: index + 1, path: `${taken.slice(0, 4)}/${name}.jpg`, name, taken, source, adjust: {}, wide: w > h };
  });
})();
