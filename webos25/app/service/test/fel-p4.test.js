"use strict";
var test = require("node:test").test;
var assert = require("node:assert/strict");
var fs = require("node:fs");
var os = require("node:os");
var path = require("node:path");
var cp = require("node:child_process");
var opt = require("../lib/w25-optin");
var V = require("../../js/view");
var profile = "webos25-armel-gst124";

test("profile 4 has a separate choice, requires FEL, and can always be turned off", function () {
  var s = {profile: profile, dvP4FelAvailable: true, dvP4FelPayload: true};
  assert.equal(V.dvP4FelView(s).checked, false);
  assert.equal(V.dvP4FelView(s).disabled, true);
  s.dvFelRequested = s.dvFelReady = true;
  assert.equal(V.dvP4FelView(s).disabled, false);
  s.dvP4FelPayload = false;
  assert.match(V.dvP4FelView(s).note, /Apply/);
  s.dvP4FelRequested = true;
  s.dvFelReady = false;
  assert.equal(V.dvP4FelView(s).disabled, false);
  assert.match(V.dvP4FelView(s).text, /not used/);
  assert.equal(V.dvP4FelView({profile: "webos6-armel-gst116", dvP4FelRequested: true}).show, false);
});

test("profile 4 marker and registry refresh leave the parent FEL choice alone", function (t) {
  var dir = fs.mkdtempSync(path.join(os.tmpdir(), "dts-fel-p4-"));
  t.after(function () { fs.rmSync(dir, {recursive: true, force: true}); });
  var dts = dir + "/dts25", flag = dts + "/dv-p4-fel", fel = dts + "/dv-fel";
  fs.mkdirSync(dts);
  fs.mkdirSync(dir + "/demux25");
  fs.writeFileSync(dir + "/demux25/libgstdovifel.so", "dovip4felparse");
  fs.writeFileSync(dir + "/new-decoder", "vx_codec");
  fs.writeFileSync(dir + "/hook", "");
  fs.writeFileSync(dts + "/init_dts25.sh", "w25_fel_wanted() { :; }\necho ran >> " + dir + "/runs\n");
  function run(on) {
    var script = opt.w25DvP4FelSteps(on)
      .split("/var/lib/webosbrew/init.d/restore_dts25").join(dir + "/hook")
      .split("$W25_HOME").join(dir)
      .split("/run/dts25/fel").join(dir + "/fel-live")
      .split("/lib/firmware/vdec.bin /usr/lib/firmware/vdec.bin").join(dir + "/new-decoder");
    var r = cp.spawnSync("sh", ["-c",
      'timeout() { [ -f "' + flag + '" ]; }\n' + script], {encoding: "utf8"});
    assert.equal(r.status, 0, r.stderr);
    return r.stdout;
  }
  assert.match(run(true), /ERROR=Turn on Full Dolby Vision/);
  assert.equal(fs.existsSync(flag), false);
  fs.writeFileSync(fel, "on\n");
  fs.writeFileSync(dir + "/fel-live", "");
  assert.match(run(true), /DV_P4_FEL_LIVE=1/);
  assert.equal(fs.existsSync(flag), true);
  assert.equal(fs.readFileSync(fel, "utf8"), "on\n");
  assert.match(run(false), /DV_P4_FEL_LIVE=0/);
  assert.equal(fs.existsSync(flag), false);
  assert.equal(fs.readFileSync(fel, "utf8"), "on\n");
  assert.equal(fs.readFileSync(dir + "/runs", "utf8"), "ran\nran\n");
  fs.writeFileSync(dir + "/new-decoder", "old decoder");
  assert.match(run(true), /ERROR=Profile 4 FEL needs/);
  assert.equal(fs.existsSync(flag), false);
  fs.writeFileSync(fel, "off\n");
  fs.unlinkSync(dir + "/fel-live");
  fs.writeFileSync(flag, "");
  assert.match(run(false), /DV_P4_FEL=0/);
  assert.equal(fs.readFileSync(fel, "utf8"), "off\n");
  assert.equal(fs.readFileSync(dir + "/runs", "utf8"), "ran\nran\n");
});
