// The real frame. Every function here is a request described in docs/API.md.
const api = {
  state: null,
  quiet: false, // the page asked for something by itself: it does not keep the frame awake
  busy: 0, // requests during which the status is not asked for
  saves: 0,

  async send(method, path, body, seconds, read) {
    const stop = new AbortController(), timer = setTimeout(() => stop.abort(), seconds * 1000);
    try {
      return await read(await fetch("/api/v1/" + path, { method, body: body && JSON.stringify(body), signal: stop.signal, cache: "no-store", headers: { "X-Photo-Frame": this.quiet ? "quiet" : "1" } }));
    } finally { clearTimeout(timer); }
  },
  call(method, path, body, seconds = 8) {
    return this.send(method, path, body, seconds, async answer => {
      const text = await answer.text();
      return { status: answer.status, ...(text[0] === "[" ? { list: JSON.parse(text) } : text ? JSON.parse(text) : {}) };
    });
  },
  wait: ms => new Promise(done => setTimeout(done, ms)),

  // What the pages need and the frame does not send.
  take(status) {
    const { battery, cable, ...rest } = status;
    if (this.state?.mode === "setup") delete rest.settings; // those being chosen are sent at the end
    this.state ||= { pages: ["frame", "wifi", "info"], photos: [], looked: {}, shown: null, skipped: [], drive: { status: "off" } };
    Object.assign(this.state, { next_change: "", picture: "" }, rest, { battery: { measured: !!battery, percent: battery?.percent, cable } });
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

  plain() { return JSON.stringify({ ...this.state, photos: 0, shown: 0 }); }, // without the images
  // Looks every few seconds if the frame is still there and if something changed.
  watch(changed) {
    let missed = 0;
    setInterval(async () => {
      if (document.hidden || this.busy || this.state.mode !== "ready") return;
      const before = this.plain(), { saves, state: { picture } } = this;
      this.quiet = true;
      try {
        const status = await this.call("GET", "status", null, 5);
        missed = 0;
        if (this.saves !== saves || this.busy) return; // the answer may be older than what was just chosen
        this.take(status);
        await this.see();
      } catch { if (++missed === 3) this.state.mode = "away"; } finally { this.quiet = false; }
      if (this.plain() !== before) changed(this.state.picture !== picture);
    }, 5000);
  },

  // The picture on the display, when there is a new one. The original photos received until now were those after the old one.
  async see() {
    const { state } = this, { picture: tag, outdated } = state;
    if (state.mode !== "ready") return;
    if (state.seen === tag) { if (state.shown && !outdated) state.shown.look = look(); return; }
    const shown = tag && await this.send("GET", "photo", null, 15, async answer => answer.ok && Engine.open(new Uint8Array(await answer.arrayBuffer())));
    Object.assign(state, { seen: tag, photos: [], looked: {}, shown: shown ? { tag, pixels: shown, look: outdated ? "" : look() } : null });
  },
  // An original photo of the card, in small, from the current one onwards. null if there are no others. A rough one is the
  // thumbnail written by the phone: it arrives at once, while for a better copy the frame has to read the whole photo.
  async example(turned, n, rough) {
    for (;;) {
      const photo = await this.send("GET", `photos/example?turned=${+turned}&n=${n}&rough=${+rough}`, null, 120, async answer => {
        if (!answer.ok) return answer.status === 503 ? "busy" : null;
        const [name, id, taken, shape] = ["Name", "Id", "Taken", "Shape"].map(key => answer.headers.get("X-Photo-" + key));
        return { id, name: decodeURIComponent(name), taken, shape: shape.split("x"), rough, file: await answer.blob() };
      });
      if (photo === "busy") await this.wait(2000); // the frame is using the card
      else if (photo?.file.size === 0) rough = false; // it has no thumbnail
      else return photo;
    }
  },
  async list_folders() {
    for (let i = 0; i < 30; i++) {
      const { status, list } = await this.call("GET", "folders", null, 20);
      if (status !== 503) { this.state.folders = list || []; return; }
      await this.wait(2000);
    }
  },
  async refresh() {
    this.busy++;
    try {
      await this.call("POST", "photo/redraw");
      for (let missed = 0; missed < 3;) {
        await this.wait(1500);
        try { this.take(await this.call("GET", "status", null, 5)); missed = 0; } catch { missed++; continue; }
        if (!this.state.refreshing) break;
      }
      await this.see();
    } finally { this.busy--; }
  },
  async reach() { try { return this.take(await this.call("GET", "status", null, 5)).mode; } catch { return "away"; } },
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
    if (answer.settings) this.state.settings = answer.settings;
    return answer.status === 200;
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

  async setup(home, settings) {
    await this.call("POST", "clock", { time: Math.floor(Date.now() / 1000) });
    await this.save(settings);
    await this.call("POST", "setup", { home });
  },
};
