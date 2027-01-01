// Enlarges the part of the drawing under the finger or the pointer. Every dot of the display becomes 10 pixels wide.
const drawing = document.getElementById("drawing"), part = document.getElementById("part"), close = document.getElementById("close");
const at = { x: 110 / 480, y: 268 / 800 }; // the orange house

function look() {
  const box = drawing.getBoundingClientRect(), big = { w: 480 * 10, h: 800 * 10 }, seen = { w: close.clientWidth, h: close.clientHeight };
  const x = Math.max(0, Math.min(big.w - seen.w, at.x * big.w - seen.w / 2)), y = Math.max(0, Math.min(big.h - seen.h, at.y * big.h - seen.h / 2));
  close.style.backgroundPosition = `${-Math.round(x / 10) * 10}px ${-Math.round(y / 10) * 10}px`;
  Object.assign(part.style, { left: x / big.w * 100 + "%", top: y / big.h * 100 + "%", width: seen.w / big.w * 100 + "%", height: seen.h / big.h * 100 + "%" });
}
function follow(event) {
  const box = drawing.getBoundingClientRect();
  at.x = (event.clientX - box.left) / box.width; at.y = (event.clientY - box.top) / box.height;
  look();
}
drawing.addEventListener("pointerdown", follow);
drawing.addEventListener("pointermove", event => { if (event.pointerType === "mouse" || event.buttons) follow(event); });
drawing.tabIndex = 0;
drawing.addEventListener("keydown", event => {
  const step = { ArrowLeft: [-.04, 0], ArrowRight: [.04, 0], ArrowUp: [0, -.024], ArrowDown: [0, .024] }[event.key];
  if (!step) return;
  event.preventDefault();
  at.x = Math.max(0, Math.min(1, at.x + step[0])); at.y = Math.max(0, Math.min(1, at.y + step[1]));
  look();
});
addEventListener("resize", look);
document.getElementById("try").hidden = false;
look();
