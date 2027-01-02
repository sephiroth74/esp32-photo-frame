// Photos as they appear on the frame: the engine of the board, compiled to WebAssembly from core/.
const Engine = {
  // The engine answers with pure colors. These are the inks measured on the panel, as the eye sees them on a white wall.
  seen: { 0x000000: [64, 41, 68], 0xffffff: [247, 247, 247], 0xff0000: [198, 44, 37], 0xffff00: [255, 240, 20], 0x00ff00: [71, 138, 103], 0x0000ff: [78, 116, 210] },
  dithering: ["floyd-steinberg", "atkinson", "stucki", "jarvis", "ordered"],

  async start(panel) {
    this.wasm = await photoframeEngine();
    this.panel = panel;
    const id = new TextEncoder().encode(panel.id + "\0");
    this.id = this.wasm._pf_alloc(id.length);
    this.wasm.HEAPU8.set(id, this.id);
    this.options = this.wasm._pf_alloc(15 * 4); // pf_options in photoframe.h
    this.gap = Math.floor(panel.ppi * 20 / 254);
    this.dayBar = Math.floor((panel.ppi * 160 + 127) / 254);
  },

  // The part of the screen for photos, as [x, y, w, h]: all of it, or what the bar with the day leaves.
  room(w, h, { bar, bar_position }) {
    return bar !== "day" ? [0, 0, w, h] : [0, bar_position === "bottom" ? 0 : this.dayBar, w, h - this.dayBar];
  },
  // One photo, or the two of a pair, inside a room.
  halves([x, y, w, h], count) {
    if (count !== 2) return [[x, y, w, h]];
    const side = (Math.max(w, h) - this.gap) >> 1;
    return w > h ? [[x, y, side, h], [x + w - side, y, side, h]] : [[x, y, w, side], [x, y + h - side, w, side]];
  },

  // parts: one photo, or the two of a pair. Each one: pixels (ImageData), image (settings), fit. on: what is over the photo.
  render(portrait, parts, on) {
    const { wasm, options, panel } = this;
    const handle = wasm._pf_image_create(this.id, (panel.height > panel.width) === portrait ? 0 : 1);
    const w = wasm._pf_image_width(handle), h = wasm._pf_image_height(handle);
    const room = this.room(w, h, on), halves = this.halves(room, parts.length);
    parts.forEach(({ pixels, image, fit }, index) => {
      let area = halves[index];
      if (parts.length === 1 && fit === "whole") {
        const scale = Math.min(room[2] / pixels.width, room[3] / pixels.height);
        const size = [Math.round(pixels.width * scale), Math.round(pixels.height * scale)];
        area = [room[0] + ((room[2] - size[0]) >> 1), room[1] + ((room[3] - size[1]) >> 1), ...size];
      }
      wasm._pf_default_options(options, this.id);
      wasm.HEAP32.set(area, options / 4 + 1);
      wasm.HEAP32.set([this.dithering.indexOf(image.dithering), image.colors === "real" ? 1 : 0], options / 4 + 9);
      wasm.HEAPF32.set([image.dithering_strength, image.brightness, image.contrast, image.saturation], options / 4 + 11);
      const data = wasm._pf_alloc(pixels.data.length);
      wasm.HEAPU8.set(pixels.data, data);
      if (wasm._pf_image_begin(handle, pixels.width, pixels.height, options) === 0)
        wasm._pf_image_rows(handle, data, pixels.height, 4);
      wasm._pf_free(data);
    });
    return this.finish(handle);
  },

  // A finished .pfr1 file, as the frame keeps it. null if it cannot be read.
  open(file) {
    const { wasm } = this, handle = wasm._pf_image_create(this.id, 0), data = wasm._pf_alloc(file.length);
    wasm.HEAPU8.set(file, data);
    const error = wasm._pf_image_open(handle, data, file.length);
    wasm._pf_free(data);
    if (!error) return this.finish(handle);
    wasm._pf_image_free(handle);
    return null;
  },

  finish(handle) {
    const { wasm } = this, w = wasm._pf_image_width(handle), h = wasm._pf_image_height(handle);
    const start = wasm._pf_image_preview(handle, this.options);
    const result = new ImageData(new Uint8ClampedArray(wasm.HEAPU8.subarray(start, start + w * h * 4)), w, h);
    wasm._pf_image_free(handle);
    const d = result.data;
    for (let i = 0; i < d.length; i += 4) {
      const ink = this.seen[d[i] << 16 | d[i + 1] << 8 | d[i + 2]];
      d[i] = ink[0]; d[i + 1] = ink[1]; d[i + 2] = ink[2];
    }
    return result;
  },
};
