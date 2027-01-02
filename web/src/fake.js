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
    memory: { used: 2.1e6, total: 9.9e6 },
    drive: { state: "off" },
    folders: ["2024", "2025", "2026"], photos: Scenes, current: 1, problems: [], skipped: [],
    get list() { return [...this.photos, ...this.skipped]; },
    get photo() { return this.photos.length ? partsFor(currentPhoto()).map(part => part.photo) : []; }, // on the display
    settings: {
      photos: { source: "card", folder: "", order: "random", turned_other_way: "pairs" },
      change: { by_itself: true, every_minutes: 240, night_pause: true, night_from: "23:00", night_to: "07:00" },
      frame: { orientation: "portrait", upside_down: false, led: true },
      image: { brightness: 2.2, contrast: 1.6, saturation: 1.2, dithering: "floyd-steinberg", dithering_strength: 1, colors: "pure" },
      on_photo: { problem_icons: true, bar: "none", bar_size: "normal", bar_position: "top", date: false, name: false, text_position: "bottom-left" },
      weather: { city: "", latitude: 0, longitude: 0, unit: "celsius" },
    },
  };
  const forecast = () => {
    const { city, unit } = state.settings.weather, degrees = n => unit === "celsius" ? n : Math.round(n * 1.8 + 32);
    state.weather = city ? { sky: "partly_cloudy", high: degrees(13), low: degrees(5) } : null;
  };
  const queued = (...items) => { state.queue = items.map(([id, progress]) => ({ photo: { ...Scenes[id] }, progress, done: progress === 1 })); };
  const cable = () => { state.display = "photo"; state.battery.cable = true; };
  const direct = photos => { state.settings.photos.source = "internal"; state.card.present = false; state.photos = photos; };
  const drive = () => { state.drive = { state: "on", account: "mario.rossi@example.com", folder: "Holidays", id: "1aB", photos: 214, ready: Scenes.length - 3, checked: "2027-01-01T13:45" }; };
  const problem = (id, code) => state.problems.push({ id, code, since: "2026-12-31T18:20" });
  const scenes = {
    setup() { state.mode = "setup"; },
    setup_no_networks() { state.mode = "setup"; Fake.networks = []; },
    code() { state.mode = "code"; },
    cable,
    day_bar() { cable(); Object.assign(state.settings.on_photo, { bar: "day", bar_position: "bottom" }); state.settings.weather.city = "Rome"; forecast(); },
    empty() { state.photos = []; },
    sending() { queued([4, 1], [6, .6], [9, 0]); },
    interrupted() { queued([4, 1], [6, null], [9, null]); },
    direct() { direct([Scenes[1]]); },
    direct_empty() { direct([]); },
    phone_card() { direct(Scenes.slice(1, 7)); state.card.present = true; },
    phone_card_empty() { direct([]); state.card.present = true; },
    skipped() { state.skipped = [["IMG_4410.HEIC", "format"], ["2024/Panorama.jpg", "large", 48e6], ["2024/DSC_0099.jpg", "damaged"], ["2025/Lake.pfr1", "panel"]].map(([path, problem, bytes]) => ({ path, problem, bytes })); },
    no_card() { state.card.present = false; problem("card_missing", "SD-01"); },
    low_battery() { state.battery.percent = 12; },
    wifi_lost() { state.wifi.lost = true; problem("network", "NET-01"); },
    own_wifi() { state.wifi.own = true; },
    drive_on() { drive(); state.settings.photos.source = "drive"; state.photos = Scenes.slice(3); },
    drive_expired() { drive(); state.drive.state = "expired"; state.settings.photos.source = "drive"; state.photos = Scenes.slice(3); problem("drive_login", "DRV-01"); },
    drive_first() { drive(); state.settings.photos.source = "drive"; state.photos = []; delete state.drive.photos; },
    drive_empty() { drive(); state.settings.photos.source = "drive"; state.photos = []; state.drive.photos = state.drive.ready = 0; },
    drive_source() { state.settings.photos.source = "drive"; state.photos = []; },
    drive_new() { state.drive = { state: "on", account: "mario.rossi@example.com" }; },
    drive_refused() { Fake.google = "unreachable"; },
    asleep() { state.mode = "away"; },
  };
  let wrong = 0;

  return {
    networks: [["Rossi", 3], ["Studio", 2], ["Vicini", 1], ["Ospiti", 2, "open"]],
    added: 11, // photos that someone put on Google Drive
    still: false,
    async load() {
      const query = new URLSearchParams(location.search);
      this.still = query.has("still");
      (scenes[query.get("scene")] || (() => {}))();
      return state;
    },
    async save(patch) { for (const [section, values] of Object.entries(patch)) Object.assign(state.settings[section], values); forecast(); },
    async cities(name) {
      await wait(900);
      if (Fake.offline) return { problem: "unreachable" };
      const known = [["Rome", "Lazio, Italy", 41.89, 12.48, "IT"], ["Rome", "Georgia, United States", 34.26, -85.16, "US"], ["Milan", "Lombardy, Italy", 45.46, 9.19, "IT"], ["Paris", "Île-de-France, France", 48.85, 2.35, "FR"]];
      return { list: known.filter(([one]) => one.toLowerCase().startsWith(name.toLowerCase())).map(([name, where, latitude, longitude, country]) => ({ name, where, latitude, longitude, country })) };
    },
    watch() {},
    async see() {},
    async done() {},
    async details() {
      await wait(700);
      return {
        board: "ProS3-D with the 7.3\" display", id: "a0:b1:c2:d3:e4:a7", chip: { model: "ESP32-S3", revision: "0.2", cores: 2, mhz: 240, celsius: 38 },
        ram: { total: 327680, free: 151552, least: 98304 }, psram: { total: 8388608, free: 7340032 }, flash: 16777216,
        software: { version: state.version, build: "439cd05 2027-01-01", system: "v5.5.1", language: "en", used: 1514031, room: 3145728 },
        ...state.card.present && { card: { type: "SDHC", format: "FAT32", bus: "SDMMC", khz: 40000, total: state.card.total, free: state.card.total - state.card.used } },
        ...!state.wifi.own && { wifi: { dbm: -61, channel: 6, address: "192.168.1.40" } },
        millivolts: 4070, running: 7860, started: "button", woke: { by_itself: 12, by_button: 3 }, faults: 0,
      };
    },
    async setup(home, settings) { for (const [section, values] of Object.entries(settings)) Object.assign(state.settings[section], values); },
    async retry() { state.card.present = true; state.problems = []; },
    async reach() { return "ready"; },
    async without_home() { Object.assign(state.wifi, { own: true, lost: false }); },
    async refresh() { await wait(state.display === "photo" ? 6000 : 800); },
    async next() {
      const { photo: shown, photos } = state, index = photos.indexOf(currentPhoto());
      await this.show([...photos.slice(index + 1), ...photos].find(photo => !shown.includes(photo)) || shown[0]);
    },
    async show(photo) {
      state.current = photo.id;
      if (state.settings.photos.source === "internal" && !state.card.present) state.photos = state.photo;
      await this.refresh();
    },
    async adjust() { return true; },
    async together() { await wait(this.slow || 300); return true; },
    async erase(photos) {
      await wait(500);
      for (const list of ["photos", "skipped"]) state[list] = state[list].filter(photo => !photos.includes(photo));
      return 0;
    },
    async thumbnail({ source }) { return { file: await Files.encode(Files.shrink(source, 260), .9) }; },
    async upload(photo, progress) {
      for (let i = 1; i <= 12; i++) { await wait(90); progress(i / 12); if (Fake.gone && i === 6) { await wait(600); throw "gone"; } }
      await wait(500); // the frame writes it
      photo.source ||= await canvasOf(photo.body); // here the photos stay whole
      Object.assign(photo, { id: Math.max(0, ...Scenes.map(s => s.id), ...state.photos.map(s => s.id)) + 1, path: "Photo Frame/" + photo.file, pixels: photo.prepared ? photo.pixels : null });
      state.photos = [photo, ...state.photos];
      return "";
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
    // Like the real one, the page leaves and comes back: here Google answers at once.
    async drive_start() { await wait(300); return { address: "#drive?state=made-up&code=made-up" }; },
    async drive_finish() {
      await wait(2500);
      if (Fake.google) return Fake.google;
      const { folder } = state.drive;
      drive();
      if (!folder) Object.assign(state.drive, { folder: "", photos: null, checked: null });
      state.problems = state.problems.filter(p => p.id !== "drive_login");
      return "";
    },
    async drive_look(id) {
      await wait(900);
      const found = { root: [["Documents", 0], ["Holidays", 9], ["Home", 3], ["Photos from the camera", 0]], shared: [["Grandma's birthday", 42]], "Photos from the camera": [["2024", 300], ["2025", 212], ["2026", 1]] };
      const counts = Object.fromEntries(Object.values(found).flat());
      return { problem: "", folders: (found[id] || []).map(([name]) => ({ id: name, name })), photos: counts[id] || 0, more: counts[id] === 300 };
    },
    async drive_choose({ name }) { drive(); state.drive.folder = name; return true; },
    async drive_check() { await wait(1200); if (Fake.google) return false; state.drive.photos += Fake.added; state.drive.checked = "2027-01-01T14:02"; return true; },
    async drive_out() { await wait(900); state.drive = { state: "off" }; if (state.settings.photos.source === "drive") { state.settings.photos.source = "card"; state.photos = Scenes; } return Fake.google || ""; },
  };
})();
const api = Fake;
