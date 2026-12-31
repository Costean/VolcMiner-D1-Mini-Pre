/* Costean OS D1 dashboard — copper theme. Author: Costean OS */
(function () {
  const $ = (s, el) => (el || document).querySelector(s);
  const $$ = (s, el) => Array.from((el || document).querySelectorAll(s));

  function fmtHash(v) {
    const n = Number(v);
    if (!isFinite(n)) return "—";
    if (n >= 1e6) return (n / 1e6).toFixed(2) + " TH/s";
    if (n >= 1e3) return (n / 1e3).toFixed(2) + " GH/s";
    return n.toFixed(2) + " MH/s";
  }
  function fmtUptime(sec) {
    sec = Math.floor(Number(sec) || 0);
    const d = Math.floor(sec / 86400);
    const h = Math.floor((sec % 86400) / 3600);
    const m = Math.floor((sec % 3600) / 60);
    const s = sec % 60;
    if (d) return d + "d " + h + "h";
    if (h) return h + "h " + m + "m";
    return m + "m " + s + "s";
  }
  function fmtLat(ms) {
    if (ms == null || ms === "" || ms === undefined) return { text: "—", cls: "mute" };
    const n = Number(ms);
    if (!isFinite(n) || n < 0) return { text: "unreachable", cls: "lat-bad" };
    let cls = "lat-good";
    if (n > 150) cls = "lat-ok";
    if (n > 400) cls = "lat-bad";
    return { text: Math.round(n) + " ms", cls };
  }
  function spark(samples) {
    // samples: array of numbers; -1 = gap
    if (!samples || !samples.length) return "";
    const w = 72, h = 18;
    const good = samples.filter((x) => x >= 0);
    if (!good.length) return "";
    const max = Math.max.apply(null, good.concat([1]));
    let d = "";
    samples.forEach((v, i) => {
      if (v < 0) return;
      const x = (i / Math.max(samples.length - 1, 1)) * (w - 2) + 1;
      const y = h - 2 - ((v / max) * (h - 4));
      d += (d ? " L" : "M") + x.toFixed(1) + " " + y.toFixed(1);
    });
    if (!d) return "";
    return '<svg class="spark" width="' + w + '" height="' + h + '" viewBox="0 0 ' + w + " " + h + '"><path d="' + d + '" fill="none" stroke="var(--acc2)" stroke-width="1.5"/></svg>';
  }

  async function getText(url) {
    const r = await fetch(url, { cache: "no-store" });
    return r.text();
  }
  async function getJSON(url) {
    const t = await getText(url);
    try { return JSON.parse(t); } catch (e) { return { raw: t }; }
  }

  $$("#nav button").forEach((btn) => {
    btn.addEventListener("click", () => {
      $$("#nav button").forEach((b) => b.classList.remove("active"));
      btn.classList.add("active");
      $$(".page").forEach((p) => p.classList.remove("active"));
      $("#page-" + btn.dataset.page).classList.add("active");
      if (btn.dataset.page === "pools") loadPoolsForm();
      if (btn.dataset.page === "split") loadSplit();
      if (btn.dataset.page === "schedule") loadSchedule();
      if (btn.dataset.page === "network") loadNetwork();
      if (btn.dataset.page === "settings") { loadAlerts(); loadPowerForm(); }
      if (btn.dataset.page === "system") loadSystem();
    });
  });

  function card(label, value, extra) {
    return '<div class="card c-cyan"><div class="label">' + label + '</div><div class="value">' + value + (extra || "") + "</div></div>";
  }

  function safe(fn) { try { fn(); } catch (e) { /* one bad section must not blank the rest */ } }
  // cgminer load-balance writes "quota":"N;url" instead of "url".
  function poolUrl(p) {
    if (!p) return "";
    if (p.url) return p.url;
    if (typeof p.quota === "string") {
      const i = p.quota.indexOf(";");
      if (i >= 0) return p.quota.slice(i + 1);
    }
    return "";
  }
  function shareParts(pcts, pools) {
    const labels = [];
    (pcts || []).forEach((n) => {
      if (Number(n) > 0) labels.push(Number(n) + "%");
    });
    const text = labels.length ? labels.join(" / ") : "—";
    const diffs = (pools || []).map((p) => Number(p.diff_accepted) || 0);
    const accs = (pools || []).map((p) => Number(p.accepted) || 0);
    const use = diffs.some((d) => d > 0) ? diffs : accs;
    const tot = use.reduce((a, b) => a + b, 0);
    let actual = "";
    if (tot > 0) {
      const shown = use.map((v, i) => {
        if (Number((pcts || [])[i]) > 0 || v > 0) return (Math.round((v * 1000) / tot) / 10) + "%";
        return null;
      }).filter(Boolean);
      actual = shown.join(" / ");
    }
    return { text, actual, total: tot };
  }
  function runtimeStrategy(split) {
    return String((split && split.strategy) || "");
  }
  function isLoadBalanceRuntime(split) {
    const s = runtimeStrategy(split);
    return /load\s*balance/i.test(s) || /^balance$/i.test(s.trim());
  }
  function isFailoverRuntime(split) {
    return /failover/i.test(runtimeStrategy(split));
  }
  function poolIsActive(p) {
    if (!p) return false;
    if (p.stratum_active === true || p.stratum_active === 1 || p.stratum_active === "1") return true;
    if (Number(p.getworks) > 0 && /Alive/i.test(String(p.status || ""))) return true;
    return false;
  }
  function splitMismatch(split) {
    if (!split) return false;
    if (split.mismatch === 1 || split.mismatch === "1" || split.mismatch === true) return true;
    const enOn = (split.enabled === 1 || split.enabled === "1");
    if (!enOn) return false;
    const s = runtimeStrategy(split);
    if (!s || s === "unknown") return false;
    return !isLoadBalanceRuntime(split);
  }

  function fmtFans(fans) {
    if (fans == null || fans === "") return "—";
    if (typeof fans === "string") return fans || "—";
    const list = fans.list || [];
    const shown = list.filter((f) => Number(f.rpm) > 0);
    if (!shown.length) return "—";
    return shown.map((f) => "Fan " + f.id + ": " + f.rpm + " RPM").join(" · ");
  }
  function fmtCount(n) {
    if (n == null || n === "") return "—";
    const x = Number(n);
    if (!isFinite(x)) return "—";
    return String(Math.round(x));
  }
  function updateBlockBanner(blocks) {
    const el = $("#block-banner");
    const detail = $("#block-banner-detail");
    if (!el) return;
    const ev = blocks && blocks.last;
    if (!ev || ev.ts == null || ev.ts === 0) {
      el.hidden = true;
      return;
    }
    const key = "costean-block-dismissed-" + ev.ts;
    try {
      if (window.localStorage && localStorage.getItem(key) === "1") {
        el.hidden = true;
        return;
      }
    } catch (e) { /* private mode */ }
    const when = ev.when || (ev.ts ? new Date(Number(ev.ts) * 1000).toLocaleString() : "");
    const pool = ev.pool || "";
    const user = ev.user || "";
    const bits = [];
    if (when) bits.push(when);
    if (pool) bits.push(pool);
    if (user) bits.push(user);
    if (ev.delta && Number(ev.delta) > 1) bits.push("+" + ev.delta + " blocks");
    if (detail) detail.textContent = bits.join(" · ");
    el.hidden = false;
    el.dataset.ts = String(ev.ts);
    const btn = $("#block-banner-dismiss");
    if (btn && !btn.dataset.bound) {
      btn.dataset.bound = "1";
      btn.addEventListener("click", () => {
        const ts = el.dataset.ts;
        try { if (window.localStorage && ts) localStorage.setItem("costean-block-dismissed-" + ts, "1"); } catch (e) {}
        el.hidden = true;
      });
    }
  }

  async function refreshDashboard() {
    let data;
    try {
      data = await getJSON("/cgi-bin/costean/status.cgi");
    } catch (e) {
      safe(() => { $("#summary-cards").innerHTML = card("Status", "API unreachable"); });
      return;
    }
    if (data && data.raw) {
      safe(() => {
        const el = $("#summary-cards");
        if (el && !el.dataset.keep) el.innerHTML = card("Status", "Invalid status data");
      });
      return;
    }
    safe(() => {
      const el = $("#fw-footer");
      if (el && data.version) el.textContent = data.version;
    });
    safe(() => {
      const s = data.summary || {};
      const diff = (s.diff_accepted != null && Number(s.diff_accepted) > 0)
        ? '<small>diff ' + Number(s.diff_accepted).toLocaleString() + '</small>'
        : "";
      // "Hardware Errors"/chain_hw on this firmware are found shares, not errors.
      const found = (s.found != null ? s.found : s.hw);
      const b = data.blocks || {};
      const life = (b.lifetime != null) ? b.lifetime : 0;
      const sess = (b.session != null) ? b.session : (s.found_blocks != null ? s.found_blocks : 0);
      let blkExtra = "";
      if (Number(sess) > 0) blkExtra += '<small>this session ' + fmtCount(sess) + "</small>";
      const best = (b.best_share != null ? b.best_share : s.best_share);
      if (best != null && Number(best) > 0) {
        blkExtra += (blkExtra ? " " : "") + "<small>best share " + Number(best).toLocaleString() + "</small>";
      }
      $("#summary-cards").innerHTML = [
        card("Hashrate 5s", fmtHash(s.mhs_5s)),
        card("Hashrate avg", fmtHash(s.mhs_av)),
        card("Accepted", fmtCount(s.accepted), diff),
        card("Rejected", fmtCount(s.rejected)),
        card("Found", fmtCount(found)),
        card("Blocks found", fmtCount(life), blkExtra),
        card("Uptime", fmtUptime(s.elapsed)),
      ].join("");
    });

    safe(() => { updateBlockBanner(data.blocks); });

    const split = (data && data.split) || {};
    safe(() => {
      const strip = $("#split-strip");
      const enOn = (split.enabled === 1 || split.enabled === "1");
      if (enOn) {
        strip.style.display = "";
        const bar = $("#split-bar");
        bar.innerHTML =
          '<i class="p0" style="width:' + (split.pct0 || 0) + '%"></i>' +
          '<i class="p1" style="width:' + (split.pct1 || 0) + '%"></i>' +
          '<i class="p2" style="width:' + (split.pct2 || 0) + '%"></i>';
        const sh = shareParts([split.pct0, split.pct1, split.pct2], data.pools || []);
        const quotas = "quotas " + (split.pct0 || 0) + "/" + (split.pct1 || 0) + "/" + (split.pct2 || 0) + "%";
        let body;
        if (splitMismatch(split)) {
          const running = runtimeStrategy(split) || "Failover";
          body = '<span class="pill crit"><span class="dot crit"></span>Configured split but miner is running ' +
            running + "</span> · " + quotas;
        } else if (isLoadBalanceRuntime(split)) {
          body = "Mining both pools at once";
          if (sh.text && sh.text !== "—") body += " — " + sh.text;
          if (sh.actual) body += " · actual share " + sh.actual + " of accepted difficulty";
          body += ' · <span class="pill"><span class="dot ok"></span>Running: Load Balance</span> · ' + quotas;
        } else {
          body = "Configured split — waiting for miner strategy";
          if (split.strategy && split.strategy !== "unknown") body += " (" + split.strategy + ")";
          body += " · " + quotas;
        }
        $("#split-strip-body").innerHTML = body;
        $("#split-strip-body").classList.toggle("split-mismatch", splitMismatch(split));
      } else {
        strip.style.display = "none";
      }
    });

    const lat = (data && data.latency) || {};
    const hist = (data && data.latency_hist) || {};

    safe(() => {
      const tb = $("#chains-table tbody");
      tb.innerHTML = "";
      const chains = data.chains || [];
      chains.forEach((c) => {
        const st = Number(c.rate) > 0 ? '<span class="status-ok">hashing</span>' : '<span class="status-bad">idle/dead</span>';
        const temp = (c.temp == null || c.temp === "") ? "—" : (c.temp + " °C");
        const found = (c.found != null ? c.found : c.hw);
        tb.innerHTML += "<tr><td>" + c.id + "</td><td class=\"mono\">" + fmtHash(c.rate) + "</td><td>" +
          fmtCount(found) + "</td><td>" + temp +
          "</td><td>" + st + "</td></tr>";
      });
      if (!chains.length) {
        tb.innerHTML = '<tr><td colspan="5" class="mute">No chain data (miner starting or API down)</td></tr>';
      }
    });

    safe(() => {
      const pb = $("#pools-table tbody");
      pb.innerHTML = "";
      (data.pools || []).forEach((p, i) => {
        const st = p.status || "—";
        const cls = /Alive/i.test(st) ? "status-ok" : /Dead|Invalid/i.test(st) ? "status-bad" : "status-warn";
        const L = fmtLat(lat["pool" + i + "_ms"]);
        const sp = spark(hist["pool" + i] || []);
        const qcfg = Number([split.pct0, split.pct1, split.pct2][i]);
        const q = (split.enabled === 1 || split.enabled === "1")
          ? (isFinite(qcfg) ? qcfg : 0)
          : (p.quota != null ? Number(p.quota) : 0);
        const active = poolIsActive(p);
        pb.innerHTML += "<tr><td>" + (i + 1) + (active ? ' <span class="tag acc">active</span>' : "") + (q > 0 ? ' <span class="mute">' + q + "%</span>" : "") + "</td><td class=\"mono\">" + esc(poolUrl(p) || p.url || "") + protoTag(p.proto) + "</td><td>" +
          (p.user || "") + '</td><td class="' + cls + '">' + st + "</td><td>" +
          fmtCount(p.accepted) + "</td><td>" +
          fmtCount(p.rejected) + "</td><td>" + fmtDiffCell(p) + '</td><td class="' + L.cls + ' mono">' + L.text + sp + "</td></tr>";
      });
    });

    safe(() => {
      $("#fans").textContent = fmtFans(data.fans);
      $("#fans").classList.toggle("mute", fmtFans(data.fans) === "—");
    });
  }


  // costean.15: protocol badge, difficulty cell, protocol form helpers
  function esc(s) {
    return String(s == null ? "" : s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
  }
  function protoTag(pr) {
    if (pr === "tls") return ' <span class="tag acc" title="Encrypted through the on-miner TLS proxy">TLS</span>';
    if (pr === "sv2") return ' <span class="tag warn" title="Stratum V2 translator (experimental)">V2 exp.</span>';
    return "";
  }
  function fmtDiffNum(v) {
    const n = Number(v);
    if (!isFinite(n) || n <= 0) return "—";
    if (n >= 1e9) return (n / 1e9).toFixed(2) + "G";
    if (n >= 1e6) return (n / 1e6).toFixed(2) + "M";
    if (n >= 1e3) return (n / 1e3).toFixed(1) + "k";
    return n >= 1 ? n.toFixed(0) : n.toPrecision(3);
  }
  function fmtDiffCell(p) {
    return '<span class="mono">' + fmtDiffNum(p.diff_accepted) + '</span> <small class="mute">last ' + fmtDiffNum(p.last_share_diff) + "</small>";
  }
  function isMiningDutch(u) {
    return /(^|[\/.@])mining-dutch\.nl(:|\/|$)/i.test(u.replace(/^[a-z0-9+.-]*:\/\//i, "/"));
  }
  function mdHost(u) {
    const m = u.replace(/^[a-z0-9+.-]*:\/\//i, "").match(/^([^:\/]+)/);
    return m ? m[1] : "";
  }
  function applyProto(f, i, fromUser) {
    const sel = f["proto" + i];
    const pr = sel.value;
    $("#proto-tls-" + i).hidden = pr !== "tls";
    $("#proto-sv2-" + i).hidden = pr !== "sv2";
    const u = f["url" + i].value.trim();
    if (fromUser && pr === "tls" && u && isMiningDutch(u)) {
      // Mining-Dutch serves TLS on the same port as plain V1 (8888).
      f["url" + i].value = "stratum+ssl://" + mdHost(u) + ":8888";
    } else if (fromUser && pr === "v1" && /^stratum\+(ssl|tls):\/\//i.test(u)) {
      f["url" + i].value = u.replace(/^stratum\+(ssl|tls):\/\//i, "stratum+tcp://");
    }
  }

  async function loadPoolsForm() {
    const conf = await getJSON("/cgi-bin/costean/get_pools.cgi");
    const pools = (conf && conf.pools) || [];
    const f = $("#pools-form");
    for (let i = 1; i <= 3; i++) {
      const p = pools[i - 1] || {};
      f["url" + i].value = poolUrl(p);
      f["user" + i].value = p.user || "";
      f["pass" + i].value = p.pass || "";
    }
    const px = await getJSON("/cgi-bin/costean/get_proxy.cgi");
    const xp = (px && px.pools) || [];
    for (let i = 1; i <= 3; i++) {
      const x = xp[i - 1] || { proto: "v1" };
      const sel = f["proto" + i];
      sel.value = (x.proto === "tls" || x.proto === "sv2") ? x.proto : "v1";
      if (sel.value === "v1" && /^stratum\+(ssl|tls):\/\//i.test(f["url" + i].value)) sel.value = "tls";
      f["insecure" + i].checked = Number(x.insecure) === 1;
      f["sv2key" + i].value = x.sv2key || "";
      sel.onchange = () => applyProto(f, i, true);
      applyProto(f, i, false);
      const ps = $("#proto-status-" + i);
      if (ps) {
        ps.textContent = (x.proto === "tls" || x.proto === "sv2")
          ? "Proxy: " + (x.running ? "running" : "not running") + (x.state ? " · " + x.state : "") + (x.detail ? " · " + x.detail : "") + (x.restarts ? " · restarts " + x.restarts : "")
          : "";
      }
    }
    const st = await getJSON("/cgi-bin/costean/status.cgi");
    const lat = (st && st.latency) || {};
    for (let i = 0; i < 3; i++) {
      const L = fmtLat(lat["pool" + i + "_ms"]);
      const el = $("#lat-hint-" + (i + 1));
      if (el) {
        const checked = lat["pool" + i + "_checked"];
        const ago = checked ? Math.max(0, Math.floor(Date.now() / 1000 - Number(checked))) + "s ago" : "—";
        el.innerHTML = 'Latency: <span class="' + L.cls + '">' + L.text + "</span> · checked " + ago;
      }
    }
  }

  $("#pools-form").addEventListener("submit", async (ev) => {
    ev.preventDefault();
    const f = ev.target;
    const body = new URLSearchParams();
    for (let i = 1; i <= 3; i++) {
      body.set("url" + i, f["url" + i].value.trim());
      body.set("user" + i, f["user" + i].value.trim());
      body.set("pass" + i, f["pass" + i].value.trim());
      body.set("proto" + i, f["proto" + i].value);
      if (f["proto" + i].value === "tls" && f["insecure" + i].checked) body.set("insecure" + i, "1");
      if (f["proto" + i].value === "sv2") body.set("sv2key" + i, f["sv2key" + i].value.trim());
    }
    $("#pools-msg").textContent = "Saving…";
    const r = await fetch("/cgi-bin/costean/set_pools.cgi", {
      method: "POST",
      headers: { "Content-Type": "application/x-www-form-urlencoded" },
      body: body.toString(),
    });
    const t = await r.text();
    if (/^ok/i.test(t.trim())) {
      $("#pools-msg").textContent = /restart/i.test(t) ? "Saved. Miner restarting." : "Saved.";
    } else {
      $("#pools-msg").textContent = t;
    }
  });

  function pctRange(k) {
    return document.getElementById(k.replace("PCT", "pct") + "-range");
  }
  function syncPct(f) {
    ["PCT0", "PCT1", "PCT2"].forEach((k) => {
      const n = f[k];
      const r = pctRange(k);
      if (!n || !r) return;
      r.oninput = () => { n.value = r.value; updateSplitPreview(f); };
      n.oninput = () => { r.value = n.value; updateSplitPreview(f); };
    });
  }
  let splitNpools = 0;
  function evenPercents(n) {
    if (n <= 1) return [100, 0, 0];
    if (n === 2) return [50, 50, 0];
    return [34, 33, 33];
  }
  function updateSplitHint(f) {
    const hint = $("#split-enable-hint");
    if (!hint) return;
    const off = String(f.ENABLED.value) !== "1";
    hint.hidden = !off;
  }
  function updateSplitPreview(f) {
    const a = Number(f.PCT0.value) || 0, b = Number(f.PCT1.value) || 0, c = Number(f.PCT2.value) || 0;
    $("#pct0l").textContent = a + "%";
    $("#pct1l").textContent = b + "%";
    $("#pct2l").textContent = c + "%";
    $("#split-preview").innerHTML =
      '<i class="p0" style="width:' + a + '%"></i><i class="p1" style="width:' + b + '%"></i><i class="p2" style="width:' + c + '%"></i>';
    const sum = a + b + c;
    $("#split-sum").textContent = "total " + sum + "%" + (sum !== 100 ? " (should be 100 when enabled)" : "");
    $("#split-sum").className = "mute" + (sum !== 100 ? " warn" : "");
    updateSplitHint(f);
  }

  async function loadSplit() {
    const info = await getJSON("/cgi-bin/costean/split.cgi");
    const f = $("#split-form");
    const s = info.split || info;
    f.ENABLED.value = String(s.enabled != null ? s.enabled : 0);
    f.PCT0.value = s.pct0 != null ? s.pct0 : 50;
    f.PCT1.value = s.pct1 != null ? s.pct1 : 50;
    f.PCT2.value = s.pct2 != null ? s.pct2 : 0;
    const r0 = pctRange("PCT0"), r1 = pctRange("PCT1"), r2 = pctRange("PCT2");
    if (r0) r0.value = f.PCT0.value;
    if (r1) r1.value = f.PCT1.value;
    if (r2) r2.value = f.PCT2.value;
    syncPct(f);
    if (s.npools != null) splitNpools = Number(s.npools) || 0;
    updateSplitPreview(f);
    const sh = shareParts([s.pct0, s.pct1, s.pct2], s.shares || []);
    const liveEl = $("#split-live");
    let live;
    if (s.enabled === 1 || s.enabled === "1") {
      if (splitMismatch(s)) {
        live = "Configured split but miner is running " + (s.strategy || "Failover");
      } else if (isLoadBalanceRuntime(s)) {
        live = "Running: Load Balance — " + sh.text;
        if (sh.actual) live += " · actual share " + sh.actual + " of accepted difficulty";
      } else {
        live = "Configured split — waiting for miner strategy";
        if (s.strategy && s.strategy !== "unknown") live += " (" + s.strategy + ")";
      }
    } else {
      live = "Split off — normal failover";
    }
    liveEl.textContent = "Status: " + live;
    liveEl.classList.toggle("split-mismatch", !!(s.enabled === 1 || s.enabled === "1") && splitMismatch(s));
  }

  $("#split-even").addEventListener("click", () => {
    const f = $("#split-form");
    const ev = evenPercents(splitNpools);
    f.PCT0.value = ev[0]; f.PCT1.value = ev[1]; f.PCT2.value = ev[2];
    const r0 = pctRange("PCT0"), r1 = pctRange("PCT1"), r2 = pctRange("PCT2");
    if (r0) r0.value = ev[0];
    if (r1) r1.value = ev[1];
    if (r2) r2.value = ev[2];
    updateSplitPreview(f);
    updateSplitHint(f);
  });

  const _splitEn = document.querySelector("#split-form [name=ENABLED]");
  if (_splitEn) _splitEn.addEventListener("change", () => updateSplitHint($("#split-form")));

  $("#split-form").addEventListener("submit", async (ev) => {
    ev.preventDefault();
    const f = ev.target;
        const body = new URLSearchParams();
    body.set("ENABLED", f.ENABLED.value);
    body.set("PCT0", f.PCT0.value);
    body.set("PCT1", f.PCT1.value);
    body.set("PCT2", f.PCT2.value);
    $("#split-msg").textContent = "Saving…";
    const r = await fetch("/cgi-bin/costean/set_split.cgi", {
      method: "POST",
      headers: { "Content-Type": "application/x-www-form-urlencoded" },
      body: body.toString(),
    });
    const t = (await r.text()).trim();
    if (/^ok\b/.test(t)) {
      const en = /enabled=1/.test(t);
      if (!en) {
        $("#split-msg").textContent = "Saved — split off, normal failover";
      } else {
        const q = (t.match(/quotas=([0-9/]+)/) || [])[1] || (f.PCT0.value + "/" + f.PCT1.value + "/" + f.PCT2.value);
        const parts = q.split("/").map((n) => Number(n)).filter((n) => n > 0).map((n) => n + "%");
        $("#split-msg").textContent = "Saved — mining both pools at once (" + parts.join(" / ") + "). Miner restarting.";
      }
    } else {
      $("#split-msg").textContent = t;
    }
    loadSplit();
  });

  async function loadNetwork() {
    $("#net-info").textContent = await getText("/cgi-bin/costean/network.cgi");
  }

  async function loadSystem() {
    const info = await getJSON("/cgi-bin/costean/system.cgi");
    const line = (info.version_line1 || "") + " · " + (info.version_line2 || "");
    $("#sys-version").textContent = line;
    const el = $("#fw-footer");
    if (el && info.version_line1) el.textContent = info.version_line1;
  }

  $("#btn-restart-miner").addEventListener("click", async () => {
    $("#sys-msg").textContent = "Restarting miner…";
    await fetch("/cgi-bin/restart_cgminer.cgi");
    $("#sys-msg").textContent = "Miner restart requested";
  });
  $("#btn-reboot").addEventListener("click", async () => {
    if (!confirm("Reboot the miner now?")) return;
    $("#sys-msg").textContent = "Rebooting…";
    await fetch("/cgi-bin/costean/reboot.cgi");
  });
  $("#upgrade-form").addEventListener("submit", async (ev) => {
    ev.preventDefault();
    const file = $("#upgrade-file").files[0];
    if (!file) { $("#upgrade-msg").textContent = "Choose a file"; return; }
    const fd = new FormData();
    fd.append("file1", file, file.name);
    $("#upgrade-msg").textContent = "Uploading…";
    try {
      await fetch("/cgi-bin/upgradeV1.cgi", { method: "POST", body: fd });
      $("#upgrade-msg").textContent = "Upload finished (check device)";
    } catch (e) {
      $("#upgrade-msg").textContent = "Upload sent (connection may drop during flash)";
    }
  });

  let chartRange = "1h";
  let lastPower = null;

  function fmtMoney(n, cur) {
    const x = Number(n);
    if (!isFinite(x)) return "—";
    const c = cur || "CAD";
    return x.toLocaleString(undefined, { minimumFractionDigits: 2, maximumFractionDigits: 2 }) + " " + c;
  }
  function fmtWatts(n) {
    const x = Number(n);
    if (!isFinite(x) || x <= 0) return "—";
    return Math.round(x) + " W";
  }

  function drawChart(el, series, opts) {
    // series: [{name, color, pts: [{x,y}]}]  y may be null
    if (!el) return;
    const w = 640, h = 140, padL = 44, padR = 10, padT = 10, padB = 22;
    const all = [];
    (series || []).forEach((s) => (s.pts || []).forEach((p) => {
      if (p && p.y != null && isFinite(p.y)) all.push(p);
    }));
    if (!all.length) {
      el.innerHTML = '<span class="mute">No samples yet — graphs fill in after a minute.</span>';
      return;
    }
    const xs = all.map((p) => p.x);
    const ys = all.map((p) => p.y);
    let x0 = Math.min.apply(null, xs), x1 = Math.max.apply(null, xs);
    if (x1 <= x0) x1 = x0 + 1;
    let y0 = Math.min.apply(null, ys), y1 = Math.max.apply(null, ys);
    if (y1 <= y0) { y0 = y0 * 0.9; y1 = y1 * 1.1 || 1; }
    const yPad = (y1 - y0) * 0.08 || 1;
    y0 -= yPad; y1 += yPad;
    // Don't extend the axis below 0 when every sample is non-negative (e.g. difficulty).
    if (ys.every(function (y) { return y >= 0; }) && y0 < 0) y0 = 0;
    const X = (x) => padL + ((x - x0) / (x1 - x0)) * (w - padL - padR);
    const Y = (y) => padT + (1 - (y - y0) / (y1 - y0)) * (h - padT - padB);
    const ticks = 4;
    let grid = "";
    for (let i = 0; i <= ticks; i++) {
      const yy = y0 + (i / ticks) * (y1 - y0);
      const y = Y(yy);
      grid += '<line x1="' + padL + '" y1="' + y.toFixed(1) + '" x2="' + (w - padR) + '" y2="' + y.toFixed(1) + '" stroke="var(--line)" stroke-width="1"/>';
      const label = (opts && opts.fmtY) ? opts.fmtY(yy) : String(Math.round(yy * 100) / 100);
      grid += '<text x="' + (padL - 6) + '" y="' + (y + 3).toFixed(1) + '" text-anchor="end" fill="var(--mute)" font-size="10">' + label + "</text>";
    }
    const t0 = new Date(x0 * 1000), t1 = new Date(x1 * 1000);
    const fmtT = (d) => d.getHours() + ":" + String(d.getMinutes()).padStart(2, "0");
    grid += '<text x="' + padL + '" y="' + (h - 6) + '" fill="var(--mute)" font-size="10">' + fmtT(t0) + "</text>";
    grid += '<text x="' + (w - padR) + '" y="' + (h - 6) + '" text-anchor="end" fill="var(--mute)" font-size="10">' + fmtT(t1) + "</text>";
    let paths = "";
    let legend = "";
    (series || []).forEach((s) => {
      const pts = (s.pts || []).filter((p) => p && p.y != null && isFinite(p.y));
      if (pts.length < 1) return;
      let d = "";
      pts.forEach((p, i) => {
        d += (i ? " L" : "M") + X(p.x).toFixed(1) + " " + Y(p.y).toFixed(1);
      });
      paths += '<path d="' + d + '" fill="none" stroke="' + (s.color || "var(--acc)") + '" stroke-width="2" stroke-linejoin="round"/>';
      legend += '<span style="color:' + (s.color || "var(--acc)") + '">●</span> ' + (s.name || "") + " ";
    });
    el.innerHTML = '<svg viewBox="0 0 ' + w + " " + h + '" preserveAspectRatio="none" aria-label="' + (opts && opts.title || "chart") + '">' + grid + paths + "</svg>" +
      (legend ? '<div class="mute" style="padding:4px 10px 8px">' + legend + "</div>" : "");
  }

  async function refreshCharts() {
    const data = await getJSON("/cgi-bin/costean/sample.cgi?range=" + encodeURIComponent(chartRange));
    const pts = (data && data.points) || [];
    const mk = (key) => pts.map((p) => ({ x: Number(p.ts), y: (p[key] == null ? null : Number(p[key])) }))
      .filter((p) => isFinite(p.x));
    const ghs = (key) => pts.map((p) => {
      const v = Number(p[key]);
      return { x: Number(p.ts), y: isFinite(v) ? v / 1000 : null };
    }).filter((p) => isFinite(p.x));
    drawChart($("#chart-hash"), [
      { name: "5s", color: "var(--acc)", pts: ghs("mhs_5s") },
      { name: "avg", color: "var(--acc2)", pts: ghs("mhs_av") },
    ], { title: "Hashrate", fmtY: (v) => v.toFixed(2) });
    drawChart($("#chart-temp"), [
      { name: "chain 1", color: "var(--acc)", pts: mk("temp1") },
      { name: "chain 2", color: "var(--acc2)", pts: mk("temp2") },
    ], { title: "Temperature", fmtY: (v) => Math.round(v) + "°" });
    drawChart($("#chart-fan"), [
      { name: "fan 1", color: "var(--acc)", pts: mk("fan1") },
      { name: "fan 2", color: "var(--gold)", pts: mk("fan2") },
    ], { title: "Fans", fmtY: (v) => String(Math.round(v)) });
    // Per-pool accepted difficulty (absolute). Delta would be nicer; this still shows share-out.
    drawChart($("#chart-shares"), [
      { name: "pool 1", color: "var(--acc)", pts: mk("dacc0") },
      { name: "pool 2", color: "var(--acc2)", pts: mk("dacc1") },
      { name: "pool 3", color: "var(--gold)", pts: mk("dacc2") },
    ], { title: "Accepted difficulty", fmtY: (v) => (v >= 1e6 ? (v / 1e6).toFixed(1) + "M" : String(Math.round(v))) });
  }

  $$(".chart-range").forEach((btn) => {
    btn.addEventListener("click", () => {
      $$(".chart-range").forEach((b) => b.classList.remove("active"));
      btn.classList.add("active");
      chartRange = btn.dataset.range || "1h";
      refreshCharts();
    });
  });

  function renderPower(status) {
    const s = (status && status.summary) || {};
    const p = lastPower || {};
    const mhs = Number(s.mhs_av != null ? s.mhs_av : s.mhs_5s) || 0;
    const ghs = mhs / 1000;
    const refW = Number(p.ref_watts) || 500;
    const refG = Number(p.ref_ghs) || 2.2;
    let watts = (p.watts_override != null && isFinite(Number(p.watts_override)))
      ? Number(p.watts_override)
      : (refG > 0 ? refW * (ghs / refG) : 0);
    const jgh = (ghs > 0 && watts > 0) ? (watts / ghs) : null;
    const kwhDay = watts > 0 ? (watts / 1000) * 24 : 0;
    const rate = Number(p.kwh_rate);
    const cur = p.currency || "CAD";
    const costDay = (isFinite(rate) && kwhDay) ? kwhDay * rate : null;
    const costMonth = (costDay != null) ? costDay * 30 : null;
    // Profit: manual revenue wins when set; else LTC+DOGE estimate from cache.
    let revDay = null;
    let revNote = "";
    const manual = p.rev_per_gh_day;
    if (manual != null && isFinite(Number(manual)) && Number(manual) > 0) {
      revDay = Number(manual) * ghs;
      revNote = "Using manual revenue per GH/s per day.";
    } else if (p.profit_enabled === 1 || p.profit_enabled === "1") {
      const c = p.profit || {};
      if (c.ok === 1 && c.ltc_price && c.ltc_diff) {
        const reward = Number(p.ltc_reward) || 6.25;
        const diff = Number(c.ltc_diff);
        const price = Number(c.ltc_price);
        const dogeP = Number(c.doge_price) || 0;
        // blocks/day = 86400 * H / (diff * 2^32), H in H/s
        const H = ghs * 1e9;
        const blocks = (diff > 0 && H > 0) ? (86400 * H) / (diff * 4294967296) : 0;
        const ltcDay = blocks * reward;
        // DOGE merged is approximate: many merged setups add roughly a similar
        // dollar amount; we only add it when a DOGE price is on hand, using a
        // conservative 0 (LTC only) plus a note. Manual field is more accurate.
        revDay = ltcDay * price;
        revNote = "LTC-only estimate from public difficulty and price (DOGE merged not included — set a manual revenue if you want both).";
        if (c.currency && String(c.currency).toUpperCase() !== String(cur).toUpperCase()) {
          revNote += " Price currency is " + c.currency + ".";
        }
      } else {
        revNote = (c && c.err) ? ("Price fetch failed (" + c.err + "). Set a manual revenue per GH/s per day.")
          : "Profit is on, but no price cache yet. Set a manual revenue or wait for a fetch.";
      }
    } else {
      revNote = "Turn on profit estimates in Settings, or enter a manual revenue per GH/s per day.";
    }
    const net = (revDay != null && costDay != null) ? (revDay - costDay) : null;
    const cell = (k, v) => '<div><div class="k">' + k + '</div><div class="v">' + v + "</div></div>";
    $("#power-body").classList.remove("mute");
    $("#power-body").innerHTML = [
      cell("Hashrate", ghs ? ghs.toFixed(2) + " GH/s" : "—"),
      cell("Power", fmtWatts(watts) + (p.watts_override != null && isFinite(Number(p.watts_override)) ? " <small>measured</small>" : " <small>est.</small>")),
      cell("Efficiency", jgh != null ? jgh.toFixed(1) + " J/GH" : "—"),
      cell("Cost / day", costDay != null ? fmtMoney(costDay, cur) : "—"),
      cell("Cost / month", costMonth != null ? fmtMoney(costMonth, cur) : "—"),
      cell("Revenue / day", revDay != null ? fmtMoney(revDay, cur) : "—"),
      cell("Net / day", net != null ? fmtMoney(net, cur) : "—"),
      '<div class="note">' + revNote + "</div>",
    ].join("");
  }

  const _origRefresh = refreshDashboard;
  // Wrap: keep existing dashboard, then power + charts (charts at a slower cadence).
  let chartTick = 0;
  refreshDashboard = async function () {
    await _origRefresh();
    try {
      if (!lastPower) lastPower = await getJSON("/cgi-bin/costean/get_power.cgi");
      const st = await getJSON("/cgi-bin/costean/status.cgi");
      renderPower(st);
    } catch (e) { /* keep the rest of the dashboard */ }
    if ((chartTick++ % 6) === 0) {
      try { await refreshCharts(); } catch (e) { /* ignore */ }
    }
  };

  async function loadAlerts() {
    const a = await getJSON("/cgi-bin/costean/get_alerts.cgi");
    const f = $("#alerts-form");
    if (!f || !a || a.raw) return;
    f.ENABLED.value = String(a.enabled != null ? a.enabled : 0);
    f.NAME.value = a.name || "VolcMiner D1 Mini Pre";
    f.WEBHOOK.value = "";
    f.WEBHOOK.placeholder = a.webhook_set ? "saved — leave blank to keep" : "https://discord.com/api/webhooks/…";
    const hint = $("#webhook-hint");
    if (hint) hint.textContent = a.webhook_set ? ("Saved: " + (a.webhook_mask || "***")) : "Not set";
    f.ALERT_HASHRATE.checked = a.alert_hashrate === 1 || a.alert_hashrate === "1";
    f.HASHRATE_GH.value = a.hashrate_gh != null ? a.hashrate_gh : 1.5;
    f.HASHRATE_MINUTES.value = a.hashrate_minutes != null ? a.hashrate_minutes : 10;
    f.ALERT_POOL.checked = a.alert_pool === 1 || a.alert_pool === "1";
    f.ALERT_TEMP.checked = a.alert_temp === 1 || a.alert_temp === "1";
    f.TEMP_C.value = a.temp_c != null ? a.temp_c : 80;
    f.ALERT_FAN.checked = a.alert_fan === 1 || a.alert_fan === "1";
    f.ALERT_REBOOT.checked = a.alert_reboot === 1 || a.alert_reboot === "1";
    f.ALERT_BLOCK.checked = a.alert_block === 1 || a.alert_block === "1";
    f.ALERT_SPLIT.checked = a.alert_split === 1 || a.alert_split === "1";
    f.COOLDOWN_SECS.value = a.cooldown_secs != null ? a.cooldown_secs : 1800;
  }

  function alertsBody(f) {
    const b = new URLSearchParams();
    b.set("ENABLED", f.ENABLED.value);
    b.set("NAME", f.NAME.value);
    if (f.WEBHOOK.value) b.set("WEBHOOK", f.WEBHOOK.value);
    b.set("ALERT_HASHRATE", f.ALERT_HASHRATE.checked ? "1" : "0");
    b.set("HASHRATE_GH", f.HASHRATE_GH.value);
    b.set("HASHRATE_MINUTES", f.HASHRATE_MINUTES.value);
    b.set("ALERT_POOL", f.ALERT_POOL.checked ? "1" : "0");
    b.set("ALERT_TEMP", f.ALERT_TEMP.checked ? "1" : "0");
    b.set("TEMP_C", f.TEMP_C.value);
    b.set("ALERT_FAN", f.ALERT_FAN.checked ? "1" : "0");
    b.set("ALERT_REBOOT", f.ALERT_REBOOT.checked ? "1" : "0");
    b.set("ALERT_BLOCK", f.ALERT_BLOCK.checked ? "1" : "0");
    b.set("ALERT_SPLIT", f.ALERT_SPLIT.checked ? "1" : "0");
    b.set("COOLDOWN_SECS", f.COOLDOWN_SECS.value);
    return b;
  }

  const alertsForm = $("#alerts-form");
  if (alertsForm) {
    alertsForm.addEventListener("submit", async (ev) => {
      ev.preventDefault();
      $("#alerts-msg").textContent = "Saving…";
      const r = await fetch("/cgi-bin/costean/set_alerts.cgi", {
        method: "POST",
        headers: { "Content-Type": "application/x-www-form-urlencoded" },
        body: alertsBody(ev.target).toString(),
      });
      const t = (await r.text()).trim();
      $("#alerts-msg").textContent = t;
      ev.target.WEBHOOK.value = "";
      loadAlerts();
    });
  }
  const testBtn = $("#btn-test-alert");
  if (testBtn) {
    testBtn.addEventListener("click", async () => {
      $("#alerts-msg").textContent = "Sending test…";
      const r = await fetch("/cgi-bin/costean/test_alert.cgi");
      $("#alerts-msg").textContent = (await r.text()).trim();
    });
  }

  async function loadPowerForm() {
    const p = await getJSON("/cgi-bin/costean/get_power.cgi");
    lastPower = p;
    const f = $("#power-form");
    if (!f || !p || p.raw) return;
    f.WATTS_OVERRIDE.value = (p.watts_override != null) ? p.watts_override : "";
    f.REF_WATTS.value = p.ref_watts != null ? p.ref_watts : 500;
    f.REF_GHS.value = p.ref_ghs != null ? p.ref_ghs : 2.2;
    f.KWH_RATE.value = p.kwh_rate != null ? p.kwh_rate : 0.15;
    f.CURRENCY.value = p.currency || "CAD";
    f.PROFIT_ENABLED.value = String(p.profit_enabled != null ? p.profit_enabled : 0);
    f.REV_PER_GH_DAY.value = (p.rev_per_gh_day != null) ? p.rev_per_gh_day : "";
    f.LTC_REWARD.value = p.ltc_reward != null ? p.ltc_reward : 6.25;
  }

  const powerForm = $("#power-form");
  if (powerForm) {
    powerForm.addEventListener("submit", async (ev) => {
      ev.preventDefault();
      const f = ev.target;
      const b = new URLSearchParams();
      b.set("WATTS_OVERRIDE", f.WATTS_OVERRIDE.value);
      b.set("REF_WATTS", f.REF_WATTS.value);
      b.set("REF_GHS", f.REF_GHS.value);
      b.set("KWH_RATE", f.KWH_RATE.value);
      b.set("CURRENCY", f.CURRENCY.value);
      b.set("PROFIT_ENABLED", f.PROFIT_ENABLED.value);
      b.set("REV_PER_GH_DAY", f.REV_PER_GH_DAY.value);
      b.set("LTC_REWARD", f.LTC_REWARD.value);
      $("#power-msg").textContent = "Saving…";
      const r = await fetch("/cgi-bin/costean/set_power.cgi", {
        method: "POST",
        headers: { "Content-Type": "application/x-www-form-urlencoded" },
        body: b.toString(),
      });
      $("#power-msg").textContent = (await r.text()).trim();
      lastPower = null;
      loadPowerForm();
    });
  }

  setInterval(() => { $("#clock").textContent = new Date().toLocaleString(); }, 1000);

  // --- costean.17: Standby, Schedule & Safe Shut down ---
  let powerPollFast = null;

  function fmtCountdown(sec) {
    sec = Math.max(0, Math.floor(Number(sec) || 0));
    const m = Math.floor(sec / 60);
    const s = sec % 60;
    return m + "m " + String(s).padStart(2, "0") + "s";
  }

  function renderPowerState(ps) {
    if (!ps || ps.raw) return;
    const banner = $("#power-state-banner");
    const badge = $("#pb-badge");
    const title = $("#pb-title");
    const detail = $("#pb-detail");
    const hero = $("#safe-unplug-hero");
    const suDetail = $("#su-detail");
    const btnStandby = $("#btn-standby");
    const btnResume = $("#btn-resume");
    const btnShutdown = $("#btn-shutdown");
    if (!banner) return;

    const st = ps.state || "mining";
    banner.className = "power-banner " + (
      st === "standby" ? "state-standby" :
      st === "cooling" ? "state-cooling" :
      st === "safe_unplug" ? "state-safe" : "state-mining"
    );

    if (st === "mining") {
      badge.className = "pill ok";
      badge.textContent = "Mining";
      title.textContent = "Mining active";
      detail.textContent = (ps.next_change && ps.next_change !== "Schedule disabled")
        ? "Next scheduled change: " + ps.next_change + (ps.local_time ? " · Clock: " + ps.local_time : "")
        : "Hashboard rails powered" + (ps.local_time ? " · Clock: " + ps.local_time : "");
      hero.hidden = true;
      btnStandby.hidden = false;
      btnResume.hidden = true;
      btnShutdown.hidden = false;
    } else if (st === "standby") {
      badge.className = "pill warn";
      badge.textContent = "Standby";
      title.textContent = ps.until ? ("Standby until " + ps.until) : "Standby (manual)";
      const railTxt = ps.rail_off_method === "cgminer_only"
        ? "cgminer stopped (rail-off skipped by config)"
        : "cgminer stopped · hashboard rail power cut";
      detail.textContent = railTxt + (ps.since ? " · since " + ps.since : "");
      hero.hidden = true;
      btnStandby.hidden = true;
      btnResume.hidden = false;
      btnShutdown.hidden = false;
    } else if (st === "cooling") {
      badge.className = "pill warn";
      badge.textContent = "Shutting down";
      const tgt = ps.cool_target_c || 40;
      const pwm = ps.cool_fan_pwm || 100;
      if (ps.cool_source === "live" && ps.cool_temp != null) {
        title.textContent = "Shutting down — cooling (" + ps.cool_temp + " °C → " + tgt + " °C)";
        detail.textContent = "Hashboard rail power off · fans forced to " + pwm + "% until chips drop below " + tgt + " °C. Do not unplug yet.";
      } else {
        const rem = ps.cool_remaining != null ? fmtCountdown(ps.cool_remaining) : fmtCountdown(ps.cool_fallback_secs || 180);
        const startTxt = ps.cool_start_temp != null ? ("last temp " + ps.cool_start_temp + " °C, ") : "";
        title.textContent = "Shutting down — cooling (" + rem + " left)";
        detail.textContent = "Hashboard rail power off · " + startTxt + "board sensors unpowered, running fans at " + pwm + "% for safety cool-down. Do not unplug yet.";
      }
      hero.hidden = true;
      btnStandby.hidden = true;
      btnResume.hidden = false;
      btnShutdown.hidden = true;
    } else if (st === "safe_unplug") {
      badge.className = "pill ok";
      badge.textContent = "Safe to unplug";
      title.textContent = "Shut down complete — safe to unplug";
      detail.textContent = "Hashboard rails are off and cool-down finished" + (ps.since ? " at " + ps.since : "") + ".";
      if (suDetail) {
        suDetail.textContent = (ps.cool_temp != null)
          ? ("Hashboard rail power is off and chips cooled to " + ps.cool_temp + " °C (below " + (ps.cool_target_c || 40) + " °C). You can safely unplug the miner now.")
          : ("Hashboard rail power is off and the safety cool-down finished. You can safely unplug the miner now.");
      }
      hero.hidden = false;
      btnStandby.hidden = true;
      btnResume.hidden = false;
      btnShutdown.hidden = true;
    }

    const lines = Array.isArray(ps.events) && ps.events.length ? ps.events.slice().reverse().join("\n") : "No state changes logged yet.";
    const el1 = $("#dash-events-log");
    const el2 = $("#power-events-log");
    if (el1) el1.textContent = lines;
    if (el2) el2.textContent = lines;

    if ($("#sched-clock") && ps.local_time) $("#sched-clock").textContent = ps.local_time;
    if ($("#sched-next") && ps.next_change) $("#sched-next").textContent = ps.next_change;

    // Fast-poll every 2s while cooling so countdown/temp updates smoothly
    if (st === "cooling" && !powerPollFast) {
      powerPollFast = setInterval(refreshPowerState, 2000);
    } else if (st !== "cooling" && powerPollFast) {
      clearInterval(powerPollFast);
      powerPollFast = null;
    }
  }

  async function refreshPowerState() {
    try {
      const ps = await getJSON("/cgi-bin/costean/get_power_state.cgi");
      renderPowerState(ps);
    } catch (e) {
      // Temporary polling failure; the next poll will try again.
    }
  }

  async function sendPowerAction(action) {
    try {
      const r = await fetch("/cgi-bin/costean/set_power_state.cgi", {
        method: "POST",
        headers: { "Content-Type": "application/x-www-form-urlencoded" },
        body: "action=" + encodeURIComponent(action),
      });
      const t = await r.text();
      let ps = null;
      try { ps = JSON.parse(t); } catch (e) { /* reported below */ }
      if (!r.ok || !ps || !ps.state || ps.ok === false) {
        throw new Error((ps && ps.error) || ("HTTP " + r.status));
      }
      renderPowerState(ps);
    } catch (e) {
      alert("Power action failed: " + (e.message || String(e)) + ". Check the miner's current state and try again.");
      refreshPowerState();
    }
  }

  if ($("#btn-standby")) {
    $("#btn-standby").addEventListener("click", () => sendPowerAction("standby"));
  }
  if ($("#btn-resume")) {
    $("#btn-resume").addEventListener("click", () => sendPowerAction("resume"));
  }
  if ($("#btn-resume-hero")) {
    $("#btn-resume-hero").addEventListener("click", () => sendPowerAction("resume"));
  }
  if ($("#btn-shutdown")) {
    $("#btn-shutdown").addEventListener("click", () => {
      if (!confirm("Shut down mining, cut hashboard rail power, and run fans high until the chips cool down for unplugging?")) return;
      sendPowerAction("shutdown");
    });
  }

  const DAY_NAMES = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];

  function buildScheduleRows(windows) {
    const wrap = $("#sched-windows");
    if (!wrap) return;
    wrap.innerHTML = "";
    for (let i = 0; i < 4; i++) {
      const w = (windows && windows[i]) || { enabled: 0, days: "", start: "00:00", end: "00:00" };
      const activeDays = new Set(String(w.days || "").split(",").filter(Boolean));
      const row = document.createElement("div");
      row.className = "sched-row";
      row.dataset.win = String(i + 1);
      let pillsHtml = "";
      for (let d = 0; d < 7; d++) {
        pillsHtml += '<span class="day-pill' + (activeDays.has(String(d)) ? " on" : "") + '" data-day="' + d + '">' + DAY_NAMES[d] + "</span>";
      }
      row.innerHTML =
        '<label class="w-head"><input type="checkbox" class="w-en"' + (w.enabled ? " checked" : "") + ' /> Window ' + (i + 1) + "</label>" +
        '<div class="day-pills">' + pillsHtml + "</div>" +
        '<div class="sched-times"><span class="mute">Standby</span><input type="time" class="w-start" value="' + (w.start || "00:00") + '" />' +
        '<span class="mute">to</span><input type="time" class="w-end" value="' + (w.end || "00:00") + '" /></div>';
      row.querySelectorAll(".day-pill").forEach((pill) => {
        pill.addEventListener("click", () => pill.classList.toggle("on"));
      });
      wrap.appendChild(row);
    }
  }

  async function loadSchedule() {
    let s;
    try {
      s = await getJSON("/cgi-bin/costean/get_schedule.cgi");
      if (!s || s.raw) throw new Error("invalid response");
    } catch (e) {
      const msg = $("#sched-msg");
      if (msg) msg.textContent = "Error: could not load the schedule from the miner. Try opening the Schedule tab again.";
      return;
    }
    const f = $("#schedule-form");
    if (!f) return;
    f.ENABLED.value = String(s.enabled ? 1 : 0);
    const tzVal = (s.tz_name || "America/Toronto") + "|" + (s.tz_posix || "EST5EDT,M3.2.0,M11.1.0");
    const preset = $("#tz-preset");
    if (preset) {
      let found = false;
      for (let i = 0; i < preset.options.length; i++) {
        if (preset.options[i].value === tzVal) { preset.selectedIndex = i; found = true; break; }
      }
      if (!found) {
        const opt = document.createElement("option");
        opt.value = tzVal;
        opt.textContent = (s.tz_name || "Custom") + " (" + s.tz_posix + ")";
        preset.appendChild(opt);
        preset.value = tzVal;
      }
    }
    f.COOL_TARGET_C.value = s.cool_target_c != null ? s.cool_target_c : 40;
    f.COOL_FALLBACK_SECS.value = s.cool_fallback_secs != null ? s.cool_fallback_secs : 180;
    f.RAIL_OFF_METHOD.value = s.rail_off_method || "loadfpga";
    if ($("#sched-clock")) $("#sched-clock").textContent = s.local_time || "—";
    if ($("#sched-next")) $("#sched-next").textContent = s.next_change || "—";
    buildScheduleRows(s.windows);
    refreshPowerState();
  }

  const schedForm = $("#schedule-form");
  if (schedForm) {
    schedForm.addEventListener("submit", async (ev) => {
      ev.preventDefault();
      try {
        const f = ev.target;
        const b = new URLSearchParams();
        b.set("ENABLED", f.ENABLED.value);
        const tzParts = ($("#tz-preset") ? $("#tz-preset").value : "America/Toronto|EST5EDT,M3.2.0,M11.1.0").split("|");
        b.set("TZ_NAME", tzParts[0] || "America/Toronto");
        b.set("TZ_POSIX", tzParts[1] || "EST5EDT,M3.2.0,M11.1.0");
        b.set("COOL_TARGET_C", f.COOL_TARGET_C.value);
        b.set("COOL_FALLBACK_SECS", f.COOL_FALLBACK_SECS.value);
        b.set("RAIL_OFF_METHOD", f.RAIL_OFF_METHOD.value);
        if ($$("#sched-windows .sched-row").length !== 4) throw new Error("the schedule has not loaded. Open the Schedule tab again.");
        $$("#sched-windows .sched-row").forEach((row) => {
          const n = row.dataset.win;
          const en = row.querySelector(".w-en").checked ? "1" : "0";
          const days = Array.from(row.querySelectorAll(".day-pill.on")).map((p) => p.dataset.day).join(",");
          const st = row.querySelector(".w-start").value || "00:00";
          const ed = row.querySelector(".w-end").value || "00:00";
          b.set("W" + n + "_EN", en);
          b.set("W" + n + "_DAYS", days);
          b.set("W" + n + "_START", st);
          b.set("W" + n + "_END", ed);
        });
        $("#sched-msg").textContent = "Saving…";
        const r = await fetch("/cgi-bin/costean/set_schedule.cgi", {
          method: "POST",
          headers: { "Content-Type": "application/x-www-form-urlencoded" },
          body: b.toString(),
        });
        const t = (await r.text()).trim();
        if (!r.ok || !/^ok\b/.test(t)) {
          throw new Error(!r.ok ? ("HTTP " + r.status + (t ? " — " + t : "")) : (t || "empty response from the miner"));
        }
        $("#sched-msg").textContent = "Saved.";
      } catch (e) {
        $("#sched-msg").textContent = "Error: could not save schedule — " + (e.message || String(e));
        return;
      }
      loadSchedule();
    });
  }

  refreshPowerState();
  setInterval(refreshPowerState, 5000);

  refreshDashboard();
  setInterval(refreshDashboard, 5000);
  // Load whichever page is already active (e.g. deep link / snap)
  const active = document.querySelector("#nav button.active");
  if (active) {
    const pg = active.dataset.page;
    if (pg === "pools") loadPoolsForm();
    if (pg === "split") loadSplit();
    if (pg === "schedule") loadSchedule();
    if (pg === "network") loadNetwork();
    if (pg === "settings") { loadAlerts(); loadPowerForm(); }
    if (pg === "system") loadSystem();
  }
})();
