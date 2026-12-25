"use strict";

const paths = {
  screens: "M4 4h10a2 2 0 0 1 2 2v3M8 15H4a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2M9 15v3M5 18h6M15 9h5a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2h-5a2 2 0 0 1-2-2v-7a2 2 0 0 1 2-2M17 17h1",
  clipboard: "M8 5H6a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V7a2 2 0 0 0-2-2h-2M10 3h4a2 2 0 1 1 0 4h-4a2 2 0 1 1 0-4M8.5 12h7m-7 4h5",
  settings: "M3 7h3m4 0h11M3 17h11m4 0h3M6 7a2.5 2.5 0 1 0 5 0 2.5 2.5 0 1 0-5 0M13 17a2.5 2.5 0 1 0 5 0 2.5 2.5 0 1 0-5 0",
  moon: "M20.8 14.3A9 9 0 0 1 9.7 3.2a9 9 0 1 0 11.1 11.1Z",
  sun: "M7 12a5 5 0 1 0 10 0 5 5 0 1 0-10 0M12 2v2m0 16v2M2 12h2m16 0h2M5 5l1.5 1.5m11 11L19 19M5 19l1.5-1.5m11-11L19 5",
  help: "M2.5 12a9.5 9.5 0 1 0 19 0 9.5 9.5 0 1 0-19 0M9 9.3a3 3 0 1 1 5.6 1.5c-.9 1.3-2.6 1.3-2.6 3.1M12 17h.01",
  alert: "M10.2 4a2 2 0 0 1 3.6 0l8 14a2 2 0 0 1-1.8 3H4a2 2 0 0 1-1.8-3ZM12 9v4m0 4h.01",
  play: "M6 4.8a1 1 0 0 1 1.6-.9l12 7.3a1 1 0 0 1 0 1.6l-12 7.3a1 1 0 0 1-1.6-.9Z",
  pause: "M6.5 5.5a1 1 0 0 1 1-1h1a1 1 0 0 1 1 1v13a1 1 0 0 1-1 1h-1a1 1 0 0 1-1-1ZM14.5 5.5a1 1 0 0 1 1-1h1a1 1 0 0 1 1 1v13a1 1 0 0 1-1 1h-1a1 1 0 0 1-1-1Z",
  move: "M3 12h18M12 3v18M6 9l-3 3 3 3m12-6 3 3-3 3M9 6l3-3 3 3M9 18l3 3 3-3",
  arrow: "M4.5 12h15m-6-6 6 6-6 6",
  pointer: "M4.5 2.5 20 13l-7 .9 4.2 7-3.6 2-4.2-7L5 21Z",
  sync: "M3 8h17m-4.5-4.5L20 8l-4.5 4.5M21 16H4m4.5-4.5L4 16l4.5 4.5",
  plus: "M5 12h14M12 5v14",
  shield: "M12 2.5 20 6v5c0 5-2.6 8.3-8 10.5C6.6 19.3 4 16 4 11V6ZM8.5 11.6l2.3 2.3 4.7-5",
  clock: "M2.5 12a9.5 9.5 0 1 0 19 0 9.5 9.5 0 1 0-19 0M12 6.5V12l3.7 2.4",
  chevron: "m9 5 7 7-7 7",
  mouse: "M5 9a7 7 0 0 1 14 0v6a7 7 0 0 1-14 0ZM12 6v4",
  keyboard: "M4 5h16a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2M6 9h.1m3.9 0h.1m3.9 0h.1m3.9 0h.1M6 12h.1m3.9 0h.1m3.9 0h.1m3.9 0h.1M8 15h8",
  type: "M4 7V4.5h16V7M12 4.5v15M8.5 19.5h7",
  image: "M6 3.5h12a2.5 2.5 0 0 1 2.5 2.5v12a2.5 2.5 0 0 1-2.5 2.5H6A2.5 2.5 0 0 1 3.5 18V6A2.5 2.5 0 0 1 6 3.5M7 8.5a1.5 1.5 0 1 0 3 0 1.5 1.5 0 1 0-3 0M4 18l4.5-4.5 3.5 3.4 5-6 3.5 3.5",
  folder: "M5 5h5l2 2h7a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2M3 10h18",
  info: "M2.5 12a9.5 9.5 0 1 0 19 0 9.5 9.5 0 1 0-19 0M12 11v5M12 7.5h.01",
  trash: "M4 6h16M9 6V3h6v3m-9 0 1 13a2 2 0 0 0 2 2h6a2 2 0 0 0 2-2l1-13M10 10v6m4-6v6",
  layers: "m12 3 10 5-10 5L2 8Zm-10 9.5 10 5 10-5M2 17l10 5 10-5",
  lock: "M7 10V7a5 5 0 0 1 10 0v3M6 10h12a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2v-7a2 2 0 0 1 2-2m6 4v3",
  monitor: "M5 4h14a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2M12 17v3m-4 0h8",
  copy: "M9 8h10a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H9a2 2 0 0 1-2-2v-9a2 2 0 0 1 2-2Zm-5 8a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h10a2 2 0 0 1 2 2",
  edit: "M4 16 16.5 3.5a2.8 2.8 0 0 1 4 4L8 20l-5 1Zm10-10 4 4",
  close: "m6 6 12 12M18 6 6 18",
  book: "M12 6Q7 3 2 5v14q5-2 10 1 5-3 10-1V5Q17 3 12 6v14"
};
const byId = id => document.getElementById(id);
const all = selector => document.querySelectorAll(selector);
function icon(node, name) {
  if (node.firstChild && node.dataset.icon === name) return;
  node.dataset.icon = name;
  node.setAttribute("aria-hidden", "true");
  const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  const shape = document.createElementNS(svg.namespaceURI, "path");
  shape.setAttribute("d", paths[name]);
  if (name === "pause") shape.setAttribute("fill", "currentColor");
  svg.append(shape);
  node.replaceChildren(svg);
}
all("i[data-icon]").forEach(node => icon(node, node.dataset.icon));

const edges = { left: "左侧", right: "右侧", top: "上方", bottom: "下方" };
const opposite = { left: "right", right: "left", top: "bottom", bottom: "top" };
const keys = { ArrowLeft: "left", ArrowRight: "right", ArrowUp: "top", ArrowDown: "bottom" };
const labels = { idle: "待配对", connecting: "连接中", connected: "已连接", sending: "控制对端", receiving: "接收控制", paused: "已暂停", stopping: "正在暂停", busy: "已有实例", rejected: "配对异常", error: "连接失败" };
const types = { text: ["文字", "type", ""], image: ["图片", "image", "mint"], file: ["文件", "folder", "amber"] };
const offline = location.protocol === "file:";
const preview = offline && window.previewPeer;
const fields = byId("fields");
const power = byId("power");
const surface = byId("surface");
let state;
let page = "desk";
let editing = false;
let busy = false;
let unavailable = false;
let closed = false;
let generation = 0;
let lastEvents = "";
let drag;
let toastTimer;

function setText(node, value) {
  if (node.textContent !== value) node.textContent = value;
}
function toast(message) {
  clearTimeout(toastTimer);
  byId("toast").textContent = message;
  byId("toast").hidden = false;
  toastTimer = setTimeout(() => { byId("toast").hidden = true; }, 3400);
}
function setTheme(dark) {
  document.documentElement.dataset.theme = dark ? "dark" : "light";
  const theme = byId("theme");
  theme.title = dark ? "切换浅色模式" : "切换深色模式";
  theme.setAttribute("aria-label", theme.title);
  icon(theme.firstElementChild, dark ? "sun" : "moon");
}
function navigate(destination) {
  document.querySelector("dialog[open]")?.close();
  page = destination;
  byId("check-pair").hidden = !needsPairCheck() || page === "pair";
  all(".page").forEach(section => { section.hidden = section.id !== page; });
  all("nav button").forEach(button => {
    if (button.dataset.page === page) button.setAttribute("aria-current", "page");
    else button.removeAttribute("aria-current");
  });
  document.title = "Deskflow Peer · " + byId(page).querySelector("h1").textContent;
  if (state && page === "pair" && !editing) populateForm();
  window.scrollTo(0, 0);
}
function badge(id, text, tone) {
  const element = byId(id);
  element.dataset.tone = tone;
  setText(element, text);
}
function showWarning(message = "", retry = false) {
  const banner = byId("warning");
  banner.hidden = !message;
  setText(banner.querySelector("span"), message);
  byId("retry").hidden = !retry;
  byId("check-pair").hidden = !needsPairCheck() || page === "pair";
}
function updateDuration() {
  if (!state?.connectedAt || byId("session-time").hidden) return;
  const elapsed = Math.max(0, Math.floor((Date.now() - state.connectedAt) / 1000));
  const parts = [Math.floor(elapsed / 3600), Math.floor(elapsed / 60) % 60, elapsed % 60];
  setText(byId("elapsed"), parts.map(part => String(part).padStart(2, "0")).join(":"));
}
function isOnline() {
  return !unavailable && ["connected", "sending", "receiving"].includes(state?.status);
}
function isRunning() {
  return isOnline() || ["connecting", "rejected", "stopping"].includes(state?.status);
}
function needsPairCheck() {
  return !unavailable && !closed && ["error", "rejected"].includes(state?.status);
}
function renderActivity(events) {
  const key = JSON.stringify(events);
  if (key === lastEvents) return;
  lastEvents = key;
  byId("empty").hidden = events.length > 0;
  const list = byId("events");
  list.replaceChildren();
  for (const item of events) {
    const [type, glyph, color] = types[item.type];
    const row = document.createElement("li");
    const tile = document.createElement("span");
    const mark = document.createElement("i");
    tile.className = "tile " + color;
    tile.append(mark);
    icon(mark, glyph);
    const description = document.createElement("span");
    const outgoing = item.direction === "sent";
    if (item.failed) {
      description.className = "failed";
      description.textContent = type + (outgoing ? "未能发送" : "未能接收");
    } else {
      description.textContent = (outgoing ? "已发送" : "已收到") + type;
    }
    const time = document.createElement("time");
    const stamp = new Date(item.time);
    time.textContent = stamp.toLocaleTimeString("zh-CN", {hour12: false});
    time.title = stamp.toLocaleString("zh-CN");
    time.dateTime = stamp.toISOString();
    row.append(tile, description, time);
    list.append(row);
  }
}
function positionTip() {
  byId("edge-tip").textContent = "在另一台电脑上，请把本机设在" + edges[opposite[byId("edge").value]] + "。";
}
function populateForm() {
  byId("name").value = state.localName;
  byId("address").value = state.remoteAddress;
  byId("pin").value = state.remoteFingerprint;
  byId("edge").value = state.edge;
  byId("form-error").hidden = true;
  positionTip();
}
function render() {
  if (!state) return;
  const paused = state.status === "paused";
  const running = isRunning();
  const online = isOnline();
  const paired = Boolean(state.remoteAddress && state.remoteFingerprint);
  const blocked = unavailable || state.status === "busy" || state.status === "stopping" || busy || closed;
  const tone = online ? "ok" : state.status === "connecting" ? "working" : needsPairCheck() ? "error" : "";
  const status = closed ? "已退出" : unavailable ? "已离线" : state.status === "idle" && paired ? "待连接" : labels[state.status];
  badge("connection", status, tone);
  power.disabled = blocked;
  icon(power.firstElementChild, running ? "pause" : needsPairCheck() ? "edit" : paired ? "play" : "plus");
  setText(power.lastElementChild, running ? "暂停共享" : needsPairCheck() ? "检查配对" : !paired ? "配对设备" : paused ? "恢复共享" : "开始共享");
  setText(byId("drag-hint"), paired ? "拖动屏幕调整相对位置" : "选择另一台电脑的位置");
  const activeClipboard = online && state.clipboardEnabled && state.supportsClipboard;
  surface.classList.toggle("online", online);
  surface.classList.toggle("unpaired", !paired);
  surface.dataset.edge = state.edge;
  all(".directions button").forEach(button => {
    button.setAttribute("aria-pressed", String(button.dataset.edge === state.edge));
    button.disabled = blocked;
  });
  byId("local").classList.toggle("active", online && state.status !== "sending" && state.keyboardEnabled);
  byId("remote").classList.toggle("active", online && state.status === "sending");
  setText(byId("local-name"), state.localName);
  setText(byId("remote-name"), state.remoteName || state.remoteAddress || "另一台电脑");
  setText(byId("local-info"), state.localSize || state.localOS);
  setText(byId("remote-info"), online ? state.remoteSize : paired ? status : "尚未配对");
  for (const side of ["local", "remote"]) {
    byId(side).title = byId(side + "-name").textContent + " · " + (paired ? "拖动调整位置，点击查看设置" : "点击进行配对");
  }
  setText(byId("latency"), online && state.latencyMs >= 0 ? (state.latencyMs < 1 ? "< 1" : String(state.latencyMs)) + " ms" : "");
  icon(document.querySelector(".link-orb i"), online ? "sync" : paused ? "pause" : needsPairCheck() ? "alert" : "screens");
  setText(byId("protection"), online ? "TLS 加密连接" : state.status === "connecting" ? "等待两端验证" : paused ? "共享已暂停" : "未建立连接");
  byId("session-time").hidden = !online || !state.connectedAt;
  updateDuration();
  const edge = edges[state.edge];
  setText(byId("input-hint"), !state.keyboardEnabled ? "仅使用本机键鼠" : !online ? "连接后可从本机" + edge + "切换" : state.status === "sending" ? "正在操作对端电脑" : state.status === "receiving" ? "正在接收对端输入" : "移出本机" + edge + "边缘即可切换");
  byId("reclaim").hidden = !online || state.status === "connected";
  byId("reclaim").disabled = blocked;
  setText(byId("clipboard-hint"), !state.clipboardEnabled ? "复制的内容仅留在本机" : !online ? "连接后自动同步剪贴板" : state.transfer ? (state.transfer === "sent" ? "正在发送文件…" : "正在接收文件…") : "在任一端复制，在另一端粘贴");
  byId("file-label").classList.toggle("off", !state.fileEnabled || (online && !state.supportsFiles));
  document.querySelector(".formats").classList.toggle("off", !state.clipboardEnabled);
  all("[data-setting]").forEach(button => {
    const file = button.dataset.setting === "fileEnabled";
    button.setAttribute("aria-checked", String(Boolean(state[button.dataset.setting]) && (!file || state.clipboardEnabled)));
    button.disabled = blocked || (file && (!state.clipboardEnabled || (online && !state.supportsFiles)));
  });
  badge("sync-state", !state.clipboardEnabled ? "已关闭" : activeClipboard ? "双向同步" : "等待连接", activeClipboard ? "ok" : "");
  setText(byId("sync-note"), !state.clipboardEnabled ? "已停止在两台设备间收发剪贴板内容。" : online && !state.supportsFiles ? "对端未启用文件传输能力，当前只能同步文字和图片。" : !state.fileEnabled ? "只共享文字和图片，普通文件不会在设备间传输。" : "复制后自动发送，无需先移动鼠标。文件传输完成后，在对端文件管理器按 Ctrl + V 即可粘贴。");
  byId("clear").disabled = blocked || !state.events.length;
  renderActivity(state.events);
  setText(byId("identity-name"), state.localName);
  setText(byId("identity-os"), state.localOS + (state.localSize ? "  ·  " + state.localSize : ""));
  setText(byId("fingerprint"), state.fingerprint || "身份不可用");
  const addresses = byId("addresses");
  const currentAddresses = state.addresses || [];
  const addressKey = currentAddresses.join(",");
  if (addresses.dataset.key !== addressKey) {
    const selection = addresses.value;
    addresses.replaceChildren(...currentAddresses.map(value => new Option(value, value)));
    if (!currentAddresses.length) addresses.add(new Option("未找到局域网 IPv4 地址", ""));
    if (currentAddresses.includes(selection)) addresses.value = selection;
    addresses.dataset.key = addressKey;
  }
  addresses.disabled = !currentAddresses.length;
  byId("pair-copy").disabled = unavailable || !state.fingerprint || !addresses.value;
  document.querySelector('[data-copy="addresses"]').disabled = unavailable || !addresses.value;
  document.querySelector('[data-copy="fingerprint"]').disabled = unavailable || !state.fingerprint;
  fields.disabled = blocked || running || (paired && !editing);
  const canEdit = paired && !editing;
  setText(byId("form-title"), !paired ? "配对另一台电脑" : editing ? "修改连接设置" : "连接详情");
  byId("edit").hidden = !canEdit || running;
  byId("edit").disabled = blocked;
  byId("cancel").hidden = !editing || !paired;
  byId("connect").disabled = blocked;
  setText(byId("connect"), running ? "暂停后修改" : !canEdit ? "确认并连接" : paused ? "恢复共享" : needsPairCheck() ? "重新连接" : "开始共享");
  if (!editing && byId("edge").value !== state.edge) {
    byId("edge").value = state.edge;
    positionTip();
  }
  byId("exit").disabled = unavailable || closed || busy;
  const note = preview ? "离线预览 · 操作只在本页演示，不连接真实设备。" : online ? "网络中断后自动重连" : state.status === "connecting" ? "正在尝试连接，请检查两端的地址与指纹。" : state.status === "paused" ? "已收回本机控制，随时可以恢复共享。" : "两台电脑上都需要运行 Deskflow Peer。";
  setText(byId("footnote"), note);
}

function apply(next) {
  const first = !state;
  const themeChanged = first || state.theme !== next.theme;
  state = next;
  unavailable = false;
  if (first || (!editing && page === "pair" && (byId("address").value !== state.remoteAddress || byId("name").value !== state.localName || byId("pin").value !== state.remoteFingerprint))) populateForm();
  if (themeChanged) {
    const theme = state.theme;
    setTheme(theme === "dark" || (theme !== "light" && matchMedia("(prefers-color-scheme: dark)").matches));
  }
  showWarning(state.detail);
  render();
}
async function request(route, body) {
  if (preview) return preview(route, body);
  if (offline) throw new Error("通过 deskflow-peer-ui 打开本机控制中心。");
  const options = { cache: "no-store", signal: AbortSignal.timeout(6000) };
  if (body) {
    options.method = "POST";
    options.headers = { "Content-Type": "application/json" };
    options.body = JSON.stringify(body);
  }
  const response = await fetch("api/" + route, options);
  if (response.status === 404) throw new Error("控制地址已失效，请重新打开 Deskflow Peer 控制中心。");
  const result = await response.json();
  if (!response.ok) throw new Error(result.error || "控制请求未能完成。");
  return result;
}
function disconnected() {
  unavailable = true;
  if (state) render();
  else badge("connection", "不可用", "error");
  showWarning(offline ? "请通过 deskflow-peer-ui 打开本机控制中心。" : "无法联系本机控制中心，请确认程序仍在运行或重新打开。", !offline);
}
async function refresh() {
  if (closed || busy || document.hidden) return;
  const revision = ++generation;
  try {
    const next = await request("state");
    if (revision === generation) apply(next);
  } catch (error) {
    if (revision === generation) disconnected();
    if (!(error instanceof TypeError || error instanceof DOMException)) console.error(error);
  }
}
async function action(route, body = {}) {
  if (busy || !state || closed || unavailable) return false;
  ++generation;
  busy = true;
  try {
    const next = await request(route, body);
    if (route === "quit") closed = true;
    apply(next);
    if (closed) showWarning("控制中心已退出，可以关闭此页面。");
    return true;
  } catch (error) {
    if (error instanceof TypeError || error instanceof DOMException) disconnected();
    else if (page === "pair") formError(error.message);
    else toast(error.message);
    return false;
  } finally {
    busy = false;
    render();
  }
}
async function changeEdge(edge) {
  if (!state || edge === state.edge || !edges[edge]) return;
  if (await action("settings", { edge })) {
    if (!editing) positionTip();
    toast("对端已设在" + edges[edge] + "，请在另一台电脑上选择" + edges[opposite[edge]] + "。");
  }
}
function directionFor(device, edge) { return device.id === "local" ? opposite[edge] : edge; }
function dragTo(event) {
  const offsetX = event.clientX - drag.startX;
  const offsetY = event.clientY - drag.startY;
  if (!drag.moving && Math.hypot(offsetX, offsetY) < 7) return;
  const stage = byId("stage");
  const bounds = stage.getBoundingClientRect();
  const deltaX = (event.clientX - bounds.left) / bounds.width - .5;
  const deltaY = (event.clientY - bounds.top) / bounds.height - .5;
  const side = Math.abs(deltaX) > Math.abs(deltaY) ? (deltaX < 0 ? "left" : "right") : (deltaY < 0 ? "top" : "bottom");
  drag.edge = directionFor(drag.device, side);
  drag.moving = true;
  stage.classList.add("dragging");
  drag.device.classList.add("moving");
  drag.device.style.setProperty("--dx", offsetX + "px");
  drag.device.style.setProperty("--dy", offsetY + "px");
  const drop = byId("drop");
  drop.hidden = false;
  drop.dataset.edge = side;
  drop.firstElementChild.textContent = "对端在" + edges[drag.edge];
}
function finishDrag(commit) {
  if (!drag) return;
  const { device, moving, edge, pointerId } = drag;
  drag = null;
  if (device.hasPointerCapture(pointerId)) device.releasePointerCapture(pointerId);
  device.classList.remove("moving");
  byId("stage").classList.remove("dragging");
  byId("drop").hidden = true;
  if (moving) {
    device.dataset.dragged = "true";
    if (commit) changeEdge(edge);
  }
}
all(".device").forEach(device => {
  device.addEventListener("pointerdown", event => {
    delete device.dataset.dragged;
    if (event.button !== 0 || !event.isPrimary || !state?.remoteAddress || busy || unavailable) return;
    device.setPointerCapture(event.pointerId);
    drag = { device, pointerId: event.pointerId, startX: event.clientX, startY: event.clientY };
  });
  device.addEventListener("pointermove", event => { if (drag?.pointerId === event.pointerId) dragTo(event); });
  device.addEventListener("pointerup", event => { if (drag?.pointerId === event.pointerId) finishDrag(true); });
  device.addEventListener("lostpointercapture", () => finishDrag(false));
  device.addEventListener("click", event => {
    if (!event.detail || !device.dataset.dragged) navigate("pair");
    delete device.dataset.dragged;
  });
  device.addEventListener("keydown", event => {
    if (keys[event.key]) {
      event.preventDefault();
      changeEdge(directionFor(device, keys[event.key]));
    }
  });
});
document.addEventListener("keydown", event => { if (event.key === "Escape") finishDrag(false); });
all(".directions button").forEach(button => button.addEventListener("click", () => changeEdge(button.dataset.edge)));
all("[data-page]").forEach(button => button.addEventListener("click", () => navigate(button.dataset.page)));
all("[data-open]").forEach(button => button.addEventListener("click", () => byId(button.dataset.open).showModal()));
all("[data-setting]").forEach(button => button.addEventListener("click", () => {
  const name = button.dataset.setting;
  action("settings", { [name]: !state[name] });
}));
byId("theme").onclick = () => {
  const dark = document.documentElement.dataset.theme !== "dark";
  if (!state || unavailable) setTheme(dark);
  else action("settings", { theme: dark ? "dark" : "light" });
};
byId("retry").onclick = refresh;
byId("reclaim").onclick = () => action("reclaim");
byId("clear").onclick = () => action("clear");
byId("confirm-exit").onclick = async () => {
  byId("exit-dialog").close();
  if (preview) toast("这是离线预览，关闭此页面即可退出。");
  else await action("quit");
};
power.onclick = () => {
  if (isRunning()) action("pause");
  else if (needsPairCheck()) navigate("pair");
  else if (state.remoteFingerprint && state.remoteAddress) action("resume");
  else navigate("pair");
};
function formError(message, field) {
  const error = byId("form-error");
  error.textContent = message;
  error.hidden = false;
  if (field) byId(field).focus();
}
function editPair() {
  editing = true;
  render();
  byId("address").focus();
}
byId("edit").onclick = editPair;
byId("cancel").onclick = () => {
  editing = false;
  populateForm();
  render();
};
fields.oninput = () => { editing = true; byId("form-error").hidden = true; };
byId("address").addEventListener("paste", event => {
  const text = event.clipboardData.getData("text/plain").trim();
  if (!text.startsWith("DeskflowPeer/")) return;
  event.preventDefault();
  const match = text.match(/^DeskflowPeer\/1\s+(\S{1,260})\s+((?:[a-f\d]{2}:){31}[a-f\d]{2})$/i);
  if (!match) return formError("配对信息不完整，请重新复制，或分别填写地址和指纹。", "address");
  if (match[2].toUpperCase() === state.fingerprint) return formError("这是本机配对信息，请使用另一台电脑的配对信息。", "address");
  byId("address").value = match[1];
  byId("pin").value = match[2].toUpperCase();
  editing = true;
  byId("form-error").hidden = true;
  toast("已填入对端地址与指纹，请核对后确认连接。");
});
byId("edge").onchange = positionTip;
byId("pairing").onsubmit = async event => {
  event.preventDefault();
  if (!state || unavailable || busy) return;
  if (isRunning()) {
    if (await action("pause")) editPair();
    return;
  }
  if (fields.disabled) {
    if (await action("resume")) navigate("desk");
    return;
  }
  const name = byId("name").value.trim();
  const address = byId("address").value.trim();
  const pin = byId("pin").value.trim();
  const edge = byId("edge").value;
  if (!name || /[\u0000-\u001f\u007f]/.test(name) || new TextEncoder().encode(name).length > 128) return formError("本机名称须为 1 至 128 个字节，不能包含控制字符。", "name");
  const host = address.match(/^([a-zA-Z0-9.-]+|\[[a-fA-F0-9:]+\])(?::(\d{1,5}))?$/);
  if (!host || (host[2] && (+host[2] < 1 || +host[2] > 65535)) || /(^\.|\.\.|\.$)/.test(host[1])) return formError("请填写有效的 IP 或主机名，端口范围为 1–65535。", "address");
  if (!/^(?:[a-f\d]{64}|(?:[a-f\d]{2}:){31}[a-f\d]{2})$/i.test(pin)) return formError("请输入完整的 64 位十六进制 SHA-256 指纹。", "pin");
  const fingerprint = pin.replaceAll(":", "").toUpperCase().match(/../g).join(":");
  if (fingerprint === state.fingerprint) return formError("这是本机指纹，请改用另一台电脑的指纹。", "pin");
  if (await action("connect", { name, address, fingerprint, edge })) {
    editing = false;
    populateForm();
    navigate("desk");
  }
};
all("[data-copy]").forEach(button => button.addEventListener("click", async () => {
  if (preview) return toast("离线预览不会写入系统剪贴板。");
  const address = byId("addresses").value;
  const values = { addresses: address, fingerprint: state.fingerprint, "pair-info": "DeskflowPeer/1 " + address + " " + state.fingerprint };
  const names = { addresses: "本机地址", fingerprint: "本机指纹", "pair-info": "配对信息" };
  const key = button.dataset.copy;
  try {
    await navigator.clipboard.writeText(values[key]);
    toast("已复制" + names[key]);
  } catch {
    byId("copy-text").value = values[key];
    byId("manual-copy").showModal();
    byId("copy-text").select();
  }
}));
async function poll() {
  if (closed) return;
  await refresh();
  if (!offline && !closed) setTimeout(poll, document.hidden || unavailable ? 5000 : 1100);
}
byId("preview").hidden = !preview;
setTheme(matchMedia("(prefers-color-scheme: dark)").matches);
document.addEventListener("visibilitychange", () => { if (!document.hidden) refresh(); });
setInterval(updateDuration, 1000);
poll();
