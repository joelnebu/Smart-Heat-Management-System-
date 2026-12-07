/* =====================================================================
 * Smart Heat Management System - data structures and algorithms
 * Hand-written (no built-in list, map or sort).
 *
 *   WorkerRegister  singly linked list    worker list
 *   BreakLog        doubly linked list    break history + undo
 *   BreakRota       circular linked list  fair break rota
 *   WorkerBST       binary search tree    lookup by worker ID
 *   SiteMap         graph (adjacency list), BFS, DFS
 *   sorting / searching with step counters
 * ===================================================================== */
"use strict";

/* ---------- Singly linked list: the worker register ----------
 * append O(1) with a tail pointer; remove O(n) to find, O(1) to unlink */
class WorkerRegister {
  constructor() { this.head = null; this.tail = null; this.count = 0; }
  append(w) {
    const n = { data: w, next: null };
    if (!this.head) this.head = this.tail = n; else { this.tail.next = n; this.tail = n; }
    this.count++;
    return n.data;
  }
  remove(id) {                                   // returns nodes visited
    let prev = null, cur = this.head, steps = 0;
    while (cur && cur.data.id !== id) { prev = cur; cur = cur.next; steps++; }
    if (!cur) return { ok: false, steps };
    if (prev) prev.next = cur.next; else this.head = cur.next;
    if (cur === this.tail) this.tail = prev;
    this.count--;
    return { ok: true, steps: steps + 1 };
  }
  linearFindId(id) {                             // LINEAR SEARCH, O(n)
    let c = 0;
    for (let p = this.head; p; p = p.next) { c++; if (p.data.id === id) return { w: p.data, c }; }
    return { w: null, c };
  }
  linearFilter(pred) {                           // every match, O(n)
    const hits = []; let c = 0;
    for (let p = this.head; p; p = p.next) { c++; if (pred(p.data)) hits.push(p.data); }
    return { hits, c };
  }
  toArray() { const a = []; for (let p = this.head; p; p = p.next) a.push(p.data); return a; }
  relink(ids) {                                  // new order by re-linking, no data moved
    const by = new Map();
    for (let p = this.head; p; p = p.next) by.set(p.data.id, p);
    let h = null, last = null;
    for (const id of ids) { const n = by.get(id); if (!n) continue; n.next = null; if (!h) h = n; else last.next = n; last = n; }
    this.head = h; this.tail = last;
  }
}

/* ---------- Doubly linked list: the break log ----------
 * append O(1); undo (remove tail) O(1); step prev / next O(1) */
class BreakLog {
  constructor() { this.head = null; this.tail = null; this.count = 0; this.nextNo = 1; }
  append(r) {
    r.no = this.nextNo++;
    const n = { r, prev: this.tail, next: null };
    if (this.tail) this.tail.next = n; else this.head = n;
    this.tail = n; this.count++;
    return n;
  }
  popLast() {
    if (!this.tail) return null;
    const old = this.tail;
    this.tail = old.prev;
    if (this.tail) this.tail.next = null; else this.head = null;
    this.count--;
    return old;
  }
  forward() { const a = []; for (let p = this.head; p; p = p.next) a.push(p); return a; }
  backward() { const a = []; for (let p = this.tail; p; p = p.prev) a.push(p); return a; }
}

/* ---------- Circular linked list: the fair break rota ----------
 * tail.next is the front. add O(1); front O(1); rotate O(1); remove O(n) */
class BreakRota {
  constructor() { this.tail = null; this.count = 0; }
  add(w) {
    const n = { w, next: null };
    if (!this.tail) { n.next = n; this.tail = n; } else { n.next = this.tail.next; this.tail.next = n; this.tail = n; }
    this.count++;
  }
  front() { return this.tail ? this.tail.next.w : null; }
  rotate() { if (this.tail) this.tail = this.tail.next; }
  remove(id) {
    if (!this.tail) return false;
    let prev = this.tail, cur = this.tail.next;
    for (let i = 0; i < this.count; i++) {
      if (cur.w.id === id) {
        if (cur === prev) this.tail = null;
        else { prev.next = cur.next; if (cur === this.tail) this.tail = prev; }
        this.count--;
        return true;
      }
      prev = cur; cur = cur.next;
    }
    return false;
  }
  list() {                                       // front first
    const a = []; if (!this.tail) return a;
    let p = this.tail.next;
    do { a.push(p.w); p = p.next; } while (p !== this.tail.next);
    return a;
  }
}

/* ---------- Binary search tree: index by unique worker ID ----------
 * insert / search / delete O(log n) average, O(n) worst; in-order O(n) */
class WorkerBST {
  constructor() { this.root = null; this.count = 0; }
  insert(w) {                                    // iterative; rejects duplicates
    const path = [];
    if (!this.root) { this.root = { key: w.id, w, l: null, r: null }; this.count++; return { ok: true, path }; }
    let n = this.root;
    for (;;) {
      path.push(n.key);
      if (w.id === n.key) return { ok: false, path };
      const side = w.id < n.key ? "l" : "r";
      if (!n[side]) { n[side] = { key: w.id, w, l: null, r: null }; this.count++; return { ok: true, path }; }
      n = n[side];
    }
  }
  search(key) {
    const path = []; let n = this.root;
    while (n) { path.push(n.key); if (key === n.key) return { w: n.w, path }; n = key < n.key ? n.l : n.r; }
    return { w: null, path };
  }
  remove(key) {
    let removed = false;
    const rec = (n, k) => {
      if (!n) return null;
      if (k < n.key) n.l = rec(n.l, k);
      else if (k > n.key) n.r = rec(n.r, k);
      else {
        removed = true;
        if (!n.l) return n.r;                    // 0 or 1 child
        if (!n.r) return n.l;
        let s = n.r; while (s.l) s = s.l;         // 2 children: in-order successor
        n.key = s.key; n.w = s.w;
        const keep = removed; n.r = rec(n.r, s.key); removed = keep;
      }
      return n;
    };
    this.root = rec(this.root, key);
    if (removed) this.count--;
    return removed;
  }
  inorder() { const a = []; const go = n => { if (!n) return; go(n.l); a.push(n.w); go(n.r); }; go(this.root); return a; }
  height(n = this.root) { return n ? 1 + Math.max(this.height(n.l), this.height(n.r)) : 0; }
  layout() {                                     // x = in-order position, y = depth
    const nodes = [], edges = []; let i = 0;
    const go = (n, d, parent) => {
      if (!n) return;
      go(n.l, d + 1, n);
      const me = { key: n.key, x: i++, d, n };
      nodes.push(me); n._pos = me;
      go(n.r, d + 1, n);
      if (parent) edges.push([parent, n]);
    };
    go(this.root, 0, null);
    return { nodes, edges };
  }
}

/* ---------- Graph: the site map as an adjacency list ----------
 * BFS, multi-source BFS and DFS all run in O(V + E) time, O(V) space */
class SiteMap {
  constructor() { this.names = []; this.cap = []; this.adj = []; }
  addZone(name, cap = 0) { this.names.push(name); this.cap.push(cap); this.adj.push([]); }
  has(u, v) { return this.adj[u].includes(v); }
  addPath(u, v) { if (u === v || this.has(u, v)) return false; this.adj[u].push(v); this.adj[v].push(u); return true; }
  closePath(u, v) {
    if (!this.has(u, v)) return false;
    this.adj[u].splice(this.adj[u].indexOf(v), 1); this.adj[v].splice(this.adj[v].indexOf(u), 1);
    return true;
  }
  isRest(z) { return this.cap[z] > 0; }
  totalCap() { let t = 0; for (const c of this.cap) t += c; return t; }
  edgeCount() { let e = 0; for (const a of this.adj) e += a.length; return e / 2; }
  bfs(s) {                                       // queue (FIFO), nearest first
    const N = this.names.length, dist = Array(N).fill(-1), parent = Array(N).fill(-1), order = [], q = [s];
    dist[s] = 0;
    for (let h = 0; h < q.length; h++) {
      const u = q[h]; order.push(u);
      for (const w of this.adj[u]) if (dist[w] === -1) { dist[w] = dist[u] + 1; parent[w] = u; q.push(w); }
    }
    return { order, dist, parent };
  }
  distToShade() {                                // multi-source BFS from every rest point
    const N = this.names.length, dist = Array(N).fill(-1), nearest = Array(N).fill(-1), q = [];
    for (let z = 0; z < N; z++) if (this.isRest(z)) { dist[z] = 0; nearest[z] = z; q.push(z); }
    for (let h = 0; h < q.length; h++) {
      const u = q[h];
      for (const w of this.adj[u]) if (dist[w] === -1) { dist[w] = dist[u] + 1; nearest[w] = nearest[u]; q.push(w); }
    }
    return { dist, nearest };
  }
  dfs(s) {                                       // recursive, goes deep first
    const seen = Array(this.names.length).fill(false), order = [], depth = [];
    const go = (u, d) => { seen[u] = true; order.push(u); depth.push(d); for (const w of this.adj[u]) if (!seen[w]) go(w, d + 1); };
    go(s, 0);
    return { order, depth };
  }
  components() {                                 // repeated DFS
    const N = this.names.length, comp = Array(N).fill(-1); let k = 0;
    const go = u => { comp[u] = k; for (const w of this.adj[u]) if (comp[w] === -1) go(w); };
    for (let i = 0; i < N; i++) if (comp[i] === -1) { go(i); k++; }
    return { comp, k };
  }
  route(parent, t) { const p = []; for (let x = t; x !== -1; x = parent[x]) p.push(x); return p.reverse(); }
}

/* ---------- Sorting (in place) with counters ----------
 * cmp(a, b) > 0 means a belongs after b */
function bubbleSort(a, cmp) {                    // best O(n), avg/worst O(n^2), space O(1), stable
  const t0 = performance.now(); let comps = 0, moves = 0;
  for (let pass = 0; pass + 1 < a.length; pass++) {
    let swapped = false;
    for (let j = 0; j + 1 < a.length - pass; j++) {
      comps++;
      if (cmp(a[j], a[j + 1]) > 0) { const t = a[j]; a[j] = a[j + 1]; a[j + 1] = t; moves++; swapped = true; }
    }
    if (!swapped) break;                         // already sorted: stop early
  }
  return { comps, moves, ms: performance.now() - t0 };
}
function insertionSort(a, cmp) {                 // best O(n), avg/worst O(n^2), space O(1), stable
  const t0 = performance.now(); let comps = 0, moves = 0;
  for (let i = 1; i < a.length; i++) {
    const key = a[i]; let j = i;
    while (j > 0) { comps++; if (cmp(a[j - 1], key) > 0) { a[j] = a[j - 1]; moves++; j--; } else break; }
    a[j] = key;
  }
  return { comps, moves, ms: performance.now() - t0 };
}

/* ---------- Searching with counters ---------- */
function linearSearchId(a, id) {                 // O(n)
  let c = 0;
  for (let i = 0; i < a.length; i++) { c++; if (a[i].id === id) return { i, c }; }
  return { i: -1, c };
}
function binarySearchId(a, id) {                 // O(log n); a must be sorted by id
  let lo = 0, hi = a.length - 1, c = 0; const steps = [];
  while (lo <= hi) {
    const mid = lo + Math.floor((hi - lo) / 2); c++;
    const v = a[mid].id;
    steps.push({ lo, hi, mid, v, res: v === id ? "found" : v < id ? "go right" : "go left" });
    if (v === id) return { i: mid, c, steps };
    if (v < id) lo = mid + 1; else hi = mid - 1;
  }
  return { i: -1, c, steps };
}

/* ---------- Comparators ---------- */
const byId = (a, b) => (a.id > b.id) - (a.id < b.id);
const byName = (a, b) => { const x = a.name.toLowerCase(), y = b.name.toLowerCase(); return x < y ? -1 : x > y ? 1 : byId(a, b); };
const bySun = (a, b) => a.sunMin !== b.sunMin ? (a.sunMin > b.sunMin ? -1 : 1) : byId(a, b);   // most exposed first
