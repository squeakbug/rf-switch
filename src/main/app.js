const names = ["D1", "D2", "D3", "D4", "D5", "D6", "D7", "D8"];
function render(states) {
  const root = document.getElementById("rows");
  root.innerHTML = "";
  for (let i = 0; i < 8; i++) {
    const on = states[i] ? 1 : 0;
    const row = document.createElement("div");
    row.className = "row";
    row.innerHTML =
      `<span class='name'>${names[i]}</span>` +
      `<span class='state ${on ? "on" : "off"}'>${on ? "HIGH" : "LOW"}</span>` +
      `<span><button onclick='setPin(${i + 1},1)'>ON</button>` +
      `<button onclick='setPin(${i + 1},0)'>OFF</button>` +
      `<button onclick='togglePin(${i + 1})'>Toggle</button></span>`;
    root.appendChild(row);
  }
}
async function refresh() {
  const r = await fetch("/api/status");
  const j = await r.json();
  render(j.pins);
  msg("");
}
async function setPin(d, v) {
  const r = await fetch(`/api/pin?d=${d}&v=${v}`);
  const j = await r.json();
  if (j.ok) {
    render(j.pins);
    msg("OK");
  } else {
    msg(j.error || "error");
  }
}
async function togglePin(d) {
  const r = await fetch(`/api/toggle?d=${d}`);
  const j = await r.json();
  if (j.ok) {
    render(j.pins);
    msg("OK");
  } else {
    msg(j.error || "error");
  }
}
async function allOff() {
  const r = await fetch("/api/alloff", { method: "POST" });
  const j = await r.json();
  render(j.pins);
  msg("All off");
}
function msg(t) {
  document.getElementById("msg").textContent = t;
}
refresh();
setInterval(refresh, 2000);
