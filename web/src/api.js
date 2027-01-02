// The real frame. Every function here is a request described in docs/API.md.
const api = {
  state: null,
  busy: 0, // requests during which the status is not asked for
  saves: 0,

  // quiet: the page asks for it by itself, so it does not keep the frame awake.
  async send(method, path, body, seconds, read, quiet) {
    const stop = new AbortController(), timer = setTimeout(() => stop.abort(), seconds * 1000);
    try {
      return await read(await fetch("/api/v1/" + path, { method, body: body && JSON.stringify(body), signal: stop.signal, cache: "no-store", headers: { "X-Photo-Frame": quiet ? "quiet" : "1" } }));
    } finally { clearTimeout(timer); }
  },
  call(method, path, body, seconds = 15, quiet = false) { // finding the frame may take five seconds more
    return this.send(method, path, body, seconds, async answer => {
      const text = await answer.text();
      return { status: answer.status, ...(text[0] === "[" ? { list: JSON.parse(text) } : text ? JSON.parse(text) : {}) };
    }, quiet);
  },
  wait: ms => new Promise(done => setTimeout(done, ms)),

  // What the pages need and the frame does not send.
  take(status) {
    const { battery, cable, ...rest } = status;
    if (this.state?.mode === "setup") delete rest.settings; // those being chosen are sent at the end
    this.state ||= { list: null, photos: [], looked: {}, shown: null };
    this.state.pages = ["photos", "frame", "wifi", ...rest.drive ? ["drive"] : [], "info"]; // it depends on who compiled the firmware
    const kept = ({ settings, drive } = {}) => [settings?.photos.source, drive?.folder, drive?.photos, drive?.ready].join();
    const source = (rest.settings || this.state.settings)?.photos.source;
    if (this.state.settings?.photos.source !== source || (source === "internal" && this.state.card?.present !== rest.card?.present)) this.state.list = null; // they are elsewhere
    else if (rest.settings?.photos.source === "drive" && kept(this.state) !== kept(rest)) this.state.stale = true; // others were downloaded
    Object.assign(this.state, { next_change: "", picture: "", weather: null }, rest, { battery: { measured: !!battery, percent: battery?.percent, cable } });
    this.state.display = status.display === "connect" || status.display === "no_photos" ? "connect" : "photo";
    return this.state;
  },

  async load() {
    const code = new URLSearchParams(location.search).get("c"); // from the QR code
    if (code) { await this.call("POST", "login", { code }); history.replaceState(null, "", location.pathname + location.hash); }
    const state = this.take(await this.call("GET", "status"));
    if (state.mode === "ready") await this.tell_time();
    return state;
  },
  async tell_time() {
    if (!this.state.clock) await this.call("POST", "clock", { time: Math.floor(Date.now() / 1000) });
    if (!this.state.settings.frame.time_zone) await this.save({ frame: { time_zone: timeZone() } });
  },

  plain() { return JSON.stringify({ ...this.state, list: 0, photos: 0, shown: 0, details: 0 }); }, // without the images
  // Looks every few seconds if the frame is still there, or if it is back, and if something changed.
  watch(changed) {
    let missed = 0, asking = false;
    setInterval(async () => {
      if (document.hidden || this.busy || asking || (this.state.mode !== "ready" && this.state.mode !== "away")) return;
      const before = this.plain(), { saves, state: { picture } } = this;
      asking = true;
      try {
        const status = await this.call("GET", "status", null, 12, true);
        missed = 0;
        if (this.saves !== saves || this.busy) return; // the answer may be older than what was just chosen
        this.take(status);
        await this.see(true);
      } catch { if (++missed === 3) this.state.mode = "away"; } finally { asking = false; }
      if (this.plain() !== before) changed(this.state.picture !== picture);
    }, 5000);
  },

  // The picture on the display, when there is a new one. The original photos received until now were those after the old one.
  async see(quiet) {
    const { state } = this, { picture: tag, outdated } = state;
    if (state.mode !== "ready") return;
    if (state.seen === tag) { if (state.shown && !outdated) state.shown.look = look(); return; }
    const shown = tag && await this.send("GET", "photo", null, 15, async answer => answer.ok && Engine.open(new Uint8Array(await answer.arrayBuffer())), quiet);
    Object.assign(state, { seen: tag, photos: [], looked: {}, shown: shown ? { tag, pixels: shown, look: outdated ? "" : look() } : null });
  },
  // An original photo of the card, in small, from the current one onwards. null if there are no others. A rough one is the
  // thumbnail written by the phone: it arrives at once, while for a better copy the frame has to read the whole photo.
  async example(turned, n, rough) {
    for (;;) {
      const photo = await this.send("GET", `photos/example?turned=${+turned}&n=${n}&rough=${+rough}`, null, 120, async answer => {
        if (!answer.ok) return answer.status === 503 ? "busy" : null;
        const read = name => decodeURIComponent(answer.headers.get("X-Photo-" + name) || "");
        return { ...await this.about(answer), path: read("Path"), adjust: JSON.parse(read("Own") || "{}"), rough };
      });
      if (photo === "busy") await this.wait(2000); // the frame is using the card
      else if (photo?.file.size === 0) rough = false; // it has no thumbnail
      else return photo;
    }
  },
  // The one that people put together with the current photo.
  async other(path) {
    const photo = { path, changed: Math.floor(Date.now() / 1000) }, got = await this.picture("view", photo);
    return got && { ...got, path, adjust: await this.own(photo), rough: false };
  },
  async list_folders() {
    for (let i = 0; i < 30; i++) {
      const { status, list } = await this.call("GET", "folders", null, 20);
      if (status !== 503) { this.state.folders = list || []; return; }
      await this.wait(2000);
    }
  },

  // ---- The photos of the card ----

  // S.list: where each photo is, how large and how new, and why it cannot be shown. The newest first.
  async list() {
    this.state.stale = false;
    for (;;) {
      const { status, list = [] } = await this.call("GET", "photos", null, 40);
      if (status === 503) { await this.wait(2000); continue; } // the frame is using the card
      if (status !== 200) { this.state.list = null; throw "missing"; } // the card was removed
      // The name is the one that the frame would write: see without_code() in core/src/app/label.cpp.
      const name = path => {
        const file = path.slice(path.lastIndexOf("/") + 1), whole = file.replace(/\.\w+$/, ""), [, rest, code] = /\.pfr1$/i.test(file) && /^(.+?)_([\da-f]{8})(?:__portrait|__landscape)?$/.exec(whole) || [];
        const date = /^(19[7-9]|20)\d\d(0[1-9]|1[0-2])(0[1-9]|[12]\d|3[01])$/.test(code);
        return code && (/[a-f]/.test(code) || (!date && /\d/.test(rest))) ? rest.replace(/^combined_(?=.)/, "").replace(/^6c_(?=.)/, "").replace(/^bw_(?=.)/, "") : whole;
      };
      const known = new Map((this.state.list || []).map(photo => [photo.path, photo])); // with their thumbnails
      let wide = {};
      try { wide = JSON.parse(localStorage.wide || "{}"); } catch {}
      this.state.list = list.sort((a, b) => b.changed - a.changed || a.path.localeCompare(b.path))
        .map(photo => known.get(photo.path)?.changed === photo.changed || known.get(photo.path)?.fresh // just sent: the clock of the phone may be different
          ? Object.assign(known.get(photo.path), { with: photo.with, changed: photo.changed, fresh: false }) : { ...photo, name: name(photo.path), prepared: /\.pfr1$/i.test(photo.path), adjust: {}, wide: wide[photo.path + "|" + photo.changed] });
      return;
    }
  },
  // Width and height of some photos, in the same order: maybe not all of them. null = it cannot be opened.
  async sizes(photos) {
    for (;;) {
      const { status, list } = await this.call("POST", "photos/sizes", { photos: photos.map(photo => photo.path) }, 60);
      if (status === 200 && list.length) return list;
      if (status !== 200 && status !== 503) throw "missing";
      await this.wait(1500);
    }
  },
  // The frame has to open the photos to know which ones are wider than they are high: the phone asks only once.
  remember() {
    const wide = (this.state.list || []).filter(photo => photo.wide !== undefined).map(photo => [photo.path + "|" + photo.changed, photo.wide]);
    try { localStorage.wide = JSON.stringify(Object.fromEntries(wide)); } catch {}
  },
  // From now on they share the screen, the first one above or on the left. Without the second, the first is on its own again.
  async together(first, second) {
    for (;;) {
      const { status } = await this.call("POST", "photos/together", { photos: [first, second].filter(Boolean).map(photo => photo.path) }, 100);
      if (status !== 503) return status === 200;
      await this.wait(1500);
    }
  },
  async about(answer) {
    const [name, id, taken, shape, drawn] = ["Name", "Id", "Taken", "Shape", "Drawn"].map(key => answer.headers.get("X-Photo-" + key) || "");
    return { id, name: decodeURIComponent(name), taken, shape: shape ? shape.split("x") : null, drawn: drawn.split(","), file: await answer.blob() };
  },
  // The browser keeps them, until the file changes. null if the photo cannot be opened, and photo.problem says why.
  async picture(kind, photo, still = () => true) {
    while (still()) {
      const stop = new AbortController(), timer = setTimeout(() => stop.abort(), 60000);
      try {
        const answer = await fetch(`/api/v1/photos/${kind}?path=${encodeURIComponent(photo.path)}&v=${photo.changed}`, { signal: stop.signal, headers: { "X-Photo-Frame": "1" } });
        if (answer.ok) return await this.about(answer);
        if (answer.status !== 503 && kind !== "view") return null;
        if (answer.status === 404 || answer.status === 415) { photo.problem = answer.status === 404 ? "missing" : "damaged"; return null; }
      } finally { clearTimeout(timer); }
      await this.wait(1500);
    }
    return null;
  },
  thumbnail(photo) { return this.picture("thumbnail", photo); },
  // As it is for the preview: in small, or a whole .pfr1 file. still: whether someone is still looking at it.
  view(photo, still) { return this.picture("view", photo, still); },
  async own(photo) {
    for (;;) {
      const { status, ...own } = await this.call("GET", "photos/own?path=" + encodeURIComponent(photo.path), null, 20);
      if (status !== 503) return own;
      await this.wait(1500);
    }
  },
  // Only what belongs to the photo: not the other one of a pair.
  adjusted({ adjust }) {
    const values = ["brightness", "contrast", "saturation", "dithering", "dithering_strength", "fit"].map(name => [name, adjust[name] ?? null]);
    return Object.fromEntries(values.map(([name, value]) => [name, typeof value === "number" ? Math.round(value * 1000) / 1000 : value]));
  },
  async adjust(photo) {
    const values = this.adjusted(photo);
    return (await this.call("PATCH", "photos/own?path=" + encodeURIComponent(photo.path), values, 100)).status === 200;
  },

  // How many could not be deleted.
  async erase(photos) {
    let failed = 0;
    for (let rest = photos.map(photo => photo.path); rest.length;) { // in groups: a request cannot be too long
      const group = rest.slice(0, 40), { status, failed: some } = await this.call("POST", "photos/delete", { photos: group }, 60);
      if (status === 503) { await this.wait(2000); continue; }
      failed += status === 200 ? some : group.length;
      rest = rest.slice(group.length);
    }
    if (failed) await this.list(); // which ones are still there
    else this.state.list = this.state.list.filter(photo => !photos.includes(photo));
    return failed;
  },

  // Empty if all went well, otherwise full or refused. An error if the frame does not answer, even trying again.
  async upload(photo, progress) {
    const own = Object.fromEntries(Object.entries(this.adjusted(photo)).filter(([, value]) => value != null));
    let gone = false;
    const once = () => new Promise((done, failed) => {
      const request = new XMLHttpRequest(); // fetch does not say how much was sent
      let heard = Date.now(), missed = 0, asking = false, whole = false;
      // A phone that leaves the network of the frame does not close the connection, and the request would wait for minutes.
      const watching = setInterval(async () => {
        if (asking || Date.now() - heard < 6000) return;
        asking = true;
        try { await this.call("GET", "status", null, 8, true); missed = 0; } catch { missed++; } finally { asking = false; }
        if (missed < 2 && Date.now() - heard < (whole ? 120000 : 20000)) return; // the frame may need a while to write the photo
        gone = missed > 1;
        request.abort();
      }, 1000);
      request.open("POST", "/api/v1/photos?name=" + encodeURIComponent(photo.file) + "&own=" + encodeURIComponent(JSON.stringify(own)));
      request.setRequestHeader("X-Photo-Frame", "1");
      request.upload.onprogress = e => { heard = Date.now(); missed = 0; whole = e.loaded === e.total; progress(e.loaded / e.total); };
      request.onloadend = () => { clearInterval(watching); request.status ? done(request) : failed(); };
      request.send(photo.body);
    });
    this.busy++;
    try {
      for (let tries = 0; ; tries++) {
        const { status, responseText } = await once().catch(() => ({ status: 0 }));
        if (status === 200) {
          const { path } = JSON.parse(responseText), { list } = this.state;
          const added = { path, name: photo.name, taken: photo.taken, bytes: photo.body.size, changed: Math.floor(Date.now() / 1000), prepared: !!photo.prepared, adjust: own, wide: photo.wide, thumb: { file: photo.small }, fresh: true };
          this.state.list = [added, ...(list || []).filter(one => one.path !== path)];
          return "";
        }
        if (status === 507) return "full";
        if (status && status !== 503) return "refused";
        if (gone || tries === 4) throw "gone";
        progress(0);
        await this.wait(1500 * (tries + 1));
      }
    } finally { this.busy--; }
  },

  next() { return this.change("photo/next"); },
  show(photo, see = true) { return this.change("photo/show", { path: photo.path }, see); },
  refresh() { return this.change("photo/redraw"); },
  async change(path, body, see = true) {
    this.busy++;
    try {
      await this.call("POST", path, body);
      for (let missed = 0; missed < 3;) {
        await this.wait(1000);
        try { this.take(await this.call("GET", "status", null, 12)); missed = 0; } catch { missed++; continue; }
        if (!this.state.refreshing) break;
      }
      if (see) await this.see();
    } finally { this.busy--; }
  },
  async reach() { try { return this.take(await this.call("GET", "status")).mode; } catch { return "away"; } },
  async retry() { await this.reach(); },

  async sign_in(code) {
    const { status, left, blocked } = await this.call("POST", "login", { code });
    if (status !== 200) return { left, blocked };
    this.take(await this.call("GET", "status"));
    await this.tell_time();
    return {};
  },

  async save(patch) {
    this.saves++;
    const answer = await this.call("PATCH", "settings", patch);
    this.saves++;
    if (answer.settings?.photos.source !== this.state.settings.photos.source) this.state.list = null; // S.list is of the source before
    if (answer.settings) this.state.settings = answer.settings;
    return answer.status === 200;
  },
  async details() {
    for (;;) {
      const { status, ...details } = await this.call("GET", "details", null, 30);
      if (status === 200) return details;
      await this.wait(1500);
    }
  },
  // The cities with this name, from the weather service: the frame asks it.
  async cities(name) {
    for (;;) {
      const { status, list } = await this.call("GET", `weather/cities?name=${encodeURIComponent(name)}&language=${locale}`, null, 40);
      if (status === 503) { await this.wait(1500); continue; }
      return status === 200 ? { list } : { problem: status === 409 ? "no_wifi" : "unreachable" };
    }
  },
  async done() { await this.call("POST", "done"); },

  async scan(again) { return (await this.call("GET", again ? "networks?again" : "networks", null, 15)).list.map(({ name, bars, open }) => [name, bars, open]); },

  // While the frame tries another network it may disappear for a moment. If it does not come back, it has moved there.
  async join(network, password) {
    this.busy++;
    try {
      await this.call("POST", "wifi", { network, password });
      for (let silent = 0; silent < 20;) {
        await this.wait(1000);
        try {
          const { state } = await this.call("GET", "wifi", null, 2);
          silent = 0;
          if (state !== "trying") return state === "joined" ? "" : state;
        } catch { silent++; }
      }
      return "";
    } finally { this.busy--; }
  },
  async without_home() { await this.call("POST", "wifi/without"); Object.assign(this.state.wifi, { own: true, lost: false, network: "" }); },

  // ---- Google Drive ----
  //
  // Empty if all went well, otherwise what went wrong: sign_in, permission, missing, refused or unreachable.
  async drive(method, path, body) {
    this.busy++;
    try {
      for (;;) {
        const { status, problem, ...answer } = await this.call(method, "drive/" + path, body, 90); // the frame waits for Google
        if (status === 503) { await this.wait(1500); continue; }
        if (status !== 200 && !problem) throw "gone";
        if (method === "POST" || problem) this.take(await this.call("GET", "status"));
        return { problem: problem || "", ...answer };
      }
    } finally { this.busy--; }
  },
  async drive_start() { return this.call("POST", "drive/start"); },
  async drive_finish(state, code) { return (await this.drive("POST", "finish", { state, code })).problem; },
  async drive_look(folder) { return this.drive("GET", "folders?in=" + folder); },
  async drive_choose({ id, name }) { return !(await this.drive("POST", "folder", { id, name })).problem; },
  // false = Google did not answer.
  async drive_check() {
    this.busy++;
    try {
      const { checked } = this.state.drive;
      if ((await this.call("POST", "drive/check")).status !== 200) return false;
      for (let i = 0; i < 90; i++) { // it may be changing the photo
        await this.wait(1000);
        this.take(await this.call("GET", "status"));
        if (!this.state.drive.checking) break;
      }
      return this.state.drive.checked !== checked;
    } finally { this.busy--; }
  },
  async drive_out() { return (await this.drive("POST", "out")).problem; },

  async setup(home, settings) {
    await this.call("POST", "clock", { time: Math.floor(Date.now() / 1000) });
    await this.save(settings);
    await this.call("POST", "setup", { home });
  },
};
