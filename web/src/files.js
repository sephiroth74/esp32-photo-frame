// Photos chosen on the phone. They become smaller before they leave: the frame receives about 100 KB a second, and its display
// does not need more. What the camera wrote about the place stays on the phone.
const Files = {
  kind: "image/jpeg",

  // So large that the photo fills the display both ways. Panoramas could still be enormous.
  shrink(image, shortest, longest = Infinity) {
    const scale = Math.min(1, shortest / Math.min(image.width, image.height), longest / Math.max(image.width, image.height));
    const canvas = document.createElement("canvas");
    canvas.width = Math.max(1, Math.round(image.width * scale)); canvas.height = Math.max(1, Math.round(image.height * scale));
    const c = canvas.getContext("2d");
    c.fillStyle = "#fff"; c.fillRect(0, 0, canvas.width, canvas.height); // transparent images
    c.imageSmoothingQuality = "high";
    c.drawImage(image, 0, 0, canvas.width, canvas.height);
    return canvas;
  },
  encode: (canvas, quality) => new Promise((done, failed) => canvas.toBlob(blob => blob ? done(blob) : failed(), Files.kind, quality)),

  // Where the numbers of an EXIF block begin. Searched everywhere, because in HEIC files it can be in any place.
  find_exif(bytes) {
    const start = [0x45, 0x78, 0x69, 0x66, 0, 0];
    for (let at = -1; (at = bytes.indexOf(start[0], at + 1)) >= 0;)
      if (start.every((value, i) => bytes[at + i] === value) && (bytes[at + 6] === 0x49 || bytes[at + 6] === 0x4d) && bytes[at + 7] === bytes[at + 6]) return at + 6;
    return -1;
  },
  // "2025-08-14", or empty.
  taken(bytes) {
    const start = this.find_exif(bytes);
    if (start < 0) return "";
    const view = new DataView(bytes.buffer, bytes.byteOffset + start), little = bytes[start] === 0x49;
    const find = (directory, tag) => {
      for (let i = 0, n = view.getUint16(directory, little); i < n; i++)
        if (view.getUint16(directory + 2 + i * 12, little) === tag) return view.getUint32(directory + 2 + i * 12 + 8, little);
      return 0;
    };
    try {
      const more = find(view.getUint32(4, little), 0x8769), at = more && find(more, 0x9003);
      const text = at ? String.fromCharCode(...bytes.subarray(start + at, start + at + 10)) : "";
      return /^(19[7-9]|20)\d+:\d\d:\d\d$/.test(text) ? text.replaceAll(":", "-") : "";
    } catch { return ""; } // damaged
  },
  // The JPEG with a new EXIF block: only the date and a thumbnail, for the list of the photos.
  async describe(jpeg, taken, thumbnail) {
    const small = new Uint8Array(await thumbnail.arrayBuffer());
    const entries = taken ? 2 : 1, more = 8 + 2 + entries * 12 + 4, second = more + (taken ? 18 + 20 : 0), start = second + 42;
    const head = new Uint8Array(4 + 6 + start), view = new DataView(head.buffer, 10);
    const size = 2 + 6 + start + small.length;
    if (size > 0xffff) return jpeg;
    head.set([0xff, 0xe1, size >> 8, size & 255, 0x45, 0x78, 0x69, 0x66, 0, 0, 0x4d, 0x4d, 0, 42, 0, 0, 0, 8]);
    let at = 8;
    const directory = (next, ...list) => {
      view.setUint16(at, list.length); at += 2;
      for (const [tag, type, count, value] of list) {
        view.setUint16(at, tag); view.setUint16(at + 2, type); view.setUint32(at + 4, count);
        type === 3 ? view.setUint16(at + 8, value) : view.setUint32(at + 8, value);
        at += 12;
      }
      view.setUint32(at, next); at += 4;
    };
    directory(second, [0x0112, 3, 1, 1], ...taken ? [[0x8769, 4, 1, more]] : []); // upright
    if (taken) {
      directory(0, [0x9003, 2, 20, more + 18]);
      head.set(new TextEncoder().encode(taken.replaceAll("-", ":") + " 12:00:00"), 10 + at); at += 20;
    }
    directory(0, [0x0103, 3, 1, 6], [0x0201, 4, 1, start], [0x0202, 4, 1, small.length]);
    return new Blob([jpeg.slice(0, 2), head, small, jpeg.slice(2)], { type: this.kind });
  },

  // What is sent for a file, or an error if the phone cannot open it.
  async open(file, panel) {
    let name = file.name.replace(/\.\w+$/, "");
    while (encodeURIComponent(name).length > 240) name = [...name].slice(0, -1).join(""); // as long as a request can be
    if (/\.pfr1$/i.test(file.name)) { // already converted with a computer
      const pixels = Engine.open(new Uint8Array(await file.arrayBuffer()));
      if (!pixels) throw "panel";
      const source = document.createElement("canvas");
      source.width = pixels.width; source.height = pixels.height;
      source.getContext("2d").putImageData(pixels, 0, 0);
      return { name, file: file.name, taken: "", source, prepared: true, pixels, body: file, small: await this.encode(this.shrink(source, 160), .8), adjust: {} };
    }
    const taken = this.taken(new Uint8Array(await file.arrayBuffer()));
    const image = await createImageBitmap(file, { imageOrientation: "from-image" });
    const source = this.shrink(image, Math.max(panel.width, panel.height), 6000);
    image.close();
    const small = await this.encode(this.shrink(source, 160), .8);
    return { name, file: name + ".jpg", taken, source, small, body: await this.describe(await this.encode(source, .9), taken, small), adjust: {} };
  },
};
