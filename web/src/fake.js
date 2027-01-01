// A frame that does not exist, for the draft: answers like the real one will, with the same settings as docs/SETTINGS.md.
// ?scene=NAME starts from one of the situations at the end.
const Fake = (() => {
  const wait = ms => new Promise(done => setTimeout(done, Fake.still ? 0 : ms));
  const state = {
    pages: ["photos", "frame", "wifi", "drive", "info"], features: { card: true, internal: true, drive: true, led: true },
    mode: "ready", // setup, code, ready, away, finished
    display: "connect", // what the display shows: connect, or photo when the frame is reachable through the cable
    address: "photoframe-a7.local", hotspot: "PhotoFrame-A7",
    panel: { id: "GDEP073E01", width: 800, height: 480, ppi: 128, inches: 7.3, colors: 6 },
    now: "2027-01-01T14:30", version: "2.0.0", next_change: "15:00", battery: { measured: true, percent: 78, cable: false },
    wifi: { network: "Rossi", bars: 3, lost: false, own: false },
    card: { present: true, photos: Scenes.length, used: 3.2e9, total: 32e9 },
    memory: { used: 2.1e6, total: 9.9e6, room: 38 },
    drive: { status: "off", account: "", photos: Scenes.length - 3, checked: "2027-01-01T13:45" },
    folders: ["2024", "2025", "2026"], photos: Scenes, current: 1, problems: [], skipped: [],
    settings: {
      photos: { source: "card", folder: "", order: "random", turned_other_way: "pairs" },
      change: { by_itself: true, every_minutes: 240, night_pause: true, night_from: "23:00", night_to: "07:00" },
      frame: { orientation: "portrait", upside_down: false, led: true },
      image: { brightness: 2.2, contrast: 1.6, saturation: 1.2, dithering: "floyd-steinberg", dithering_strength: 1, colors: "pure" },
      on_photo: { problem_icons: true, status_bar: false, status_bar_size: "normal", status_bar_position: "top", date: false, name: false, text_position: "bottom-left" },
    },
  };
  const queued = (...items) => { state.queue = items.map(([id, progress]) => ({ photo: Scenes[id], progress, done: progress === 1 })); };
  const cable = () => { state.display = "photo"; state.battery.cable = true; };
  const internal = () => { state.settings.photos.source = "internal"; state.photos = Scenes.slice(0, 7); };
  const drive = () => { Object.assign(state.drive, { status: "on", account: "mario.rossi@example.com" }); };
  const problem = (id, code) => state.problems.push({ id, code, since: "2026-12-31T18:20" });
  const scenes = {
    setup() { state.mode = "setup"; },
    setup_no_networks() { state.mode = "setup"; Fake.networks = []; },
    code() { state.mode = "code"; },
    cable,
    empty() { state.photos = []; },
    sending() { queued([4, 1], [6, .6], [9, 0]); internal(); },
    interrupted() { queued([4, 1], [6, null], [9, null]); internal(); },
    memory_full() { internal(); state.memory.room = 2; state.memory.used = 9.5e6; },
    skipped() { state.skipped = [{ file: "IMG_4410.HEIC", why: "format" }, { file: "Panorama.jpg", why: "large", size: 48e6 }, { file: "DSC_0099.jpg", why: "damaged" }]; },
    no_card() { state.card.present = false; problem("card_missing", "SD-01"); },
    low_battery() { state.battery.percent = 12; },
    wifi_lost() { state.wifi.lost = true; problem("network", "NET-01"); },
    own_wifi() { state.wifi.own = true; },
    drive_on() { drive(); state.settings.photos.source = "drive"; state.photos = Scenes.slice(3); },
    drive_expired() { drive(); state.drive.status = "expired"; state.settings.photos.source = "drive"; state.photos = Scenes.slice(3); problem("drive_login", "DRV-01"); },
    drive_late() { Fake.code_expires = true; },
    asleep() { state.mode = "away"; },
  };
  let wrong = 0;

  return {
    networks: [["Rossi", 3], ["Studio", 2], ["Vicini", 1], ["Ospiti", 2, "open"]],
    still: false,
    async load() {
      const query = new URLSearchParams(location.search);
      this.still = query.has("still");
      (scenes[query.get("scene")] || (() => {}))();
      return state;
    },
    async save(patch) { for (const [section, values] of Object.entries(patch)) Object.assign(state.settings[section], values); },
    watch() {},
    async see() {},
    async done() {},
    async setup(home, settings) { for (const [section, values] of Object.entries(settings)) Object.assign(state.settings[section], values); },
    async retry() { state.card.present = true; state.problems = []; },
    async reach() { return "ready"; },
    async without_home() { Object.assign(state.wifi, { own: true, lost: false }); },
    async refresh() { await wait(6000); },
    async erase(ids) { await wait(500); state.photos = state.photos.filter(photo => !ids.includes(photo.id)); },
    async upload(photo, progress) {
      for (let i = 1; i <= 12; i++) { await wait(90); progress(i / 12); }
      photo.id = Math.max(0, ...Scenes.map(s => s.id), ...state.photos.map(s => s.id)) + 1;
      state.photos = [photo, ...state.photos];
      state.memory.room--;
    },
    async scan() { await wait(1400); return this.networks; },
    // "Studio" is too far away and the password "wrong password" is wrong: to try the errors.
    async join(name, password) {
      await wait(2600);
      if (name === "Studio") return "far";
      if (password === "wrong password") return "wrong";
      if (state.mode !== "setup") Object.assign(state.wifi, { network: name, bars: 3, lost: false, own: false });
      return "";
    },
    async sign_in(code) {
      await wait(500);
      if (code === "482913") { wrong = 0; state.mode = "ready"; return {}; }
      return ++wrong < 5 ? { left: 5 - wrong } : (wrong = 0, { blocked: 60 });
    },
    async drive_code() { await wait(500); return { code: "WDJB-MJHT", address: "google.com/device", until: "15:00" }; },
    async drive_confirmed() {
      await wait(9000);
      if (Fake.code_expires) return Fake.code_expires = false;
      drive(); state.problems = state.problems.filter(p => p.id !== "drive_login");
      return true;
    },
    async drive_out() { state.drive.status = "off"; state.settings.photos.source = "card"; state.photos = Scenes; },
  };
})();
const api = Fake;
