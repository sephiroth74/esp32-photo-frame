// The real frame. Every function here is a request described in docs/API.md.
const api = {
  state: null,
  quiet: false, // the page asked for something by itself: it does not keep the frame awake

  async call(method, path, body, seconds = 8) {
    const stop = new AbortController(), timer = setTimeout(() => stop.abort(), seconds * 1000);
    try {
      const answer = await fetch("/api/v1/" + path, { method, body: body && JSON.stringify(body), signal: stop.signal, cache: "no-store", headers: { "X-Photo-Frame": this.quiet ? "quiet" : "1" } });
      const text = await answer.text();
      return { status: answer.status, ...(text[0] === "[" ? { list: JSON.parse(text) } : text ? JSON.parse(text) : {}) };
    } finally { clearTimeout(timer); }
  },

  // What the pages need and the frame does not send.
  take(status) {
    const { battery, cable, ...rest } = status;
    if (this.state?.mode === "setup") delete rest.settings; // those being chosen are sent at the end
    const pages = ["wifi", "info"];
    Object.assign(this.state ||= {}, { pages, photos: [], skipped: [], drive: { status: "off" } }, rest, { battery: { measured: !!battery, percent: battery?.percent, cable } });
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

  // Looks every few seconds if the frame is still there and if something changed.
  watch(changed) {
    let missed = 0;
    setInterval(async () => {
      if (document.hidden || this.busy || this.state.mode !== "ready") return;
      const before = JSON.stringify(this.state);
      this.quiet = true;
      try { this.take(await this.call("GET", "status", null, 5)); missed = 0; } catch { if (++missed === 3) this.state.mode = "away"; }
      this.quiet = false;
      if (JSON.stringify(this.state) !== before) changed();
    }, 5000);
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

  async save(patch) { const answer = await this.call("PATCH", "settings", patch); if (answer.settings) this.state.settings = answer.settings; },
  async done() { await this.call("POST", "done"); },

  async scan(again) { return (await this.call("GET", again ? "networks?again" : "networks", null, 15)).list.map(({ name, bars, open }) => [name, bars, open]); },

  // While the frame tries another network it may disappear for a moment. If it does not come back, it has moved there.
  async join(network, password) {
    this.busy = true;
    try {
      await this.call("POST", "wifi", { network, password });
      for (let silent = 0; silent < 20;) {
        await new Promise(done => setTimeout(done, 1000));
        try {
          const { state } = await this.call("GET", "wifi", null, 2);
          silent = 0;
          if (state !== "trying") return state === "joined" ? "" : state;
        } catch { silent++; }
      }
      return "";
    } finally { this.busy = false; }
  },
  async without_home() { await this.call("POST", "wifi/without"); Object.assign(this.state.wifi, { own: true, lost: false, network: "" }); },

  async setup(home, settings) {
    await this.call("POST", "clock", { time: Math.floor(Date.now() / 1000) });
    await this.save(settings);
    await this.call("POST", "setup", { home });
  },
};
