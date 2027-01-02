// The pages served by the frame. `api` is the only contact with it: api.js, or the pretend frame of fake.js in the draft.
const $ = id => document.getElementById(id);
const NAMES = { en: "English", it: "Italiano" };
let S, locale, selecting = null, openRow = "", queue = [], setup = { step: 1 }, folder = null, side = "", most = 60;

// --- Texts ---

const t = (key, values = {}) => TEXTS[locale][key].replace(/\{(\w+)\}/g, (_, name) => values[name] ?? "");
const tn = (key, n, values) => t(`${key}.${n === 1 ? "one" : "many"}`, { n, ...values });
const clock = time => new Date("2027-01-01T" + time).toLocaleTimeString(locale, { hour: "numeric", minute: "2-digit" });
const moment = time => new Date(time).toLocaleString(locale, { day: "numeric", month: "short", hour: "numeric", minute: "2-digit" });
const day = date => new Date(date + "T12:00").toLocaleDateString(locale, { day: "numeric", month: "short", year: "numeric" });
const amount = (n, unit, unitDisplay = "long") => new Intl.NumberFormat(locale, { style: "unit", unit, unitDisplay, maximumFractionDigits: 1 }).format(n);
const chipSize = n => n >= 1048576 ? amount(n / 1048576, "megabyte", "short") : amount(Math.round(n / 1024), "kilobyte", "short"); // as chips count it
const bytes = n => n >= 1e9 ? amount(n / 1e9, "gigabyte", "short") : amount(n / 1e6, "megabyte", "short");
const every = minutes => (minutes % 10080 === 0 ? amount(minutes / 10080, "week") : minutes % 1440 === 0 ? amount(minutes / 1440, "day")
  : minutes % 60 === 0 ? amount(minutes / 60, "hour") : amount(minutes, "minute")).replace(/^1\s/, ""); // every hour, not every 1 hour

// --- Elements ---

function h(tag, props, ...children) {
  const node = document.createElement(tag);
  for (const [key, value] of Object.entries(props || {})) {
    if (value == null || value === false) continue;
    if (key.startsWith("on")) node.addEventListener(key.slice(2), value);
    else if (key === "value") node.value = value;
    else node.setAttribute(key, value === true ? "" : value);
  }
  node.append(...children.flat(9).filter(child => child != null && child !== false));
  return node;
}
const svg = (box, body, size) => {
  const holder = h("template");
  holder.innerHTML = `<svg viewBox="${box}" ${size ? `width="${size}" height="${size}"` : ""} aria-hidden="true">${body}</svg>`;
  return holder.content.firstChild;
};
// Drawn on a square of 24, with lines of 2.
const ICONS = {
  photos: '<rect x="3" y="4" width="18" height="16" rx="3"/><path d="m4 17.5 5-5.5 4 4 2.5-2.5 4.5 4"/><circle cx="15.5" cy="8.7" r=".9"/>',
  frame: '<path d="m8.5 7 3.5-4 3.5 4"/><rect x="4" y="7" width="16" height="14" rx="2"/><rect x="8.5" y="11.5" width="7" height="5"/>',
  wifi: '<path d="M3 9.5a13 13 0 0 1 18 0M6.3 13a8.3 8.3 0 0 1 11.4 0"/><path d="M9.6 16.4a3.6 3.6 0 0 1 4.8 0L12 19z"/>',
  drive: '<path d="M7 19h10.2a3.9 3.9 0 0 0 .7-7.7A6 6 0 0 0 6.4 9.8 4.7 4.7 0 0 0 7 19z"/>',
  info: '<circle cx="12" cy="12" r="9"/><path d="M12 11v5.5M12 7.5v.2"/>',
  add: '<path d="M12 5v14M5 12h14"/>',
  back: '<path d="M20 12H5m6-6-6 6 6 6"/>',
  check: '<path d="m5 12.5 4.5 4.5L19 7.5"/>',
  folder: '<path d="M3 7a2 2 0 0 1 2-2h4l2.5 2.5H19a2 2 0 0 1 2 2V17a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/>',
  people: '<circle cx="9" cy="8.5" r="3.5"/><path d="M2.5 19.5a6.5 6.5 0 0 1 13 0M16 5.3a3.5 3.5 0 0 1 0 6.4M18 14.3a6.5 6.5 0 0 1 3.5 5.2"/>',
  next: '<path d="m9.5 5.5 6.5 6.5-6.5 6.5"/>',
};
const icon = name => svg("0 0 24 24", `<g fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${ICONS[name]}</g>`, 24);
const button = (text, onclick, kind = "", props) => h("button", { type: "button", class: "button " + kind, onclick, ...props }, text);
// Something is being done, or is arriving.
const wheel = () => h("span", { class: "wheel", "aria-hidden": "true" });
const loading = (text, kind = "") => h("p", { class: "loading " + kind, role: "status" }, wheel(), h("span", {}, text));
const link = (text, onclick) => h("button", { type: "button", class: "link", onclick }, text);
const wifiIcon = bars => svg("0 0 24 20", [1, 2, 3].map(i => `<path d="M${12 - i * 3.4} ${17 - i * 4.2}a${i * 4.8} ${i * 4.8} 0 0 1 ${i * 6.8} 0" fill="none" stroke="#23172a" stroke-width="${i <= bars ? 3 : 1}"/>`).join("") + '<circle cx="12" cy="17" r="2" fill="#23172a"/>', 28);

// Changing a value draws the page again: the control in use keeps the focus.
const field = (key, props) => ({ "data-key": key, ...props });
const choice = (name, value, current, title, note, onchange, disabled) =>
  h("label", { class: "choice" }, h("input", field(name + value, { type: "radio", name, checked: value === current, disabled, onchange: () => onchange(value) })),
    h("span", {}, disabled ? h("b", {}, title) : title, note && h("small", {}, note)));
const toggle = (key, on, title, note, onchange) =>
  h("label", { class: "choice switch" }, h("span", {}, title, note && h("small", {}, note)),
    h("input", field(key, { type: "checkbox", role: "switch", checked: on, onchange: e => onchange(e.target.checked) })));
const picker = (key, title, options, current, onchange) =>
  h("label", { class: "field" }, h("span", {}, title), h("select", field(key, { onchange: e => onchange(e.target.value) }),
    options.map(([value, text]) => h("option", { value, selected: String(value) === String(current) }, text))));
const pictures = (name, options, current, onchange) =>
  h("div", { class: "pictures", role: "radiogroup" }, options.map(([value, text, drawing]) =>
    h("label", {}, drawing, h("input", field(name + value, { type: "radio", name, checked: value === current, onchange: () => onchange(value) })), text)));

// The frame in small, upright or not, with photos as [x, y, w, h].
function drawing(portrait, photos) {
  const [w, h] = portrait ? [48, 74] : [74, 48];
  const inside = photos.map(([x, y, pw, ph]) => `<rect x="${x}" y="${y}" width="${pw}" height="${ph}" fill="#97a3a4"/><path d="M${x} ${y + ph}v${-ph * .3}l${pw * .3} ${-ph * .28} ${pw * .28} ${ph * .24} ${pw * .2} ${-ph * .14} ${pw * .22} ${ph * .2}v${ph * .28 - ph * .0}z" fill="#285942"/><circle cx="${x + pw * .74}" cy="${y + ph * .26}" r="${Math.min(pw, ph) * .11}" fill="#fff700"/>`).join("");
  return svg(`0 0 ${w} ${h}`, `<rect x="2" y="2" width="${w - 4}" height="${h - 4}" fill="#fff" stroke="#35241d" stroke-width="4"/>${inside}`);
}

// --- The wall ---

const portrait = () => S.settings.frame.orientation === "portrait";
const turned = photo => (photo.source.width > photo.source.height) === portrait();
const currentPhoto = () => S.photos.find(photo => photo.id === S.current) || S.photos[0];
// What changes how a photo is converted.
const look = () => JSON.stringify([S.settings.frame.orientation, S.settings.photos.turned_other_way, S.settings.image, S.settings.on_photo.bar === "day" && S.settings.on_photo.bar_position]);
const pixelsOf = photo => photo.pixels ||= photo.source.getContext("2d").getImageData(0, 0, photo.source.width, photo.source.height);

// Same steps as a slider in both directions: 0 is the recommended value, 10 is the farthest one.
const ADJUST = { brightness: [2.2, 2.2], contrast: [1.6, 2.2], saturation: [1.2, 2.5] };
const toStep = (name, value) => Math.round(10 * Math.log(value / ADJUST[name][0]) / Math.log(ADJUST[name][1]));
const fromStep = (name, step) => ADJUST[name][0] * ADJUST[name][1] ** (step / 10);

// The one that people put together with this photo, if it is known.
const companion = photo => photo?.adjust.with && (chosenPhotos().includes(photo) ? chosenPhotos() : S.list?.includes(photo) ? S.list : S.photos).find(one => one.path === photo.adjust.with);
// The photos that share the screen with this one because people said so, in the order of the display. At least one of them is
// turned the other way from the frame: the other one is cropped, if it has to be.
function together(photo) {
  const other = companion(photo), wide = one => one.source ? one.source.width > one.source.height : one.wide;
  if (!other || [photo, other].every(one => wide(one) === !portrait())) return [photo];
  return photo.adjust.second ? [other, photo] : [photo, other];
}
function partsFor(photo) {
  const joined = together(photo).length === 2 && companion(photo), both = joined && joined.source;
  const fit = both ? "pairs" : turned(photo) ? photo.adjust.fit || S.settings.photos.turned_other_way : "crop";
  const part = one => ({ photo: one, pixels: pixelsOf(one), image: { ...S.settings.image, ...one.adjust }, fit: fit === "pairs" ? "whole" : fit });
  if (both) return photo.adjust.second ? [part(joined), part(photo)] : [part(photo), part(joined)];
  if (fit !== "pairs" || direct() || chosenPhotos().includes(photo)) return [part(photo)]; // without the card, no others will be there
  const index = S.photos.indexOf(photo);
  const other = [...S.photos.slice(index + 1), ...S.photos.slice(0, Math.max(0, index))].find(one => one.path !== photo.path && turned(one) && !one.adjust.with && (one.adjust.fit || "pairs") === "pairs");
  return other ? [part(photo), part(other)] : [part(photo)];
}

// The real frame sends the picture of its display, S.shown, which is the preview until a setting changes the photo. Then the
// preview is made here from the same photo, or from one turned the other way when that is what people are choosing. They are
// asked for one at a time, and only when they are needed: first a rough copy of each, then a better one.
function preview() {
  if (api.example && S.seen !== S.picture) return { draw: S.shown }; // it is arriving
  const unchanged = S.shown && (S.shown.look === look() || (S.prepared && S.shown.pixels.height > S.shown.pixels.width === portrait()));
  const other = openRow === "other" && !(unchanged && S.photo.length === 2);
  if (unchanged && !other && !(openRow === "colors" && S.prepared)) return { draw: S.shown };
  const first = api.example && !S.looked.first ? null : currentPhoto();
  const draw = (other ? S.photos.find(turned) || first : first) || S.shown;
  return { draw, missing: api.example && (another(other) || better(draw)) };
}
// The next photo to ask for. null if those already here are enough.
function another(other) {
  if (!S.looked.first) return { turned: false, n: 0 };
  const joined = currentPhoto()?.adjust.with;
  if (!other && joined) return companion(currentPhoto()) ? null : { path: joined };
  const side = S.settings.frame.orientation, enough = S.settings.photos.turned_other_way === "pairs" ? 2 : 1;
  if (!other && !(currentPhoto() && turned(currentPhoto()))) return null;
  return S.looked[side] === "all" || S.photos.filter(turned).length >= enough ? null : { turned: true, n: S.looked[side] || 0 };
}
function better(draw) {
  const photo = draw && draw !== S.shown && partsFor(draw).map(part => part.photo).find(one => one.rough);
  return photo ? { ...photo.from, photo } : null;
}
// What is in the preview, and what it still needs from the frame. On the page of a single photo, maybe the other one of a pair.
const drawn = () => show.page === "photo" ? opened : show.page === "new" ? chosen?.items[chosen.at]?.photo : preview().draw;
function missing() {
  if (show.page === "frame") return preview().missing;
  if (show.page !== "photo" || !api.example || !opened?.ready || opened.prepared || companion(opened)) return null;
  const side = S.settings.frame.orientation, alone = turned(opened) && (opened.adjust.fit || S.settings.photos.turned_other_way) === "pairs" && partsFor(opened).length === 1;
  return alone && S.looked[side] !== "all" ? { turned: true, n: S.looked[side] || 0 } : better(opened);
}
let fetching = false;
async function fetchPhotos() {
  if (fetching) return;
  fetching = true;
  try {
    for (let next; S.mode === "ready" && (next = missing());) {
      const { looked } = S, side = S.settings.frame.orientation;
      $("frame").classList.toggle("working", !next.photo);
      const got = await (next.path ? api.other(next.path) : api.example(next.turned, next.n, !next.photo));
      const source = got && await canvasOf(got.file, got.shape).catch(() => null);
      if (looked !== S.looked) continue; // another photo is on the display: what arrived is of before
      if (next.photo) {
        next.photo.rough = false;
        if (source && got.id === next.photo.id) Object.assign(next.photo, { source, pixels: null });
      } else {
        if (source && !S.photos.some(one => one.id === got.id)) S.photos.push({ ...got, source, from: next });
        if (next.path) { if (!source) delete currentPhoto().adjust.with; } // it is no longer there
        else if (next.turned) looked[side] = got ? next.n + 1 : "all";
        else if (!got) Object.assign(looked, { first: true, portrait: "all", landscape: "all" });
        else { looked.first = true; S.current = got.id; }
      }
      paint(drawn(), !next.photo);
    }
  } catch (error) { console.error(error); setTimeout(fetchPhotos, 5000); } finally { fetching = false; }
  if (show.page === "frame") $("frame").classList.remove("working");
}

// The photo of its own page, and the one that people put together with it: at first the thumbnail, then a better copy. Those
// before are forgotten, or they would fill the memory of the phone.
let opened = null;
const loaded = new Set();
function openPhoto(photo) {
  opened = photo;
  const needed = [photo, photo.known && companion(photo)].filter(Boolean);
  for (const one of loaded) if (!needed.includes(one)) { for (const key of ["source", "pixels", "rough", "known", "ready"]) delete one[key]; loaded.delete(one); }
  for (const one of needed) if (!one.opening && !one.ready && !one.problem) loadPhoto(one);
}
async function loadPhoto(photo) {
  photo.opening = true;
  loaded.add(photo);
  const still = () => (opened === photo || companion(opened) === photo) && ["photo", "pair"].includes(show.page) && !photo.gone;
  const take = async ({ file, shape }, rough) => {
    while (!Engine.wasm) await api.wait(200);
    const pixels = photo.prepared && (rough ? await blurred(file) : Engine.open(new Uint8Array(await file.arrayBuffer()))), source = !photo.prepared && await canvasOf(file, shape);
    if (still()) { Object.assign(photo, photo.prepared ? { pixels } : { source, pixels: null }, { rough, ready: !rough }); show(!rough, true); }
  };
  try {
    if (!photo.thumb && !photo.asked) {
      photo.asked = true;
      const got = await api.thumbnail(photo).catch(() => { photo.asked = false; });
      if (got) { square(photo); const { file, shape, ...about } = got; Object.assign(photo, about); fill(photo, { file, shape }); }
    }
    if (photo.thumb) await take(photo.thumb, true).catch(console.error); // the better copy may still arrive
    if (!photo.prepared && still()) { photo.adjust = await api.own(photo); photo.with = photo.adjust.with; photo.known = true; if (still()) show(false, true); }
    const got = still() && await api.view(photo, still);
    if (got) {
      const { file, shape, ...about } = got;
      Object.assign(photo, about);
      await take(got, false);
    } else if (still() && photo.problem === "missing") S.stale = true; // the list was older than this
  } catch (error) { console.error(error); await api.wait(4000); } // and it tries again
  photo.opening = false;
  if (still() && !photo.ready) show(false, true);
}
// The thumbnail of a converted photo, as large as the display.
async function blurred(file) {
  const image = await createImageBitmap(file, { imageOrientation: "from-image" }), { width, height } = S.panel;
  const size = (image.width > image.height) === (width > height) ? [width, height] : [height, width];
  const c = h("canvas", { width: size[0], height: size[1] }).getContext("2d");
  c.drawImage(image, 0, 0, ...size);
  return c.getImageData(0, 0, ...size);
}

// Much like core/src/ui/screens.cpp writes them. parts: name and date of the photo, or of the two of a pair. prepared: a .pfr1
// file, which takes the whole screen, also below the bar with the day.
function writeTexts(c, w, h, parts, prepared) {
  const on = S.settings.on_photo, paper = "#f7f7f7", ink = "#402944";
  const small = on.bar_size === "small", low = on.bar_position === "bottom", bar = { none: 0, status: small ? 27 : 41, day: Engine.dayBar }[on.bar];
  const halves = Engine.halves(prepared ? [0, 0, w, h] : Engine.room(w, h, on), parts.length);
  c.font = "17px Ubuntu"; c.textBaseline = "middle";
  const warn = on.problem_icons && (S.problems.length || batteryLow());
  parts.forEach((photo, index) => {
    const missing = name => on[name] && !photo.drawn?.includes(name); // whoever converted it may have already written them
    const text = [missing("date") && photo.taken && day(photo.taken), missing("name") && photo.name].filter(Boolean).join(" · ");
    if (!text) return;
    const [vertical, side] = on.text_position.split("-");
    const half = halves[index], wide = c.measureText(text).width + 18, margin = 15;
    const x = half[0] + (side === "left" ? margin : side === "right" ? half[2] - wide - margin : (half[2] - wide) / 2);
    const y = vertical === "top" ? half[1] + margin + (half[1] === 0 && !low ? bar : 0) : half[1] + half[3] - 30 - margin - (half[1] + half[3] === h && low ? bar : 0);
    c.fillStyle = paper; c.beginPath(); c.roundRect(x, y, wide, 30, 7); c.fill();
    c.fillStyle = ink; c.fillText(text, x + 9, y + 16);
  });
  if (on.bar === "day") writeDay(c, w, low ? h - bar : 0, bar, paper, ink);
  if (on.bar === "status") {
    const top = low ? h - bar : 0, middle = top + bar / 2;
    c.fillStyle = paper; c.fillRect(0, top, w, bar);
    c.fillStyle = ink; c.fillRect(30, low ? top - 1 : bar, w - 60, 1);
    if (small) c.font = "13px Ubuntu";
    c.fillText(moment(S.now || Date.now()), 30, middle + 1);
    if (S.battery.percent != null) {
      const level = S.battery.percent + "%", x = w - 30 - c.measureText(level).width, k = small ? .65 : 1;
      c.fillText(level, x, middle + 1);
      c.strokeStyle = ink; c.lineWidth = 2 * k; c.strokeRect(x - 34 * k, middle - 6 * k, 24 * k, 12 * k); c.fillRect(x - 31 * k, middle - 3 * k, 18 * k * S.battery.percent / 100, 6 * k); c.fillRect(x - 9 * k, middle - 3 * k, 3 * k, 6 * k);
    }
  }
  if (warn && on.bar !== "status") { // the status bar has its own icons
    if (low) h -= bar;
    c.fillStyle = paper; c.beginPath(); c.roundRect(w - 62, h - 62, 47, 47, 8); c.fill();
    c.fillStyle = "#c62c25"; c.beginPath(); c.moveTo(w - 38.5, h - 55); c.lineTo(w - 22, h - 25); c.lineTo(w - 55, h - 25); c.fill();
    c.fillStyle = paper; c.fillRect(w - 40, h - 45, 3, 10); c.fillRect(w - 40, h - 32, 3, 3);
  }
}
// The bar with the day on the left and the weather on the right.
function writeDay(c, w, top, height, paper, ink) {
  const { weather } = S, now = new Date(S.now || Date.now()), middle = top + height / 2, margin = 30;
  const lines = (x, above, below) => {
    c.fillStyle = ink;
    c.font = "bold 22px Ubuntu"; c.fillText(above, x, middle - 12);
    c.font = "17px Ubuntu"; c.fillText(below, x, middle + 15);
  };
  const wide = (...both) => Math.max(...["bold 22px Ubuntu", "17px Ubuntu"].map((font, i) => { c.font = font; return c.measureText(both[i]).width; }));
  const name = part => now.toLocaleDateString(locale, { [part]: "long" });
  c.fillStyle = paper; c.fillRect(0, top, w, height);
  c.fillStyle = ink; c.font = "bold 46px Ubuntu"; c.fillText(now.getDate(), margin, middle + 2);
  const left = margin + c.measureText(now.getDate()).width + 11;
  lines(left, name("month"), name("weekday"));
  if (!weather) return;
  const degrees = `${weather.high}° / ${weather.low}°`, sky = t("sky." + weather.sky), x = w - margin - wide(degrees, sky);
  lines(x, degrees, sky);
  drawSky(c, weather.sky, x - 64, middle - 28, 55, paper, ink);
  c.fillRect(Math.round((left + wide(name("month"), name("weekday")) + x - 64) / 2), middle - 23, 1.5, 46);
}
// The same shapes as core/src/ui/canvas.cpp, on a square of 1.
function drawSky(c, sky, x, y, size, paper, ink) {
  const cloud = (dx, dy, k) => [[ink, 0], [paper, .05]].forEach(([color, less]) => {
    c.fillStyle = color;
    for (const [px, py, r] of [[.3, .56, .18], [.52, .42, .24], [.75, .57, .17]]) { c.beginPath(); c.arc(dx + px * k, dy + py * k, r * k - less, 0, 7); c.fill(); }
    c.beginPath(); c.roundRect(dx + .14 * k + less, dy + .46 * k + less, .76 * k - 2 * less, .28 * k - 2 * less, .13 * k - less); c.fill();
  });
  const line = (color, width, ...points) => { c.strokeStyle = color; c.lineWidth = width; c.beginPath(); points.forEach(([px, py], i) => i ? c.lineTo(px, py) : c.moveTo(px, py)); c.stroke(); };
  const sun = (cx, cy, k) => [[ink, .032], ["#fff700", 0]].forEach(([color, more]) => {
    c.fillStyle = color; c.beginPath(); c.arc(cx, cy, .2 * k + more, 0, 7); c.fill();
    for (let i = 0; i < 8; i++) { const a = i * Math.PI / 4, at = r => [cx + r * k * Math.cos(a), cy + r * k * Math.sin(a)]; line(color, 2 * (.055 * k + more), at(.34), at(.43)); }
  });
  c.save(); c.translate(x, y); c.scale(size, size); c.lineCap = "round"; c.lineJoin = "round";
  if (sky === "clear") sun(.5, .5, 1.1);
  else if (sky === "partly_cloudy") { sun(.66, .34, .78); cloud(.02, .22, .84); }
  else if (sky === "cloudy") { cloud(.36, .06, .62); cloud(0, .2, .86); }
  else {
    cloud(0, -.16, 1);
    for (let i = 0; i < 3; i++) {
      const cx = .3 + .22 * i;
      if (sky === "rain") line("#2f55c4", .064, [cx + .03, .72], [cx - .04, .9]);
      if (sky === "snow") { c.fillStyle = "#2f55c4"; c.beginPath(); c.arc(cx, i === 1 ? .9 : .76, .055, 0, 7); c.fill(); }
      if (sky === "fog" && i < 2) line(ink, .05, [.2 + .1 * i, .76 + .13 * i], [.72 + .1 * i, .76 + .13 * i]);
    }
    if (sky === "storm") {
      const bolt = [[.6, .05], [.2, .56], [.46, .56], [.38, .95], [.8, .4], [.54, .4], [.6, .05]].map(([px, py]) => [.28 + .46 * px, .46 + .54 * py]);
      line(ink, .07, ...bolt); c.fillStyle = "#fff700"; c.fill();
    }
  }
  c.restore();
}

// photo: one to convert, or one already converted, such as S.shown.
let painted = "", dissolve = 0;
function paint(photo, slowly) {
  const canvas = $("picture"), ready = photo?.pixels && (photo === S.shown || photo.prepared);
  const c = canvas.getContext("2d", { willReadFrequently: true });
  const [w, h] = ready ? [photo.pixels.width, photo.pixels.height]
    : (S.panel.width > S.panel.height) === portrait() ? [S.panel.height, S.panel.width] : [S.panel.width, S.panel.height];
  $("frame").classList.toggle("landscape", w > h);
  if (!Engine.wasm) return;
  if (!ready && !photo?.source) photo = null; // it is arriving
  const parts = photo && !ready ? partsFor(photo) : [], shown = photo === S.shown ? S.photo : ready ? [photo] : parts.map(part => part.photo);
  const key = JSON.stringify([w, ready && [photo.tag, photo.path, photo.rough, photo.drawn], parts.map(part => [part.photo.id, part.photo.path, part.photo.rough, part.image, part.fit]), S.settings.on_photo, S.weather, S.battery, S.problems, locale]);
  if (key === painted) return;
  painted = key;
  cancelAnimationFrame(dissolve);
  const before = slowly && canvas.width === w && canvas.height === h ? c.getImageData(0, 0, w, h) : null;
  canvas.width = w; canvas.height = h;
  canvas.setAttribute("aria-label", photo ? `${t("wall.label")}: ${shown.map(one => one.name).join(", ")}` : t("wall.label"));
  if (!photo) { c.fillStyle = "#f7f7f7"; c.fillRect(0, 0, w, h); return; }
  c.putImageData(ready ? photo.pixels : Engine.render(portrait(), parts, S.settings.on_photo), 0, 0);
  writeTexts(c, w, h, shown, ready && (photo === S.shown ? S.prepared : photo.prepared));
  if (!before || matchMedia("(prefers-reduced-motion: reduce)").matches) return;

  // The new photo takes the place of the old one a dot at a time, like ink.
  const after = new Uint32Array(c.getImageData(0, 0, w, h).data.buffer), mix = new Uint32Array(before.data.buffer);
  const start = performance.now();
  const bayer = (x, y) => { let v = 0; for (let bit = 0; bit < 3; bit++) { const a = x >> bit & 1, b = y >> bit & 1; v = v << 2 | (a ^ b) << 1 | b; } return v; };
  const order = Array.from({ length: 64 }, (_, i) => bayer(i & 7, i >> 3));
  const step = now => {
    const level = (now - start) / 1100 * 64;
    for (let y = 0, i = 0; y < h; y++) for (let x = 0; x < w; x++, i++) if (order[(y & 7) << 3 | x & 7] <= level) mix[i] = after[i];
    c.putImageData(before, 0, 0);
    if (level < 64) dissolve = requestAnimationFrame(step);
  };
  c.putImageData(before, 0, 0);
  dissolve = requestAnimationFrame(step);
}

// --- Frame of the page ---

function bar(content, kind = "") {
  $("bar").className = kind;
  $("bar").replaceChildren(...[content].flat().filter(Boolean));
}
let usualBar = () => bar(null), barTimer = 0;
// What was pressed takes a while: the page says it at once, and until then it does not take anything else. Nor does it ask the
// frame for what nobody is waiting for, because the frame answers one request at a time.
let doing = false;
async function during(text, work) {
  clearTimeout(barTimer);
  barTimer = 0;
  doing = true;
  bar(h("div", { class: "doing" }, wheel(), h("span", {}, text)));
  $("page").inert = $("top").inert = $("nav").inert = true;
  try { return await work(); } finally {
    doing = false;
    $("page").inert = $("top").inert = $("nav").inert = false;
    if (!barTimer) usualBar(); // otherwise it is already saying how it went
    fetchThumbnails();
    measure();
  }
}
function say(text, action) {
  clearTimeout(barTimer);
  bar(h("div", {}, h("span", {}, text), action));
  barTimer = setTimeout(() => { barTimer = 0; usualBar(); }, action ? 9000 : 4000);
}
function setBar(draw, keepMessage) { usualBar = draw; if (doing || (keepMessage && barTimer)) return; clearTimeout(barTimer); barTimer = 0; draw(); }

function ask(title, text, action, kind = "danger", other = t("cancel")) {
  return new Promise(answer => {
    const dialog = $("ask");
    dialog.replaceChildren(h("h2", {}, title), h("p", {}, text), h("div", { class: "buttons" },
      button(action, () => dialog.close("yes"), kind), other && button(other, () => dialog.close(""))));
    dialog.onclose = () => answer(dialog.returnValue === "yes");
    dialog.returnValue = "";
    dialog.showModal();
  });
}

// What the buttons of the frame do: the gestures of core/src/app/flow.cpp, which depend on how long NEXT is held and on what the
// display shows.
function showKeys() {
  const light = S.features.led && S.settings.frame.led;
  const rows = list => h("dl", {}, list.map(([name, what, led]) => h("div", {}, h("dt", {}, name),
    led && light && h("dd", { class: "led" }, h("i", { class: led }), t("keys.led." + led)), h("dd", {}, what))));
  const hold = (name, led) => [t("keys." + name), t(name === "short" && direct() ? "keys.short.same" : `keys.${name}.what`), led];
  const dialog = h("dialog", { class: "keys", "aria-labelledby": "keys", onclose: () => dialog.remove() },
    h("h2", { id: "keys", tabindex: -1, autofocus: true }, t("keys.title")),
    h("h3", {}, "NEXT"), h("p", {}, t("keys.next"), light && " " + t("keys.next.led")),
    rows([hold("short", "white"), hold("long", "blue"), hold("cancel", "blinking"), hold("reset", "red")]),
    h("h3", {}, t("keys.elsewhere")), h("p", {}, t("keys.elsewhere.what")),
    rows(["connect", "photos", "problem", "battery", "erase", "welcome"].map(name => [t("keys.on." + name), t(`keys.on.${name}.what`)])),
    h("h3", {}, "RST"), h("p", {}, t("keys.rst")),
    h("div", { class: "buttons" }, button(t("close"), () => dialog.close(), "main wide")));
  document.body.append(dialog);
  dialog.showModal();
}

async function finish() { await api.done(); S.mode = "finished"; show(); }
// The frame may still answer for a while, or for as long as its cable is plugged in.
async function goOn() { S.mode = await during(t("away.looking"), () => api.reach()); show(); }
const batteryLow = () => S.battery.percent != null && S.battery.percent < 20 && !S.battery.cable;
// redrawing: the display is changing because of a button of this page. pending: something changed after it was last drawn.
// again: it has to be drawn once more, as soon as it has finished.
let redrawing = false, pending = false, again = false;
const changing = () => redrawing || (S.refreshing && S.display === "photo");
async function redraw(change = () => api.refresh()) {
  if (redrawing) { again = true; return show(); }
  redrawing = true;
  do {
    pending = again = false;
    show();
    try { await change(); } catch {} // watch() will tell if the frame is no longer there
    change = () => api.refresh();
  } while (again);
  redrawing = false;
  show(true);
}
const changePhoto = photo => redraw(() => photo ? api.show(photo) : api.next());

// It stays there as long as the display does not show the last changes: when they will be seen, and how to see them now.
function changesBar() {
  const line = (text, action) => bar(h("div", {}, h("span", { role: "status" }, text), action));
  const late = S.display !== "connect" && (pending || (S.outdated && !S.prepared && !redrawing));
  if (changing()) return line(again ? t("frame.updating.again") : late ? t("saved.late") : t("frame.updating"), late && !again && link(t("saved.again"), () => redraw()));
  if (!late) return bar(null);
  line(S.settings.change.by_itself && S.next_change ? t("saved.next", { time: clock(S.next_change) }) : t("saved.press"), link(t("saved.now"), () => redraw()));
}
// Something that is seen on the display has been saved.
function saved(text = t("saved.done")) {
  if (S.display !== "connect") pending = true;
  show();
  if (S.display === "connect") say(text);
}

async function save(patch, visible) {
  if (await api.save(patch).catch(() => false) === false) { show(); return say(t("saved.not")); }
  if ((patch.photos?.folder ?? patch.photos?.source) != null && api.example) Object.assign(S, { photos: [], looked: {}, list: null }); // they were the other ones
  if (visible) return saved();
  show();
  say(t("saved"));
}

const go = hash => { location.hash = hash; };
const photoAt = argument => argument && S.list?.find(photo => photo.path === decodeURIComponent(argument));
function show(slowly, keepMessage) {
  const focus = document.activeElement?.dataset.key, scroll = scrollY, along = document.querySelector(".strip")?.scrollLeft;
  let [name, argument] = location.hash.slice(1).split("/");
  const ready = S.mode === "ready";
  if (!ready) name = S.mode;
  else if (!(S.pages.includes(name) || name === "skipped" || (name === "new" && chosen)) && !(["photo", "pair"].includes(name) && photoAt(argument))) name = S.pages[0];
  if (!ready) $("page").inert = false; // the frame is gone while it was doing something
  document.documentElement.lang = locale;
  const view = { wall: "", photo: null, back: null, bar: () => bar(null) };
  const content = pages[name](argument, view);
  show.page = name;
  const tab = { photo: "photos", pair: "photos", new: "photos", skipped: "photos" }[name] || name;
  document.title = ready ? `${t("nav." + tab)} – Photo Frame` : "Photo Frame";
  const walled = ready && S.pages.includes("frame");
  document.body.className = walled ? "walled" : ready ? "" : "alone";
  $("wall").hidden = !walled;
  $("wall").className = view.wall || "desk";
  document.body.classList.toggle("desk", !view.wall);
  $("nav").hidden = !ready;
  $("nav").replaceChildren(...S.pages.map(page => h("a", { href: "#" + page, "aria-current": page === tab && "page" }, h("i", {}, icon(page)), t("nav." + page))));
  $("top").replaceChildren(...[
    view.back && button(icon("back"), view.back, "", { "aria-label": t("back") }),
    ready && S.display === "connect" && name !== "photos" && name !== "new" && button(t("done"), finish, "end"),
    (name === "setup" || name === "code") && button(NAMES[locale === "it" ? "en" : "it"], () => language(locale === "it" ? "en" : "it"), "end"),
  ].filter(Boolean));
  document.body.classList.toggle("back", !!view.back);
  $("page").replaceChildren(...[content].flat(9).filter(Boolean));
  if (walled) {
    paint(view.photo || S.shown || currentPhoto(), slowly);
    $("frame").classList.toggle("working", !!view.waiting);
    fetchPhotos();
  }
  watchTiles();
  setBar(view.bar, keepMessage);
  if (focus) document.querySelector(`[data-key="${CSS.escape(focus)}"]`)?.focus({ preventScroll: true });
  if (show.last === name + argument) scrollTo(0, scroll); else scrollTo(0, 0);
  if (along) document.querySelector(".strip")?.scrollTo(along, 0);
  show.last = name + argument;
}
function language(code) {
  locale = code;
  try { localStorage.language = code; } catch {}
  painted = "";
  show();
}

// --- Photos ---

// A photo in the list, whole: one sees at once which way it is turned. It stays the same when the page is drawn again, or it
// would blink.
function square(photo) {
  if (!photo.img) {
    photo.img = h("img", { alt: "", draggable: "false" });
    photo.img.photo = photo;
    if (photo.thumb || photo.small) fill(photo, photo.thumb || { file: photo.small });
  }
  return photo.img;
}
// It is as large as it can be, and black bands around a thumbnail are cut.
function fill(photo, { file, shape }) {
  const { img } = photo;
  photo.thumb = { file, shape };
  img.onload = () => {
    const ratio = shape ? shape[0] / shape[1] : img.naturalWidth / img.naturalHeight;
    photo.wide ??= ratio > 1;
    img.style.aspectRatio = ratio;
    img.style[ratio > 1 ? "height" : "width"] = "auto";
  };
  img.src = URL.createObjectURL(file);
}

// Only the squares that are on the screen, or about to be, ask for their thumbnail: there may be thousands of photos.
const near = new Set();
const watcher = new IntersectionObserver(tiles => {
  for (const { target, isIntersecting } of tiles) {
    if (target.photo) isIntersecting ? near.add(target.photo) : near.delete(target.photo);
    else if (isIntersecting) { most += 60; show(); } // the end of the list
  }
  fetchThumbnails();
}, { rootMargin: "400px" });
function watchTiles() {
  watcher.disconnect();
  near.clear();
  document.querySelectorAll(".tile img, #more").forEach(one => watcher.observe(one));
}
let asking = 0;
async function fetchThumbnails() {
  while (asking < 2 && !doing) {
    const photo = [...near].find(one => !one.thumb && !one.asked);
    if (!photo) return;
    asking++;
    photo.asked = true;
    api.thumbnail(photo).then(got => {
      if (!got) return photo.img.replaceWith(photo.img = h("span", { class: "unseen" }, photo.name)); // it cannot be opened
      const { file, shape, ...about } = got;
      Object.assign(photo, about);
      fill(photo, { file, shape });
    }, async () => { await api.wait(3000); photo.asked = false; }).finally(() => { asking--; fetchThumbnails(); });
  }
}

// shape: width and height of the photo, when the file is a thumbnail that may have black bands around it.
async function canvasOf(file, shape) {
  const image = await createImageBitmap(file, { imageOrientation: "from-image" });
  const ratio = shape ? shape[0] / shape[1] : image.width / image.height;
  const wide = Math.min(image.width, image.height * ratio), high = Math.min(image.height, image.width / ratio);
  const scale = Math.min(1, 1600 / Math.max(wide, high));
  const source = h("canvas", { width: Math.round(wide * scale), height: Math.round(high * scale) });
  source.getContext("2d", { willReadFrequently: true }).drawImage(image, (image.width - wide) / 2, (image.height - high) / 2, wide, high, 0, 0, source.width, source.height);
  return source;
}
// Which way the photos are turned: see api.remember(). todo: those on this page that are still unknown.
let todo = [], measuring = false;
async function measure() {
  if (measuring || doing || !todo.length || !api.sizes) return;
  measuring = true;
  try {
    while (todo.length && S.mode === "ready" && !doing) {
      const some = todo.slice(0, 32);
      (await api.sizes(some)).forEach((size, i) => { some[i].wide = size && size[0] > size[1]; });
      show(false, true);
    }
    api.remember();
  } catch { await api.wait(3000); }
  measuring = false;
}
const isSide = (photo, side) => photo.wide != null && photo.wide === (side === "landscape");

// From now on the two photos share the screen. Without the second, the first is on its own again.
async function join(first, second) {
  if (!await api.together(first, second).catch(() => false)) { say(t("saved.not")); return false; }
  for (const photo of [first, second]) if (photo) for (const one of [photo, S.list.find(one => one.path === photo.with)]) if (one) {
    delete one.with; delete one.adjust.with; delete one.adjust.second;
  }
  if (second) {
    first.with = first.adjust.with = second.path;
    second.with = second.adjust.with = first.path;
    second.adjust.second = true;
  }
  if (api.example) Object.assign(S, { photos: [], looked: {} });
  return true;
}
function cannotJoin(first, second) {
  const ready = [first, second].find(photo => photo.prepared), other = portrait() ? "landscape" : "portrait";
  const why = ready ? t("pair.prepared", { name: ready.name }) : [first, second].every(photo => photo.wide != null && !isSide(photo, other)) && t("pair.only." + other);
  return why && ask(t("pair.cannot"), why, t("ok"), "main", "").then(() => true);
}
let joining = null; // the photo chosen to go with the one of this page
async function putTogether(first, second) {
  if (await cannotJoin(first, second)) return;
  joining = second;
  show(false, true); // it is marked at once
  const joined = await during(t("pair.joining"), () => join(first, second));
  joining = null;
  if (!joined) return show(false, true);
  selecting = null;
  go("photo/" + encodeURIComponent(first.path));
  await new Promise(done => addEventListener("hashchange", done, { once: true })); // it draws the page, and would hide the message
  [first, second].some(isShown) ? saved(t("pair.joined")) : say(t("pair.joined"));
}
const isShown = photo => S.photo.some(one => one.path === photo.path) || leaving.includes(photo);

let listing = false;
async function fetchList() {
  if (listing) return;
  listing = true;
  try { await api.list(); } catch { await api.wait(3000); }
  listing = false;
  show();
}

async function erase(photos) {
  show();
  const failed = await during(t("photos.deleting"), () => api.erase(photos).catch(() => photos.length));
  show();
  say(failed ? tn("photos.not_deleted", failed) : tn("photos.deleted", photos.length));
}

// Photos chosen on the phone that are still there: people look at them and adjust them before they leave. at: the one being
// adjusted. They all stay in the memory of the phone, and sending the most takes about one minute with this page open.
const MOST = 20;
let chosen = null;
const chosenPhotos = () => chosen ? chosen.items.map(item => item.photo).filter(Boolean) : [];
const openFile = item => item.opening ||= Files.open(item.file, S.panel).then(photo => {
  photo.wide = photo.source.width > photo.source.height;
  return item.photo = Object.assign(photo, { path: "new/" + item.number, id: "new/" + item.number, known: true });
});
const unopened = (item, why) => why === "panel" ? `${item.file.name}: ${t("skipped.panel")}` : t("photos.unreadable", { name: item.file.name });
// On the network of the frame Android opens this page in a window of its own ("Sign in to network"), which cannot open files.
// Meanwhile the browser uses the mobile data, because that network has no internet. An address that Android does not know makes
// it offer the browser: who accepts also accepts the network. See CaptivePortalLoginActivity in the source of Android.
const inSystemWindow = () => (S.wifi.own || S.wifi.lost) && /Android.*; wv\)/.test(navigator.userAgent);
// Phones leave a network without internet on their own, and then nothing reaches the frame.
const ownNetwork = () => (S.wifi?.own || S.wifi?.lost) && [h("p", {}, t("own.check", { network: S.hotspot })), h("p", {}, t("own.mobile")), h("p", {}, t("own.again"))];
function pickFiles(input) {
  if (!inSystemWindow()) return input.click();
  const dialog = $("ask");
  dialog.replaceChildren(h("h2", {}, t("window.title")), h("p", {}, t("window.what")), h("div", { class: "buttons" },
    h("a", { class: "button main", href: "photoframe:browser" }, t("window.open")), button(t("cancel"), () => dialog.close())));
  dialog.onclose = null;
  dialog.showModal();
}
async function addFiles(files) {
  if (files.length > MOST) {
    if (!await ask(t("new.too_many", { n: MOST }), t("new.too_many.what", { total: files.length, n: MOST }), t("new.first", { n: MOST }), "main")) return;
    files = files.slice(0, MOST);
  }
  const mine = chosen = { items: files.map((file, number) => ({ file, number, progress: 0 })), at: 0 };
  if (direct() && files.length > 2) mine.picking = new Set();
  go("new");
  for (const item of [...mine.items]) {
    try { await openFile(item); } catch (why) {
      if (chosen !== mine) return;
      await ask(t("photos.skipped.one", { n: 1 }), unopened(item, why), t("ok"), "main", "");
      const index = mine.items.indexOf(item);
      mine.items.splice(index, 1);
      if (mine.at > index || mine.at === mine.items.length) mine.at = Math.max(0, mine.at - 1);
    }
    if (chosen !== mine) return;
    if (!mine.items.length) return leaveChosen();
    show(false, true);
  }
  if (mine.picking || !direct() || mine.items.length < 2) return;
  if (mine.items.every(sideways)) return pickChosen(...mine.items);
  mine.picking = new Set();
  show();
}
function leaveChosen() { chosen = null; go("photos"); show(); }
// Without the card only what goes on the display can leave: one photo, or two turned the other way. Among those chosen on the
// phone people tap the ones they want: picking has the first of two, and all the others wait in case they go back.
const sideways = item => !!item.photo && !item.photo.prepared && isSide(item.photo, portrait() ? "landscape" : "portrait");
async function pick(item) {
  const { picking } = chosen, [first] = picking;
  if (picking.delete(item)) return show();
  if (!first && !sideways(item)) return pickChosen(item);
  if (first && await cannotJoin(first.photo, item.photo)) return;
  picking.add(item);
  if (picking.size === 2) pickChosen(...picking); else show();
}
function pickChosen(...items) {
  Object.assign(chosen, { all: chosen.items, items, at: 0, picking: null });
  if (items.length === 2) pairChosen(...items.map(item => item.photo)); else show();
  scrollTo(0, 0);
}
function pickAgain() {
  partChosen();
  Object.assign(chosen, { items: chosen.all, all: null, picking: new Set() });
  show();
}
// Another one to put with the photo already chosen. Or one of the two is not wanted any more.
async function addOther(file) {
  const mine = chosen, [first] = mine.items, item = { file, number: Math.max(...(mine.all || mine.items).map(one => one.number)) + 1, progress: 0 };
  try { await during(t("new.opening"), () => openFile(item)); } catch (why) {
    return chosen === mine && ask(t("photos.skipped.one", { n: 1 }), unopened(item, why), t("ok"), "main", "");
  }
  if (chosen !== mine || await cannotJoin(first.photo, item.photo)) return;
  mine.items = [first, item];
  mine.all?.push(item);
  pairChosen(first.photo, item.photo);
}
function dropChosen(photo) {
  partChosen();
  Object.assign(chosen, { items: chosen.items.filter(item => item.photo !== photo), at: 0 });
  show();
}
function partChosen() { for (const { adjust } of chosenPhotos()) { delete adjust.with; delete adjust.second; } }
function pairChosen(first, second) {
  first.adjust.with = second.path; second.adjust.with = first.path;
  second.adjust.second = true; delete first.adjust.second;
  chosen.items.sort((a, b) => !!a.photo.adjust.second - !!b.photo.adjust.second);
  show(false, true);
}
// Only those in the preview stay open.
function openChosen(needed) {
  for (const photo of chosenPhotos()) {
    if (photo.prepared) continue;
    if (!needed.includes(photo)) photo.source = photo.pixels = null;
    else if (!photo.source && !photo.opening) photo.opening = canvasOf(photo.body).then(source => { Object.assign(photo, { source, pixels: null, opening: null }); show(false, true); });
  }
}
function sendChosen() {
  queue = chosen.items;
  const pair = queue.length === 2 && together(queue[0].photo).length === 2;
  for (const item of queue) item.pair = pair;
  chosen = null;
  go("photos");
  return sendQueue();
}
// Without the SD card and without Drive, the frame only has the photo that the phone sent last, or the two that share the
// screen. They go straight to the display and stay there until others take their place: there is no list.
// With the card they all stay there, in a list of their own, but even so the display only changes when people want.
const fromPhone = () => S.settings.photos.source === "internal", direct = () => fromPhone() && !S.card.present;
let leaving = []; // those on their way to the display, which still shows the ones before
async function showSent(...photos) {
  if (photos.length === 2 && !await join(...photos)) return show();
  leaving = photos;
  const behind = S.display === "connect";
  await redraw(() => api.show(photos[0], !behind)); // then this page is over, and the new picture can wait
  leaving = [];
  if (direct()) S.list = (S.list || []).filter(photo => photos.includes(photo)); // those before are gone
  if (behind && S.display === "connect") return finish(); // it was chosen to see it there
  show(true);
}
// Always on the screen until all of them have arrived. While there is nothing to measure, the line moves by itself.
function sendingBar() {
  const at = queue.findIndex(item => !item.done), { photo, progress } = queue[at], percent = Math.round(progress * 100), many = queue.length > 1, moving = percent > 0 && percent < 100;
  const text = !photo ? t("new.opening") : percent === 100 ? t("sending.writing") : t(many ? "sending.many" : "sending.one", { n: at + 1, total: queue.length });
  const number = h("span", { class: "percent" }, moving && percent + "%"), style = moving ? `width:${percent}%` : "", before = document.querySelector("#bar .sending");
  if (before?.dataset.text === text && before.dataset.moving === String(moving)) { // the same wheel goes on turning
    before.querySelector(".percent").replaceWith(number);
    before.querySelector("i").style = style;
    return;
  }
  bar(h("div", { class: "sending", "data-text": text, "data-moving": String(moving) }, wheel(), h("span", { role: "status" }, h("b", {}, text), h("small", {}, t("sending.stay"))), number,
    h("div", { class: "progress" + (moving ? "" : " unknown") }, h("i", { style }))));
}
async function sendQueue() {
  const waiting = queue.filter(item => !item.done);
  waiting.forEach(item => { item.progress = 0; });
  for (const item of waiting) {
    show();
    const skip = (title, text, action, other) => { queue = queue.filter(one => one !== item); return ask(title, text, action, "main", other); };
    try { await openFile(item); } catch (why) {
      if (await skip(t("photos.skipped.one", { n: 1 }), unopened(item, why), t("continue"))) continue;
      queue = queue.filter(one => one.done);
      break;
    }
    show();
    let error;
    try {
      error = await api.upload(item.photo, progress => { item.progress = progress; if (show.page === "photos") setBar(sendingBar); });
    } catch { queue.forEach(one => { if (!one.done) one.progress = null; }); return show(); }
    if (error === "full") {
      queue = queue.filter(one => one.done);
      await ask(t("photos.card_full"), t("photos.card_full.what"), t("continue"), "main", "");
      break;
    }
    if (error) { await skip(t("photos.skipped.one", { n: 1 }), `${item.file.name}: ${t("skipped.damaged")}`, t("continue"), ""); continue; }
    item.done = true;
    item.added = S.list[0];
    if (direct() && api.example) { // the page can go on adjusting it, without asking the frame for it
      const { source, pixels } = item.photo;
      if (source) { Object.assign(item.added, { source, pixels, known: true, ready: true }); loaded.add(item.added); }
    }
    if (api.example) item.photo = item.opening = null; // the list has its thumbnail
  }
  const added = queue.filter(item => item.done);
  queue = [];
  const photos = added.map(item => item.added), pair = added.length === 2 && added[0].pair;
  if (direct() && added.length) return showSent(...photos);
  if (fromPhone() && added.length && (pair || added.length === 1 || !S.photo.length)) return showSent(...pair ? photos : [photos[0]]); // the others wait in the list
  if (pair) await join(...photos);
  show(true);
  if (added.length) say(tn("photos.added", added.length));
}

// --- Google Drive ---

// back: what Google wrote in the address, until it is used. failed: what went wrong while signing in. left: Google does not know
// that people have signed out. path: the folders opened one inside the other, with what was found there.
const SITE = "sephiroth74.github.io/esp32-photo-frame"; // without a verified name, Google shows the site of the app instead
const google = { back: null, connecting: false, failed: "", left: false, path: [] };
function comeBack() {
  const found = /^#drive\?(.+)/.exec(location.hash);
  if (!found) return;
  google.back = Object.fromEntries(new URLSearchParams(found[1]));
  history.replaceState(null, "", location.pathname + location.search + "#drive"); // it is good only once
}
async function connect() {
  const { state, code, error } = google.back || {};
  if (google.connecting || !google.back) return;
  Object.assign(google, { back: null, connecting: true, failed: "", left: false, path: [] });
  google.failed = error === "access_denied" ? "denied" : error || !code ? "refused" : await api.drive_finish(state, code).catch(() => "gone");
  google.connecting = false;
  if (!google.failed && !S.drive.folder) go("#drive/folders"); else show();
}
async function look_in(folder) {
  if (folder.looking || folder.inside) return;
  folder.looking = true;
  const inside = await api.drive_look(folder.id).catch(() => ({ problem: "gone" }));
  Object.assign(folder, { looking: false, problem: inside.problem, inside: inside.problem ? null : inside });
  if (show.page === "drive") show();
}
// Among the sources of the photos: until there is a folder, choosing it leads to where people turn it on.
function driveSource() {
  const { state, folder } = S.drive, to = state !== "on" ? "#drive" : "#drive/folders";
  const link = t(state === "off" ? "frame.source.drive_on" : state === "expired" ? "drive.sign_in" : folder ? "drive.change" : "drive.choose");
  return ["drive", [folder || t("frame.source.drive_off"), h("a", { href: to }, link)], false, !folder && to];
}
function folders(view) {
  const { path } = google;
  if (!path.length) path.push({ id: "root", name: t("drive.mine"), top: true });
  const here = path.at(-1), { inside, problem } = here;
  view.back = () => { if (path.length === 1) return go("#drive"); path.pop(); show(); };
  if (!problem) look_in(here);
  const row = (folder, picture = "folder") => h("li", {}, h("button", { type: "button", onclick: () => { path.push(folder); show(); scrollTo(0, 0); } }, icon(picture), h("span", {}, folder.name), icon("next")));
  const choose = async () => {
    const chosen = await during(t("drive.looking"), () => api.drive_choose(here).catch(() => false));
    if (!chosen) return say(t("saved.not"));
    go("#drive");
    say(t("saved"));
  };
  if (problem) return [h("h1", {}, here.name), h("div", { class: "notice" }, h("h2", {}, t("drive.failed.look")), h("p", {}, t("drive.error." + problem)), h("div", { class: "buttons" },
    problem === "sign_in" ? h("a", { class: "button", href: "#drive" }, t("drive.sign_in")) : button(t("retry"), () => { here.problem = ""; show(); })))];
  const shared = here.id === "root" && { id: "shared", name: t("drive.shared"), top: true }, { photos, more } = inside || {};
  return [h("h1", {}, here.top && path.length === 1 ? t("drive.choose") : here.name), here.top && path.length === 1 && h("p", {}, t("drive.choose.what")),
    !inside ? loading(t("drive.looking")) : [
      !here.top && [h("p", {}, !photos ? t("drive.here.none") : more ? t("drive.here.more", { n: photos }) : tn("drive.here", photos)),
        h("div", { class: "buttons top" }, button(t("drive.use_folder"), choose, "main wide"))],
      inside.folders.length || shared ? h("ul", { class: "list" }, shared && row(shared, "people"), inside.folders.map(folder => row({ ...folder }))) : h("p", { class: "small" }, t("drive.no_folders")),
      more && here.top && h("p", { class: "small gap" }, t("drive.more_folders"))]];
}

// The texts of the display have no full stop at the end.
const remedy = problem => t(`problem.${problem.id}.fix`, { button: "NEXT" }) + ".";
function problemNotice(problem, action) {
  return h("div", { class: "notice" }, h("h2", {}, t("problem." + problem.id)), h("p", {}, remedy(problem)), action && h("div", { class: "buttons" }, action));
}

// They change all the time: every visit to the page asks for them again.
async function fetchDetails() {
  if (fetchDetails.busy || (S.details && show.last?.startsWith("info"))) return;
  fetchDetails.busy = true;
  try { S.details = await api.details(); } catch { await api.wait?.(3000); }
  fetchDetails.busy = false;
  if (show.page === "info") show();
}

const tile = (photo, label, onclick, ...over) => h("button", {
  type: "button", class: "tile", "aria-label": label + (photo.with ? ", " + t("pair.with", { name: nameAt(photo.with) }) : ""), "aria-pressed": selecting ? String(selecting.has(photo)) : joining === photo && "true", "data-key": "photo" + photo.path, onclick,
}, square(photo), photo.with && h("span", { class: "joined" }, drawing(portrait(), portrait() ? [[6, 6, 36, 29], [6, 39, 36, 29]] : [[6, 6, 29, 36], [39, 6, 29, 36]])), over);
const nameAt = path => S.list.find(photo => photo.path === path)?.name || path;
const dithering = name => name === "ordered" ? t("adjust.ordered") : name.replace(/(^|-)\w/g, letter => letter.toUpperCase());
const strengthSlider = (value, onchange, key = "") => slider(key + "strength", t("adjust.strength"), Math.round(value * 100) + "%", { min: 0, max: 100, step: 5, value: value * 100, class: "plain" }, (value, final) => { onchange(value / 100, final); return value + "%"; });
// What people can adjust of one photo. key: for those of the second one, when there are two on the page.
function controls(photo, keep, key = "") {
  const image = { ...S.settings.image, ...photo.adjust }, own = Object.keys(photo.adjust).filter(name => name !== "with" && name !== "second");
  const change = (name, value, final = true) => { if (value == null) delete photo.adjust[name]; else photo.adjust[name] = value; final ? keep(photo) : paint(photo); };
  return [
    sliders(image, change, key),
    picker(key + "dithering", t("adjust.dithering"), [["", `${t("photo.fit.default")} (${dithering(S.settings.image.dithering)})`], ...Engine.dithering.map(name => [name, dithering(name)])], photo.adjust.dithering || "", value => change("dithering", value || null)),
    strengthSlider(image.dithering_strength, (value, final) => change("dithering_strength", value, final), key),
    own.length > 0 && link(t("adjust.reset"), () => { own.forEach(name => delete photo.adjust[name]); keep(photo); }),
  ];
}
// A photo turned the other way, on its own.
const fitting = (photo, keep) => picker("fit", t("photo.fit"), [["", t("photo.fit.default")], ...(direct() ? ["crop", "whole"] : ["pairs", "crop", "whole"]).map(fit => [fit, t("frame.other." + fit)])], photo.adjust.fit || "", value => { if (value) photo.adjust.fit = value; else delete photo.adjust.fit; keep(photo); });
const alone = photo => !direct() && (photo.adjust.fit || S.settings.photos.turned_other_way) === "pairs" && h("p", { class: "small", style: "margin:6px 0 0" }, t("pair.auto"));
// The two photos of a pair, one below the other: the name alone does not say which one is being adjusted.
const both = (photos, keep, more = () => null) => photos.map((photo, index) => h("section", { class: "one" },
  h("div", { class: "which" }, h("span", { class: "tile" }, square(photo)),
    h("div", {}, h("h2", {}, t(portrait() ? index ? "pair.under" : "pair.above" : index ? "pair.right" : "pair.left")), h("p", { class: "small" }, photo.name, photo.taken && [h("br"), day(photo.taken)])), more(photo)),
  photo.problem ? h("p", { class: "error" }, t("skipped." + photo.problem)) : !photo.known ? loading(t("photo.loading"), "gap") : controls(photo, keep, index ? "second_" : "")));

const pages = {
  photos(_, view) {
    view.wall = "big";
    const source = S.settings.photos.source, far = source === "drive"; // the frame can only read there
    const input = h("input", { type: "file", multiple: true, accept: "image/*,.pfr1", hidden: true, onchange: e => e.target.files.length && addFiles([...e.target.files]) });
    const problem = S.problems.find(p => ({ card_missing: "card", internal: "internal", drive_login: "drive", drive_unreachable: "drive", network: "drive" })[p.id] === source);
    const missing = problem?.id === "card_missing";
    const notices = [
      batteryLow() && h("div", { class: "notice" }, h("h2", {}, t("battery.low", { n: S.battery.percent }))),
      problem && problemNotice(problem, missing ? [button(t("retry"), async () => { await api.retry(); show(); }), h("a", { class: "button", href: "#frame/source", onclick: () => { openRow = "source"; } }, t("photos.source"))] : problem.id === "drive_login" && h("a", { class: "button", href: "#drive" }, t("drive.sign_in"))),
    ];
    const waiting = queue.filter(item => !item.done);
    const cut = waiting.filter(item => item.progress === null);
    const behind = S.display === "connect"; // the display shows how to connect, and the photo only changes here
    const wallText = behind ? t("wall.connect") : changing() ? t("wall.refreshing") : !S.settings.change.by_itself || fromPhone() ? t("wall.press") : S.next_change && t("wall.at", { time: clock(S.next_change) });
    view.waiting = redrawing && behind;
    if ((!S.list || S.stale) && !missing) fetchList();
    const arriving = waiting.slice(0, 30).map(item => h("div", { class: "tile waiting" }, item.photo && square(item.photo)));
    const interrupted = cut.length > 0 && h("div", { class: "notice" }, h("h2", {}, tn("photos.cut", cut.length)), ownNetwork(), h("div", { class: "buttons" }, button(t("retry"), sendQueue, "main"), button(t("cancel"), () => { queue = []; show(); })));
    const sending = waiting.length > cut.length;

    if (direct()) {
      const mine = leaving.length ? leaving : S.photo.map(one => photoAt(encodeURIComponent(one.path))).filter(Boolean); // those before are about to go
      view.bar = () => sending ? sendingBar() : bar(!waiting.length && button([icon("add"), t("direct.choose")], () => pickFiles(input), "fab", { disabled: changing() }), "add");
      return [
        notices, interrupted,
        waiting.length > 0 ? h("div", { class: "grid" }, arriving)
          : S.photo.length ? [h("h1", {}, t(behind ? "direct.ready" : "photos.on_frame")), changing() ? loading(t("wall.refreshing")) : h("p", {}, t(behind ? "wall.connect" : "direct.stays"))]
          : [h("h1", {}, t("direct.title")), h("p", {}, t("direct.what")), h("p", {}, t("direct.two." + (portrait() ? "landscape" : "portrait")))],
        h("div", { class: "buttons" }, behind && S.photo.length > 0 && !sending && !redrawing && button(t("photo.show"), finish, "main"),
          !waiting.length && mine.some(photo => !photo.prepared) && h("a", { class: "button", href: "#photo/" + encodeURIComponent(mine[0].path) }, t(mine.length === 2 ? "pair.adjust" : "photo.adjust"))),
        input,
      ];
    }
    const good = (S.list || []).filter(photo => !photo.problem), bad = (S.list || []).length - good.length;
    const place = photo => photo.path.slice(0, Math.max(0, photo.path.lastIndexOf("/")));
    const count = {};
    for (const photo of good) count[place(photo)] = (count[place(photo)] || 0) + 1;
    if (!(folder in count)) folder = null;
    const here = folder === null ? good : good.filter(photo => place(photo) === folder);
    const chosen = side ? here.filter(photo => isSide(photo, side)) : here;
    todo = side ? here.filter(photo => photo.wide === undefined) : [];
    measure();

    const inDrive = far && S.drive.id && h("a", { href: "https://drive.google.com/drive/folders/" + S.drive.id, target: "_blank", rel: "noreferrer" }, t("photos.drive.open"));
    if (far && S.list && !S.list.length) {
      if (!S.drive.folder || S.drive.state !== "on") return [!S.drive.folder ? [h("h1", {}, t("photos.empty.title")), h("p", {}, t("photos.drive.connect"))] : notices,
        h("div", { class: "buttons" }, h("a", { class: "button main wide", href: S.drive.state === "on" ? "#drive/folders" : "#drive" }, t(S.drive.state === "on" ? "drive.choose" : "drive.sign_in")))];
      if (S.drive.photos === 0) return [notices, h("h1", {}, t("photos.drive.none")), h("p", {}, t("photos.drive.none.what", { name: S.drive.folder })),
        h("div", { class: "buttons" }, button(t("retry"), () => changePhoto(), "main", { disabled: changing() })), h("p", {}, inDrive)];
      return [notices, !problem && loading(t("photos.drive.first"))];
    }
    if (S.list && !S.list.length && !waiting.length && !missing) return [notices, h("h1", {}, t("photos.empty.title")), h("p", {}, t("photos.empty.what")), S.card.present && !fromPhone() && h("p", {}, t("photos.empty.card")), h("div", { class: "buttons" }, button(t("photos.add"), () => pickFiles(input), "main wide")), input];

    view.bar = () => sending ? sendingBar() : selecting
      ? bar(h("div", { class: "choices" }, h("span", {}, selecting.size ? tn("photos.selected", selecting.size) : t(far ? "photos.select.hint_two" : "photos.select.hint")), link(t("cancel"), () => { selecting = null; show(); }),
        selecting.size > 0 && h("div", { class: "buttons" }, selecting.size === 2 && button(t("pair.join"), () => putTogether(...selecting)), !far && button(t("delete"), async () => {
          const photos = [...selecting];
          if (!await ask(tn("photos.delete", photos.length) + "?", t("photos.delete.card"), t("delete"))) return;
          selecting = null;
          await erase(photos);
        }, "danger"))))
      : !far && bar(!missing && !waiting.length && button([icon("add"), t("photos.add")], () => pickFiles(input), "fab"), "add");

    return [
      notices,
      !missing && h("div", { class: "on_wall" }, wallText && (changing() ? loading(t("wall.refreshing")) : h("p", {}, wallText)), h("div", { class: "buttons" },
        behind && S.photo.length > 0 && !sending && button(t("photo.show"), finish, "main", { disabled: redrawing }), (S.list?.length > 1 || S.shown) && button(t("wall.change"), () => changePhoto(), "", { disabled: changing(), "data-key": "change" }))),
      interrupted,
      !missing && h("div", { class: "heading" }, S.list ? h("h2", {}, tn("photos." + source, far ? Math.max(S.drive.photos || 0, good.length) : good.length)) : loading(t("photos.looking")), good.length > 0 && !waiting.length && !selecting && link(t("photos.select"), () => { selecting = new Set(); show(); })),
      far && S.list && !selecting && h("p", { class: "small", style: "margin-top:2px" }, S.drive.photos > good.length && [tn("photos.drive.ready", good.length), " "], inDrive),
      bad > 0 && !selecting && h("div", { class: "notice mild", style: "margin-top:14px" }, h("h2", {}, tn("photos.skipped", bad)), h("a", { href: "#skipped" }, t("photos.skipped.see"))),
      !missing && good.length > 1 && h("div", { class: "filters" },
        Object.keys(count).length > 1 && h("select", field("folder", { class: "chip", "aria-label": t("drive.folder"), "aria-pressed": folder !== null && "true", onchange: e => { folder = e.target.value ? e.target.value.slice(1) : null; most = 60; show(); } }),
          [["", t("photos.folders")], ...Object.keys(count).sort().map(name => ["/" + name, `${name || t("photos.no_folder")} (${count[name]})`])].map(([value, text]) => h("option", { value, selected: value === (folder === null ? "" : "/" + folder) }, text))),
        ["portrait", "landscape"].map(one => h("button", field("side_" + one, { type: "button", class: "chip", "aria-pressed": String(side === one), onclick: () => { side = side === one ? "" : one; most = 60; show(); } }), side === one && icon("check"), t("photos.side." + one)))),
      !missing && todo.length > 0 && loading(t("photos.measuring", { n: here.length - todo.length, total: here.length }), "small"),
      !missing && side && !todo.length && !chosen.length && h("p", {}, t("photos.side.none")),
      !missing && h("div", { class: "grid" },
        arriving,
        chosen.slice(0, most).map(photo => tile(photo, selecting ? photo.name : t("photos.open", { name: photo.name }),
          () => { if (!selecting) return go("photo/" + encodeURIComponent(photo.path)); selecting.has(photo) ? selecting.delete(photo) : selecting.add(photo); show(); },
          selecting ? h("span", { class: "mark" }) : isShown(photo) && h("span", { class: "tag" }, t("photos.on_frame"))))),
      !missing && chosen.length > most && h("div", { id: "more" }),
      input,
    ];
  },

  // Before they leave.
  new(_, view) {
    if (chosen.picking) return pages.pick(view);
    const { items, at } = chosen, photo = items[at]?.photo, pair = photo ? together(photo) : [], many = items.length > 1 && pair.length < 2 && !direct();
    const straight = direct() || (fromPhone() && !many); // to the display
    const one = items.length === 1 && photo?.source && photo.wide === portrait(); // there is room for another one
    const input = one && h("input", { type: "file", accept: "image/*", hidden: true, onchange: e => e.target.files.length && addOther(e.target.files[0]) });
    const ready = direct() ? items.every(item => item.photo) && (items.length < 2 || pair.length === 2) : !!photo;
    openChosen(pair);
    Object.assign(view, { wall: "medium", photo: photo || {}, waiting: !photo || (!photo.source && !photo.prepared), back: chosen.all ? pickAgain : leaveChosen });
    view.bar = () => bar(h("div", { class: "choices" }, h("div", { class: "buttons" }, button(t("cancel"), leaveChosen, "least"),
      button(straight ? t("photo.show") : tn("new.add", items.length), sendChosen, "main", { disabled: !ready || (straight && changing()) }))));
    const keep = () => show();
    return [
      h("h1", {}, many ? t("new.title", { n: items.length }) : t("direct.ready")),
      !photo ? loading(t("new.opening")) : h("p", {}, t(photo.prepared && !many ? "photo.prepared" : "new.what")),
      many && h("div", { class: "strip" }, items.map((item, index) => h("button", field("new" + item.number, {
        type: "button", class: "tile", "aria-label": item.photo?.name || item.file.name, "aria-pressed": String(index === at), disabled: !item.photo, onclick: () => { chosen.at = index; show(); },
      }), item.photo && square(item.photo)))),
      photo && many && h("h2", { class: "gap" }, photo.name),
      photo?.prepared ? many && h("p", { class: "small", style: "margin-top:4px" }, t("photo.prepared"))
        : pair.length === 2 ? [h("div", { class: "buttons" }, button(t("pair.swap"), () => pairChosen(...pair.toReversed()))), both(pair, keep, one => link(t("new.drop"), () => dropChosen(one)))]
        : photo?.source && [one && [h("div", { class: "buttons" }, button([icon("add"), t("new.other")], () => pickFiles(input))), h("p", { class: "small", style: "margin-top:8px" }, t("new.other.what")), input],
          photo.wide === portrait() && [fitting(photo, keep), alone(photo)], controls(photo, keep)],
    ];
  },

  pick(view) {
    const { items, picking } = chosen, side = portrait() ? "portrait" : "landscape";
    openChosen([]);
    view.back = leaveChosen;
    view.bar = () => bar(h("div", { class: "choices" }, picking.size > 0 && h("span", {}, t("pick.other." + side)), h("div", { class: "buttons" }, button(t("cancel"), leaveChosen, picking.size ? "least" : ""),
      picking.size > 0 && button(t("pick.alone"), () => pickChosen(...picking)))));
    return [
      h("h1", {}, t("pick.title")), h("p", {}, t("pick.what." + side)),
      items.some(item => !item.photo) && loading(t("pick.opening", { n: items.filter(item => item.photo).length, total: items.length }), "small"),
      h("div", { class: "grid" }, items.map(item => h("button", field("pick" + item.number, {
        type: "button", class: "tile", "aria-label": item.photo?.name || item.file.name, "aria-pressed": String(picking.has(item)), disabled: !item.photo, onclick: () => pick(item),
      }), item.photo && square(item.photo), picking.size > 0 && item.photo && !item.photo.prepared && h("span", { class: "mark" })))),
    ];
  },

  photo(argument, view) {
    const photo = photoAt(argument);
    if (api.view) openPhoto(photo); else for (const one of [opened = photo, companion(photo)]) if (one) Object.assign(one, { known: true, ready: true });
    const pair = together(photo), two = pair.length === 2, shown = pair.some(isShown);
    Object.assign(view, { wall: "medium", photo, waiting: pair.some(one => !one.ready && !one.problem), back: () => go("photos") });
    const keep = async one => { show(); await api.adjust(one).catch(() => false) ? (shown ? saved() : say(t("saved"))) : say(t("saved.not")); };
    if (shown) view.bar = changesBar;
    const sideways = photo.source && turned(photo);
    const remove = (one, kind) => !direct() && S.settings.photos.source !== "drive" && kind(t("delete"), async () => {
      if (!await ask(t("photos.delete.name", { name: one.name }), t("photos.delete.card"), t("delete"))) return;
      one.gone = true; go("photos"); await erase([one]);
    });
    const send = !direct() && !photo.problem && button(t(S.display === "connect" ? "photo.choose" : "photo.show"), async () => { go("photos"); await changePhoto(photo); if (S.display === "connect") say(t("photo.shown.done")); }, "main", { disabled: changing() });
    if (photo.with && !photo.known && !photo.problem) return [h("h1", {}, t("pair.title")), loading(t("photo.loading"))];
    if (two) return [
      h("h1", {}, t("pair.title")), h("p", {}, t("pair.with.what"), " ", t("pair.adjust.what")),
      h("div", { class: "buttons" }, send,
        button(t("pair.swap"), async () => { if (await during(t("pair.swapping"), () => join(...pair.toReversed()))) shown ? saved() : (show(true), say(t("saved"))); }),
        !direct() && button(t("pair.part"), async () => { if (await during(t("pair.parting"), () => join(photo))) { show(true); say(t("pair.parted")); } })),
      both(pair, keep, one => remove(one, link)),
    ];
    return [
      h("h1", {}, photo.name), photo.taken && h("p", {}, day(photo.taken)),
      photo.problem && h("p", { class: "error" }, t("skipped." + photo.problem)),
      !direct() && h("div", { class: "buttons" }, send, photo.problem !== "missing" && remove(photo, button)),
      photo.prepared ? h("p", { class: "small gap" }, t("photo.prepared")) : photo.problem ? null : !photo.known ? loading(t("photo.loading"), "gap") : [
        h("h2", { class: "gap" }, t("photo.adjust")), h("p", { class: "small", style: "margin-top:4px" }, t("photo.adjust.what")),
        sideways && [fitting(photo, keep), alone(photo), !direct() && h("div", { class: "buttons" }, h("a", { class: "button", href: "#pair/" + argument }, t("pair.choose")))],
        controls(photo, keep),
      ],
    ];
  },

  // The other photo of a pair: first those turned the other way from the frame, which are cropped less.
  pair(argument, view) {
    const photo = photoAt(argument), way = portrait() ? "landscape" : "portrait";
    if (api.view) openPhoto(photo); else photo.ready = true;
    Object.assign(view, { wall: "medium", photo, waiting: !photo.ready && !photo.problem, back: () => go("photo/" + argument) });
    const others = (S.list || []).filter(one => one !== photo && !one.problem && !one.prepared).sort((a, b) => isSide(b, way) - isSide(a, way));
    todo = others.filter(one => one.wide === undefined);
    measure();
    return [
      h("h1", {}, t("pair.choose")), h("p", {}, t(portrait() ? "pair.below" : "pair.beside", { name: photo.name })),
      todo.length > 0 ? loading(t("photos.measuring", { n: others.length - todo.length, total: others.length }), "small") : h("p", { class: others.length && "small" }, t(others.length ? "pair.cropped." + way : "pair.none")),
      h("div", { class: "grid" }, others.slice(0, most).map(one => tile(one, one.name, () => putTogether(photo, one), one === joining && h("span", { class: "mark" })))),
      others.length > most && h("div", { id: "more" }),
    ];
  },

  skipped(_, view) {
    view.back = () => go("photos");
    return [h("h1", {}, t("skipped.title")), h("ul", { class: "list" }, (S.list || []).filter(photo => photo.problem).map(photo => h("li", {}, h("div", { class: "row" },
      h("span", {}, h("b", {}, photo.path), h("small", {}, t("skipped." + photo.problem, { size: photo.bytes ? bytes(photo.bytes) : "" }))),
      S.settings.photos.source !== "drive" && button(t("delete"), async () => { if (await ask(tn("photos.delete", 1) + "?", t("photos.delete.card"), t("delete"))) { await erase([photo]); if (!S.list.some(one => one.problem)) go("photos"); } })))))];
  },

  // --- Settings of the frame ---

  frame(argument, view) {
    const s = S.settings, { photos, change, frame, image, on_photo: on } = s;
    Object.assign(view, { wall: "small", photo: preview().draw, bar: changesBar });
    const needFolders = () => { if (openRow === "source" && !S.folders && S.card.present) api.list_folders().then(() => show(), () => {}); };
    needFolders();
    const row = (id, title, summary, ...content) => h("details", {
      name: "frame", open: openRow === id, ontoggle: e => {
        if (e.target !== e.currentTarget) return;
        if (e.target.open) { openRow = id; if (e.target.getBoundingClientRect().bottom > innerHeight - 70) e.target.scrollIntoView(); } else if (openRow === id) openRow = "";
        paint(preview().draw);
        fetchPhotos();
        needFolders();
      },
    }, h("summary", field("row" + id), h("b", {}, title), h("span", {}, summary)), h("div", { class: "stack" }, content));
    const where = t("frame.texts." + on.text_position), what = on.date && on.name ? "both" : on.date ? "date" : on.name ? "name" : "none";
    const recommended = Object.keys(ADJUST).every(name => toStep(name, image[name]) === 0) && image.dithering === "floyd-steinberg" && image.dithering_strength === 1 && image.colors === "pure";
    const P = portrait();
    return [h("h1", {}, t("nav.frame")), h("div", { class: "rows" },
      row("source", t("frame.source"), [t("frame.source." + photos.source), photos.source === "card" ? photos.folder : photos.source === "drive" && S.drive?.folder].filter(Boolean).join(", "),
        h("fieldset", {}, [
          S.features.card && ["card", S.card.present ? cardNote("frame.source.photos") : t("frame.source.no_card"), !S.card.present],
          S.features.internal && ["internal", t(S.card.present ? "phone.note" : "direct.note")],
          S.drive && driveSource(),
        ].filter(Boolean).map(([value, note, disabled, elsewhere]) => choice("source", value, photos.source, t("frame.source." + value), note, value => { if (!elsewhere) return save({ photos: { source: value } }); go(elsewhere); show(); }, disabled))),
        photos.source === "card" && S.card.present && picker("folder", t("frame.folder"), [["", t("frame.folder.all")], ...new Set([...S.folders || [], photos.folder].filter(Boolean))].map(one => Array.isArray(one) ? one : [one, one]), photos.folder, folder => save({ photos: { folder } }))),
      fromPhone() ? h("div", { class: "off", "aria-disabled": "true" }, h("b", {}, t("frame.change")), h("span", {}, t(direct() ? "frame.change.phone" : "frame.change.manual")))
      : row("change", t("frame.change"), !change.by_itself ? t("frame.change.manual") : t(change.night_pause ? "frame.change.summary_night" : "frame.change.summary", { every: every(change.every_minutes), from: clock(change.night_from), to: clock(change.night_to) }),
        picker("every", t("frame.change.when"), [...[...new Set([15, 30, 60, 120, 240, 480, 720, 1440, 10080, change.every_minutes])].sort((a, b) => a - b).map(n => [n, t("frame.change.summary", { every: every(n) })]), ["manual", t("frame.change.manual")]],
          change.by_itself ? change.every_minutes : "manual", n => save({ change: n === "manual" ? { by_itself: false } : { by_itself: true, every_minutes: +n } })),
        !change.by_itself && h("small", {}, t("frame.change.manual.what")),
        change.by_itself && [
          h("small", {}, t("frame.change.battery")),
          toggle("night", change.night_pause, t("frame.change.night"), "", night_pause => save({ change: { night_pause } })),
          change.night_pause && h("div", { class: "pair" }, ["from", "to"].map(end => h("label", {}, h("b", {}, t("frame.change." + end)), h("input", field("night" + end, { type: "time", value: change["night_" + end], onchange: e => e.target.value && save({ change: { ["night_" + end]: e.target.value } }) }))))),
        ],
        picker("order", t("frame.order"), ["random", "name"].map(order => [order, t("frame.order." + order)]), photos.order, order => save({ photos: { order } }))),
      row("hang", t("frame.hang"), t("frame.hang." + frame.orientation),
        pictures("orientation", [["portrait", t("frame.hang.portrait"), drawing(true, [[9, 11, 30, 52]])], ["landscape", t("frame.hang.landscape"), drawing(false, [[11, 9, 52, 30]])]], frame.orientation, orientation => save({ frame: { orientation } }, true)),
        toggle("upside", frame.upside_down, t("frame.hang.upside"), t("frame.hang.upside.what"), upside_down => save({ frame: { upside_down } }, true))),
      row("other", t("frame.other"), t("frame.other." + photos.turned_other_way),
        pictures("other", [
          ["pairs", t("frame.other.pairs"), drawing(P, P ? [[8, 9, 32, 27], [8, 38, 32, 27]] : [[9, 8, 27, 32], [38, 8, 27, 32]])],
          ["crop", t("frame.other.crop"), drawing(P, P ? [[8, 9, 32, 56]] : [[9, 8, 56, 32]])],
          ["whole", t("frame.other.whole"), drawing(P, P ? [[8, 25, 32, 24]] : [[25, 8, 24, 32]])],
        ], photos.turned_other_way, turned_other_way => save({ photos: { turned_other_way } }, true))),
      row("texts", t("frame.texts"), what === "none" ? t("frame.texts.none") : t("frame.texts.summary", { what: t("frame.texts." + what), where }),
        h("div", {}, ["date", "name"].map(name => toggle(name, on[name], t("frame.texts." + name), "", value => save({ on_photo: { [name]: value } }, true)))),
        what !== "none" && h("fieldset", {}, h("legend", {}, h("b", {}, t("frame.texts.position")), `: ${where}`), h("div", { class: "places" + (P ? "" : " landscape") },
          ["top-left", "top-center", "top-right", "bottom-left", "bottom-center", "bottom-right"].map(place => h("label", {}, h("input", field(place, { type: "radio", name: "place", checked: on.text_position === place, "aria-label": t("frame.texts." + place), onchange: () => save({ on_photo: { text_position: place } }, true) })))))),
        on.bar !== "status" && h("div", {}, toggle("icons", on.problem_icons, t("frame.texts.icons"), "", problem_icons => save({ on_photo: { problem_icons } }, true)))),
      row("bar", t("frame.bar"), on.bar === "none" ? t("frame.bar.none") : [t("frame.bar.summary", { bar: t("frame.bar." + on.bar), where: t("frame.bar.in_" + on.bar_position) }), on.bar === "day" && s.weather.city].filter(Boolean).join(", "),
        h("fieldset", {}, ["none", "status", "day"].map(bar => choice("bar", bar, on.bar, t("frame.bar." + bar), bar !== "none" && t(`frame.bar.${bar}.what`), bar => save({ on_photo: { bar } }, true)))),
        on.bar !== "none" && h("div", { class: "pair" },
          picker("bar_position", t("frame.bar.position"), ["top", "bottom"].map(one => [one, t("frame.bar." + one)]), on.bar_position, bar_position => save({ on_photo: { bar_position } }, true)),
          on.bar === "status" ? picker("bar_size", t("frame.bar.size"), ["normal", "small"].map(one => [one, t("frame.bar." + one)]), on.bar_size, bar_size => save({ on_photo: { bar_size } }, true))
            : picker("unit", t("frame.bar.unit"), [["celsius", "°C"], ["fahrenheit", "°F"]], s.weather.unit, unit => save({ weather: { unit } }, true))),
        on.bar === "day" && cityField()),
      row("colors", t("frame.colors"), t(recommended ? "adjust.recommended" : "adjust.custom"),
        h("small", {}, t("frame.colors.what")), S.prepared && h("small", {}, t("frame.colors.prepared")),
        sliders(image, (name, value, final) => { image[name] = value; final ? save({ image: { [name]: value } }, true) : paint(preview().draw); }),
        h("details", { open: openRow === "colors" && show.more, ontoggle: e => { show.more = e.target.open; } }, h("summary", field("more"), h("b", {}, t("adjust.more"))), h("div", {},
          picker("dithering", t("adjust.dithering"), Engine.dithering.map(name => [name, dithering(name)]), image.dithering, dithering => save({ image: { dithering } }, true)),
          strengthSlider(image.dithering_strength, (value, final) => { image.dithering_strength = value; final ? save({ image: { dithering_strength: value } }, true) : paint(preview().draw); }),
          toggle("real", image.colors === "real", t("adjust.real"), "", on => save({ image: { colors: on ? "real" : "pure" } }, true)))),
        !recommended && link(t("adjust.reset"), () => save({ image: { brightness: 2.2, contrast: 1.6, saturation: 1.2, dithering: "floyd-steinberg", dithering_strength: 1, colors: "pure" } }, true))),
      row("more", t("frame.more"), t(frame.led ? "frame.more.summary" : "frame.more.summary_off"),
        toggle("led", frame.led, t("frame.led"), t("frame.led.what"), led => save({ frame: { led } })),
        picker("language", t("frame.language"), Object.entries(NAMES), locale, language), h("small", {}, t("frame.language.what"))))];
  },

  // --- WiFi ---

  wifi(_, view) {
    const { wifi } = S, box = h("div", {});
    const home = () => {
      const title = wifi.own ? t("wifi.own") : wifi.lost ? t("wifi.lost", { name: wifi.network }) : wifi.network;
      box.replaceChildren(
        wifi.lost ? h("div", { class: "notice" }, h("h2", {}, title), h("p", {}, t("wifi.lost.what"))) : h("h2", {}, title),
        ...wifi.lost ? [] : [h("p", {}, wifi.own ? t("wifi.own.what", { name: S.hotspot }) : t("wifi.signal." + wifi.bars)), h("p", {}, h("b", {}, t("wifi.address")), h("br"), S.address)],
        h("div", { class: "buttons" }, button(t(wifi.own ? "wifi.choose" : "wifi.change"), choose, wifi.lost || wifi.own ? "main" : ""), !wifi.own && button(t("wifi.without"), async () => { if (await ask(t("wifi.without") + "?", t("wifi.own.what", { name: S.hotspot }), t("wifi.without"), "main")) { await api.without_home(); show(); } })));
    };
    const choose = () => box.replaceChildren(networks({
      stays: !wifi.own && !wifi.lost && wifi.network, cancel: home,
      joined: name => box.replaceChildren(h("h2", {}, t("wifi.moved", { name })), h("p", {}, t("wifi.moved.what", { address: S.address }))),
    }));
    home();
    return [h("h1", {}, t("nav.wifi")), box];
  },

  // --- Google Drive ---

  drive(argument, view) {
    const { drive } = S, title = h("h1", {}, "Google Drive"), on = drive.state === "on";
    if (google.back) queueMicrotask(connect);
    if (google.back || google.connecting) return [title, loading(t("drive.connecting"))];
    if (S.wifi.own || S.wifi.lost) return [title, h("h2", {}, t("drive.no_wifi")), h("div", { class: "buttons" }, h("a", { class: "button main", href: "#wifi" }, t(S.wifi.own ? "wifi.choose" : "nav.wifi")))];
    if (on && argument === "folders") return folders(view);

    const notice = (title, text, ...more) => h("div", { class: "notice" }, h("h2", {}, title), h("p", {}, text), more);
    const failed = google.failed && notice(t("drive.failed"), t("drive.error." + google.failed));
    const connected = url => h("a", { class: "button", href: url, target: "_blank", rel: "noreferrer" }, t("drive.out.link"));
    const left = google.left && notice(t("drive.out.title"), t("drive.out.what"), h("div", { class: "buttons" }, connected("https://myaccount.google.com/connections")));
    const out = button(t("drive.sign_out"), async () => {
      if (!await ask(t("drive.sign_out.title"), t("drive.sign_out.what"), t("drive.sign_out"))) return;
      google.failed = "";
      google.left = !!await during(t("drive.signing_out"), () => api.drive_out().catch(() => "gone"));
      show();
    });
    const start = h("div", { class: "buttons" }, button(t("drive.sign_in"), async e => {
      e.target.disabled = true;
      const { address } = await api.drive_start().catch(() => ({}));
      if (address) return location.assign(address);
      google.failed = "gone";
      show();
    }, "main wide"), drive.state === "expired" && out);
    if (!on) return [title, failed, left,
      drive.state === "expired" && !failed ? notice(t("problem.drive_login"), t("drive.expired.what")) : [h("p", {}, t("drive.what")), h("p", {}, t("drive.what.password"))],
      h("ol", { class: "steps" }, ["account", "warning", "allow"].map(step => h("li", {}, t("drive.step." + step, { site: SITE.split("/")[0] })))), start,
      h("p", { class: "small gap" }, h("a", { href: `https://${SITE}/${locale === "en" ? "" : locale + "/"}privacy/`, target: "_blank", rel: "noreferrer" }, t("drive.privacy")))];

    const used = S.settings.photos.source === "drive", ready = drive.folder;
    const check = async () => {
      const before = drive.photos || 0, done = await during(t("drive.looking"), () => api.drive_check().catch(() => false)), more = S.drive.photos - before;
      show();
      if (S.drive.state === "on") say(!done ? t("drive.error.unreachable") : more > 0 ? tn("drive.check.more", more) : t("drive.check.done"));
    };
    const facts = [["account", drive.account], ["folder", drive.folder || t("drive.folder.none")], drive.photos != null && ["photos", drive.ready < drive.photos ? t("drive.photos.ready", { total: drive.photos, n: drive.ready }) : String(drive.photos)], drive.checked && ["checked", moment(drive.checked)]].filter(Boolean);
    return [title, failed, h("dl", {}, facts.map(([name, value]) => h("div", {}, h("dt", {}, t("drive." + name)), h("dd", {}, value)))),
      ready && used && h("p", { class: "gap" }, t("drive.in_use")),
      h("div", { class: "buttons" }, ready && !used && button(t("drive.use"), () => { save({ photos: { source: "drive" } }); go("photos"); }, "main"),
        h("a", { class: "button" + (drive.folder ? "" : " main"), href: "#drive/folders" }, t(drive.folder ? "drive.change" : "drive.choose")), ready && used && button(t("drive.check"), check), out)];
  },

  // --- Information ---

  info() {
    const { battery, card, memory, panel } = S;
    const level = !battery.measured ? battery.cable && t("info.battery.only_cable") : battery.percent == null ? t("info.battery.unknown") : battery.cable ? t("info.battery.cable", { n: battery.percent }) : battery.percent + "%";
    const used = of => t("info.used", { used: bytes(of.used), total: bytes(of.total) });
    const facts = [
      level && [t("info.battery"), level], [t("nav.wifi"), S.wifi.own ? t("wifi.own") : S.wifi.lost ? t("wifi.lost", { name: S.wifi.network }) : S.wifi.network],
      S.features.card && [t("frame.source.card"), !card.present ? t("frame.source.no_card") : card.total ? used(card) : t("frame.source.card_in")], [t("info.own_memory"), used(memory)],
      [t("info.display"), t("info.display.colors", { inches: panel.inches.toLocaleString(locale), n: panel.colors })], [t("info.version"), S.version], [t("info.address"), S.address],
    ].filter(Boolean);
    fetchDetails();
    const d = S.details, free = of => t("info.free", { free: chipSize(of.free), total: chipSize(of.total) });
    const technical = d ? [
      [t("info.board"), d.board], [t("info.id"), d.id],
      [t("info.chip"), [`${d.chip.model} ${d.chip.revision}`, t("info.cores", { n: d.chip.cores }), `${d.chip.mhz} MHz`, d.chip.celsius && amount(d.chip.celsius, "celsius", "short")].filter(Boolean).join(", ")],
      d.ram && [t("info.ram"), `${free(d.ram)}, ${t("info.least", { n: chipSize(d.ram.least) })}`], d.psram && [t("info.psram"), free(d.psram)],
      [t("info.flash"), t("info.flash.what", { total: chipSize(d.flash), used: chipSize(d.software.used), room: chipSize(d.software.room) })],
      [t("info.build"), [d.software.version, d.software.build, d.software.language].filter(Boolean).join(", ")], [t("info.system"), "ESP-IDF " + d.software.system.replace(/^v/, "")],
      d.card && [t("frame.source.card"), [`${d.card.type} ${bytes(d.card.total)}`, d.card.format, t("info.room", { n: bytes(d.card.free) }), `${d.card.bus} ${d.card.khz / 1000} MHz`].join(", ")],
      d.wifi && [t("info.signal"), `${d.wifi.dbm} dBm, ${t("info.channel", { n: d.wifi.channel })}`], d.wifi && [t("info.number"), d.wifi.address],
      d.millivolts && [t("info.voltage"), `${(d.millivolts / 1000).toLocaleString(locale, { minimumFractionDigits: 2 })} V`],
      [t("info.running"), d.running < 3600 ? amount(Math.round(d.running / 60), "minute") : d.running < 172800 ? amount(Math.round(d.running / 360) / 10, "hour") : amount(Math.round(d.running / 86400), "day")],
      [t("info.started"), t("info.started." + d.started)], [t("info.woke"), t("info.woke.what", { itself: d.woke.by_itself, button: d.woke.by_button })], [t("info.faults"), String(d.faults)],
    ].filter(Boolean) : [];
    const copy = async () => {
      const text = h("textarea", { style: "position:fixed;opacity:0" });
      text.value = [...facts, ...technical].map(fact => fact.join(": ")).concat( ...S.problems.map(p => `${p.code} ${p.since || ""}`), navigator.userAgent).join("\n");
      document.body.append(text); text.select();
      document.execCommand("copy"); // the other way needs https, which the frame cannot have
      text.remove();
      say(t("info.copied"));
    };
    const list = rows => h("dl", {}, rows.map(([name, value]) => h("div", {}, h("dt", {}, name), h("dd", {}, value))));
    return [h("h1", {}, t("info.title")), h("div", { class: "buttons top" }, button(t("keys.open"), showKeys)),
      S.problems.length ? S.problems.map(p => h("div", { class: "notice" }, h("h2", {}, t("problem." + p.id)), h("p", {}, remedy(p)), h("p", { class: "small" }, p.since ? t("info.since", { code: p.code, time: moment(p.since) }) : p.code))) : h("p", {}, t("info.fine")),
      list(facts),
      h("h2", { class: "gap" }, t("info.support")), d ? list(technical) : loading(t("info.looking")),
      d && h("div", { class: "buttons" }, button(t("info.copy"), copy)),
      h("h2", { class: "gap" }, t("info.reset")), h("p", {}, t("info.reset.what"))];
  },

  // --- Getting in ---

  code() {
    const message = h("p", { role: "alert", class: "error" });
    const input = h("input", field("code", {
      type: "text", class: "digits", inputmode: "numeric", autocomplete: "one-time-code", maxlength: 7, "aria-label": t("code.title"),
      oninput: async () => {
        const digits = input.value.replace(/\D/g, "").slice(0, 6);
        input.value = digits.length > 3 ? digits.slice(0, 3) + " " + digits.slice(3) : digits;
        if (digits.length < 6) return;
        input.disabled = true;
        const { left, blocked } = await api.sign_in(digits);
        if (!left && !blocked) { show(); return prepare(); }
        for (let rest = blocked; rest > 0 && input.isConnected; rest--) { message.textContent = t("code.blocked", { time: `${Math.floor(rest / 60)}:${String(rest % 60).padStart(2, "0")}` }); await new Promise(done => setTimeout(done, 1000)); }
        message.textContent = left ? tn("code.wrong", left) : "";
        input.disabled = false; input.value = ""; input.focus();
      },
    }));
    setTimeout(() => input.focus({ preventScroll: true }));
    return [h("h1", {}, t("code.title")), h("p", {}, t("code.what")), input, message, h("p", { class: "gap" }, t("code.missing"))];
  },

  setup(_, view) {
    const head = title => [h("p", { class: "small", style: "margin-bottom:6px" }, t("setup.step", { n: setup.step, total: 3 })), h("h1", {}, title)];
    const next = (text = t("continue"), action) => h("div", { class: "buttons" }, button(text, async e => { e.target.disabled = true; await action?.(); setup.step++; show(); }, "main wide"));
    if (setup.step > 1 && setup.step < 4) view.back = () => { setup.step--; show(); };
    if (setup.step === 1)
      return [h("p", { class: "small", style: "margin-bottom:6px" }, `${t("welcome.title")}. ${t("setup.step", { n: 1, total: 3 })}`), h("h1", {}, t("wifi.choose")), networks({
        joined: name => { setup.home = name; setup.step = 2; show(); }, without: () => { setup.home = ""; setup.step = 2; show(); },
      })];
    if (setup.step === 2)
      return [head(t("setup.hang")), pictures("orientation", [["portrait", t("frame.hang.portrait"), drawing(true, [[9, 11, 30, 52]])], ["landscape", t("frame.hang.landscape"), drawing(false, [[11, 9, 52, 30]])]], S.settings.frame.orientation, orientation => { S.settings.frame.orientation = orientation; show(); }),
        h("p", { class: "small", style: "margin-top:14px" }, t("setup.change_later")), next()];
    if (setup.step === 3) {
      const sources = [
        ["card", S.card.present ? cardNote("setup.card.found") : t("frame.source.no_card"), !S.card.present], ["internal", t(S.card.present ? "phone.note" : "direct.note")], ["drive", setup.home ? t("setup.drive") : t("setup.drive.no_wifi"), !setup.home],
      ].filter(([value]) => S.features[value]), { photos } = S.settings, possible = sources.filter(([, , disabled]) => !disabled);
      if (possible.length && !possible.some(([value]) => value === photos.source)) photos.source = possible[0][0]; // without a card it starts from the next one
      return [head(t("setup.source")), h("fieldset", {}, sources.map(([value, note, disabled]) => choice("source", value, photos.source, t("frame.source." + value), note, source => { photos.source = source; show(); }, disabled))),
      S.features.card && !S.card.present && button(t("retry"), async () => { await api.retry(); show(); }),
      h("p", { class: "small", style: "margin-top:14px" }, t("setup.change_later")), next(t("setup.finish"), () => api.setup(!!setup.home, { photos: { source: photos.source }, frame: { orientation: S.settings.frame.orientation, time_zone: timeZone() } }))];
    }
    return [h("h1", {}, t("setup.ready")), setup.home
      ? h("ol", { class: "steps" }, h("li", {}, t("setup.ready.display")), h("li", {}, t("setup.ready.phone", { home: setup.home })), h("li", {}, t("setup.ready.scan")))
      : h("p", {}, t("setup.ready.own"))];
  },

  away: () => [h("h1", {}, t("away.title")), ownNetwork() || [h("p", {}, t("away.what")), h("p", {}, t("away.check"))], h("div", { class: "buttons" }, button(t("retry"), goOn, "main"))],
  finished: () => [h("h1", {}, t("finished.title")), h("p", {}, t("finished.what")), h("p", {}, t("finished.again")), h("div", { class: "buttons" }, button(t("back"), goOn))],
};

function slider(key, title, text, props, onchange) {
  const value = h("b", {}, text);
  // While a finger is on it, the settings that arrive from the frame must not replace those being tried.
  const update = final => e => { if (final === !!slider.held) api.busy += final ? -1 : 1, slider.held = !final; value.textContent = onchange(+e.target.value, final); };
  let waiting = 0;
  const place = at => `--at:${(at - props.min) / (props.max - props.min) * 100}%`;
  return h("label", { class: "slider" }, h("span", {}, title, value), h("input", field(key, {
    type: "range", ...props, style: place(props.value), onchange: e => { cancelAnimationFrame(waiting); update(true)(e); },
    oninput: e => { e.target.style = place(e.target.value); cancelAnimationFrame(waiting); waiting = requestAnimationFrame(() => update(false)(e)); },
  })));
}
const signed = step => step > 0 ? "+" + step : step < 0 ? "−" + -step : "0";
const sliders = (image, onchange, key = "") => Object.keys(ADJUST).map(name => {
  const now = toStep(name, image[name]);
  return slider(key + name, t("adjust." + name), signed(now), { min: -10, max: 10, step: 1, value: now }, (step, final) => { onchange(name, step ? fromStep(name, step) : ADJUST[name][0], final); return signed(step); });
});

// The card may hold thousands of photos: until they are counted, it is only there.
const cardNote = key => S.card.photos == null ? t("frame.source.card_in") : tn(key, S.card.photos);

// The time zone of the phone as the frame understands it, for example CET-1CEST,M3.5.0,M10.5.0/3: two offsets and the two
// days of the year when they change, looked for in the calendar of the phone.
function timeZone(year = new Date().getFullYear()) {
  const offset = time => -new Date(time).getTimezoneOffset();
  const name = minutes => `<${minutes < 0 ? "-" : "+"}${String(Math.floor(Math.abs(minutes) / 60)).padStart(2, "0")}${Math.abs(minutes) % 60 ? String(Math.abs(minutes) % 60).padStart(2, "0") : ""}>`;
  const hours = minutes => `${minutes < 0 ? "-" : ""}${Math.floor(Math.abs(minutes) / 60)}${Math.abs(minutes) % 60 ? ":" + String(Math.abs(minutes) % 60).padStart(2, "0") : ""}`;
  const changes = [];
  const minute = 60000, day = 1440 * minute, start = new Date(year, 0, 1).getTime();
  for (let d = 0; d < 365; d++) {
    let from = start + d * day, to = from + day;
    if (offset(from) === offset(to)) continue;
    while (to - from > minute) { const middle = from + Math.floor((to - from) / 2 / minute) * minute; offset(middle) === offset(from) ? from = middle : to = middle; }
    changes.push({ before: offset(from), after: offset(to), wall: new Date(to + offset(from) * minute) }); // to be read as UTC
  }
  const now = offset(start);
  if (changes.length !== 2) return name(now) + hours(-offset(Date.now()));
  const summer = changes.find(change => change.after > change.before), winter = changes.find(change => change !== summer);
  // The change is written with the clock that was valid until then: third parts are week (5 = the last one), day and time.
  const rule = ({ wall }) => {
    const last = new Date(Date.UTC(wall.getUTCFullYear(), wall.getUTCMonth() + 1, 0)).getUTCDate(), date = wall.getUTCDate();
    const week = date + 7 > last ? 5 : Math.ceil(date / 7), at = wall.getUTCHours() * 60 + wall.getUTCMinutes();
    return `M${wall.getUTCMonth() + 1}.${week}.${wall.getUTCDay()}${at === 120 ? "" : "/" + hours(at)}`;
  };
  return `${name(summer.before)}${hours(-summer.before)}${name(summer.after)}${hours(-summer.after)},${rule(summer)},${rule(winter)}`;
}

// Choosing a network: the same in the first setup and on the WiFi page.
function networks({ joined, without, cancel, stays }) {
  const box = h("div", {});
  let searched = false;
  const list = async error => {
    box.replaceChildren(h("p", { role: "status" }, t("wifi.looking")));
    const found = await api.scan(searched);
    searched = true;
    box.replaceChildren(...[
      typeof error === "string" ? h("p", { role: "alert", class: "error" }, error) : "",
      found.length ? h("ul", { class: "list" }, found.map(([name, bars, open]) => h("li", {}, h("button", { type: "button", onclick: () => open ? join(name, "", error => list(error)) : password(name) }, h("span", {}, name, h("small", {}, t("wifi.bars." + bars))), wifiIcon(bars)))),
        h("li", {}, h("button", { type: "button", onclick: () => password("") }, h("span", {}, t("wifi.other")))))
        : [h("h2", {}, t("wifi.none")), h("p", {}, t("wifi.none.what"))],
      h("p", { class: "small", style: "margin-top:16px" }, t("wifi.missing")),
      h("div", { class: "buttons" }, button(t("wifi.again"), list), without && button(t("wifi.without"), without), cancel && button(t("cancel"), cancel)),
    ].flat());
  };
  const password = (name, error = "", typed = "") => {
    const ssid = !name && h("input", { type: "text", autocomplete: "off", autocapitalize: "off", spellcheck: "false" });
    const secret = h("input", { type: "password", autocomplete: "off", value: typed, "aria-invalid": error && "true" });
    const message = h("p", { role: "alert", class: "error", style: "margin:10px 0 0" }, error);
    box.replaceChildren(h("form", {
      onsubmit: e => {
        e.preventDefault();
        if (secret.value.length < 8 && (name || secret.value)) { message.textContent = t("wifi.short"); secret.focus(); return; }
        const chosen = name || ssid.value.trim();
        if (chosen) join(chosen, secret.value, error => password(name, error, secret.value)); else ssid.focus();
      },
    },
    ...[ssid && h("label", { class: "field" }, h("span", {}, t("wifi.name")), ssid),
      h("label", { class: "field" }, h("span", {}, name ? t("wifi.password", { name }) : t("wifi.password.other")), secret), message,
      h("div", { style: "margin-top:8px" }, toggle("show", false, t("wifi.show"), "", on => { secret.type = on ? "text" : "password"; })),
      stays && h("p", { class: "small", style: "margin-top:12px" }, t("wifi.stays", { name: stays })),
      h("div", { class: "buttons" }, h("button", { class: "button main" }, t("wifi.join")), button(t("back"), list))].filter(Boolean)));
    (ssid || secret).focus({ preventScroll: true });
  };
  const join = async (name, secret, failed) => {
    box.replaceChildren(h("p", { role: "status" }, t("wifi.joining", { name })), h("div", { class: "progress" }, h("i", { style: "width:0;transition-duration:6s" })));
    requestAnimationFrame(() => requestAnimationFrame(() => { const line = box.querySelector("i"); if (line) line.style.width = "90%"; }));
    const error = await api.join(name, secret);
    if (error) failed(t("wifi." + error, { name })); else joined(name);
  };
  list();
  return box;
}

// The city of the weather: the one chosen, or the search of another. What was typed stays when the page is drawn again.
const town = { text: "", found: null, error: "", looking: false, open: false };
// The weather service wants the name as it is written in its list: for "Reggio Emilia" or "Paris Texas" it finds nothing. Then the last
// words are left out, and they choose among the cities found with the others.
async function findCity(name) {
  const plain = text => text.normalize("NFD").replace(/\p{M}/gu, "").toLowerCase().split(/[^\p{L}\p{N}]+/u).filter(Boolean);
  const words = name.split(/[\s,]+/).filter(Boolean);
  let answer = await api.cities(name);
  for (let most = words.length - 1; most > 0 && most > words.length - 3 && answer.list && !answer.list.length; most--) {
    answer = await api.cities(words.slice(0, most).join(" "));
    const others = plain(words.slice(most).join(" ")).filter(word => word.length > 2);
    const close = answer.list?.filter(one => others.every(word => plain(`${one.name} ${one.where}`).some(other => other.startsWith(word))));
    if (close?.length) answer.list = close;
  }
  return answer;
}

function cityField() {
  const { city } = S.settings.weather, away = S.wifi.own || S.wifi.lost;
  const choose = one => {
    Object.assign(town, { text: "", found: null, error: "", open: false });
    S.weather = null; // it was of the other city
    const unit = !city && ["US", "BS", "BZ", "FM", "KY", "LR", "MH", "PW"].includes(one.country) ? { unit: "fahrenheit" } : {};
    save({ weather: { city: one.name, latitude: one.latitude, longitude: one.longitude, ...unit } }, true);
  };
  const search = async e => {
    e.preventDefault();
    const name = town.text.trim();
    if (!name) return document.querySelector("[data-key=city]").focus();
    Object.assign(town, { found: null, error: "", looking: true });
    show();
    const { list, problem } = await findCity(name).catch(() => ({ problem: "unreachable" }));
    Object.assign(town, { looking: false, found: list, error: problem ? t("frame.bar." + problem) : list.length ? "" : t("frame.bar.city.nothing") });
    if (show.page === "frame") show();
  };
  const about = h("small", {}, h("a", { href: "https://open-meteo.com/", target: "_blank", rel: "noreferrer" }, t("frame.bar.source")));
  if (city && !town.open) return h("div", { class: "field" }, h("span", {}, t("frame.bar.city")),
    h("div", { class: "city" }, h("b", {}, city), link(t("frame.bar.city.change"), () => { town.open = true; show(); document.querySelector("[data-key=city]")?.focus(); }), link(t("frame.bar.city.remove"), () => choose({ name: "", latitude: 0, longitude: 0 }))),
    !S.weather && h("p", {}, h("small", {}, t(away ? "frame.bar.no_wifi" : "frame.bar.waiting"))), h("small", {}, t("frame.bar.battery")), " ", about);
  if (away) return h("small", {}, t("frame.bar.no_wifi"));
  return h("form", { class: "field", onsubmit: search }, h("label", {}, h("span", {}, t("frame.bar.city")),
      h("div", { class: "city" }, h("input", field("city", { type: "text", value: town.text, autocomplete: "off", enterkeyhint: "search", maxlength: 60, oninput: e => { town.text = e.target.value; } })), h("button", { class: "button", disabled: town.looking }, t("frame.bar.city.search")))),
    town.looking ? loading(t("frame.bar.city.looking"), "small") : town.error ? h("p", { class: "error", role: "alert" }, town.error)
      : town.found ? h("ul", { class: "list" }, town.found.map(one => h("li", {}, h("button", { type: "button", onclick: () => choose(one) }, h("span", {}, one.name, h("small", {}, one.where))))))
      : h("p", {}, h("small", {}, t("frame.bar.city.without"))),
    city && button(t("cancel"), () => { Object.assign(town, { text: "", found: null, error: "", open: false }); show(); }), about);
}

// --- Start ---

// The page can be used while the engine starts and the picture arrives.
async function prepare() {
  if (S.mode !== "ready" || Engine.wasm) return;
  await Promise.all([Engine.start(S.panel), document.fonts.load("18px Ubuntu")]);
  try { await api.see(); } catch {} // watch() tries again
  show();
}

(async () => {
  const query = new URLSearchParams(location.search);
  let saved;
  try { saved = localStorage.language; } catch {}
  locale = [query.get("lang"), saved, ...navigator.languages.map(code => code.slice(0, 2))].find(code => TEXTS[code]) || "en";
  S = await api.load();
  queue = S.queue || [];
  // Drawing the page again would close a list that is open, or a dialog.
  api.watch(newPicture => { if (newPicture && !redrawing) pending = false; if (S.mode !== "ready" || newPicture || !document.activeElement?.closest("form, select, input[type=time], dialog")) show(newPicture, true); });
  openRow = location.hash.split("/")[1] || "";
  comeBack();
  addEventListener("hashchange", () => { comeBack(); selecting = null; if (location.hash.startsWith("#frame/")) openRow = location.hash.split("/")[1]; show(); });
  show();
  await prepare();
})();
