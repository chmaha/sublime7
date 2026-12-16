(function () {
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

  document.addEventListener("DOMContentLoaded", function () {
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
