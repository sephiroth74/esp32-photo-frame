// The pages served by the frame. `api` is the only contact with it: in the draft it is the pretend frame of fake.js.
const api = Fake;
const $ = id => document.getElementById(id);
const NAMES = { en: "English", it: "Italiano" };
const PAGES = ["photos", "frame", "wifi", "drive", "info"];
let S, locale, selecting = null, openRow = "", queue = [], setup = { step: 1 };

// --- Texts ---

const t = (key, values = {}) => TEXTS[locale][key].replace(/\{(\w+)\}/g, (_, name) => values[name] ?? "");
const tn = (key, n, values) => t(`${key}.${n === 1 ? "one" : "many"}`, { n, ...values });
const clock = time => new Date("2027-01-01T" + time).toLocaleTimeString(locale, { hour: "numeric", minute: "2-digit" });
const moment = time => new Date(time).toLocaleString(locale, { day: "numeric", month: "short", hour: "numeric", minute: "2-digit" });
const day = date => new Date(date + "T12:00").toLocaleDateString(locale, { day: "numeric", month: "short", year: "numeric" });
const amount = (n, unit, unitDisplay = "long") => new Intl.NumberFormat(locale, { style: "unit", unit, unitDisplay, maximumFractionDigits: 1 }).format(n);
const bytes = n => n >= 1e9 ? amount(n / 1e9, "gigabyte", "short") : amount(n / 1e6, "megabyte", "short");
const every = minutes => minutes % 10080 === 0 ? amount(minutes / 10080, "week") : minutes % 1440 === 0 ? amount(minutes / 1440, "day")
  : minutes % 60 === 0 ? amount(minutes / 60, "hour") : amount(minutes, "minute");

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
const button = (text, onclick, kind = "", props) => h("button", { type: "button", class: "button " + kind, onclick, ...props }, text);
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
const pixelsOf = photo => photo.pixels ||= photo.source.getContext("2d").getImageData(0, 0, photo.source.width, photo.source.height);

// Same steps as a slider in both directions: 0 is the recommended value, 10 is the farthest one.
const ADJUST = { brightness: [2.2, 2.2], contrast: [1.6, 2.2], saturation: [1.2, 2.5] };
const toStep = (name, value) => Math.round(10 * Math.log(value / ADJUST[name][0]) / Math.log(ADJUST[name][1]));
const fromStep = (name, step) => ADJUST[name][0] * ADJUST[name][1] ** (step / 10);

function partsFor(photo) {
  const fit = turned(photo) ? photo.adjust.fit || S.settings.photos.turned_other_way : "crop";
  const part = one => ({ photo: one, pixels: pixelsOf(one), image: { ...S.settings.image, ...one.adjust }, fit: fit === "pairs" ? "whole" : fit });
  if (fit !== "pairs") return [part(photo)];
  const index = S.photos.indexOf(photo);
  const other = [...S.photos.slice(index + 1), ...S.photos.slice(0, index)].find(one => turned(one) && (one.adjust.fit || "pairs") === "pairs");
  return other ? [part(photo), part(other)] : [part(photo)];
}

// Texts as core/src/ui/screens.cpp writes them. The final page will use that code too.
function writeTexts(c, w, h, parts) {
  const on = S.settings.on_photo, paper = "#f7f7f7", ink = "#402944";
  const bar = on.status_bar ? 42 : 0;
  c.font = "18px Ubuntu"; c.textBaseline = "middle";
  const warn = on.problem_icons && (S.problems.length || S.battery.percent < 20);
  parts.forEach(({ photo }, index) => {
    const text = [on.date && day(photo.taken), on.name && photo.name].filter(Boolean).join(" · ");
    if (!text) return;
    const [vertical, side] = on.text_position.split("-");
    const half = parts.length === 2 ? (portrait() ? [0, index * h / 2, w, h / 2] : [index * w / 2, 0, w / 2, h]) : [0, 0, w, h];
    const wide = c.measureText(text).width + 18, margin = 15;
    const x = half[0] + (side === "left" ? margin : side === "right" ? half[2] - wide - margin : (half[2] - wide) / 2);
    const top = half[1] + margin + (half[1] === 0 ? bar : 5);
    const y = vertical === "top" ? top : half[1] + half[3] - 30 - margin;
    c.fillStyle = paper; c.beginPath(); c.roundRect(x, y, wide, 30, 7); c.fill();
    c.fillStyle = ink; c.fillText(text, x + 9, y + 16);
  });
  if (bar) {
    c.fillStyle = paper; c.fillRect(0, 0, w, bar);
    c.fillStyle = ink; c.fillText(moment("2027-01-01T14:30"), 16, bar / 2 + 1);
    const level = S.battery.percent + "%", x = w - 16 - c.measureText(level).width;
    c.fillText(level, x, bar / 2 + 1);
    c.strokeStyle = ink; c.lineWidth = 2; c.strokeRect(x - 34, 15, 24, 12); c.fillRect(x - 31, 18, 18 * S.battery.percent / 100, 6); c.fillRect(x - 9, 18, 3, 6);
  }
  if (warn) {
    c.fillStyle = paper; c.beginPath(); c.roundRect(w - 62, h - 62, 47, 47, 8); c.fill();
    c.fillStyle = "#c62c25"; c.beginPath(); c.moveTo(w - 38.5, h - 55); c.lineTo(w - 22, h - 25); c.lineTo(w - 55, h - 25); c.fill();
    c.fillStyle = paper; c.fillRect(w - 40, h - 45, 3, 10); c.fillRect(w - 40, h - 32, 3, 3);
  }
}

let painted = "", dissolve = 0;
function paint(photo, slowly) {
  const canvas = $("picture");
  const c = canvas.getContext("2d", { willReadFrequently: true });
  const [w, h] = (S.panel.width > S.panel.height) === portrait() ? [S.panel.height, S.panel.width] : [S.panel.width, S.panel.height];
  $("frame").classList.toggle("landscape", w > h);
  const parts = photo ? partsFor(photo) : [];
  const key = JSON.stringify([w, parts.map(part => [part.photo.id, part.image, part.fit]), S.settings.on_photo, S.battery, S.problems, locale]);
  if (key === painted) return;
  painted = key;
  cancelAnimationFrame(dissolve);
  const before = slowly && canvas.width === w && canvas.height === h ? c.getImageData(0, 0, w, h) : null;
  canvas.width = w; canvas.height = h;
  canvas.setAttribute("aria-label", photo ? `${t("wall.label")}: ${parts.map(part => part.photo.name).join(", ")}` : t("wall.label"));
  if (!photo) { c.fillStyle = "#f7f7f7"; c.fillRect(0, 0, w, h); return; }
  c.putImageData(Engine.render(portrait(), parts), 0, 0);
  writeTexts(c, w, h, parts);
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
function say(text, action) {
  clearTimeout(barTimer);
  bar(h("div", {}, h("span", {}, text), action));
  barTimer = setTimeout(() => usualBar(), action ? 9000 : 4000);
}
function setBar(draw) { usualBar = draw; clearTimeout(barTimer); draw(); }

function ask(title, text, action, kind = "danger", other = t("cancel")) {
  return new Promise(answer => {
    const dialog = $("ask");
    dialog.replaceChildren(h("h2", {}, title), h("p", {}, text), h("div", { class: "buttons" },
      button(action, () => dialog.close("yes"), kind), button(other, () => dialog.close(""))));
    dialog.onclose = () => answer(dialog.returnValue === "yes");
    dialog.returnValue = "";
    dialog.showModal();
  });
}

async function finish() { S.mode = "finished"; show(); }
async function changePhoto(id) {
  const index = S.photos.indexOf(currentPhoto());
  const shown = partsFor(currentPhoto()).map(part => part.photo);
  S.current = id || [...S.photos.slice(index + 1), ...S.photos].find(photo => !shown.includes(photo))?.id || S.current;
  if (S.display === "photo") {
    S.refreshing = true;
    show();
    await api.refresh();
    S.refreshing = false;
  }
  show(true);
}

async function save(patch, visible) {
  await api.save(patch);
  show();
  if (!visible) say(t("saved"));
  else if (S.display === "connect") say(t("saved.done"));
  else if (!S.settings.change.by_itself) say(t("saved.press"), link(t("saved.now"), () => changePhoto(S.current)));
  else say(t("saved.next", { time: clock(S.next_change) }), link(t("saved.now"), () => changePhoto(S.current)));
}

const go = hash => { location.hash = hash; };
function show(slowly) {
  const focus = document.activeElement?.dataset.key, scroll = scrollY;
  let [name, argument] = location.hash.slice(1).split("/");
  const ready = S.mode === "ready";
  if (!ready) name = S.mode;
  else if (!pages[name] || (name === "photo" && !S.photos.some(photo => photo.id === +argument))) name = "photos";
  document.documentElement.lang = locale;
  const view = { wall: "", photo: null, back: null, bar: () => bar(null) };
  const content = pages[name](argument, view);
  const tab = { photo: "photos", skipped: "photos" }[name] || name;
  document.title = ready ? `${t("nav." + tab)} – Photo Frame` : "Photo Frame";
  document.body.className = ready ? "walled" : "alone";
  $("wall").hidden = !ready;
  $("wall").className = view.wall || "desk";
  document.body.classList.toggle("desk", !view.wall);
  $("nav").hidden = !ready;
  $("nav").replaceChildren(...PAGES.map(page => h("a", { href: "#" + page, "aria-current": page === tab && "page" }, t("nav." + page))));
  $("top").replaceChildren(...[
    view.back && button(t("back"), view.back),
    ready && S.display === "connect" && name !== "photos" && button(t("done"), finish, "end"),
    (name === "setup" || name === "code") && button(NAMES[locale === "it" ? "en" : "it"], () => language(locale === "it" ? "en" : "it"), "end"),
  ].filter(Boolean));
  document.body.classList.toggle("back", !!view.back);
  $("page").replaceChildren(...[content].flat(9).filter(Boolean));
  if (ready) paint(view.photo || currentPhoto(), slowly);
  setBar(view.bar);
  if (focus) document.querySelector(`[data-key="${CSS.escape(focus)}"]`)?.focus({ preventScroll: true });
  if (show.last === name + argument) scrollTo(0, scroll); else scrollTo(0, 0);
  show.last = name + argument;
}
function language(code) {
  locale = code;
  try { localStorage.language = code; } catch {}
  painted = "";
  show();
}

// --- Photos ---

function thumbnail(photo) {
  const size = 260, { source } = photo;
  const canvas = h("canvas", { width: size, height: size });
  const side = Math.min(source.width, source.height);
  canvas.getContext("2d").drawImage(source, (source.width - side) / 2, (source.height - side) / 2, side, side, 0, 0, size, size);
  return canvas;
}

async function openFile(file) {
  const image = await createImageBitmap(file, { imageOrientation: "from-image" });
  const scale = Math.min(1, 1600 / Math.max(image.width, image.height));
  const source = h("canvas", { width: Math.round(image.width * scale), height: Math.round(image.height * scale) });
  source.getContext("2d", { willReadFrequently: true }).drawImage(image, 0, 0, source.width, source.height);
  return { name: file.name.replace(/\.\w+$/, ""), file: file.name, taken: new Date(file.lastModified).toISOString().slice(0, 10), source, adjust: {} };
}

async function addFiles(files) {
  const room = S.settings.photos.source === "internal" ? S.memory.room : Infinity;
  if (files.length > room) {
    if (!room || !await ask(t("photos.full.title"), t("photos.full.what", { n: files.length, room }), t("photos.full.first", { room }), "main")) return;
    files = files.slice(0, room);
  }
  const first = S.photos.length === 0;
  queue = files.map(file => ({ file, progress: 0 }));
  let added = 0;
  for (const item of queue) {
    show();
    try { item.photo = await openFile(item.file); } catch {
      queue = queue.filter(one => one !== item);
      await ask(t("photos.skipped.one", { n: 1 }), t("photos.unreadable", { name: item.file.name }), t("continue"), "main");
      continue;
    }
    show();
    await api.upload(item.photo, progress => { item.progress = progress; const line = document.querySelector(".tile.waiting i"); if (line) line.style.width = progress * 100 + "%"; });
    item.done = true;
    added++;
  }
  queue = [];
  if (first && S.photos.length) S.current = S.photos.at(-1).id;
  show(true);
  if (added) say(tn("photos.added", added));
}

// The texts of the display have no full stop at the end.
const remedy = problem => t(`problem.${problem.id}.fix`, { button: "NEXT" }) + ".";
function problemNotice(problem, action) {
  return h("div", { class: "notice" }, h("h2", {}, t("problem." + problem.id)), h("p", {}, remedy(problem)), action && h("div", { class: "buttons" }, action));
}

const pages = {
  photos(_, view) {
    view.wall = "big";
    const source = S.settings.photos.source;
    const input = h("input", { type: "file", multiple: true, accept: "image/*", hidden: true, onchange: e => addFiles([...e.target.files]) });
    const problem = S.problems.find(p => ({ card_missing: "card", drive_login: "drive", network: "drive" })[p.id] === source);
    const missing = problem?.id === "card_missing";
    const full = source === "internal" && S.memory.room === 0;
    const notices = [
      S.battery.percent < 20 && !S.battery.cable && h("div", { class: "notice" }, h("h2", {}, t("battery.low", { n: S.battery.percent }))),
      problem && problemNotice(problem, missing ? [button(t("retry"), () => { S.card.present = true; S.problems = []; show(); }), h("a", { class: "button", href: "#frame/source", onclick: () => { openRow = "source"; } }, t("photos.source"))] : problem.id === "drive_login" && h("a", { class: "button", href: "#drive" }, t("drive.sign_in"))),
    ];
    const waiting = queue.filter(item => !item.done);
    const cut = waiting.filter(item => item.progress === null);
    const wallText = S.refreshing ? t("wall.refreshing") : S.display === "connect" ? t("wall.connect") : S.settings.change.by_itself ? t("wall.at", { time: clock(S.next_change) }) : t("wall.press");

    if (!S.photos.length && !waiting.length) return [notices, h("h1", {}, t("photos.empty.title")), h("p", {}, t("photos.empty.what")), S.card.present && h("p", {}, t("photos.empty.card")), h("div", { class: "buttons" }, button(t("photos.add"), () => input.click(), "main wide")), input];

    view.bar = () => selecting
      ? bar(h("div", {}, h("span", {}, selecting.size ? tn("photos.selected", selecting.size) : t("photos.select.hint")), link(t("cancel"), () => { selecting = null; show(); }),
        selecting.size > 0 && button(t("delete"), async () => {
          const ids = [...selecting];
          if (!await ask(tn("photos.delete", ids.length) + "?", t("photos.delete." + source), t("delete"))) return;
          await api.erase(ids);
          selecting = null;
          show();
          say(tn("photos.deleted", ids.length));
        }, "danger")))
      : bar(!missing && !waiting.length && button(t("photos.add"), () => input.click(), "main wide", { disabled: full }), "add");

    return [
      notices,
      !missing && h("div", { class: "on_wall" }, h("p", {}, wallText), h("div", { class: "buttons" },
        S.display === "connect" && button(t("done"), finish, "", { disabled: waiting.length > cut.length }), button(t("wall.change"), () => changePhoto(), "", { disabled: S.refreshing, "data-key": "change" }))),
      cut.length > 0 && h("div", { class: "notice" }, h("h2", {}, tn("photos.cut", cut.length)), h("div", { class: "buttons" }, button(t("retry"), async () => {
        for (const item of cut) { item.progress = 0; show(); await api.upload(item.photo, progress => { item.progress = progress; const line = document.querySelector(".tile.waiting i"); if (line) line.style.width = progress * 100 + "%"; }); item.done = true; }
        queue = []; show(); say(tn("photos.added", cut.length));
      }, "main"))),
      waiting.length > 0 && !cut.length && h("p", {}, h("b", {}, t("photos.sending", { n: queue.length - waiting.length + 1, total: queue.length }))),
      !missing && h("div", { class: "heading" }, h("h2", {}, tn("photos." + source, S.photos.length)), !waiting.length && !selecting && link(t("photos.select"), () => { selecting = new Set(); show(); })),
      !missing && source === "internal" && h("small", {}, full ? t("photos.room.none") : tn("photos.room", S.memory.room)),
      S.skipped.length > 0 && !selecting && h("div", { class: "notice mild", style: "margin-top:14px" }, h("h2", {}, tn("photos.skipped", S.skipped.length)), h("a", { href: "#skipped" }, t("photos.skipped.see"))),
      !missing && h("div", { class: "grid" },
        waiting.map(item => h("div", { class: "tile waiting" }, item.photo && thumbnail(item.photo), item.progress !== null && h("div", { class: "progress" }, h("i", { style: `width:${item.progress * 100}%` })))),
        S.photos.map(photo => h("button", {
          type: "button", class: "tile", "aria-label": selecting ? photo.name : t("photos.open", { name: photo.name }), "aria-pressed": selecting && String(selecting.has(photo.id)), "data-key": "photo" + photo.id,
          onclick: () => { if (!selecting) return go("photo/" + photo.id); selecting.has(photo.id) ? selecting.delete(photo.id) : selecting.add(photo.id); show(); },
        }, thumbnail(photo), selecting ? h("span", { class: "mark" }) : partsFor(currentPhoto()).some(part => part.photo === photo) && h("span", { class: "tag" }, t("photos.on_frame"))))),
      input,
    ];
  },

  photo(id, view) {
    const photo = S.photos.find(one => one.id === +id);
    Object.assign(view, { wall: "medium", photo, back: () => go("photos") });
    const change = (name, value) => { if (value == null) delete photo.adjust[name]; else photo.adjust[name] = value; };
    return [
      h("h1", {}, photo.name), h("p", {}, day(photo.taken)),
      h("div", { class: "buttons" },
        button(t("photo.show"), async () => { S.current = photo.id; go("photos"); await changePhoto(photo.id); if (S.display === "connect") say(t("photo.shown.done")); }, "main"),
        button(t("delete"), async () => {
          if (!await ask(tn("photos.delete", 1) + "?", t("photos.delete." + S.settings.photos.source), t("delete"))) return;
          await api.erase([photo.id]); go("photos"); say(tn("photos.deleted", 1));
        })),
      h("h2", { class: "gap" }, t("photo.adjust")), h("p", { class: "small", style: "margin-top:4px" }, t("photo.adjust.what")),
      turned(photo) && picker("fit", t("photo.fit"), [["", t("photo.fit.default")], ...["pairs", "crop", "whole"].map(fit => [fit, t("frame.other." + fit)])], photo.adjust.fit || "", value => { change("fit", value || null); show(); say(t("saved")); }),
      sliders({ ...S.settings.image, ...photo.adjust }, (name, value, final) => { change(name, value); final ? (show(), say(t("saved"))) : paint(photo); }),
      Object.keys(photo.adjust).length > 0 && link(t("adjust.reset"), () => { photo.adjust = {}; show(); say(t("saved")); }),
    ];
  },

  skipped(_, view) {
    view.back = () => go("photos");
    return [h("h1", {}, t("skipped.title")), h("ul", { class: "list" }, S.skipped.map(one => h("li", {}, h("div", { class: "row" },
      h("span", {}, h("b", {}, one.file), h("small", {}, t("skipped." + one.why, { size: one.size ? bytes(one.size) : "" }))),
      button(t("delete"), async () => { if (await ask(tn("photos.delete", 1) + "?", t("photos.delete.card"), t("delete"))) { S.skipped = S.skipped.filter(other => other !== one); S.skipped.length ? show() : go("photos"); } })))))];
  },

  // --- Settings of the frame ---

  frame(argument, view) {
    const s = S.settings, { photos, change, frame, image, on_photo: on } = s;
    const sample = S.photos.find(photo => turned(photo));
    Object.assign(view, { wall: "small", photo: openRow === "other" ? sample : null });
    const row = (id, title, summary, ...content) => h("details", {
      name: "frame", open: openRow === id, ontoggle: e => {
        if (e.target !== e.currentTarget) return;
        if (e.target.open) { openRow = id; if (e.target.getBoundingClientRect().bottom > innerHeight - 70) e.target.scrollIntoView(); } else if (openRow === id) openRow = "";
        paint(openRow === "other" && sample || currentPhoto());
      },
    }, h("summary", field("row" + id), h("b", {}, title), h("span", {}, summary)), h("div", { class: "stack" }, content));
    const where = t("frame.texts." + on.text_position), what = on.date && on.name ? "both" : on.date ? "date" : on.name ? "name" : "none";
    const count = n => tn("frame.source.photos", n);
    const recommended = Object.keys(ADJUST).every(name => toStep(name, image[name]) === 0) && image.dithering === "floyd-steinberg" && image.dithering_strength === 1 && image.colors === "pure";
    const P = portrait();
    return [h("h1", {}, t("nav.frame")), h("div", { class: "rows" },
      row("source", t("frame.source"), t("frame.source." + photos.source) + (photos.source === "card" && photos.folder ? `, ${photos.folder}` : ""),
        h("fieldset", {}, [
          ["card", S.card.present ? count(Scenes.length) : t("frame.source.no_card"), !S.card.present],
          ["internal", tn("photos.room", S.memory.room)],
          ["drive", S.drive.status === "off" ? t("frame.source.drive_off") : S.drive.account, S.drive.status === "off"],
        ].map(([value, note, disabled]) => choice("source", value, photos.source, t("frame.source." + value), note, value => save({ photos: { source: value } }), disabled))),
        photos.source === "card" && S.card.present && picker("folder", t("frame.folder"), [["", t("frame.folder.all")], ...S.folders.map(name => [name, name])], photos.folder, folder => save({ photos: { folder } }))),
      row("change", t("frame.change"), !change.by_itself ? t("frame.change.press") : t(change.night_pause ? "frame.change.summary_night" : "frame.change.summary", { every: every(change.every_minutes), from: clock(change.night_from), to: clock(change.night_to) }),
        toggle("by_itself", change.by_itself, t("frame.change.by_itself"), !change.by_itself && t("frame.change.press"), by_itself => save({ change: { by_itself } })),
        change.by_itself && [
          picker("every", t("frame.change.every"), [15, 30, 60, 120, 240, 480, 720, 1440, 10080].map(n => [n, every(n)]), change.every_minutes, n => save({ change: { every_minutes: +n } })),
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
        h("div", {}, toggle("status_bar", on.status_bar, t("frame.texts.bar"), "", status_bar => save({ on_photo: { status_bar } }, true)),
          toggle("icons", on.problem_icons, t("frame.texts.icons"), "", problem_icons => save({ on_photo: { problem_icons } }, true)))),
      row("colors", t("frame.colors"), t(recommended ? "adjust.recommended" : "adjust.custom"),
        h("small", {}, t("frame.colors.what")),
        sliders(image, (name, value, final) => { image[name] = value; final ? save({ image: { [name]: value } }, true) : paint(currentPhoto()); }),
        h("details", { open: openRow === "colors" && show.more, ontoggle: e => { show.more = e.target.open; } }, h("summary", field("more"), h("b", {}, t("adjust.more"))), h("div", {},
          picker("dithering", t("adjust.dithering"), Engine.dithering.map(name => [name, name === "ordered" ? t("adjust.ordered") : name.replace(/(^|-)\w/g, letter => letter.toUpperCase())]), image.dithering, dithering => save({ image: { dithering } }, true)),
          slider("strength", t("adjust.strength"), Math.round(image.dithering_strength * 100) + "%", { min: 0, max: 100, step: 5, value: image.dithering_strength * 100, class: "plain" }, (value, final) => { image.dithering_strength = value / 100; final ? save({}, true) : paint(currentPhoto()); return value + "%"; }),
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
        h("div", { class: "buttons" }, button(t(wifi.own ? "wifi.choose" : "wifi.change"), choose, wifi.lost || wifi.own ? "main" : ""), !wifi.own && button(t("wifi.without"), async () => { if (await ask(t("wifi.without") + "?", t("wifi.own.what", { name: S.hotspot }), t("wifi.without"), "main")) { wifi.own = true; wifi.lost = false; show(); } })));
    };
    const choose = () => box.replaceChildren(networks({
      stays: !wifi.own && !wifi.lost && wifi.network, cancel: home,
      joined: name => box.replaceChildren(h("h2", {}, t("wifi.moved", { name })), h("p", {}, t("wifi.moved.what", { address: S.address }))),
    }));
    home();
    return [h("h1", {}, t("nav.wifi")), box];
  },

  // --- Google Drive ---

  drive() {
    const { drive } = S, box = h("div", {});
    const start = async () => {
      const { code, address, until } = await api.drive_code();
      box.replaceChildren(
        h("ol", { class: "steps" }, h("li", {}, t("drive.step.open", { address }), h("div", { class: "buttons", style: "margin-top:10px" }, h("a", { class: "button main", href: "https://" + address, target: "_blank", rel: "noreferrer" }, t("drive.open")))),
          h("li", {}, t("drive.step.code"), h("span", { class: "big_code" }, code)), h("li", {}, t("drive.step.confirm"))),
        h("p", { role: "status" }, t("drive.waiting", { time: clock(until) })), button(t("cancel"), () => show()));
      const confirmed = await api.drive_confirmed();
      if (!box.isConnected) return;
      if (confirmed) return show();
      box.replaceChildren(h("p", { role: "alert", class: "error" }, t("drive.code_expired")), h("div", { class: "buttons" }, button(t("drive.new_code"), start, "main"), button(t("cancel"), () => show())));
    };
    if (S.wifi.own) box.append(h("h2", {}, t("drive.no_wifi")), h("div", { class: "buttons" }, h("a", { class: "button main", href: "#wifi" }, t("wifi.choose"))));
    else if (drive.status === "off") box.append(h("p", {}, t("drive.what")), h("div", { class: "buttons" }, button(t("drive.sign_in"), start, "main")));
    else if (drive.status === "expired") box.append(h("div", { class: "notice" }, h("h2", {}, t("problem.drive_login")), h("p", {}, t("drive.expired.what")), h("div", { class: "buttons" }, button(t("drive.sign_in"), start, "main"))));
    else {
      const used = S.settings.photos.source === "drive";
      box.append(h("dl", {}, [["account", drive.account], ["folder", "Photo Frame"], ["photos", String(Scenes.length - 3)], ["checked", moment(drive.checked)]].map(([name, value]) => h("div", {}, h("dt", {}, t("drive." + name)), h("dd", {}, value)))),
        h("div", { class: "buttons" }, used ? h("p", { style: "width:100%;margin:0" }, t("drive.in_use")) : button(t("drive.use"), () => save({ photos: { source: "drive" } }), "main"),
          button(t("drive.sign_out"), async () => { if (await ask(t("drive.sign_out.title"), t("drive.sign_out.what"), t("drive.sign_out"))) { await api.drive_out(); show(); } })));
    }
    if (new URLSearchParams(location.search).has("code")) start();
    return [h("h1", {}, "Google Drive"), box];
  },

  // --- Information ---

  info() {
    const { battery, card, memory, panel } = S;
    const level = battery.percent == null ? t("info.battery.unknown") : battery.cable ? t("info.battery.cable", { n: battery.percent }) : battery.percent + "%";
    const used = of => t("info.used", { used: bytes(of.used), total: bytes(of.total) });
    const facts = [
      [t("info.battery"), level], ["WiFi", S.wifi.own ? t("wifi.own") : S.wifi.lost ? t("wifi.lost", { name: S.wifi.network }) : S.wifi.network],
      [t("frame.source.card"), card.present ? used(card) : t("frame.source.no_card")], [t("frame.source.internal"), used(memory)],
      [t("info.display"), t("info.display.colors", { inches: panel.inches.toLocaleString(locale), n: panel.colors })], [t("info.version"), S.version], [t("info.address"), S.address],
    ];
    facts[1][0] = t("nav.wifi");
    const copy = async () => {
      const text = h("textarea", { style: "position:fixed;opacity:0" });
      text.value = [...facts.map(fact => fact.join(": ")), ...S.problems.map(p => `${p.code} ${p.since}`)].join("\n");
      document.body.append(text); text.select();
      document.execCommand("copy"); // the other way needs https, which the frame cannot have
      text.remove();
      say(t("info.copied"));
    };
    return [h("h1", {}, t("info.title")),
      S.problems.length ? S.problems.map(p => h("div", { class: "notice" }, h("h2", {}, t("problem." + p.id)), h("p", {}, remedy(p)), h("p", { class: "small" }, t("info.since", { code: p.code, time: moment(p.since) })))) : h("p", {}, t("info.fine")),
      h("dl", {}, facts.map(([name, value]) => h("div", {}, h("dt", {}, name), h("dd", {}, value)))),
      h("div", { class: "buttons" }, button(t("info.copy"), copy)),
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
        if (!left && !blocked) return show();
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
    const next = (text = t("continue")) => h("div", { class: "buttons" }, button(text, () => { setup.step++; show(); }, "main wide"));
    if (setup.step > 1 && setup.step < 4) view.back = () => { setup.step--; show(); };
    if (setup.step === 1)
      return [h("p", { class: "small", style: "margin-bottom:6px" }, `${t("welcome.title")}. ${t("setup.step", { n: 1, total: 3 })}`), h("h1", {}, t("wifi.choose")), networks({
        joined: name => { setup.home = name; setup.step = 2; show(); }, without: () => { setup.home = ""; setup.step = 2; show(); },
      })];
    if (setup.step === 2)
      return [head(t("setup.hang")), pictures("orientation", [["portrait", t("frame.hang.portrait"), drawing(true, [[9, 11, 30, 52]])], ["landscape", t("frame.hang.landscape"), drawing(false, [[11, 9, 52, 30]])]], S.settings.frame.orientation, orientation => { S.settings.frame.orientation = orientation; show(); }),
        h("p", { class: "small", style: "margin-top:14px" }, t("setup.change_later")), next()];
    if (setup.step === 3)
      return [head(t("setup.source")), h("fieldset", {}, [
        ["card", S.card.present ? tn("setup.card.found", S.photos.length) : t("frame.source.no_card"), !S.card.present], ["internal", t("setup.internal")], ["drive", setup.home ? t("setup.drive") : t("setup.drive.no_wifi"), !setup.home],
      ].map(([value, note, disabled]) => choice("source", value, S.settings.photos.source, t("frame.source." + value), note, source => { S.settings.photos.source = source; show(); }, disabled))),
      h("p", { class: "small", style: "margin-top:14px" }, t("setup.change_later")), next(t("setup.finish"))];
    return [h("h1", {}, t("setup.ready")), setup.home
      ? h("ol", { class: "steps" }, h("li", {}, t("setup.ready.display")), h("li", {}, t("setup.ready.phone", { home: setup.home })), h("li", {}, t("setup.ready.scan")))
      : h("p", {}, t("setup.ready.own"))];
  },

  away: () => [h("h1", {}, t("away.title")), h("p", {}, t("away.what")), h("p", {}, t("away.check")), h("div", { class: "buttons" }, button(t("retry"), () => { S.mode = "ready"; show(); }, "main"))],
  finished: () => [h("h1", {}, t("finished.title")), h("p", {}, t("finished.what")), h("p", {}, t("finished.again"))],
};

function slider(key, title, text, props, onchange) {
  const value = h("b", {}, text);
  const update = final => e => { value.textContent = onchange(+e.target.value, final); };
  let waiting = 0;
  return h("label", { class: "slider" }, h("span", {}, title, value), h("input", field(key, {
    type: "range", ...props, onchange: update(true),
    oninput: e => { cancelAnimationFrame(waiting); waiting = requestAnimationFrame(() => update(false)(e)); },
  })));
}
const signed = step => step > 0 ? "+" + step : step < 0 ? "−" + -step : "0";
const sliders = (image, onchange) => Object.keys(ADJUST).map(name => {
  const now = toStep(name, image[name]);
  return slider(name, t("adjust." + name), signed(now), { min: -10, max: 10, step: 1, value: now }, (step, final) => { onchange(name, step ? fromStep(name, step) : ADJUST[name][0], final); return signed(step); });
});

// Choosing a network: the same in the first setup and on the WiFi page.
function networks({ joined, without, cancel, stays }) {
  const box = h("div", {});
  const list = async () => {
    box.replaceChildren(h("p", { role: "status" }, t("wifi.looking")));
    const found = await api.scan();
    box.replaceChildren(...[
      found.length ? h("ul", { class: "list" }, found.map(([name, bars, open]) => h("li", {}, h("button", { type: "button", onclick: () => open ? join(name, "", list) : password(name) }, h("span", {}, name, h("small", {}, t("wifi.bars." + bars))), wifiIcon(bars)))),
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

// --- Start ---

(async () => {
  const query = new URLSearchParams(location.search);
  let saved;
  try { saved = localStorage.language; } catch {}
  locale = [query.get("lang"), saved, ...navigator.languages.map(code => code.slice(0, 2))].find(code => TEXTS[code]) || "en";
  S = await api.load();
  await Promise.all([Engine.start(S.panel), document.fonts.load("18px Ubuntu")]);
  queue = api.queue.map(([id, progress]) => ({ photo: Scenes[id], progress, done: progress === 1 }));
  openRow = location.hash.split("/")[1] || "";
  addEventListener("hashchange", () => { selecting = null; if (location.hash.startsWith("#frame/")) openRow = location.hash.split("/")[1]; show(); });
  show();
})();
