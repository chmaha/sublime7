(function () {
  var COLOURS = {
    violet: { name: "Violet", bg0: "#2b2a2e", bg1: "#111014", pn: "#18171c", bx: "#131117", ac: "#baa7ff", a2: "#d9cfff", dk: "#110e1b", hv: "#383545" },
    sky:    { name: "Sky", bg0: "#292c2e", bg1: "#0e1214", pn: "#151a1c", bx: "#0f1417", ac: "#75c7f0", a2: "#b3e0f7", dk: "#09151b", hv: "#2f3e45" },
    amber:  { name: "Amber", bg0: "#302d26", bg1: "#16130a", pn: "#1f1b11", bx: "#1a160b", ac: "#ffca16", a2: "#ffe27f", dk: "#211900", hv: "#4d4323" },
    tomato: { name: "Tomato", bg0: "#2f2a29", bg1: "#15100f", pn: "#1e1716", bx: "#191210", ac: "#ff977d", a2: "#ffc6b8", dk: "#1f0f0b", hv: "#493732" },
    mint:   { name: "Mint", bg0: "#282e2d", bg1: "#0e1413", pn: "#151c1a", bx: "#0f1715", ac: "#58d5ba", a2: "#a3e8d9", dk: "#081b17", hv: "#2e4540" },
    pink:   { name: "Pink", bg0: "#2e292c", bg1: "#140e12", pn: "#1c1619", bx: "#171014", ac: "#ff8dcc", a2: "#ffc0e3", dk: "#1b0a14", hv: "#45313c" },
    lime:   { name: "Lime", bg0: "#2c2e29", bg1: "#12140e", pn: "#1a1c15", bx: "#14170f", ac: "#bde56c", a2: "#dbf1ae", dk: "#151b09", hv: "#3e452f" }
  };
  var KEY = "sublime7-colour", FIRST = "violet";

  function load() {
    var m = /[?&]colour=([a-z]+)/.exec(window.location.search);
    if (m && COLOURS.hasOwnProperty(m[1])) return m[1];
    try { var c = window.localStorage.getItem(KEY); if (c && COLOURS.hasOwnProperty(c)) return c; } catch (e) {}
    return FIRST;
  }

  function save(c) {
    try { window.localStorage.setItem(KEY, c); } catch (e) {}
  }

  function apply(c) {
    var root = document.documentElement;
    Object.keys(COLOURS[c]).forEach(function (k) { if (k !== "name") root.style.setProperty("--" + k, COLOURS[c][k]); });
    document.querySelectorAll("img[data-shot]").forEach(function (img) {
      var src = "img/" + c + "/" + img.getAttribute("data-shot") + ".webp";
      if (img.getAttribute("src") !== src) img.src = src;
    });
    document.querySelectorAll(".swatch").forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-colour") === c ? "true" : "false");
    });
    document.querySelectorAll("[data-colour-name]").forEach(function (el) { el.textContent = COLOURS[c].name; });
  }

  function buildSwatches() {
    document.querySelectorAll(".swatches").forEach(function (box) {
      Object.keys(COLOURS).forEach(function (c) {
        var b = document.createElement("button");
        b.type = "button";
        b.className = "swatch";
        b.setAttribute("data-colour", c);
        b.setAttribute("aria-label", COLOURS[c].name);
        b.title = COLOURS[c].name;
        b.style.setProperty("--sw", COLOURS[c].ac);
        b.addEventListener("click", function () { save(c); apply(c); });
        box.appendChild(b);
      });
    });
  }

  function buildTabs() {
    document.querySelectorAll("[data-tabs]").forEach(function (group) {
      var buttons = group.querySelectorAll("[role=tab]");
      buttons.forEach(function (btn) {
        btn.addEventListener("click", function () {
          buttons.forEach(function (o) {
            var on = o === btn;
            o.setAttribute("aria-selected", on ? "true" : "false");
            o.tabIndex = on ? 0 : -1;
            document.getElementById(o.getAttribute("aria-controls")).hidden = !on;
          });
        });
        btn.addEventListener("keydown", function (e) {
          if (e.key !== "ArrowRight" && e.key !== "ArrowLeft") return;
          var list = Array.prototype.slice.call(buttons), i = list.indexOf(btn);
          var next = list[(i + (e.key === "ArrowRight" ? 1 : list.length - 1)) % list.length];
          next.focus();
          next.click();
        });
      });
    });
  }

  function buildCallouts() {
    document.querySelectorAll(".annotated").forEach(function (fig) {
      var marks = fig.querySelectorAll(".mark"), items = document.querySelectorAll("[data-for='" + fig.id + "'] li");
      function hi(n, on) {
        marks.forEach(function (m) { if (m.getAttribute("data-n") === n) m.classList.toggle("on", on); });
        items.forEach(function (li) { if (li.getAttribute("data-n") === n) li.classList.toggle("on", on); });
      }
      marks.forEach(function (m) {
        m.addEventListener("mouseenter", function () { hi(m.getAttribute("data-n"), true); });
        m.addEventListener("mouseleave", function () { hi(m.getAttribute("data-n"), false); });
      });
      items.forEach(function (li) {
        li.addEventListener("mouseenter", function () { hi(li.getAttribute("data-n"), true); });
        li.addEventListener("mouseleave", function () { hi(li.getAttribute("data-n"), false); });
      });
    });
  }

  apply(load());
  document.addEventListener("DOMContentLoaded", function () {
    buildSwatches();
    apply(load());
    buildTabs();
    buildCallouts();
    latestRelease();
  });

  function latestRelease() {
    if (!window.fetch) return;
    fetch("https://api.github.com/repos/chmaha/sublime7/releases/latest", { headers: { Accept: "application/vnd.github+json" } })
      .then(function (r) { return r.ok ? r.json() : null; })
      .then(function (rel) {
        if (!rel || !rel.tag_name || !rel.assets) return;
        var version = rel.tag_name.replace(/^v/, "");
        document.querySelectorAll("[data-release=version]").forEach(function (el) { el.textContent = version; });
        rel.assets.forEach(function (a) {
          document.querySelectorAll("[data-asset]").forEach(function (el) {
            if (a.name.slice(-el.dataset.asset.length) === el.dataset.asset) el.href = a.browser_download_url;
          });
          document.querySelectorAll("[data-size]").forEach(function (el) {
            if (a.name.slice(-el.dataset.size.length) === el.dataset.size) el.textContent = Math.round(a.size / 1e6) + " MB";
          });
        });
      })
      .catch(function () {});
  }
})();
