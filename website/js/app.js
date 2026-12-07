/* Smart Heat Management System - pages, events and saving.
 * Data structures and algorithms are in structures.js. */
"use strict";
const $ = id => document.getElementById(id);
const esc = s => String(s).replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const hhmm = m => String(Math.floor(m / 60) % 24).padStart(2, "0") + ":" + String(m % 60).padStart(2, "0");
const plural = (n, w) => `${n} ${w}${n === 1 ? "" : "s"}`;
const MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
const STORE = "shms-v1";

/* ======================= State ======================= */
let S;
function blank() {
  const site = new SiteMap();
  ZONES.forEach(z => site.addZone(z[0], z[1]));
  PATHS.forEach(p => site.addPath(p[0], p[1]));
  return { site, reg: new WorkerRegister(), bst: new WorkerBST(), rota: new BreakRota(), log: new BreakLog(), closed: [],
           roundNo: 0, clock: 600, year: 2026, month: 7, day: 10, temp: 41, picks: null, sel: -1, info: null,
           logOldest: false, gRoute: null, tPath: [], tFound: null, editId: null };
}
function seed() {
  S = blank();
  SEED.forEach(r => {
    const w = S.reg.append({ id: r[0], name: r[1], crew: r[2], zone: r[3], sunMin: r[4], sinceRest: r[5], breaks: r[6] });
    S.bst.insert(w); S.rota.add(w);
  });
}
function save() {
  try {
    localStorage.setItem(STORE, JSON.stringify({
      v: 1, workers: S.reg.toArray(), rota: S.rota.list().map(w => w.id), cap: S.site.cap, closed: S.closed,
      log: S.log.forward().map(n => n.r), nextNo: S.log.nextNo, roundNo: S.roundNo, clock: S.clock,
      year: S.year, month: S.month, day: S.day, temp: S.temp }));
  } catch (e) { /* storage unavailable: keep working in memory */ }
}
function load() {
  let d = null;
  try { d = JSON.parse(localStorage.getItem(STORE) || "null"); } catch (e) { d = null; }
  if (!d || d.v !== 1 || !Array.isArray(d.workers)) return false;
  try {
    S = blank();
    d.workers.forEach(w => { const x = S.reg.append(w); S.bst.insert(x); });
    d.rota.forEach(id => { const w = S.bst.search(id).w; if (w) S.rota.add(w); });
    d.cap.forEach((c, i) => { if (i < S.site.cap.length) S.site.cap[i] = c; });
    d.closed.forEach(p => { if (S.site.closePath(p[0], p[1])) S.closed.push(p); });
    d.log.forEach(r => { S.log.nextNo = r.no; S.log.append(r); });
    S.log.nextNo = d.nextNo || S.log.nextNo;
    ["roundNo", "clock", "year", "month", "day", "temp"].forEach(k => { if (typeof d[k] === "number") S[k] = d[k]; });
    return true;
  } catch (e) { return false; }
}

/* ======================= Rules ======================= */
const inSeason = () => { const md = S.month * 100 + S.day; return md >= 615 && md <= 915; };   // 15 Jun - 15 Sep
const middayNow = () => inSeason() && S.clock >= 750 && S.clock < 900;                          // 12:30 - 15:00
function rankByUrgency(v) {        // insertion sort: most minutes since rest, then most sun, then lower ID
  const before = (x, y) => x.sinceRest !== y.sinceRest ? x.sinceRest > y.sinceRest : x.sunMin !== y.sunMin ? x.sunMin > y.sunMin : x.id < y.id;
  for (let i = 1; i < v.length; i++) { const key = v[i]; let j = i; while (j > 0 && before(key, v[j - 1])) { v[j] = v[j - 1]; j--; } v[j] = key; }
  return v;
}
function shadeReport() {           // multi-source BFS + DFS components
  const site = S.site, cov = site.distToShade(), comps = site.components(), per = Array(ZONES.length).fill(0);
  S.reg.toArray().forEach(w => per[w.zone]++);
  const hasShade = Array(comps.k).fill(false);
  ZONES.forEach((z, i) => { if (site.isRest(i)) hasShade[comps.comp[i]] = true; });
  const gaps = [], cut = [];
  ZONES.forEach((z, i) => { if (!hasShade[comps.comp[i]]) cut.push(i); else if (cov.dist[i] > MAX_WALK) gaps.push(i); });
  return { cov, comps, per, gaps, cut };
}

/* ======================= One break round ======================= */
function planRound() {
  const limit = limitFor(S.temp), ban = middayNow(), all = S.reg.toArray(), picks = [], picked = new Set();
  let dueCount = 0, rotaCount = 0;
  if (ban) rankByUrgency(all.slice()).forEach(w => { picks.push({ w, reason: "Midday break" }); picked.add(w.id); });
  else {
    const due = rankByUrgency(all.filter(w => w.sinceRest >= limit)); dueCount = due.length;
    due.forEach(w => { picks.push({ w, reason: "Overdue" }); picked.add(w.id); });
    let slots = ROTA_SLOTS, steps = 0; const n = S.rota.count;
    while (slots > 0 && steps < n) {
      const w = S.rota.front(); S.rota.rotate(); steps++;
      if (picked.has(w.id) || w.sinceRest === 0) continue;
      picks.push({ w, reason: "Rota" }); picked.add(w.id); slots--; rotaCount++;
    }
  }
  const free = S.site.cap.slice();
  for (const p of picks) {
    const b = S.site.bfs(p.w.zone); p.rest = -1;
    for (const z of b.order) if (S.site.isRest(z) && free[z] > 0) { free[z]--; p.rest = z; p.hops = b.dist[z]; p.route = S.site.route(b.parent, z); break; }
  }
  S.roundNo++;
  const rested = new Set(), start = S.clock;
  for (const p of picks) {
    p.from = p.w.zone; p.since = p.w.sinceRest;
    if (p.rest < 0) continue;
    S.log.append({ round: S.roundNo, date: `${S.year}-${String(S.month).padStart(2, "0")}-${String(S.day).padStart(2, "0")}`, time: start, id: p.w.id, name: p.w.name,
      from: S.site.names[p.from], rest: S.site.names[p.rest], reason: p.reason, hops: p.hops, prevSince: p.w.sinceRest, prevSun: p.w.sunMin });
    p.w.sinceRest = 0; p.w.breaks++; rested.add(p.w.id);
  }
  for (const w of all) if (!rested.has(w.id)) { w.sunMin += ROUND_MIN; w.sinceRest += ROUND_MIN; }
  S.clock += ROUND_MIN;
  S.picks = picks; S.sel = picks.findIndex(p => p.rest >= 0);
  S.info = { ban, limit, dueCount, rotaCount, start, total: all.length, placed: rested.size, unplaced: picks.length - rested.size, cap: S.site.totalCap() };
  save(); renderAll();
}
function undoLast() {
  const node = S.log.tail;
  if (!node) return "The break log is empty.";
  const r = node.r;
  if (r.round !== S.roundNo) return "Only breaks from the latest round can be undone.";
  const w = S.bst.search(r.id).w;
  if (!w || w.sinceRest !== 0) return "This break can't be undone: the worker's record has changed since.";
  w.sinceRest = r.prevSince + ROUND_MIN; w.sunMin = r.prevSun + ROUND_MIN; w.breaks--;
  S.log.popLast(); save();
  return `Undid break #${r.no} for ${r.name}.`;
}

/* ======================= Workers ======================= */
function addWorker(id, name, crew, zone) {
  if (S.bst.search(id).w) return { ok: false, msg: `ID ${id} is already in use.` };
  const w = { id, name, crew, zone, sunMin: 0, sinceRest: 0, breaks: 0 };
  S.bst.insert(w); S.reg.append(w); S.rota.add(w); save();
  return { ok: true, w };
}
function deleteWorker(id) {
  const r = S.reg.remove(id);
  if (!r.ok) return false;
  S.bst.remove(id); S.rota.remove(id); save();
  return true;
}
function nextFreeId() { let id = 5100; while (S.bst.search(id).w) id++; return id; }
function statusOf(w) {
  const limit = limitFor(S.temp);
  if (middayNow()) return ["Midday break", "m"];
  if (w.sinceRest >= limit) return ["Break due", "p"];
  if (w.sinceRest === 0) return ["Just rested", ""];
  return [`${limit - w.sinceRest} min left`, ""];
}

/* ======================= Map drawing ======================= */
const X = x => 100 + (x + 0.3) * 105, Y = y => 48 + (5.4 - y) * 100;
const ekey = (u, v) => u < v ? u + "-" + v : v + "-" + u;
function drawMap(svgId, route) {
  const site = S.site, rep = shadeReport(), closed = new Set(S.closed.map(p => ekey(p[0], p[1])));
  const cutSet = new Set(rep.cut), gapSet = new Set(rep.gaps);
  let s = "";
  PATHS.forEach(([u, v]) => {
    const c = closed.has(ekey(u, v)), x1 = X(ZONES[u][2]), y1 = Y(ZONES[u][3]), x2 = X(ZONES[v][2]), y2 = Y(ZONES[v][3]);
    s += `<g class="edge" data-u="${u}" data-v="${v}"><line x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}" stroke="transparent" stroke-width="20"/>` +
      `<line x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}" stroke="${c ? "var(--bad)" : "var(--mute)"}" stroke-width="${c ? 3 : 2}" ${c ? 'stroke-dasharray="6 6"' : ""}/>` +
      (c ? `<text x="${(x1 + x2) / 2}" y="${(y1 + y2) / 2 - 6}" text-anchor="middle" font-size="15" fill="var(--bad)" font-weight="600">closed</text>` : "") +
      `<title>Click to ${c ? "reopen" : "close"} this path</title></g>`;
  });
  if (route && route.length > 1) s += `<polyline points="${route.map(z => X(ZONES[z][2]) + "," + Y(ZONES[z][3])).join(" ")}" fill="none" stroke="var(--hi)" stroke-width="7" stroke-linecap="round" stroke-linejoin="round" opacity=".85" class="route" pointer-events="none"/>`;
  ZONES.forEach((z, i) => {
    const x = X(z[2]) - 78, y = Y(z[3]) - 29, rest = site.isRest(i), cut = cutSet.has(i), gap = gapSet.has(i);
    const fill = rest ? "var(--dark)" : cut ? "var(--bad)" : "var(--card)", ink = rest || cut ? "var(--darkInk)" : "var(--ink)";
    const ends = route && (route[0] === i || route[route.length - 1] === i), n = rep.per[i];
    const sub = rest ? `${site.cap[i]} places` + (n ? ` · ${n} working` : "") : plural(n, "worker") + (gap ? ` · ${rep.cov.dist[i]} links` : cut ? " · no shade" : "");
    s += `<g><rect x="${x}" y="${y}" width="156" height="58" rx="8" fill="${fill}" stroke="${gap || ends ? "var(--hi)" : "var(--ink)"}" stroke-width="${gap || ends ? 3 : 1.2}" ${gap ? 'stroke-dasharray="7 5"' : ""}/>` +
      `<text x="${x + 78}" y="${y + 25}" text-anchor="middle" font-size="17" font-weight="600" fill="${ink}">${esc(z[0])}</text>` +
      `<text x="${x + 78}" y="${y + 46}" text-anchor="middle" font-size="15" fill="${ink}" opacity=".85">${esc(sub)}</text></g>`;
  });
  $(svgId).innerHTML = s;
}
function toggleEdge(e) {
  const g = e.target.closest(".edge"); if (!g) return;
  const u = +g.dataset.u, v = +g.dataset.v, i = S.closed.findIndex(p => p[0] === u && p[1] === v);
  if (i >= 0) { S.site.addPath(u, v); S.closed.splice(i, 1); } else if (S.site.closePath(u, v)) S.closed.push([u, v]);
  S.gRoute = null; $("gOut").innerHTML = ""; save(); renderAll();
}

/* ======================= DASHBOARD ======================= */
function renderHome() {
  const limit = limitFor(S.temp), due = S.reg.toArray().filter(w => w.sinceRest >= limit).length, rep = shadeReport(), far = rep.gaps.length + rep.cut.length;
  $("stats").innerHTML =
    `<div class="stat"><b>${S.reg.count}</b><span>Workers on site</span></div>` +
    `<div class="stat ${due ? "alert" : ""}"><b>${due}</b><span>Break due now</span></div>` +
    `<div class="stat"><b>${S.site.totalCap()}</b><span>Shade places</span></div>` +
    `<div class="stat ${far ? "alert" : ""}"><b>${far}</b><span>Zones far from shade</span></div>`;
  const mid = middayNow() ? "<b>now</b>: all outdoor work stops" : inSeason() ? "12:30 – 15:00 today" : "not in season";
  $("status").innerHTML = `${bandFor(S.temp)}: break after <b>${limit} min</b> in the sun<br>Midday break: ${mid}`;
  $("date").value = `${S.year}-${String(S.month).padStart(2, "0")}-${String(S.day).padStart(2, "0")}`;
  $("time").value = hhmm(S.clock); $("temp").value = S.temp; $("tempv").textContent = S.temp + " °C";
  $("clockChip").innerHTML = `<b>${hhmm(S.clock)}</b> · ${S.day} ${MONTHS[S.month - 1]} · ${S.temp} °C`;
  const p = S.picks && S.sel >= 0 ? S.picks[S.sel] : null;
  drawMap("homeMap", p && p.route);
  $("rotaNext").innerHTML = S.rota.list().slice(0, 5).map(w => `<li><span>${esc(w.name)}</span><span class="note">${w.sinceRest} min since rest</span></li>`).join("") || `<li class="note">Nobody on the rota</li>`;
  renderRound();
}
function renderRound() {
  if (!S.picks) { $("round").innerHTML = `<p class="msg note">Press “Plan next round” to see who rests and where. Click a worker to show their route.</p>`; return; }
  const I = S.info, P = S.picks;
  let h = `<p class="msg"><b>Round ${S.roundNo} · ${hhmm(I.start)}</b> — ` + (I.ban ? `midday break: all ${I.total} workers rest in shade.`
    : `${plural(I.dueCount, "overdue break")}, ${I.rotaCount} from the rota.`) + `</p>`;
  if (!P.length) h += `<p class="msg">Nobody needs a break this round.</p>`;
  else {
    h += `<div class="scroll"><table><thead><tr><th>Worker</th><th>Working in</th><th class="n">Since rest</th><th>Reason</th><th>Go to</th></tr></thead><tbody>`;
    P.forEach((p, i) => {
      const cls = p.reason === "Overdue" ? "p" : p.reason === "Midday break" ? "m" : "";
      h += `<tr data-i="${i}" class="click ${i === S.sel ? "sel" : ""}"><td>${esc(p.w.name)}</td><td>${esc(S.site.names[p.from])}</td><td class="n">${p.since} min</td>` +
        `<td><span class="pill ${cls}">${p.reason}</span></td><td>${p.rest >= 0 ? esc(S.site.names[p.rest]) + ` <span class="note">· ${plural(p.hops, "link")}</span>` : '<span class="warn">No shade free</span>'}</td></tr>`;
    });
    h += `</tbody></table></div>`;
  }
  if (I.unplaced) h += `<p class="msg warn">No shade left for ${plural(I.unplaced, "worker")}.` + (I.ban ? ` Short by ${I.total - I.cap} places: add shade on the Site map page.` : "") + `</p>`;
  $("round").innerHTML = h;
}

/* ======================= WORKERS ======================= */
function renderWorkers() {
  const q = $("wq").value.trim(), sortKey = $("wsort").value;
  let list, found = "";
  if (/^\d+$/.test(q)) {                                   // ID: binary search tree
    const r = S.bst.search(+q); list = r.w ? [r.w] : [];
    found = r.w ? `Found by ID in ${plural(r.path.length, "step")}.` : "No worker with that ID.";
  } else if (q) {                                          // name or crew: linear search
    const n = q.toLowerCase(), r = S.reg.linearFilter(n.length === 1 ? w => w.crew.toLowerCase() === n : w => w.name.toLowerCase().includes(n));
    list = r.hits; found = `${r.hits.length} ${r.hits.length === 1 ? "match" : "matches"}.`;
  } else list = S.reg.toArray();
  if (sortKey !== "reg") {
    const cmp = sortKey === "id" ? byId : sortKey === "name" ? byName : sortKey === "sun" ? bySun
      : (a, b) => a.sinceRest !== b.sinceRest ? (a.sinceRest > b.sinceRest ? -1 : 1) : bySun(a, b);
    insertionSort(list, cmp);
  }
  $("wfound").textContent = found || `${plural(S.reg.count, "worker")}.`;
  $("regtable").innerHTML = `<thead><tr><th class="n">ID</th><th>Name</th><th>Crew</th><th>Working in</th><th class="n">Sun today</th><th class="n">Since rest</th><th>Status</th></tr></thead><tbody>` +
    (list.map(w => { const [t, c] = statusOf(w);
      return `<tr class="click ${w.id === S.editId ? "sel" : ""}" data-id="${w.id}"><td class="n">${w.id}</td><td>${esc(w.name)}</td><td>${esc(w.crew)}</td><td>${esc(S.site.names[w.zone])}</td><td class="n">${w.sunMin} min</td><td class="n">${w.sinceRest} min</td><td><span class="pill ${c}">${t}</span></td></tr>`; }).join("")
      || `<tr><td colspan="7" class="note">No workers found.</td></tr>`) + `</tbody>`;
  $("formTitle").textContent = S.editId ? "Edit worker" : "Add a worker";
  $("bAdd").hidden = !!S.editId; $("bUpd").hidden = $("bDel").hidden = !S.editId;
}
function readForm() {
  const id = Math.round(+$("fId").value), name = $("fName").value.trim().replace(/\s+/g, " "), crew = ($("fCrew").value.trim() || "A").toUpperCase(), zone = +$("fZone").value;
  if (!(id >= 1 && id <= 999999)) return { err: "Enter a worker ID between 1 and 999999." };
  if (!/^[A-Z]$/.test(crew)) return { err: "Crew must be one letter, A to Z." };
  if (!name) return { err: "Enter the worker's name." };
  return { id, name, crew, zone };
}
function wmsg(t, bad) { $("wmsg").innerHTML = t ? `<span class="${bad ? "warn" : "ok"}">${t}</span>` : ""; }
function clearForm() { S.editId = null; $("fId").value = nextFreeId(); $("fId").disabled = false; $("fName").value = ""; $("fCrew").value = "A"; $("fZone").value = "0"; }

/* ======================= SITE MAP ======================= */
function renderMapPage() {
  drawMap("gMap", S.gRoute);
  const rep = shadeReport(), N = S.site.names;
  let h = rep.gaps.length || rep.cut.length ? "" : `<p class="msg ok">Every zone is within ${MAX_WALK} links of shade.</p>`;
  if (rep.gaps.length) h += `<p class="msg">More than ${MAX_WALK} links from shade:</p><ul class="plain">${rep.gaps.map(i => `<li><b>${esc(N[i])}</b> · ${rep.cov.dist[i]} links to ${esc(N[rep.cov.nearest[i]])} <span class="note">(${plural(rep.per[i], "worker")})</span></li>`).join("")}</ul>`;
  if (rep.cut.length) h += `<p class="msg warn">Cut off from all shade: ${rep.cut.map(i => esc(N[i])).join(", ")}.</p>`;
  if (rep.cut.length) { const z = rep.cut.reduce((a, b) => rep.per[b] > rep.per[a] ? b : a); h += `<p class="note">Tip: reopen the closed path, or add a shade point in ${esc(N[z])}.</p>`; }
  else if (rep.gaps.length) h += `<p class="note">Tip: a shade point in ${esc(N[rep.gaps.reduce((a, b) => rep.cov.dist[b] > rep.cov.dist[a] ? b : a)])} would help most.</p>`;
  $("gCover").innerHTML = h;
}
function nearestShade() {
  const s = +$("gStart").value, b = S.site.bfs(s), N = S.site.names; let t = -1;
  for (const z of b.order) if (S.site.isRest(z)) { t = z; break; }
  if (t < 0) { S.gRoute = null; $("gOut").innerHTML = `<p class="msg warn">No shade can be reached from ${esc(N[s])}.</p>`; }
  else if (t === s) { S.gRoute = null; $("gOut").innerHTML = `<p class="msg">${esc(N[s])} is a shade point.</p>`; }
  else { S.gRoute = S.site.route(b.parent, t); $("gOut").innerHTML = `<p class="msg"><b>${esc(N[t])}</b> · ${plural(b.dist[t], "link")}</p><p class="note">${S.gRoute.map(z => esc(N[z])).join(" → ")}</p>`; }
  renderMapPage();
}

/* ======================= BREAK LOG ======================= */
function renderLog() {
  const L = S.logOldest ? S.log.forward() : S.log.backward();       // doubly linked list: both directions
  $("logDir").textContent = S.logOldest ? "Newest first" : "Oldest first";
  $("logCount").textContent = plural(S.log.count, "break") + " recorded";
  $("logTable").innerHTML = L.length ? `<thead><tr><th class="n">#</th><th>Date</th><th>Time</th><th>Worker</th><th>From</th><th>Rested at</th><th>Reason</th></tr></thead><tbody>` +
    L.map(n => { const r = n.r, cls = r.reason === "Overdue" ? "p" : r.reason === "Midday break" ? "m" : "";
      return `<tr><td class="n">${r.no}</td><td>${esc(r.date || "")}</td><td>${hhmm(r.time)}</td><td>${esc(r.name)} <span class="note">${r.id}</span></td><td>${esc(r.from || "")}</td><td>${esc(r.rest)}</td><td><span class="pill ${cls}">${esc(r.reason)}</span></td></tr>`; }).join("") + `</tbody>`
    : `<tbody><tr><td class="note">No breaks yet. Plan a round on the Dashboard.</td></tr></tbody>`;
}
function downloadCsv() {
  const rows = [["No", "Date", "Time", "Worker ID", "Worker", "From", "Rested at", "Reason", "Links walked"]];
  S.log.forward().forEach(n => { const r = n.r; rows.push([r.no, r.date || "", hhmm(r.time), r.id, r.name, r.from || "", r.rest, r.reason, r.hops]); });
  const csv = rows.map(r => r.map(c => `"${String(c).replace(/"/g, '""')}"`).join(",")).join("\r\n");
  try {
    const a = document.createElement("a");
    a.href = URL.createObjectURL(new Blob([csv], { type: "text/csv" }));
    a.download = "break-log.csv"; document.body.appendChild(a); a.click(); a.remove();
    $("dMsg").textContent = "Downloaded break-log.csv.";
  } catch (e) { $("dMsg").textContent = "Download isn't available here."; }
}

/* ======================= ROTA ======================= */
function renderRota() {
  const R = S.rota.list(), n = R.length, cx = 280, cy = 280, rad = 215, r0 = n > 30 ? 15 : 22;
  let s = `<defs><marker id="ah" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto"><path d="M0,0 L10,5 L0,10 z" fill="var(--mute)"/></marker></defs>`;
  const pos = i => { const t = -Math.PI / 2 + (2 * Math.PI * i) / Math.max(n, 1); return [cx + rad * Math.cos(t), cy + rad * Math.sin(t)]; };
  for (let i = 0; i < n && n > 1; i++) {
    const [x1, y1] = pos(i), [x2, y2] = pos((i + 1) % n), dx = x2 - x1, dy = y2 - y1, L = Math.hypot(dx, dy) || 1;
    s += `<line x1="${x1 + dx / L * r0}" y1="${y1 + dy / L * r0}" x2="${x2 - dx / L * (r0 + 2)}" y2="${y2 - dy / L * (r0 + 2)}" stroke="var(--mute)" stroke-width="1.5" marker-end="url(#ah)"/>`;
  }
  R.forEach((w, i) => {
    const [x, y] = pos(i), front = i === 0;
    s += `<g><title>${esc(w.name)} (${w.id})</title><circle cx="${x}" cy="${y}" r="${r0}" fill="${front ? "var(--hi)" : "var(--card)"}" stroke="var(--ink)" stroke-width="1.2"/>` +
      `<text x="${x}" y="${y + 4}" text-anchor="middle" font-size="${r0 > 20 ? 11 : 9}" font-weight="600" fill="${front ? "#FFFFFF" : "var(--ink)"}">${esc(w.name.split(" ").map(p => p[0]).join("").slice(0, 3))}</text></g>`;
  });
  const f = S.rota.front();
  s += f ? `<text x="${cx}" y="${cy - 8}" text-anchor="middle" font-size="15" fill="var(--mute)">Next extra break</text><text x="${cx}" y="${cy + 20}" text-anchor="middle" font-size="22" font-weight="700" fill="var(--ink)">${esc(f.name)}</text>`
    : `<text x="${cx}" y="${cy}" text-anchor="middle" font-size="16" fill="var(--mute)">The rota is empty</text>`;
  $("ring").innerHTML = s;
  $("rotaList").innerHTML = R.map((w, i) => `<li class="${i === 0 ? "first" : ""}"><span>${esc(w.name)}</span><span class="note">${w.sinceRest} min since rest</span></li>`).join("");
}

/* ======================= HOW IT WORKS ======================= */
const HOW = [
  ["Worker list", "Singly linked list", "Add at the end in one step; remove by changing one link", "O(1) add"],
  ["Break log", "Doubly linked list", "Read newest or oldest first; undo the last break", "O(1) undo"],
  ["Break rota", "Circular linked list", "Goes round everyone in turn and remembers where it stopped", "O(1) next"],
  ["Find by ID", "Binary search tree", "Halves the search at every step", "O(log n)"],
  ["Site map", "Graph (adjacency list)", "Zones are points, walking paths are links", "O(V + E)"],
  ["Route to shade", "Breadth-first search", "Checks the closest zones first, so the first free shade is the nearest", "O(V + E)"],
  ["Zones far from shade", "Multi-source BFS", "Measures every zone's distance to shade in one pass", "O(V + E)"],
  ["Zones cut off", "Depth-first search", "Finds parts of the site that a closed path has separated", "O(V + E)"],
  ["Who rests first", "Insertion sort", "Ranks overdue workers, longest without rest first", "O(n²), fast when nearly sorted"],
  ["Search by name", "Linear search", "Checks each worker once", "O(n)"]];
function renderHow() {
  $("howTable").innerHTML = `<thead><tr><th>Feature</th><th>Built with</th><th>Why</th><th>Cost</th></tr></thead><tbody>` +
    HOW.map(r => `<tr><td><b>${r[0]}</b></td><td>${r[1]}</td><td>${r[2]}</td><td class="nowrap"><code>${r[3]}</code></td></tr>`).join("") + `</tbody>`;
}
function renderTree() {
  const { nodes, edges } = S.bst.layout(), n = nodes.length, hgt = S.bst.height();
  const W = Math.max(640, n * 52 + 40), H = Math.max(160, hgt * 78 + 40), px = i => 46 + i * 52, py = d => 36 + d * 78;
  const path = new Set(S.tPath), svg = $("bst");
  svg.setAttribute("viewBox", `0 0 ${W} ${H}`); svg.style.minWidth = W > 900 ? W * 0.75 + "px" : "";
  let s = "";
  edges.forEach(([p, c]) => { const on = path.has(p.key) && path.has(c.key);
    s += `<line x1="${px(p._pos.x)}" y1="${py(p._pos.d)}" x2="${px(c._pos.x)}" y2="${py(c._pos.d)}" stroke="${on ? "var(--hi)" : "var(--mute)"}" stroke-width="${on ? 3.5 : 1.5}"/>`; });
  nodes.forEach(nd => { const on = path.has(nd.key), found = nd.key === S.tFound;
    s += `<g><title>${nd.key}: ${esc(nd.n.w.name)}</title><circle cx="${px(nd.x)}" cy="${py(nd.d)}" r="23" fill="${found ? "var(--hi)" : on ? "var(--hiSoft)" : "var(--card)"}" stroke="${on || found ? "var(--hi)" : "var(--ink)"}" stroke-width="${on ? 2.5 : 1.2}"/>` +
      `<text x="${px(nd.x)}" y="${py(nd.d) + 5}" text-anchor="middle" font-size="13" font-weight="600" fill="${found ? "#FFFFFF" : "var(--ink)"}">${nd.key}</text></g>`; });
  svg.innerHTML = n ? s : `<text x="20" y="40" font-size="16" fill="var(--mute)">No workers yet.</text>`;
}
function runLab() {
  const n = Math.max(100, Math.min(3000, Math.round(+$("pN").value) || 2000)); $("pN").value = n;
  let seedv = 7; const rnd = () => (seedv = (seedv * 1103515245 + 12345) % 2147483648) / 2147483648;
  const used = new Set(), base = [];
  while (base.length < n) { const id = 100000 + Math.floor(rnd() * 900000); if (!used.has(id)) { used.add(id); base.push({ id, name: "W" + id, sunMin: Math.floor(rnd() * 300) }); } }
  const sorted = base.slice().sort((a, b) => a.id - b.id), bst = new WorkerBST(); base.forEach(w => bst.insert(w));
  const head = { next: null }; let last = head; base.forEach(w => { last.next = { data: w, next: null }; last = last.next; });
  const Q = 1000; let lc = 0, bc = 0, tc = 0;
  for (let q = 0; q < Q; q++) {
    const id = q % 2 ? base[Math.floor(rnd() * n)].id : 50000 + q;
    for (let p = head.next; p; p = p.next) { lc++; if (p.data.id === id) break; }
    bc += binarySearchId(sorted, id).c; tc += bst.search(id).path.length;
  }
  const bs = bubbleSort(base.slice(), byId), is = insertionSort(base.slice(), byId);
  const al = lc / Q, ab = bc / Q, at = tc / Q, mx = Math.max(al, 1), sm = Math.max(bs.comps, 1);
  $("pOut").innerHTML = `<h3>Finding a worker (average steps)</h3><div class="bars">` +
    `<div><small>One by one: ${al.toFixed(0)}</small><div class="b alt" style="width:${al / mx * 100}%"></div></div>` +
    `<div><small>Binary search: ${ab.toFixed(1)}</small><div class="b" style="width:${ab / mx * 100}%"></div></div>` +
    `<div><small>Search tree: ${at.toFixed(1)}</small><div class="b" style="width:${at / mx * 100}%"></div></div></div>` +
    `<h3 style="margin-top:14px">Sorting by ID (comparisons)</h3><div class="bars">` +
    `<div><small>Bubble sort: ${bs.comps.toLocaleString()}</small><div class="b alt" style="width:${bs.comps / sm * 100}%"></div></div>` +
    `<div><small>Insertion sort: ${is.comps.toLocaleString()}</small><div class="b" style="width:${is.comps / sm * 100}%"></div></div></div>`;
}

/* ======================= Routing and wiring ======================= */
function renderAll() { renderHome(); renderWorkers(); renderMapPage(); renderLog(); renderRota(); renderTree(); }
const VIEWS = ["home", "workers", "map", "log", "rota", "how"];
function route() {
  const v = VIEWS.includes(location.hash.slice(1)) ? location.hash.slice(1) : "home";
  VIEWS.forEach(x => $("v-" + x).classList.toggle("on", x === v));
  document.querySelectorAll("nav.tabs a").forEach(a => { const on = a.dataset.v === v; a.classList.toggle("on", on); if (on) a.setAttribute("aria-current", "page"); else a.removeAttribute("aria-current"); });
  window.scrollTo(0, 0);
}
function init(fresh) {
  if (fresh || !load()) seed();
  S.picks = null;
  const opts = ZONES.map((z, i) => `<option value="${i}">${esc(z[0])}</option>`).join("");
  $("fZone").innerHTML = opts; $("gStart").innerHTML = opts; $("gTz").innerHTML = opts;
  $("gStart").value = "11"; $("gTz").value = "10";
  ["wmsg", "dMsg", "cMsg", "tMsg", "gTmsg"].forEach(id => $(id).textContent = "");
  $("gOut").innerHTML = ""; $("pOut").innerHTML = ""; S.gRoute = null;
  clearForm(); renderAll();
}

// Dashboard
$("plan").addEventListener("click", planRound);
$("newday").addEventListener("click", () => { S.clock = 420; S.reg.toArray().forEach(w => { w.sunMin = 0; w.sinceRest = 0; w.breaks = 0; }); S.picks = null; save(); renderAll(); });
$("nowBtn").addEventListener("click", () => { const d = new Date(); S.year = d.getFullYear(); S.month = d.getMonth() + 1; S.day = d.getDate(); S.clock = d.getHours() * 60 + Math.floor(d.getMinutes() / 15) * 15; save(); renderHome(); renderWorkers(); });
$("temp").addEventListener("input", e => { S.temp = +e.target.value; save(); renderHome(); renderWorkers(); });
$("date").addEventListener("change", e => { const v = e.target.value.split("-"); if (v.length === 3) { S.year = +v[0]; S.month = +v[1]; S.day = +v[2]; save(); renderHome(); renderWorkers(); } });
$("time").addEventListener("change", e => { const v = e.target.value.split(":"); if (v.length >= 2 && v[0] !== "") { S.clock = (+v[0]) * 60 + (+v[1]); save(); renderHome(); renderWorkers(); } });
$("round").addEventListener("click", e => { const tr = e.target.closest("tr[data-i]"); if (!tr) return; S.sel = +tr.dataset.i; renderHome(); });
$("homeMap").addEventListener("click", toggleEdge);
$("gMap").addEventListener("click", toggleEdge);
$("reset").addEventListener("click", () => { try { localStorage.removeItem(STORE); } catch (e) {} init(true); location.hash = "#home"; });

// Workers
$("wq").addEventListener("input", renderWorkers);
$("wsort").addEventListener("change", renderWorkers);
$("regtable").addEventListener("click", e => {
  const tr = e.target.closest("tr[data-id]"); if (!tr) return;
  const w = S.bst.search(+tr.dataset.id).w; if (!w) return;
  S.editId = w.id; $("fId").value = w.id; $("fId").disabled = true; $("fName").value = w.name; $("fCrew").value = w.crew; $("fZone").value = w.zone;
  wmsg(""); renderWorkers();
});
$("wform").addEventListener("submit", e => {
  e.preventDefault(); if (S.editId) return;
  const f = readForm(); if (f.err) return wmsg(f.err, true);
  const r = addWorker(f.id, f.name, f.crew, f.zone); if (!r.ok) return wmsg(r.msg, true);
  clearForm(); renderAll(); wmsg(`Added ${esc(f.name)}.`);
});
$("bUpd").addEventListener("click", () => {
  const f = readForm(); if (f.err) return wmsg(f.err, true);
  const w = S.bst.search(S.editId).w; if (!w) return wmsg("This worker no longer exists.", true);
  w.name = f.name; w.crew = f.crew; w.zone = f.zone; save(); clearForm(); renderAll(); wmsg(`Saved ${esc(w.name)}.`);
});
$("bDel").addEventListener("click", () => {
  const w = S.bst.search(S.editId).w; if (!w) return;
  deleteWorker(w.id); clearForm(); renderAll(); wmsg(`Removed ${esc(w.name)}.`);
});
$("bNew").addEventListener("click", () => { clearForm(); wmsg(""); renderWorkers(); });

// Site map
$("gNear").addEventListener("click", nearestShade);
$("gTent").addEventListener("click", () => {
  const z = +$("gTz").value, c = Math.max(0, Math.min(50, Math.round(+$("gTc").value || 0)));
  S.site.cap[z] = c; S.gRoute = null; $("gOut").innerHTML = ""; save(); renderAll();
  $("gTmsg").textContent = c ? `${S.site.names[z]}: ${c} shade places.` : `${S.site.names[z]} is no longer a shade point.`;
});

// Break log
$("logDir").addEventListener("click", () => { S.logOldest = !S.logOldest; renderLog(); });
$("dUndo").addEventListener("click", () => { $("dMsg").textContent = undoLast(); S.picks = null; renderAll(); });
$("csv").addEventListener("click", downloadCsv);

// Rota
$("cRot").addEventListener("click", () => {
  const was = S.rota.front(); if (!was) return; S.rota.rotate(); save();
  $("cMsg").textContent = `${was.name} moved to the back. Next: ${S.rota.front().name}.`; renderAll();
});

// How it works
$("tSearch").addEventListener("click", () => {
  const id = Math.round(+$("tId").value), r = S.bst.search(id);
  S.tPath = r.path; S.tFound = r.w ? id : null; renderTree();
  $("tMsg").innerHTML = r.w ? `<b>${esc(r.w.name)}</b> · ${r.path.join(" → ")} · ${plural(r.path.length, "step")}` : `Not found · ${r.path.join(" → ") || "empty"}`;
});
$("pGo").addEventListener("click", () => { $("pOut").innerHTML = `<p class="msg note">Running…</p>`; setTimeout(runLab, 30); });

window.addEventListener("hashchange", route);
renderHow(); init(false); route();
