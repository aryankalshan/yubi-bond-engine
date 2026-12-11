// Small SVG charts. Values arrive already computed by the engine; this file only draws.
const NS = "http://www.w3.org/2000/svg";

export function svgEl(tag, attrs = {}, parent) {
  const node = document.createElementNS(NS, tag);
  for (const [k, v] of Object.entries(attrs)) if (v !== undefined && v !== null) node.setAttribute(k, v);
  if (parent) parent.appendChild(node);
  return node;
}

function text(parent, x, y, value, attrs = {}) {
  const t = svgEl("text", { x, y, ...attrs }, parent);
  t.textContent = value;
  return t;
}

function linear([d0, d1], [r0, r1]) {
  const span = d1 - d0 || 1;
  const f = (v) => r0 + ((v - d0) / span) * (r1 - r0);
  f.domain = [d0, d1];
  return f;
}

export function niceTicks(min, max, count = 5) {
  if (!(max > min)) return [min];
  const raw = (max - min) / count;
  const mag = 10 ** Math.floor(Math.log10(raw));
  const step = [1, 2, 2.5, 5, 10].map((m) => m * mag).find((s) => s >= raw) || 10 * mag;
  const out = [];
  for (let v = Math.ceil(min / step) * step; v <= max + step * 1e-9; v += step) out.push(+v.toFixed(12));
  return out;
}

// ---------- tooltip ----------
const tip = () => document.getElementById("tooltip");

function showTip(evt, html) {
  const t = tip();
  t.innerHTML = html;
  t.hidden = false;
  const pad = 14;
  const { innerWidth: w, innerHeight: h } = window;
  const r = t.getBoundingClientRect();
  let x = evt.clientX + pad;
  let y = evt.clientY + pad;
  if (x + r.width > w - 8) x = evt.clientX - r.width - pad;
  if (y + r.height > h - 8) y = evt.clientY - r.height - pad;
  t.style.left = `${Math.max(8, x)}px`;
  t.style.top = `${Math.max(8, y)}px`;
}

function hideTip() {
  tip().hidden = true;
}

function hover(node, html) {
  node.addEventListener("pointermove", (e) => showTip(e, html()));
  node.addEventListener("pointerleave", hideTip);
}

function frame(container, height, label) {
  container.replaceChildren();
  const width = Math.max(280, Math.floor(container.clientWidth || 600));
  const svg = svgEl("svg", { viewBox: `0 0 ${width} ${height}`, width, height, role: "img", "aria-label": label }, container);
  return { svg, width, height };
}

function empty(container, message, height = 220) {
  const { svg, width } = frame(container, height, message);
  text(svg, width / 2, height / 2, message, { "text-anchor": "middle", class: "empty" });
}

// ---------- 1. dated cash flows ----------
export function cashFlowChart(container, { flows, settlement, zoom, fmtAmount, fmtDate, label }) {
  if (!flows.length) return empty(container, "No cash flows");
  const narrow = container.clientWidth < 560;
  const { svg, width, height } = frame(container, narrow ? 240 : 290, label);
  const m = { top: 22, right: 18, bottom: 40, left: 52 };
  const times = flows.map((f) => f.time);
  const settleTime = settlement ? Date.parse(settlement) : null;
  let t0 = Math.min(...times, settleTime ?? Infinity);
  let t1 = Math.max(...times, settleTime ?? -Infinity);
  const padT = Math.max((t1 - t0) * 0.03, 20 * 864e5);
  t0 -= padT;
  t1 += padT;
  const x = linear([t0, t1], [m.left, width - m.right]);

  // Group flows that share a payment date into one stacked bar.
  const groups = new Map();
  for (const f of flows) {
    if (!groups.has(f.date)) groups.set(f.date, []);
    groups.get(f.date).push(f);
  }
  const stacks = [...groups.values()].map((g) => g.sort((a, b) => (a.kind === "coupon" ? -1 : 1)));
  const totals = stacks.map((g) => g.reduce((s, f) => s + f.amount, 0));
  const couponMax = Math.max(0, ...flows.filter((f) => f.kind === "coupon").map((f) => f.amount));
  const fullMax = Math.max(...totals, ...flows.map((f) => f.pv ?? 0));
  const yMax = zoom && couponMax > 0 ? couponMax * 1.35 : fullMax * 1.08;
  const y = linear([0, yMax], [height - m.bottom, m.top]);

  const grid = svgEl("g", { class: "axis" }, svg);
  for (const v of niceTicks(0, yMax, narrow ? 4 : 5)) {
    svgEl("line", { x1: m.left, x2: width - m.right, y1: y(v), y2: y(v), class: "gridline" }, grid);
    text(grid, m.left - 8, y(v) + 4, fmtAmount(v, 0), { "text-anchor": "end" });
  }
  text(svg, 0, 12, "per 100 original face", { class: "axis-title" });

  // Year ticks.
  const y0 = new Date(t0).getUTCFullYear();
  const y1 = new Date(t1).getUTCFullYear();
  const every = Math.max(1, Math.ceil((y1 - y0 + 1) / (narrow ? 4 : 9)));
  for (let yr = y0 + 1; yr <= y1; yr += 1) {
    if ((yr - y0) % every) continue;
    const tx = x(Date.UTC(yr, 0, 1));
    if (tx < m.left || tx > width - m.right) continue;
    svgEl("line", { x1: tx, x2: tx, y1: height - m.bottom, y2: height - m.bottom + 5, class: "baseline" }, grid);
    text(grid, tx, height - m.bottom + 18, String(yr), { "text-anchor": "middle" });
  }
  svgEl("line", { x1: m.left, x2: width - m.right, y1: y(0), y2: y(0), class: "baseline" }, svg);

  // Hatch pattern for flows the buyer is not entitled to.
  const defs = svgEl("defs", {}, svg);
  const pattern = svgEl("pattern", { id: "hatch", width: 6, height: 6, patternUnits: "userSpaceOnUse", patternTransform: "rotate(45)" }, defs);
  svgEl("rect", { width: 6, height: 6, fill: "#ece9e2" }, pattern);
  svgEl("rect", { width: 3, height: 6, fill: "#d6d2c8" }, pattern);

  const plotW = width - m.left - m.right;
  const barW = Math.max(3, Math.min(18, (plotW / Math.max(stacks.length, 1)) * 0.55));
  const bars = svgEl("g", {}, svg);
  stacks.forEach((g) => {
    let base = 0;
    for (const f of g) {
      const top = base + f.amount;
      const clipped = y(top) < m.top - 1;
      const yTop = clipped ? m.top - 4 : y(top);
      const fill = f.entitled ? (f.kind === "coupon" ? "var(--coupon)" : "var(--principal)") : "url(#hatch)";
      const r = svgEl("rect", {
        x: x(f.time) - barW / 2, y: yTop, width: barW, height: Math.max(1, y(base) - yTop), rx: 1.5, fill,
        stroke: f.entitled ? "none" : "#c9c4b8",
      }, bars);
      hover(r, () => f.tooltip);
      if (clipped) {
        // Axis break: the bar continues beyond the focused range.
        svgEl("path", { d: `M${x(f.time) - barW / 2 - 2},${m.top + 6} l${barW + 4},-5 v4 l${-barW - 4},5 z`, fill: "var(--panel)" }, bars);
        text(bars, x(f.time), m.top - 8, fmtAmount(f.amount, 2), { "text-anchor": "middle", class: "value-label", fill: "var(--principal)" });
      }
      base = top;
    }
  });

  // PV markers for entitled flows (yield or curve PV, as labelled by the caller).
  const markers = svgEl("g", {}, svg);
  for (const f of flows) {
    if (f.pv == null) continue;
    let cy = y(f.pv);
    if (cy < m.top) continue;
    const c = svgEl("circle", { cx: x(f.time), cy, r: narrow ? 3 : 3.5, fill: "#fff", stroke: "var(--principal)", "stroke-width": 1.6 }, markers);
    hover(c, () => f.tooltip);
  }

  if (settleTime != null) {
    const sx = x(settleTime);
    svgEl("line", { x1: sx, x2: sx, y1: m.top, y2: height - m.bottom, class: "marker-line" }, svg);
    const anchor = sx > width * 0.75 ? "end" : "start";
    text(svg, sx + (anchor === "start" ? 5 : -5), m.top + 10, `Settlement ${fmtDate(settlement)}`, { class: "marker-label", "text-anchor": anchor });
  }
}

// ---------- 2. horizontal bars centred at zero ----------
export function divergingBars(container, { rows, fmt, onSelect, label, unit }) {
  if (!rows.length) return empty(container, "No scenario results");
  const narrow = container.clientWidth < 560;
  const rowH = 34;
  // Value labels sit in their own right-hand column so they never collide with bars or names.
  const m = { top: 26, right: narrow ? 92 : 118, bottom: 30, left: narrow ? 96 : 150 };
  const maxChars = Math.floor((m.left - 14) / 6.6);
  const clip = (s) => (s.length > maxChars ? `${s.slice(0, maxChars - 1)}…` : s);
  const height = m.top + m.bottom + rows.length * rowH;
  const { svg, width } = frame(container, height, label);
  const finite = rows.filter((r) => r.value != null);
  const extent = Math.max(1e-9, ...finite.map((r) => Math.abs(r.value))) * 1.05;
  const x = linear([-extent, extent], [m.left, width - m.right]);
  const axis = svgEl("g", { class: "axis" }, svg);
  for (const v of niceTicks(-extent, extent, narrow ? 3 : 5)) {
    svgEl("line", { x1: x(v), x2: x(v), y1: m.top - 4, y2: height - m.bottom, class: "gridline" }, axis);
    text(axis, x(v), height - m.bottom + 16, fmt(v, true), { "text-anchor": "middle" });
  }
  text(svg, width - 6, 12, `change, ${unit}`, { "text-anchor": "end", class: "axis-title" });
  text(svg, x(0) - 6, 12, "◀ loss", { "text-anchor": "end", class: "axis-title" });
  text(svg, x(0) + 6, 12, "gain ▶", { class: "axis-title" });
  svgEl("line", { x1: x(0), x2: x(0), y1: m.top - 4, y2: height - m.bottom, class: "zero" }, svg);

  rows.forEach((r, i) => {
    const cy = m.top + i * rowH + rowH / 2;
    const g = svgEl("g", { class: onSelect ? "clickable" : "" }, svg);
    if (r.selected)
      svgEl("rect", { x: 4, y: cy - rowH / 2 + 2, width: width - 8, height: rowH - 4, rx: 6, fill: "var(--accent-soft)" }, g);
    else svgEl("rect", { x: 4, y: cy - rowH / 2 + 2, width: width - 8, height: rowH - 4, fill: "transparent" }, g);
    const name = text(g, m.left - 10, cy + 4, clip(r.label), { "text-anchor": "end", class: "axis", "font-size": 12, fill: "var(--text)", "font-weight": r.selected ? 650 : 500 });
    name.classList.add("value-label");
    if (r.value == null) {
      text(g, width - m.right + 8, cy + 4, r.missing || "not available", { class: "value-label", fill: "var(--faint)" });
    } else {
      const up = r.value > 0, down = r.value < 0;
      const x0 = x(Math.min(0, r.value)), x1 = x(Math.max(0, r.value));
      svgEl("rect", { x: x0, y: cy - 9, width: Math.max(1, x1 - x0), height: 18, rx: 3,
        fill: up ? "var(--pos)" : down ? "var(--neg)" : "var(--faint)", opacity: r.selected ? 1 : 0.82 }, g);
      const arrow = up ? "▲ " : down ? "▼ " : "";
      text(g, width - 6, cy + 4, arrow + (up ? "+" : "") + fmt(r.value, true),
        { "text-anchor": "end", class: "value-label", fill: up ? "var(--pos)" : down ? "var(--neg)" : "var(--muted)" });
    }
    hover(g, () => r.tooltip);
    if (onSelect) g.addEventListener("click", () => onSelect(r.id));
  });
}

// ---------- 3. cumulative demand step chart ----------
export function demandStep(container, { levels, requested, filled, marginal, clearing, partial, fmtQty, fmtPrice, label }) {
  if (!levels.length) return empty(container, "The book has no bids");
  const narrow = container.clientWidth < 560;
  const { svg, width, height } = frame(container, narrow ? 260 : 320, label);
  const m = { top: 24, right: 20, bottom: 42, left: 62 };
  const total = levels[levels.length - 1].cumulative;
  const qMax = Math.max(total, requested || 0) * 1.12 || 1;
  const prices = levels.map((l) => l.price);
  const pSpan = Math.max(...prices) - Math.min(...prices) || Math.max(...prices) * 0.002 || 1;
  const pLo = Math.min(...prices) - pSpan * 0.25;
  const pHi = Math.max(...prices) + pSpan * 0.25;
  const x = linear([0, qMax], [m.left, width - m.right]);
  const y = linear([pLo, pHi], [height - m.bottom, m.top]);

  const axis = svgEl("g", { class: "axis" }, svg);
  for (const v of niceTicks(pLo, pHi, narrow ? 4 : 5)) {
    svgEl("line", { x1: m.left, x2: width - m.right, y1: y(v), y2: y(v), class: "gridline" }, axis);
    text(axis, m.left - 8, y(v) + 4, fmtPrice(v), { "text-anchor": "end" });
  }
  for (const v of niceTicks(0, qMax, narrow ? 4 : 6)) {
    svgEl("line", { x1: x(v), x2: x(v), y1: height - m.bottom, y2: height - m.bottom + 5, class: "baseline" }, axis);
    text(axis, x(v), height - m.bottom + 18, fmtQty(v), { "text-anchor": "middle" });
  }
  text(svg, 0, 12, "price per 100", { class: "axis-title" });
  text(svg, width - m.right, height - 4, "cumulative quantity", { "text-anchor": "end", class: "axis-title" });
  svgEl("line", { x1: m.left, x2: width - m.right, y1: height - m.bottom, y2: height - m.bottom, class: "baseline" }, svg);

  const defs = svgEl("defs", {}, svg);
  const mk = (id, a, b) => {
    const p = svgEl("pattern", { id, width: 6, height: 6, patternUnits: "userSpaceOnUse", patternTransform: "rotate(45)" }, defs);
    svgEl("rect", { width: 6, height: 6, fill: b }, p);
    svgEl("rect", { width: 3, height: 6, fill: a }, p);
  };
  mk("unknown", "#f2c94c55", "#fff8e1");
  mk("unfilled", "#f4c1bc", "#ffffff");

  // Filled quantity under the curve.
  if (filled > 0) {
    let d = `M${x(0)},${y(pLo)}`;
    let q = 0;
    for (const l of levels) {
      const end = Math.min(l.cumulative, filled);
      d += ` L${x(q)},${y(l.price)} L${x(end)},${y(l.price)}`;
      q = end;
      if (q >= filled) break;
    }
    d += ` L${x(filled)},${y(pLo)} Z`;
    svgEl("path", { d, fill: "rgba(74,77,208,0.14)" }, svg);
  }
  // Requested beyond the book.
  if (requested > total) {
    svgEl("rect", { x: x(total), y: m.top, width: x(requested) - x(total), height: height - m.bottom - m.top,
      fill: partial ? "url(#unknown)" : "url(#unfilled)", stroke: partial ? "#ecd28a" : "#f4c1bc" }, svg);
    const mid = (x(total) + x(requested)) / 2;
    if (x(requested) - x(total) > 70)
      text(svg, mid, m.top + 16, partial ? "Unknown depth" : "Unfilled", { "text-anchor": "middle", class: "marker-label", fill: partial ? "var(--warn)" : "var(--neg)" });
  }

  // The staircase.
  let d = "";
  let q = 0;
  levels.forEach((l, i) => {
    d += i === 0 ? `M${x(0)},${y(l.price)}` : ` L${x(q)},${y(l.price)}`;
    d += ` L${x(l.cumulative)},${y(l.price)}`;
    q = l.cumulative;
  });
  svgEl("path", { d, fill: "none", stroke: "var(--accent)", "stroke-width": 2.2, "stroke-linejoin": "round" }, svg);
  if (partial)
    svgEl("line", { x1: x(total), x2: Math.min(width - m.right, x(total) + 40), y1: y(levels[levels.length - 1].price), y2: y(levels[levels.length - 1].price),
      stroke: "var(--warn)", "stroke-dasharray": "3 3", "stroke-width": 2 }, svg);
  levels.forEach((l) => {
    const c = svgEl("circle", { cx: x(l.cumulative), cy: y(l.price), r: 4, fill: "#fff", stroke: "var(--accent)", "stroke-width": 2 }, svg);
    hover(c, () => l.tooltip);
  });

  if (marginal != null) {
    svgEl("line", { x1: m.left, x2: width - m.right, y1: y(marginal), y2: y(marginal), class: "marker-line", stroke: "var(--principal)" }, svg);
    text(svg, m.left + 6, y(marginal) - 6,
      `${clearing != null ? "Clearing price" : "Marginal bid"} ${fmtPrice(marginal)}`, { class: "marker-label" });
  }
  if (requested > 0) {
    const rx = x(requested);
    svgEl("line", { x1: rx, x2: rx, y1: m.top, y2: height - m.bottom, class: "marker-line" }, svg);
    text(svg, rx + (rx > width * 0.7 ? -5 : 5), height - m.bottom - 8, `Requested ${fmtQty(requested)}`,
      { "text-anchor": rx > width * 0.7 ? "end" : "start", class: "marker-label" });
  }
}
