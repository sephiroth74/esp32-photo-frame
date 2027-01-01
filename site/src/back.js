// Google sends people back here after the sign-in, because it only accepts public addresses with https. The frame is at home,
// with an address like 192.168.1.40, so this page sends them on. "state" is what the frame gave to Google when it all started:
// random characters, a dot, and the address of the frame.

// Only what can be at home: this page must not send anybody anywhere else on the internet.
function frameAddress(state) {
  const host = /^[\w-]{22,}\.(.+)$/.exec(state || "")?.[1] || "";
  if (/^[a-z0-9-]{1,63}\.local$/i.test(host)) return host;
  if (!/^(0|[1-9]\d{0,2})(\.(0|[1-9]\d{0,2})){3}$/.test(host)) return null;
  const [a, b, ...others] = host.split(".").map(Number);
  if ([a, b, ...others].some(n => n > 255)) return null;
  return a === 10 || (a === 172 && b >= 16 && b < 32) || (a === 192 && b === 168) ? host : null;
}

// After "#", so that the frame receives the code from its own page and not in the address of a request.
function wayBack(search) {
  const asked = new URLSearchParams(search), host = frameAddress(asked.get("state"));
  if (!host || !(asked.get("code") || asked.get("error"))) return null;
  const kept = new URLSearchParams();
  for (const name of ["state", "code", "error"])
    if (asked.get(name)) kept.set(name, asked.get(name));
  return `http://${host}/#drive?${kept}`;
}

if (typeof document !== "undefined") {
  const language = (navigator.languages || [navigator.language]).map(name => name.slice(0, 2)).find(name => TEXTS[name]) || "en";
  document.documentElement.lang = language;
  document.title = TEXTS[language].title;
  for (const place of document.querySelectorAll("[data-text]")) place.textContent = TEXTS[language][place.dataset.text];

  // The first time it goes straight to the frame. Coming back here with the browser only shows the button: the address is
  // remembered by this tab alone, and the code in it works once.
  const first = wayBack(location.search);
  let way = first;
  try {
    if (first) sessionStorage.way = first;
    else way = sessionStorage.way;
  } catch {}
  document.getElementById(way ? "going" : "empty").hidden = false;
  if (way) document.getElementById("frame").href = way;
  if (first) {
    history.replaceState(null, "", location.pathname);
    location.assign(first);
  }
}
