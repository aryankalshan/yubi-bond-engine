// bondengine dashboard. The engine's JSON is the source of every number; this file
// only validates input, calls the local adapter and formats results for display.
import { cashFlowChart, divergingBars, demandStep } from "./charts.js";

const $ = (id) => document.getElementById(id);
const ESC = { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" };
const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ESC[c]);
const MINUS = "−";

// ---------------------------------------------------------------- formatting (display only)
const nf = new Map();
function fmtNum(v, digits = 2) {
  if (v == null || !Number.isFinite(v)) return "—";
  const key = digits;
  if (!nf.has(key)) nf.set(key, new Intl.NumberFormat("en-US", { minimumFractionDigits: digits, maximumFractionDigits: digits }));
  const s = nf.get(key).format(Math.abs(v) < 0.5 * 10 ** -digits ? 0 : v);
  return s.replace("-", MINUS);
}
const fmtPrice = (v) => fmtNum(v, 4);
const fmtPct = (decimal, d = 4) => (decimal == null ? "—" : `${fmtNum(decimal * 100, d)}%`);
const fmtBp = (decimal, d = 2) => (decimal == null ? "—" : `${fmtNum(decimal * 1e4, d)} bp`);
const fmtQty = (v) => fmtNum(v, Number.isInteger(v) ? 0 : 2);
const fmtMoney = (v, ccy, d = 0) => (v == null ? "—" : `${ccy} ${fmtNum(v, d)}`);
const MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
function fmtDate(iso) {
  if (!iso) return "—";
  const [y, m, d] = iso.split("-").map(Number);
  return `${d} ${MONTHS[m - 1]} ${y}`;
}
function signed(v, format) {
  if (v == null || !Number.isFinite(v)) return `<span class="signed flat">—</span>`;
  const dir = v > 0 ? "up" : v < 0 ? "down" : "flat";
  const mark = v > 0 ? "▲ " : v < 0 ? "▼ " : "";
  const word = v > 0 ? "increase" : v < 0 ? "decrease" : "no change";
  let s = format(v);
  if (v > 0) s = s.replace(/(\d)/, "+$1"); // explicit sign, not only colour
  return `<span class="signed ${dir}"><span aria-hidden="true">${mark}</span><span class="sr-only">${word} </span>${esc(s)}</span>`;
}
const FREQ = { 1: "annual", 2: "semiannual", 4: "quarterly", 12: "monthly" };
const ENTITLEMENT = {
  ELIGIBLE: ["Owed to buyer", "chip-ok"],
  PAID_ON_OR_BEFORE_SETTLEMENT: ["Paid before settlement", ""],
  EX_COUPON: ["Ex-coupon · seller keeps", "chip-warn"],
};

const ICON = {
  error: `<svg aria-hidden="true" viewBox="0 0 20 20"><circle cx="10" cy="10" r="8" fill="none" stroke="currentColor" stroke-width="1.7"/><path d="M10 6v5m0 3v.01" stroke="currentColor" stroke-width="1.9" stroke-linecap="round"/></svg>`,
  warn: `<svg aria-hidden="true" viewBox="0 0 20 20"><path d="M10 3 18 17H2z" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linejoin="round"/><path d="M10 8v4m0 2.5v.01" stroke="currentColor" stroke-width="1.9" stroke-linecap="round"/></svg>`,
  info: `<svg aria-hidden="true" viewBox="0 0 20 20"><circle cx="10" cy="10" r="8" fill="none" stroke="currentColor" stroke-width="1.7"/><path d="M10 9v5m0-8v.01" stroke="currentColor" stroke-width="1.9" stroke-linecap="round"/></svg>`,
};
function alertHtml(kind, title, body = "", items = []) {
  const list = items.length ? `<ul>${items.map((i) => `<li>${i}</li>`).join("")}</ul>` : "";
  return `<div class="alert alert-${kind}" role="${kind === "error" ? "alert" : "status"}">${ICON[kind] || ICON.info}<div><strong>${esc(title)}</strong>${body}${list}</div></div>`;
}
function announce(message) {
  const a = $("announcer");
  a.textContent = "";
  requestAnimationFrame(() => (a.textContent = message));
}

// ---------------------------------------------------------------- state and engine calls
const VIEWS = {
  pricing: { title: "Bond Pricing", form: "pricing-form", button: "reprice", status: "pricing-status", alerts: "pricing-alerts", results: "pricing-results", run: "pricing-run" },
  portfolio: { title: "Portfolio Scenarios", form: "portfolio-form", button: "run-portfolio", status: "portfolio-status", alerts: "portfolio-alerts", results: "portfolio-results", run: "portfolio-run" },
  auction: { title: "Auction Demand", form: "auction-form", button: "run-auction", status: "auction-status", alerts: "auction-alerts", results: "auction-results", run: "auction-run" },
};
const state = {
  meta: null,
  view: "pricing",
  runs: { pricing: {}, portfolio: {}, auction: {} },
  charts: {},
  sort: { key: "payment_date", dir: "ascending" },
  portfolio: { scenario: null, currency: null },
  priceQuoteContext: null,
};

class InputError extends Error {
  constructor(field, message) {
    super(message);
    this.field = field;
  }
}

async function api(path, body, signal) {
  const res = await fetch(path, {
    method: body ? "POST" : "GET",
    headers: body ? { "Content-Type": "application/json" } : {},
    body: body ? JSON.stringify(body) : undefined,
    signal,
  });
  let data = null;
  try {
    data = await res.json();
  } catch {
    data = null;
  }
  return { status: res.status, data };
}

// Runs one engine request for a view. Inputs are never touched here, so edits survive
// both slow and failed runs.
async function runEngine(view, path, buildRequest, render) {
  const v = VIEWS[view];
  const run = state.runs[view];
  const button = $(v.button);
  const alerts = $(v.alerts);
  const status = $(v.status);
  document.querySelectorAll(`#${v.form} [aria-invalid]`).forEach((n) => n.removeAttribute("aria-invalid"));

  let request;
  try {
    request = buildRequest();
  } catch (e) {
    if (!(e instanceof InputError)) throw e;
    const field = e.field && $(e.field);
    if (field) {
      field.setAttribute("aria-invalid", "true");
      field.focus();
    }
    alerts.innerHTML = alertHtml("error", "Check the input", `<p>${esc(e.message)}. Nothing was sent to the engine.</p>`);
    markStale(view, true);
    return;
  }

  run.controller?.abort();
  const controller = new AbortController();
  run.controller = controller;
  button.setAttribute("aria-busy", "true");
  status.innerHTML = `<span>Running engine…</span>`;
  $(v.results).setAttribute("aria-busy", "true");

  let reply;
  try {
    reply = await api(path, request, controller.signal);
  } catch (e) {
    if (e.name === "AbortError") return;
    reply = { status: 0, data: null, network: true };
  } finally {
    if (run.controller === controller) {
      button.removeAttribute("aria-busy");
      $(v.results).removeAttribute("aria-busy");
    }
  }
  if (run.controller !== controller) return;

  const time = new Date().toLocaleTimeString("en-GB");
  if (reply.network || reply.status === 0) {
    alerts.innerHTML = alertHtml("error", "Cannot reach the dashboard server",
      "<p>Check that <code>python3 dashboard/server.py</code> is still running, then try again. Your inputs are unchanged.</p>");
    status.innerHTML = `<span>Request failed at ${time}</span>`;
    markStale(view, true);
    return;
  }
  if (reply.status === 400) {
    const err = reply.data?.error || {};
    alerts.innerHTML = alertHtml("error", "The adapter rejected the request",
      `<p>Field <code>${esc(err.field)}</code>: ${esc(err.message)}. The engine was not run.</p>`);
    status.innerHTML = `<span>Rejected at ${time}</span>`;
    markStale(view, true);
    return;
  }
  const resp = reply.data || {};
  const diagnostics = (resp.diagnostics || []).map((d) => `<code>${esc(d)}</code>`);
  if (reply.status !== 200 || resp.exit_code == null || resp.exit_code === 1 || !resp.result) {
    alerts.innerHTML = alertHtml("error", resp.exit_code == null && reply.status === 200 ? "The engine did not finish" : "The engine could not run this request",
      `<p>Exit code ${esc(resp.exit_code ?? reply.status)}. Nothing was valued; the previous result is shown dimmed and your inputs are unchanged.</p>`,
      diagnostics.length ? diagnostics : ["No diagnostics were returned."]);
    status.innerHTML = `<span>Engine failed · exit ${esc(resp.exit_code ?? "—")} · ${time}</span>`;
    run.failed = { request, response: resp };
    renderRunDetails(view, request, resp);
    markStale(view, true);
    announce(`${v.title}: engine run failed`);
    return;
  }

  run.request = request;
  run.response = resp;
  run.failed = null;
  run.signature = JSON.stringify(request);
  alerts.innerHTML = "";
  render(resp.result, resp, alerts);
  if (resp.exit_code === 2) {
    alerts.insertAdjacentHTML("afterbegin", alertHtml("warn", "Partial result: some items failed",
      "<p>The engine returned exit code 2. Valid items are shown; the failures are listed here and in the results.</p>",
      diagnostics));
  }
  status.innerHTML = `<span>Engine exit ${resp.exit_code} · ${fmtNum(resp.elapsed_ms, 0)} ms · ${time}</span>`;
  renderRunDetails(view, request, resp);
  markStale(view, false);
  $(v.results).hidden = false;
  updateDownload();
}

function renderRunDetails(view, request, resp) {
  $(VIEWS[view].run).querySelector("div").innerHTML = `
    <div>Command: <code>${esc(resp.command)}</code></div>
    <div>Exit code: <strong>${esc(resp.exit_code)}</strong> · ${fmtNum(resp.elapsed_ms, 1)} ms</div>
    <div>Request: <code>${esc(JSON.stringify(request))}</code></div>
    ${resp.diagnostics?.length ? `<div>Diagnostics (stderr):<pre>${esc(resp.diagnostics.join("\n"))}</pre></div>` : "<div>No diagnostics.</div>"}`;
}

function markStale(view, failedOrRejected) {
  const v = VIEWS[view];
  const run = state.runs[view];
  const results = $(v.results);
  const current = currentSignature(view);
  const stale = failedOrRejected || (run.signature && current !== run.signature);
  results.classList.toggle("stale", Boolean(run.signature && stale));
  const status = $(v.status);
  status.querySelector(".stale-note")?.remove();
  if (run.signature && stale && !failedOrRejected)
    status.insertAdjacentHTML("beforeend", `<span class="stale-note">Inputs changed: run again to update the results</span>`);
}

function currentSignature(view) {
  try {
    return JSON.stringify(BUILDERS[view]());
  } catch {
    return "invalid";
  }
}

function updateDownload() {
  $("download-json").disabled = !state.runs[state.view].response;
}

function downloadJson() {
  const run = state.runs[state.view];
  if (!run.response) return;
  const payload = {
    view: state.view,
    request: run.request,
    engine: { command: run.response.command, exit_code: run.response.exit_code, diagnostics: run.response.diagnostics, elapsed_ms: run.response.elapsed_ms },
    result: run.response.result,
  };
  const parts = [state.view, run.request.bond_id, run.request.settlement, run.request.portfolio, run.request.book, run.request.size].filter((p) => p != null);
  const name = `bondengine-${parts.join("-").replace(/[^A-Za-z0-9._-]+/g, "_")}.json`;
  const url = URL.createObjectURL(new Blob([JSON.stringify(payload, null, 2)], { type: "application/json" }));
  const a = Object.assign(document.createElement("a"), { href: url, download: name });
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

// Commas are accepted only as digit grouping (1,000,000 or Indian 10,00,000), never as a
// decimal point: "101,25" must not silently become 10125.
const GROUPED = [/^\d{1,3}(,\d{3})+$/, /^\d{1,2}(,\d{2})*,\d{3}$/];
function parseNumber(id, label) {
  const shown = $(id).value.trim();
  let raw = shown.replace(MINUS, "-");
  if (raw === "") throw new InputError(id, `${label} is empty`);
  const parts = raw.match(/^[-+]?([\d,]*)(\.\d*)?([eE][-+]?\d+)?$/);
  if (parts && parts[1].includes(",")) {
    if (!GROUPED.some((re) => re.test(parts[1])))
      throw new InputError(id, `${label} has a comma in an unexpected place (“${shown}”). Use a dot for decimals, for example 101.25`);
    raw = raw.replace(/,/g, "");
  }
  if (!/^[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?$/.test(raw)) throw new InputError(id, `${label} must be a number, got “${shown}”`);
  const v = Number(raw);
  if (!Number.isFinite(v)) throw new InputError(id, `${label} is out of range`);
  return v;
}

function kpi({ label, value, unit = "", cls = "", valueCls = "", extra = "" }) {
  return `<div class="kpi ${cls}"><div class="kpi-label">${label}</div><div class="kpi-value ${valueCls}">${value}</div><div class="kpi-unit">${unit}</div>${extra}</div>`;
}

// Sortable table rendering shared by the views.
function sortableHead(columns, sort, onSort, tableId) {
  return `<thead><tr>${columns
    .map((c) => {
      const active = sort && sort.key === c.key;
      const ariaSort = active ? ` aria-sort="${sort.dir}"` : "";
      const arrow = active ? (sort.dir === "ascending" ? "▲" : "▼") : "↕";
      const content = onSort && c.sortable !== false
        ? `<button type="button" class="sort-btn" data-key="${c.key}" data-table="${tableId}">${c.label}<span class="arrow" aria-hidden="true">${arrow}</span></button>`
        : c.label;
      return `<th scope="col" class="${c.num ? "num" : ""}"${ariaSort}>${content}</th>`;
    })
    .join("")}</tr></thead>`;
}

// ================================================================= Bond Pricing
const combo = { options: [], filtered: [], active: -1, selected: null };

function bondLabel(b) {
  const parts = [b.type, b.currency, b.coupon_rate != null ? fmtPct(b.coupon_rate, 2) : null, b.maturity_date ? `matures ${fmtDate(b.maturity_date)}` : null];
  return parts.filter(Boolean).join(" · ");
}

function renderOptions() {
  const list = $("bond-listbox");
  const q = $("bond-input").value.trim().toLowerCase();
  const showAll = !q || (combo.selected && q === combo.selected.id.toLowerCase());
  combo.filtered = combo.options.filter((b) =>
    showAll || [b.id, b.type, b.currency, b.group, b.maturity_date].some((s) => String(s ?? "").toLowerCase().includes(q)));
  if (!combo.filtered.length) {
    list.innerHTML = `<li class="empty" role="presentation">No bond matches “${esc(q)}”</li>`;
    $("bond-input").removeAttribute("aria-activedescendant");
    return;
  }
  let html = "";
  let group = null;
  combo.filtered.forEach((b, i) => {
    if (b.group !== group) {
      group = b.group;
      html += `<li class="group" role="presentation">${esc(group)}</li>`;
    }
    const sel = combo.selected && combo.selected.id === b.id;
    html += `<li role="option" id="bond-opt-${i}" data-index="${i}" aria-selected="${sel}" class="${i === combo.active ? "active" : ""}">
      <span class="opt-id">${esc(b.id)}</span><span class="opt-ccy">${esc(b.currency ?? "")}</span>
      <span class="opt-meta">${esc(bondLabel(b))}</span></li>`;
  });
  list.innerHTML = html;
  if (combo.active >= 0) {
    $("bond-input").setAttribute("aria-activedescendant", `bond-opt-${combo.active}`);
    $(`bond-opt-${combo.active}`)?.scrollIntoView({ block: "nearest" });
  } else $("bond-input").removeAttribute("aria-activedescendant");
}

function openList(open) {
  $("bond-listbox").hidden = !open;
  $("bond-input").setAttribute("aria-expanded", String(open));
  if (open) renderOptions();
  else {
    combo.active = -1;
    $("bond-input").removeAttribute("aria-activedescendant");
  }
}

function chooseBond(bond, { run = true } = {}) {
  combo.selected = bond;
  $("bond-input").value = bond.id;
  openList(false);
  const stored = state.meta.quotes[bond.id];
  if (stored && ["clean", "dirty", "yield"].includes(stored.type)) {
    $(`qt-${stored.type}`).checked = true;
    $("quote-value").value = stored.type === "yield" ? String(+(stored.value * 100).toPrecision(12)) : String(stored.value);
    const settlement = state.meta.sample_data ? state.meta.default_settlement : null;
    state.priceQuoteContext = { settlement, source: "stored" };
    $("quote-source").textContent = settlement ? `Sample quote for ${fmtDate(settlement)}` : "Quote from quotes.json (date unspecified)";
  } else {
    $("quote-source").textContent = "No stored quote for this bond: using your value";
  }
  updateQuoteUnit();
  if (run) runPricing();
  else markStale("pricing", false);
}

function initCombobox() {
  combo.options = state.meta.bonds;
  const input = $("bond-input");
  input.addEventListener("input", () => {
    combo.active = 0;
    openList(true);
  });
  input.addEventListener("focus", () => input.select());
  input.addEventListener("click", () => openList($("bond-listbox").hidden));
  input.addEventListener("keydown", (e) => {
    const open = !$("bond-listbox").hidden;
    if (e.key === "ArrowDown" || e.key === "ArrowUp") {
      e.preventDefault();
      if (!open) {
        combo.active = Math.max(0, combo.filtered.findIndex((b) => b.id === combo.selected?.id));
        openList(true);
        return;
      }
      const n = combo.filtered.length;
      if (!n) return;
      combo.active = (combo.active + (e.key === "ArrowDown" ? 1 : -1) + n) % n;
      renderOptions();
    } else if (e.key === "Enter") {
      if (open && combo.filtered[combo.active]) {
        e.preventDefault();
        chooseBond(combo.filtered[combo.active]);
      } else if (open) {
        e.preventDefault();
      }
    } else if (e.key === "Escape") {
      if (open) {
        e.preventDefault();
        openList(false);
        input.value = combo.selected?.id ?? "";
      }
    } else if (e.key === "Tab" && open) {
      openList(false);
      input.value = combo.selected?.id ?? "";
    }
  });
  input.addEventListener("blur", () => setTimeout(() => {
    if (document.activeElement !== input) {
      openList(false);
      input.value = combo.selected?.id ?? "";
    }
  }, 120));
  $("bond-listbox").addEventListener("mousedown", (e) => e.preventDefault());
  $("bond-listbox").addEventListener("click", (e) => {
    const li = e.target.closest("li[role=option]");
    if (li) chooseBond(combo.filtered[+li.dataset.index]);
  });
}

function quoteType() {
  return document.querySelector('input[name="quote-type"]:checked').value;
}

function updateQuoteUnit() {
  const t = quoteType();
  const input = $("quote-value");
  $("quote-unit").textContent = t === "yield" ? "% yield" : t === "none" ? "" : "per 100";
  $("quote-label").textContent = t === "yield" ? "Yield to maturity" : t === "none" ? "Quote value (not used)" : `${t === "clean" ? "Clean" : "Dirty"} price`;
  input.disabled = t === "none";
  updateQuoteDateWarning();
  updateYieldHint();
}

function updateYieldHint() {
  const hint = $("yield-unit-hint");
  let value = 0;
  try {
    if (quoteType() === "yield") value = parseNumber("quote-value", "Yield");
  } catch { /* Validation is handled on Reprice; a hint must not block editing. */ }
  const show = Math.abs(value) > 0 && Math.abs(value) < 0.5;
  hint.hidden = !show;
  hint.textContent = show
    ? `You entered ${String(value)}%. Did you mean ${String(Number((value * 100).toPrecision(12)))}%?`
    : "";
}

function updateQuoteDateWarning() {
  const warning = $("quote-date-warning");
  const context = state.priceQuoteContext;
  const settlement = $("settlement").value;
  const mismatch = ["clean", "dirty"].includes(quoteType()) && context?.settlement && settlement && context.settlement !== settlement;
  warning.hidden = !mismatch;
  warning.innerHTML = mismatch ? alertHtml("warn", "Price quote is for another settlement date",
    `<p>This price was ${context.source === "stored" ? "loaded" : "entered"} for ${esc(fmtDate(context.settlement))}; selected settlement is ${esc(fmtDate(settlement))}. Enter a price for this date, use a yield assumption, or select Curve only. Repricing reuses the entered price; it does not forecast a new market quote.</p>`) : "";
}

function rememberEnteredQuote() {
  state.priceQuoteContext = { settlement: $("settlement").value, source: "entered" };
  $("quote-source").textContent = `Your quote for ${fmtDate($("settlement").value)}`;
  updateQuoteDateWarning();
  updateYieldHint();
}

function buildPricing() {
  if (!combo.selected) throw new InputError("bond-input", "Choose a bond from the list");
  const settlement = $("settlement").value;
  if (!/^\d{4}-\d{2}-\d{2}$/.test(settlement)) throw new InputError("settlement", "Enter a settlement date");
  const t = quoteType();
  const req = { bond_id: combo.selected.id, settlement, quote_type: t };
  if (t !== "none") {
    const v = parseNumber("quote-value", t === "yield" ? "Yield" : "Quote");
    req.quote_value = t === "yield" ? v / 100 : v; // the engine takes yields as decimals
  }
  return req;
}

function runPricing() {
  return runEngine("pricing", "/api/analyze", buildPricing, renderPricing);
}

function renderPricing(result) {
  const r = result.results[0];
  const strip = $("instrument-strip");
  const alerts = $("pricing-alerts");
  if (r.status === "FAILED") {
    const e = r.error || {};
    strip.innerHTML = `<div class="ident">${esc(r.bond_id)} <span class="chip chip-bad">Failed validation</span></div>`;
    alerts.insertAdjacentHTML("beforeend", alertHtml("error", `${r.bond_id} could not be valued`,
      `<p><code>${esc(e.code)}</code> in field <code>${esc(e.field || "—")}</code>: ${esc(e.message)}</p>`));
    $("pricing-kpis").innerHTML = ["Clean price", "Dirty price", "Accrued interest", "Yield to maturity"]
      .map((label) => kpi({ label, value: "Not available", valueCls: "undefined", unit: "bond failed validation" })).join("");
    $("valuation-compare").innerHTML = `<p class="empty-state">No valuation: the term sheet was rejected.</p>`;
    state.charts.cf = null;
    $("cf-chart").innerHTML = "";
    $("cf-legend").innerHTML = "";
    $("cf-table").innerHTML = "";
    $("cf-table-sub").textContent = "";
    return;
  }

  const ins = r.instrument;
  const typeName = { fixed: "Fixed rate", zero: "Zero coupon", step: "Step coupon", amortizing: "Amortizing" }[ins.type] || ins.type;
  const statusChip = r.status === "OK" ? "" : r.status === "CLOSED" ? `<span class="chip">Closed</span>` : `<span class="chip chip-warn">${esc(r.status)}</span>`;
  strip.innerHTML = `
    <div class="ident">${esc(r.bond_id)} <span class="chip chip-info">${esc(typeName)}</span> <span class="chip">${esc(ins.currency)}</span> ${statusChip}</div>
    <dl>
      ${ins.type !== "zero" ? `<div><dt>Coupon</dt><dd>${fmtPct(ins.coupon_rate, 3)} ${esc(FREQ[ins.frequency] || ins.frequency + "×/yr")}</dd></div>` : `<div><dt>Yield basis</dt><dd>${esc(FREQ[ins.frequency] || ins.frequency)}</dd></div>`}
      <div><dt>Day count</dt><dd>${esc(ins.day_count)}</dd></div>
      <div><dt>Issued</dt><dd>${fmtDate(ins.issue_date)}</dd></div>
      <div><dt>Matures</dt><dd>${fmtDate(ins.maturity_date)}</dd></div>
      <div><dt>Rolls</dt><dd>${esc(ins.coupon_roll)} / ${esc(ins.redemption_roll)}</dd></div>
      <div><dt>Outstanding</dt><dd>${fmtNum(r.outstanding_principal_per_100, 2)} per 100</dd></div>
    </dl>`;

  const yv = r.yield_valuation && !r.yield_valuation.error ? r.yield_valuation : null;
  const cv = r.curve_valuation && !r.curve_valuation.error ? r.curve_valuation : null;
  for (const [name, v] of [["Yield valuation", r.yield_valuation], ["Curve valuation", r.curve_valuation]])
    if (v?.error)
      alerts.insertAdjacentHTML("beforeend", alertHtml("warn", `${name} not available`,
        `<p><code>${esc(v.error.code)}</code>: ${esc(v.error.message)}</p>`));

  const implied = r.implied || {};
  const ytm = implied.yield_to_maturity;
  const zs = implied.z_spread;
  const primary = yv || cv;
  const basis = yv ? `<span class="tag">Yield basis</span>` : cv ? `<span class="tag curve">Curve basis</span>` : "";
  const quote = r.quote;
  const closed = r.status === "CLOSED";
  const undefinedKpi = (label, why) => kpi({ label, value: "Not defined", valueCls: "undefined", unit: why });

  let yieldCard;
  if (closed) yieldCard = undefinedKpi("Yield to maturity", "bond closed: no payments remain");
  else if (yv) yieldCard = kpi({ label: `Yield to maturity <span class="tag">${yv.source === "input_yield" ? "Input" : "Implied"}</span>`,
    value: fmtPct(yv.yield, 4), cls: "primary", unit: `compounded ${esc(FREQ[yv.compounding_periods_per_year] || yv.compounding_periods_per_year + "×/yr")}` });
  else if (ytm && ytm.status !== "OK") yieldCard = undefinedKpi("Yield to maturity", `no yield reproduces this price (${esc(ytm.status)})`);
  else yieldCard = undefinedKpi("Yield to maturity", "no quote given: curve valuation only");

  $("pricing-kpis").innerHTML = closed
    ? ["Clean price", "Dirty price"].map((l) => undefinedKpi(l, "bond closed: no payments remain")).join("")
      + kpi({ label: "Accrued interest", value: fmtPrice(r.accrued_interest), unit: "per 100 original face" }) + yieldCard
    : [
      kpi({ label: `Clean price ${basis}`, value: fmtPrice(primary?.clean_price), cls: "primary", unit: "per 100 original face" }),
      kpi({ label: `Dirty price ${basis}`, value: fmtPrice(primary?.dirty_price), unit: "per 100 original face · clean + accrued" }),
      kpi({ label: "Accrued interest", value: fmtPrice(r.accrued_interest), unit: r.accrued_interest < 0 ? "per 100 · negative: inside ex-coupon window" : "per 100 original face" }),
      yieldCard,
    ].join("");

  // Valuation comparison.
  const yr = yv?.risk, cr = cv?.risk;
  const cell = (v, f) => (v == null ? `<span class="sr-only">not available</span><span aria-hidden="true">—</span>` : f(v));
  const zText = zs ? (zs.status === "OK" ? fmtBp(zs.value) : `Not defined (${esc(zs.status)})`) : "—";
  $("valuation-compare").innerHTML = closed ? `<p class="empty-state">The bond is closed at this settlement date: no payments remain, so prices, yield and risk are undefined.</p>` : `
    <table class="compare">
      <caption class="sr-only">Yield-based and curve-based valuation of ${esc(r.bond_id)}</caption>
      <thead><tr><th scope="col">Per 100 original face</th><th scope="col"><span class="tag">Yield basis</span></th><th scope="col"><span class="tag curve">Curve basis</span></th></tr></thead>
      <tbody>
        <tr><th scope="row">Dirty price</th><td>${cell(yv?.dirty_price, fmtPrice)}</td><td>${cell(cv?.dirty_price, fmtPrice)}</td></tr>
        <tr><th scope="row">Clean price</th><td>${cell(yv?.clean_price, fmtPrice)}</td><td>${cell(cv?.clean_price, fmtPrice)}</td></tr>
        <tr><th scope="row">Accrued interest</th><td>${cell(yv?.accrued_interest, fmtPrice)}</td><td>${cell(cv?.accrued_interest, fmtPrice)}</td></tr>
        <tr class="section"><th scope="rowgroup" colspan="3">Risk</th></tr>
        <tr><th scope="row">${yv ? "Modified" : "Modified / effective"} duration</th><td>${cell(yr?.modified_duration_years, (v) => `${fmtNum(v, 3)} y`)}</td><td>${cell(cr?.effective_duration_years, (v) => `${fmtNum(v, 3)} y`)}</td></tr>
        <tr><th scope="row">Convexity</th><td>${cell(yr?.convexity_years_squared, (v) => fmtNum(v, 2))}</td><td>${cell(cr?.effective_convexity_years_squared, (v) => fmtNum(v, 2))}</td></tr>
        <tr><th scope="row">DV01 <span class="sr-only">price fall for plus 1 basis point</span></th><td>${cell(yr?.dv01_per_100_face_price_fall_for_plus_1bp, (v) => fmtNum(v, 5))}</td><td>${cell(cr?.dv01_per_100_face_price_fall_for_plus_1bp, (v) => fmtNum(v, 5))}</td></tr>
        <tr class="section"><th scope="rowgroup" colspan="3">Rate and spread</th></tr>
        <tr><th scope="row">Yield to maturity</th><td>${cell(yv?.yield, (v) => fmtPct(v, 4))}</td><td>—</td></tr>
        <tr><th scope="row">Z-spread used</th><td>—</td><td>${cell(cv?.z_spread, (v) => fmtBp(v))}</td></tr>
        <tr><th scope="row">Implied Z-spread</th><td colspan="2">${zText}</td></tr>
      </tbody>
    </table>
    <div class="basis-note">
      ${yv ? `<p><span class="tag">Yield basis</span> discounts at ${fmtPct(yv.yield, 4)}, ${yv.source === "input_yield" ? "the input yield" : `implied from the ${esc(quote?.type)} quote of ${fmtPrice(quote?.value)}`}; time in quasi-coupon periods.</p>` : ""}
      ${cv ? `<p><span class="tag curve">Curve basis</span> discounts on <strong>${esc(cv.curve_id)}</strong> (snapshot ${esc(cv.snapshot_id)}) with Z-spread ${fmtBp(cv.z_spread)}. ${zs?.status === "OK" ? `A spread of ${fmtBp(zs.value)} over this curve reproduces the quote.` : ""}</p>` : ""}
      <p>DV01: price fall per 100 face for a +1 bp move. Duration and convexity in years.</p>
    </div>`;

  // Cash flows: chart and table share one list.
  const settlement = r.settlement_date;
  const pvKey = yv ? "yield" : "curve";
  const flows = r.cashflows.map((f) => {
    const entitled = f.eligibility === "ELIGIBLE";
    const pending = entitled && f.contractual_date <= settlement;
    const pv = f[`${pvKey}_pv_per_100`];
    const df = f[`${pvKey}_discount_factor`];
    return { ...f, entitled, pending, pv: entitled ? pv : null, df: entitled ? df : null,
      time: Date.parse(f.payment_date), date: f.payment_date, amount: f.amount_per_100,
      tooltip: `<b>${f.kind === "coupon" ? "Coupon" : "Principal"}</b> paid ${fmtDate(f.payment_date)}<br>
        Amount <span class="tnum">${fmtPrice(f.amount_per_100)}</span> per 100<br>
        ${entitled ? `PV (${pvKey} basis) <span class="tnum">${fmtPrice(pv)}</span>` : esc(ENTITLEMENT[f.eligibility]?.[0] || f.eligibility)}
        ${pending ? "<br>Accrual ended; payment still pending" : ""}` };
  });
  state.pricingFlows = { flows, settlement, pvKey, bond: r.bond_id, dirty: primary?.dirty_price };
  drawCashFlows();
  $("cf-legend").innerHTML = `
    <li><span class="sw coupon"></span>Coupon owed to buyer</li>
    <li><span class="sw principal"></span>Principal owed to buyer</li>
    <li><span class="sw inactive"></span>Not owed: paid before settlement or ex-coupon</li>
    <li><span class="sw pv"></span>Present value (${pvKey} basis)</li>
    <li><span class="sw line"></span>Settlement date</li>`;
  renderCashFlowTable();
}

function drawCashFlows() {
  const d = state.pricingFlows;
  if (!d) return;
  const owed = d.flows.filter((f) => f.entitled);
  state.charts.cf = () => cashFlowChart($("cf-chart"), {
    flows: d.flows, settlement: d.settlement, zoom: $("cf-zoom").checked, fmtAmount: fmtNum, fmtDate,
    label: `Cash flows of ${d.bond}: ${owed.length} of ${d.flows.length} payments owed to the buyer at settlement ${fmtDate(d.settlement)}. Amounts per 100 original face. The same data is in the cash-flow detail table.`,
  });
  state.charts.cf();
}

const CF_COLUMNS = [
  { key: "kind", label: "Type" },
  { key: "accrual_start", label: "Accrual start" },
  { key: "accrual_end", label: "Accrual end" },
  { key: "payment_date", label: "Payment date" },
  { key: "amount", label: "Amount", num: true },
  { key: "df", label: "Discount factor", num: true },
  { key: "pv", label: "Present value", num: true },
  { key: "eligibility", label: "Entitlement" },
];

function renderCashFlowTable() {
  const d = state.pricingFlows;
  if (!d) return;
  const { key, dir } = state.sort;
  const sign = dir === "ascending" ? 1 : -1;
  const rows = [...d.flows].sort((a, b) => {
    const x = a[key] ?? (a.kind === "principal" && key.startsWith("accrual") ? "" : null);
    const y = b[key] ?? (b.kind === "principal" && key.startsWith("accrual") ? "" : null);
    if (x == null && y == null) return 0;
    if (x == null) return 1;
    if (y == null) return -1;
    return (x < y ? -1 : x > y ? 1 : 0) * sign || (a.time - b.time);
  });
  const total = d.flows.reduce((s, f) => s + (f.pv ?? 0), 0);
  $("cf-table").innerHTML = `
    <caption class="sr-only">Cash flows of ${esc(d.bond)}, per 100 original face, present values on the ${d.pvKey} basis</caption>
    ${sortableHead(CF_COLUMNS, state.sort, true, "cf")}
    <tbody>${rows.map((f) => {
      const [label, cls] = ENTITLEMENT[f.eligibility] || [f.eligibility, ""];
      return `<tr class="${f.entitled ? "" : "muted"}">
        <th scope="row"><span class="kind-dot ${f.kind}" aria-hidden="true"></span>${f.kind === "coupon" ? "Coupon" : "Principal"}${f.irregular_period ? ' <span class="chip">Irregular</span>' : ""}</th>
        <td class="num">${f.accrual_start ? fmtDate(f.accrual_start) : "—"}</td>
        <td class="num">${f.accrual_end ? fmtDate(f.accrual_end) : "—"}</td>
        <td class="num">${fmtDate(f.payment_date)}${f.payment_date !== f.contractual_date ? `<br><span class="hint">due ${fmtDate(f.contractual_date)}</span>` : ""}</td>
        <td class="num">${fmtPrice(f.amount)}</td>
        <td class="num">${f.df == null ? "—" : fmtNum(f.df, 6)}</td>
        <td class="num">${f.pv == null ? "—" : fmtPrice(f.pv)}</td>
        <td><span class="chip ${cls}">${esc(label)}</span>${f.pending ? ' <span class="chip chip-info">Payment pending</span>' : ""}</td>
      </tr>`;
    }).join("")}</tbody>
    <tfoot><tr><th scope="row" colspan="6">Sum of present values (= dirty price, ${d.pvKey} basis)</th><td class="num">${fmtPrice(total)}</td><td></td></tr></tfoot>`;
  $("cf-table-sub").textContent = `${d.flows.filter((f) => f.entitled).length} of ${d.flows.length} payments owed to the buyer · per 100 original face · select a column heading to sort`;
}

// ================================================================= Portfolio
function describeScenario(id) {
  const s = (state.meta.scenarios || []).find((x) => x.id === id);
  if (!s) return "";
  const bp = (v) => `${v > 0 ? "+" : v < 0 ? MINUS : ""}${fmtNum(Math.abs(v), 0)} bp`;
  const parts = [];
  if (s.parallel_bp) parts.push(`Parallel ${bp(s.parallel_bp)}`);
  if (s.tenor_shifts_bp?.length) parts.push(s.tenor_shifts_bp.map((t) => `${fmtNum(t.years, 0)}y ${bp(t.bp)}`).join(" → "));
  if (s.spread_bp) parts.push(`Spread ${bp(s.spread_bp)}`);
  if (s.currency) parts.push(`${s.currency} only`);
  return parts.join(", ") || "No shock (base reproduction)";
}

function buildPortfolio() {
  const raw = $("workers").value.trim();
  if (!/^\d+$/.test(raw) || +raw < 1 || +raw > 64) throw new InputError("workers", "Workers must be a whole number from 1 to 64");
  return { portfolio: $("portfolio-file").value, workers: +raw };
}

function runPortfolio() {
  return runEngine("portfolio", "/api/portfolio", buildPortfolio, renderPortfolio);
}

function renderPortfolio(data, resp, alerts) {
  state.portfolioData = data;
  const ids = data.scenario_totals.map((s) => s.scenario_id);
  if (!ids.includes(state.portfolio.scenario)) state.portfolio.scenario = ids.find((i) => i !== "zero-shock") ?? ids[0] ?? null;
  const currencies = data.base_totals.by_currency.map((c) => c.currency);
  if (!currencies.includes(state.portfolio.currency)) state.portfolio.currency = currencies[0] ?? null;
  if (data.failed_positions > 0) {
    const n = data.positions?.length ?? data.failed_positions;
    alerts.insertAdjacentHTML("beforeend", alertHtml("warn", `${data.failed_positions} of ${n} positions failed`,
      "<p>Failed positions are excluded from the totals, which are marked incomplete. Each reason is listed in the positions table.</p>"));
  }
  if (data.note === "EMPTY_PORTFOLIO") alerts.insertAdjacentHTML("beforeend", alertHtml("info", "The portfolio has no positions"));
  drawPortfolio();
}

function drawPortfolio() {
  const data = state.portfolioData;
  if (!data) return;
  const sid = state.portfolio.scenario;
  const ccy = state.portfolio.currency;
  const scen = data.scenario_totals.find((s) => s.scenario_id === sid);
  const unknown = data.failed_positions_with_unknown_currency || 0;

  $("currency-cards").innerHTML = data.base_totals.by_currency.map((b) => {
    const s = scen?.by_currency.find((c) => c.currency === b.currency);
    const complete = b.complete && (s?.complete ?? true);
    return `<div class="kpi ${complete ? "" : "kpi-warn"}">
      <div class="kpi-label"><span>${esc(b.currency)} positions</span>${complete ? '<span class="chip chip-ok">Complete</span>' : '<span class="chip chip-warn">Incomplete</span>'}</div>
      <div class="kpi-value small">${s ? signed(s.change_vs_base, (v) => fmtMoney(v, b.currency)) : "—"}</div>
      <div class="kpi-unit">Change vs base under <strong>${esc(sid)}</strong></div>
      <dl class="rows">
        <dt>Base value</dt><dd>${fmtMoney(b.value, b.currency)}</dd>
        <dt>Scenario value</dt><dd>${s ? fmtMoney(s.value, b.currency) : "—"}</dd>
        <dt>DV01 (base)</dt><dd>${fmtMoney(b.dv01_value, b.currency)}</dd>
        <dt>Positions</dt><dd>${b.positions_included} valued${b.positions_failed ? `, ${b.positions_failed} failed` : ""}</dd>
      </dl>${unknown && !b.positions_failed ? `<p class="kpi-unit">Incomplete because ${unknown} failed position${unknown > 1 ? "s have" : " has"} no known currency and could belong to this total.</p>` : ""}</div>`;
  }).join("") || `<div class="kpi"><div class="kpi-value undefined">No valued positions</div></div>`;

  // Currency toggle for the chart (values in different currencies are never mixed).
  const currencies = data.base_totals.by_currency.map((c) => c.currency);
  $("currency-toggle").innerHTML = currencies.map((c) =>
    `<input type="radio" name="chart-ccy" id="ccy-${esc(c)}" value="${esc(c)}" ${c === ccy ? "checked" : ""}><label for="ccy-${esc(c)}">${esc(c)}</label>`).join("");
  $("currency-toggle").hidden = currencies.length < 2;
  $("scenario-chart-sub").textContent = ccy ? `Change in ${ccy} portfolio value, ${ccy}` : "";

  const rows = data.scenario_totals.map((s) => {
    const t = s.by_currency.find((c) => c.currency === ccy);
    return { id: s.scenario_id, label: s.scenario_id, value: t ? t.change_vs_base : null, selected: s.scenario_id === sid,
      missing: "not valued",
      tooltip: `<b>${esc(s.scenario_id)}</b><br>${esc(describeScenario(s.scenario_id))}<br>` +
        (t ? `Value <span class="tnum">${fmtMoney(t.value, ccy)}</span><br>Change <span class="tnum">${fmtMoney(t.change_vs_base, ccy)}</span>${t.complete ? "" : "<br>Incomplete total"}` : "No positions") };
  });
  state.charts.scenarios = () => divergingBars($("scenario-chart"), {
    rows, fmt: (v) => fmtNum(v, rows.some((r) => Math.abs(r.value ?? 0) >= 100) ? 0 : 2), unit: ccy ? `${ccy}` : "",
    onSelect: selectScenario,
    label: `Change in ${ccy} portfolio value by scenario; ${sid} selected. The values are listed in the scenario list and positions table.`,
  });
  state.charts.scenarios();

  $("scenario-list").innerHTML = `<legend class="sr-only">Scenario to inspect</legend>` + rows.map((r, i) => `
    <label class="scenario-option">
      <input type="radio" name="scenario" value="${esc(r.id)}" ${r.selected ? "checked" : ""}>
      <span class="name">${esc(r.id)}</span>
      <span class="chg">${r.value == null ? "—" : signed(r.value, (v) => fmtMoney(v, ccy))}</span>
      <span class="desc">${esc(describeScenario(r.id))}</span>
    </label>`).join("");

  const errors = new Map((data.errors || []).filter((e) => !e.scenario_id).map((e) => [e.position_id + "\u0000" + e.bond_id, e]));
  const scenarioErrors = (data.errors || []).filter((e) => e.scenario_id === sid);
  const positions = data.positions || [];
  let failed = 0;
  const body = positions.map((p) => {
    if (p.status === "FAILED") {
      failed += 1;
      const e = errors.get(p.position_id + "\u0000" + p.bond_id) || { code: p.error_code };
      return `<tr class="failed"><th scope="row">${esc(p.position_id)}</th><td>${esc(p.bond_id)}</td><td>—</td>
        <td colspan="6" class="reason"><code>${esc(e.code)}</code>${e.field ? ` in <code>${esc(e.field)}</code>` : ""}: ${esc(e.message || "")}</td>
        <td><span class="chip chip-bad">Failed</span></td></tr>`;
    }
    const s = p.scenarios.find((x) => x.scenario_id === sid);
    const closed = p.status === "CLOSED";
    const sFailed = s && s.status === "FAILED";
    return `<tr><th scope="row">${esc(p.position_id)}</th><td>${esc(p.bond_id)}</td><td>${esc(p.currency)}</td>
      <td class="num">${fmtNum(p.quantity_face, 0)}</td>
      <td class="num">${closed ? "—" : fmtPrice(p.base.dirty_price)}</td>
      <td class="num">${sFailed || closed ? "—" : fmtPrice(s?.dirty_price)}</td>
      <td class="num">${fmtMoney(p.base.value, p.currency)}</td>
      <td class="num">${sFailed ? "—" : fmtMoney(s?.value, p.currency)}</td>
      <td class="num">${sFailed ? "—" : signed(s?.change_vs_base, (v) => fmtMoney(v, p.currency))}</td>
      <td>${sFailed ? '<span class="chip chip-bad">Scenario failed</span>' : closed ? '<span class="chip">Closed</span>' : '<span class="chip chip-ok">Valued</span>'}</td></tr>`;
  }).join("");
  $("positions-table").innerHTML = `
    <caption class="sr-only">Position results under scenario ${esc(sid)}; values in each position's currency</caption>
    <thead><tr><th scope="col">Position</th><th scope="col">Bond</th><th scope="col">Ccy</th><th scope="col" class="num">Quantity (face)</th>
      <th scope="col" class="num">Base dirty</th><th scope="col" class="num">Scenario dirty</th><th scope="col" class="num">Base value</th>
      <th scope="col" class="num">Scenario value</th><th scope="col" class="num">Change</th><th scope="col">Status</th></tr></thead>
    <tbody>${body || `<tr><td colspan="10" class="empty-state">No positions</td></tr>`}</tbody>`;
  $("positions-sub").textContent = `Scenario ${sid}: ${describeScenario(sid)} · dirty prices per 100 original face · values in each position's currency` +
    (failed ? ` · ${failed} failed position${failed > 1 ? "s" : ""} shown with the reason` : "") +
    (scenarioErrors.length ? ` · ${scenarioErrors.length} valuation(s) failed in this scenario` : "");
}

function selectScenario(id) {
  state.portfolio.scenario = id;
  drawPortfolio();
  announce(`Scenario ${id} selected`);
}

// ================================================================= Auction
function buildAuction() {
  return { book: $("book-file").value, size: parseNumber("auction-size", "Requested size") };
}

function runAuction() {
  return runEngine("auction", "/api/demand", buildAuction, renderAuction);
}

function renderAuction(data, resp, alerts) {
  const x = data.sizes[0];
  const levels = data.demand_curve;
  $("size-hint").textContent = `In ${data.quantity_unit}`;
  const statusChip = { FILLED: ["Fully subscribed", "chip-ok"], UNDERSUBSCRIBED: ["Undersubscribed", "chip-bad"], ZERO_SIZE: ["No size requested", ""], NO_BIDS: ["No bids", "chip-bad"] }[x.status] || [x.status, ""];
  $("book-strip").innerHTML = `
    <div class="ident">${esc(data.book_id)} ${data.book_coverage === "partial" ? '<span class="chip chip-warn">Partial book</span>' : '<span class="chip chip-ok">Complete book</span>'}
      <span class="chip ${statusChip[1]}">${esc(statusChip[0])}</span></div>
    <dl>
      <div><dt>Security</dt><dd>${esc(data.security_id)}</dd></div>
      <div><dt>Quantity</dt><dd>${esc(data.quantity_unit)}</dd></div>
      <div><dt>Price</dt><dd>${esc(data.price_basis)}</dd></div>
      <div><dt>Demand in supplied bids</dt><dd>${fmtQty(data.total_demand_in_supplied_bids)}</dd></div>
    </dl>`;
  if (data.book_coverage === "partial")
    alerts.insertAdjacentHTML("beforeend", alertHtml("warn", "Partial book coverage", `<p>${esc(data.coverage_note)}. Unfilled quantity means unknown demand, not zero demand.</p>`));
  if (x.status === "UNDERSUBSCRIBED")
    alerts.insertAdjacentHTML("beforeend", alertHtml("error", `Undersubscribed: ${fmtQty(x.unfilled)} of ${fmtQty(x.requested)} unfilled`,
      "<p>The supplied bids cannot absorb the requested size, so there is no uniform clearing price. The marginal bid and pay-as-bid VWAP describe the part that was filled.</p>"));

  const why = { UNDERSUBSCRIBED: "undersubscribed: no full-clear price", ZERO_SIZE: "no size requested", NO_BIDS: "the book has no bids" }[x.status] || "not defined";
  const opt = (v, f) => (v == null ? null : f(v));
  const card = (label, v, unit, cls = "") => v == null
    ? kpi({ label, value: "Not defined", valueCls: "undefined", unit: why })
    : kpi({ label, value: v, unit, cls });
  $("auction-kpis").innerHTML = [
    card("Filled", fmtQty(x.filled), data.quantity_unit, "primary"),
    card("Unfilled", fmtQty(x.unfilled), x.unfilled > 0 ? `<strong>${esc(data.quantity_unit)} not placed</strong>` : data.quantity_unit, x.unfilled > 0 ? "kpi-alert" : ""),
    card("Marginal bid", opt(x.marginal_bid_price, fmtPrice), "price of the last unit filled"),
    card("Uniform clearing price", opt(x.uniform_price_clearing_price, fmtPrice), "every winner pays this"),
    card("Pay-as-bid VWAP", opt(x.pay_as_bid_vwap, fmtPrice), "each fill at its own bid"),
    card("Cut-off pro-rata", opt(x.cutoff_pro_rata_ratio, (v) => `${fmtNum(v * 100, 2)}%`), "share of the marginal level filled"),
  ].join("");

  const marginal = x.marginal_bid_price;
  state.auctionChart = { levels, x, partial: data.book_coverage === "partial", unit: data.quantity_unit, book: data.book_id };
  drawAuction();
  $("demand-chart-sub").textContent = `Price per 100 against cumulative quantity (${data.quantity_unit})`;
  $("demand-legend").innerHTML = `
    <li><span class="sw line"></span>Requested size, marginal bid</li>
    <li><span class="sw fill"></span>Filled quantity</li>
    ${x.unfilled > 0 ? (data.book_coverage === "partial" ? '<li><span class="sw unknown"></span>Beyond the supplied bids: depth unknown</li>' : '<li><span class="sw unfilled"></span>Unfilled: no bids</li>') : ""}`;

  const el = data.level_elasticity || [];
  $("ladder-table").innerHTML = `
    <caption class="sr-only">Bid ladder for ${esc(data.book_id)}, prices per 100, quantities in ${esc(data.quantity_unit)}</caption>
    <thead><tr><th scope="col" class="num">Price</th><th scope="col" class="num">Quantity</th><th scope="col" class="num">Cumulative</th><th scope="col" class="num">Bids</th><th scope="col" class="num">Arc elasticity</th></tr></thead>
    <tbody>${levels.map((l, i) => {
      const e = el[i];
      const isMarginal = marginal != null && l.price === marginal;
      const elText = !e ? `<span class="hint" title="no lower level">n/a</span>` : e.arc_elasticity != null ? fmtNum(e.arc_elasticity, 1) : `<span class="hint">Undefined: ${esc(e.status.replace(/^UNDEFINED_/, "").replace(/_/g, " ").toLowerCase())}</span>`;
      return `<tr class="${isMarginal ? "highlight" : ""}"><th scope="row" class="num">${isMarginal ? '<span class="marginal-mark" aria-hidden="true">▸ </span><span class="sr-only">marginal level, </span>' : ""}${fmtPrice(l.price)}</th>
        <td class="num">${fmtQty(l.incremental_quantity)}</td><td class="num">${fmtQty(l.cumulative_quantity)}</td>
        <td class="num">${l.bid_count}</td><td class="num">${elText}</td></tr>`;
    }).join("") || `<tr><td colspan="5" class="empty-state">No bids</td></tr>`}</tbody>`;

  if (x.allocations_by_bid) {
    $("alloc-sub").textContent = `Size ${fmtQty(x.requested)} · price priority, pro-rata at the cut-off · ${data.quantity_unit}`;
    const total = x.allocations_by_bid.reduce((s, a) => s + a.allocated, 0);
    $("alloc-table").innerHTML = `
      <caption class="sr-only">Allocation by bid for size ${fmtQty(x.requested)}</caption>
      <thead><tr><th scope="col">Bidder</th><th scope="col" class="num">Input row</th><th scope="col" class="num">Bid price</th><th scope="col" class="num">Bid quantity</th><th scope="col" class="num">Allocated</th><th scope="col" class="num">Filled</th></tr></thead>
      <tbody>${x.allocations_by_bid.map((a) => `<tr><th scope="row">${esc(a.bidder)}</th><td class="num">${a.input_row}</td><td class="num">${fmtPrice(a.price)}</td>
        <td class="num">${fmtQty(a.bid_quantity)}</td><td class="num">${fmtQty(a.allocated)}</td><td class="num">${a.bid_quantity ? `${fmtNum((a.allocated / a.bid_quantity) * 100, 1)}%` : "—"}</td></tr>`).join("")
        || `<tr><td colspan="6" class="empty-state">Nothing allocated</td></tr>`}</tbody>
      <tfoot><tr><th scope="row" colspan="4">Total allocated</th><td class="num">${fmtQty(total)}</td><td></td></tr></tfoot>`;
  } else {
    $("alloc-sub").textContent = "";
    $("alloc-table").innerHTML = `<tbody><tr><td class="empty-state">${esc(x.allocation_note || "No bid-level allocation for this request.")}</td></tr></tbody>`;
  }
}

function drawAuction() {
  const a = state.auctionChart;
  if (!a) return;
  state.charts.demand = () => demandStep($("demand-chart"), {
    levels: a.levels.map((l) => ({ price: l.price, cumulative: l.cumulative_quantity,
      tooltip: `<b>Price ${fmtPrice(l.price)}</b><br>Cumulative <span class="tnum">${fmtQty(l.cumulative_quantity)}</span><br>At this level <span class="tnum">${fmtQty(l.incremental_quantity)}</span> (${l.bid_count} bid${l.bid_count === 1 ? "" : "s"})` })),
    requested: a.x.requested, filled: a.x.filled, marginal: a.x.marginal_bid_price, clearing: a.x.uniform_price_clearing_price,
    partial: a.partial, fmtQty, fmtPrice: (v) => fmtNum(v, 2),
    label: `Cumulative demand for ${a.book}: ${fmtQty(a.x.filled)} of ${fmtQty(a.x.requested)} ${a.unit} filled. The same data is in the bid ladder table.`,
  });
  state.charts.demand();
}

// ================================================================= shell
const BUILDERS = { pricing: buildPricing, portfolio: buildPortfolio, auction: buildAuction };
const RUNNERS = { pricing: runPricing, portfolio: runPortfolio, auction: runAuction };

function route(userNavigation) {
  const name = (location.hash.match(/^#\/(\w+)/) || [])[1];
  // Hashes that are not routes (such as #main from the skip link) keep the current view.
  if (userNavigation && !name && location.hash) return;
  const view = VIEWS[name] ? name : "pricing";
  state.view = view;
  for (const key of Object.keys(VIEWS)) $(`view-${key}`).hidden = key !== view;
  document.querySelectorAll(".nav a").forEach((a) => (a.dataset.view === view ? a.setAttribute("aria-current", "page") : a.removeAttribute("aria-current")));
  $("view-title").textContent = VIEWS[view].title;
  document.title = `${VIEWS[view].title} · bondengine`;
  updateDownload();
  if (state.meta && !state.runs[view].signature && !state.runs[view].controller) RUNNERS[view]();
  if (userNavigation) $("main").focus({ preventScroll: false });
  requestAnimationFrame(redrawCharts);
}

function redrawCharts() {
  if (state.view === "pricing") state.charts.cf?.();
  if (state.view === "portfolio") state.charts.scenarios?.();
  if (state.view === "auction") state.charts.demand?.();
}

function fillSelect(id, items) {
  $(id).innerHTML = items.map((i) => `<option value="${esc(i.file)}">${esc(i.label)} (${esc(i.file)})</option>`).join("");
}

async function init() {
  let meta;
  try {
    const r = await api("/api/meta");
    if (r.status !== 200) throw new Error(`status ${r.status}`);
    meta = r.data;
  } catch (e) {
    $("engine-status").innerHTML = `<span class="dot off"></span>Adapter not reachable`;
    $("pricing-alerts").innerHTML = alertHtml("error", "Cannot reach the dashboard server", "<p>Start it with <code>python3 dashboard/server.py</code> and reload.</p>");
    return;
  }
  state.meta = meta;
  $("engine-status").innerHTML = `<span class="dot"></span>${esc(meta.engine.version || "bondengine")} connected<br><span class="engine-path"><code>${esc(meta.engine.path)}</code><br>data: <code>${esc(meta.data_directory)}</code></span>`;
  const snap = meta.snapshot;
  $("sample-chip").textContent = meta.sample_data ? "Sample data" : "Custom data";
  $("sample-chip").className = meta.sample_data ? "chip chip-sample" : "chip chip-info";
  $("snapshot-label").innerHTML = snap.id ? `Market snapshot <strong>${esc(snap.id)}</strong> · as of <time datetime="${esc(snap.as_of)}">${fmtDate(snap.as_of)}</time>` : "No market snapshot";
  if (snap.description) $("snapshot-label").title = snap.description;

  fillSelect("portfolio-file", meta.portfolios);
  fillSelect("book-file", meta.books);
  $("settlement").value = meta.default_settlement || snap.as_of || "";

  initCombobox();
  const first = meta.bonds.find((b) => b.id === "FIX-2031") || meta.bonds[0];

  // Events.
  $("pricing-form").addEventListener("submit", (e) => { e.preventDefault(); runPricing(); });
  $("portfolio-form").addEventListener("submit", (e) => { e.preventDefault(); runPortfolio(); });
  $("auction-form").addEventListener("submit", (e) => { e.preventDefault(); runAuction(); });
  document.querySelectorAll('input[name="quote-type"]').forEach((r) => r.addEventListener("change", () => {
    updateQuoteUnit();
    $("quote-source").textContent = "Your quote";
    markStale("pricing", false);
  }));
  for (const [id, view] of [["settlement", "pricing"], ["quote-value", "pricing"], ["workers", "portfolio"], ["auction-size", "auction"]])
    $(id).addEventListener("input", () => {
      $(id).removeAttribute("aria-invalid");
      if (id === "quote-value") rememberEnteredQuote();
      if (id === "settlement") updateQuoteDateWarning();
      markStale(view, false);
    });
  $("portfolio-file").addEventListener("change", runPortfolio);
  $("book-file").addEventListener("change", runAuction);
  $("cf-zoom").addEventListener("change", drawCashFlows);
  $("currency-toggle").addEventListener("change", (e) => {
    state.portfolio.currency = e.target.value;
    drawPortfolio();
    $(`ccy-${e.target.value}`)?.focus();
  });
  $("scenario-list").addEventListener("change", (e) => {
    if (e.target.name !== "scenario") return;
    selectScenario(e.target.value);
    document.querySelector(`#scenario-list input[value="${CSS.escape(e.target.value)}"]`)?.focus();
  });
  document.addEventListener("click", (e) => {
    const btn = e.target.closest(".sort-btn[data-table=cf]");
    if (!btn) return;
    const key = btn.dataset.key;
    state.sort = { key, dir: state.sort.key === key && state.sort.dir === "ascending" ? "descending" : "ascending" };
    renderCashFlowTable();
    document.querySelector(`.sort-btn[data-table=cf][data-key="${key}"]`)?.focus();
    announce(`Sorted by ${CF_COLUMNS.find((c) => c.key === key).label}, ${state.sort.dir}`);
  });
  $("download-json").addEventListener("click", downloadJson);
  document.querySelector(".skip-link").addEventListener("click", (e) => {
    e.preventDefault();
    $("main").focus();
  });
  window.addEventListener("hashchange", () => route(true));
  let pending = null;
  let lastWidth = 0;
  new ResizeObserver(([entry]) => {
    const w = Math.round(entry.contentRect.width);
    if (w === lastWidth) return; // redraw on width changes only
    lastWidth = w;
    cancelAnimationFrame(pending);
    pending = requestAnimationFrame(redrawCharts);
  }).observe($("main"));

  chooseBond(first, { run: false });
  route(false);
}

init();
