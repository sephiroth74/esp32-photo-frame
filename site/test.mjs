// node site/test.mjs: the page that takes people back to their frame must not send them anywhere else.
import { readFileSync } from "node:fs";
const { frameAddress, wayBack } = new Function(readFileSync(new URL("src/back.js", import.meta.url), "utf-8") + "\nreturn { frameAddress, wayBack };")();
const r = "abcdefghijklmnopqrstuvwxyz"; let bad = 0, n = 0;
const is = (what, got, want) => { n++; if (got !== want) { bad++; console.log("WRONG", what, got, want); } };
for (const h of ["192.168.1.40", "10.0.0.1", "172.16.0.9", "172.31.255.255", "photoframe.local", "PhotoFrame-A7.local"]) is(h, frameAddress(r + "." + h), h);
for (const h of ["8.8.8.8", "172.32.0.1", "172.15.0.1", "192.169.1.1", "192.168.1", "192.168.1.256", "192.168.1.1:81", "192.168.1.1@evil.com", "evil.com", "evil.com/.local", "a.b.local", "192.168.1.1/x", "192.168.01.1", "0300.168.1.1",
  "10.1", "localhost", "127.0.0.1", "169.254.1.1", "evil.com#.local", "-", "", "192.168.1.1\n", "\n192.168.1.1", "192.168.1.1%2f"]) is(JSON.stringify(h), frameAddress(r + "." + h), null);
is("short", frameAddress("abc.192.168.1.40"), null); is("none", frameAddress(null), null);
is("way", wayBack(`?code=4%2F0Ab%26x&state=${r}.192.168.1.40&scope=x`), `http://192.168.1.40/#drive?state=${r}.192.168.1.40&code=4%2F0Ab%26x`);
is("refused", wayBack(`?error=access_denied&state=${r}.photoframe.local`), `http://photoframe.local/#drive?state=${r}.photoframe.local&error=access_denied`);
is("nothing", wayBack(`?state=${r}.192.168.1.40`), null); is("empty", wayBack(""), null);
console.log(`${n - bad} of ${n} right`);
process.exit(bad ? 1 : 0);
