"use strict";

// First run npm ci --prefix .github/scripts. From the repo root: node .github/scripts/frontend.js /path/to/chrome 68
const fs = require("node:fs");
const postcss = require("postcss");
const http = require("node:http");
const os = require("node:os");
const path = require("node:path");
const { spawn } = require("node:child_process");
const root = path.resolve("webos25/app");
const [chrome, major, isolation] = process.argv.slice(2);
const { resolution } = require(path.join(root, "appinfo.json"));
const profiles = path.join(root, "service/test/fixtures");
const cases = fs.readdirSync(profiles).filter(f => f.endsWith(".json"));
if (!cases.length) throw Error("No service fixtures found");
const html = fs.readFileSync(path.join(root, "index.html"), "utf8");
const profile = fs.mkdtempSync(path.join(os.tmpdir(), "webos-ui-"));
// Keep old Chromium builds independent of the host's newer Fontconfig XML.
if (isolation === "--isolated") {
  process.env.FONTCONFIG_FILE = path.join(profile, "fonts.conf");
  fs.writeFileSync(process.env.FONTCONFIG_FILE,
    `<fontconfig><dir>/usr/share/fonts/truetype/dejavu</dir><cachedir>${profile}</cachedir></fontconfig>`);
}

// CSSOM drops unsupported declarations. Parse the source once and keep its locations.
const styles = [];
for (const name of fs.readdirSync(path.join(root, "css")).filter(n => n.endsWith(".css"))) {
  const file = "webos25/app/css/" + name;
  const rules = new Map();
  postcss.parse(fs.readFileSync(file, "utf8"), { from: file }).walkDecls(decl => {
    if (decl.parent.type !== "rule" || decl.prop.startsWith("--")) return;
    const key = decl.prop + ": " + decl.value;
    if (!rules.has(key)) rules.set(key, { file, prop: decl.prop, value: decl.value, lines: [] });
    rules.get(key).lines.push(decl.source.start.line);
  });
  styles.push(...rules.values());
}

function warnAboutCSS(indices) {
  for (const i of indices) {
    const { file, prop, value, lines } = styles[i];
    const locations = lines.length > 1 ? ` (lines ${lines.join(", ")})` : "";
    const message = `Chromium ${major} does not support ${prop}: ${value}${locations}`;
    const escape = s => s.replace(/%/g, "%25").replace(/\r/g, "%0D").replace(/\n/g, "%0A");
    const location = escape(file).replace(/:/g, "%3A").replace(/,/g, "%2C");
    console.log(`::warning file=${location},line=${lines[0]}::${escape(message)}`);
  }
}

let browser, completed = 0;
process.exitCode = 1;

const server = http.createServer((req, res) => {
  const url = new URL(req.url, "http://localhost");
  if (req.method === "POST" && url.pathname === "/results") {
    let report = "";
    req.setEncoding("utf8").on("data", chunk => report += chunk).on("end", () => {
      const { index, errors, version, unsupported } = JSON.parse(report);
      if (index === 0) warnAboutCSS(unsupported);
      if (version !== major) errors.push("Expected Chromium " + major + ", got " + version);
      console.log(cases[index], errors.length ? errors : "OK");
      failures += errors.length;
      completed++;
      res.end();
      if (index === cases.length - 1) {
        process.exitCode = failures || completed !== cases.length ? 1 : 0;
        browser.kill();
      }
    });
    return;
  }
  if (url.pathname === "/") {
    const index = Number(url.searchParams.get("case"));
    const status = require(path.join(profiles, cases[index]));
    const declarations = index === 0 ? styles.map(s => [s.prop, s.value]) : [];
    const args = JSON.stringify([index, cases.length, status, declarations]).replace(/</g, "\\u003c");
    res.setHeader("Content-Type", "text/html; charset=utf-8");
    return res.end(html.replace("</head>", () => `<script>(${check})(...${args})</script></head>`));
  }
  const file = path.join(root, url.pathname);
  if (!file.startsWith(root + path.sep) || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
    res.writeHead(404).end();
    return;
  }
  fs.createReadStream(file).pipe(res);
});

let failures = 0;
server.listen(0, "127.0.0.1", () => {
  browser = spawn(chrome, ["--headless", "--remote-debugging-port=0", "--disable-gpu", "--disable-background-networking",
    ...(isolation === "--isolated" ? ["--no-sandbox", "--disable-dev-shm-usage"] : []),
    "--user-data-dir=" + profile, "--window-size=" + resolution.replace("x", ","),
    "http://127.0.0.1:" + server.address().port], { stdio: "inherit", timeout: 60000 });
  browser.on("exit", (code, signal) => {
    if (completed !== cases.length) console.error("Browser exited early", code, signal, cases[completed]);
    server.close();
    fs.rmSync(profile, { recursive: true, force: true, maxRetries: 3 });
  });
});

// Injected before the app scripts. The fixture replaces Luna.
function check(index, count, status, declarations) {
  const unsupported = [];
  declarations.forEach(([prop, value], i) => {
    if (!CSS.supports(prop, value)) unsupported.push(i);
  });
  const errors = [];
  localStorage.clear();
  window.addEventListener("error", e => errors.push(e.message));
  window.addEventListener("unhandledrejection", e => errors.push(String(e.reason)));
  window.webOS = { service: { request(uri, opts) {
    Promise.resolve().then(() => opts.onSuccess(opts.method === "status" ? status : { returnValue: true }));
  } } };
  window.addEventListener("load", async () => {
    // Let startup promises settle and the browser report unhandled rejections.
    await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    if (!window.lastStatus || window.lastStatus.profile !== status.profile) {
      errors.push("The app did not load the expected TV profile");
    }
    const version = navigator.userAgent.match(/Chrome\/(\d+)/)[1];
    await fetch("/results", { method: "POST", body: JSON.stringify({ index, errors, version, unsupported }) });
    if (index + 1 < count) location.search = "?case=" + (index + 1);
  });
}
