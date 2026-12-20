#include "locator.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "geo.h"
#include "json_line.h"
#include "phy.h"
#include "settings.h"

namespace locator {

namespace {

Locator* self(cli::Context& ctx) { return static_cast<Locator*>(ctx.user); }

void beaconKey(char* buf, size_t size, long n, const char* suffix) {
  snprintf(buf, size, "b%ld%s", n, suffix);
}

void writeBeacon(telemetry::JsonLine& j, const config::Settings& s, long n) {
  const config::BeaconEntry& b = s.beacon[n - 1];
  j.field("n", n)
      .field("on", b.on != 0)
      .field("x", b.x, 3)
      .field("y", b.y, 3)
      .field("z", b.z, 3)
      .field("off", b.offset, 3)
      .field("address", static_cast<unsigned long>(config::beaconAddress(n)));
}

bool parseBeaconNumber(const char* text, long* n, cli::Context& ctx) {
  if (!cli::parseLong(text, n) || *n < 1 || *n > config::kMaxBeaconId) {
    ctx.reply.field("err", "beacon number 1..8");
    return false;
  }
  return true;
}

bool setDoubleKey(config::Store& store, long n, const char* suffix, double v, cli::Context& ctx) {
  char key[8];
  beaconKey(key, sizeof(key), n, suffix);
  const char* err = nullptr;
  if (!store.setDouble(key, v, &err)) {
    ctx.reply.field("key", key).field("err", err);
    return false;
  }
  return true;
}

bool cmdBeacon(const cli::Args& args, cli::Context& ctx) {
  config::Store& store = self(ctx)->store();
  if (args.argc() == 0) {
    for (long n = 1; n <= config::kMaxBeaconId; ++n) {
      telemetry::JsonLineBuf<192> line;
      line.field("type", "beacon");
      writeBeacon(line, store.settings(), n);
      ctx.out.line(line.finish());
    }
    ctx.reply.field("count", static_cast<unsigned>(config::kMaxBeaconId));
    return true;
  }

  long n = 0;
  if (!parseBeaconNumber(args.arg(0), &n, ctx)) return false;
  const char* action = args.arg(1);
  if (action == nullptr) {
    writeBeacon(ctx.reply, store.settings(), n);
    return true;
  }

  if (strcmp(action, "on") == 0 || strcmp(action, "off") == 0) {
    if (args.argc() != 2) {
      ctx.reply.field("err", "usage: beacon <n> on|off");
      return false;
    }
    char key[8];
    beaconKey(key, sizeof(key), n, "on");
    store.set(key, strcmp(action, "on") == 0 ? "1" : "0", nullptr);
  } else if (strcmp(action, "pos") == 0) {
    double x = 0, y = 0, z = 0;
    if ((args.argc() != 4 && args.argc() != 5) || !cli::parseDouble(args.arg(2), &x) ||
        !cli::parseDouble(args.arg(3), &y) || (args.argc() == 5 && !cli::parseDouble(args.arg(4), &z))) {
      ctx.reply.field("err", "usage: beacon <n> pos <x> <y> [z]");
      return false;
    }
    if (!setDoubleKey(store, n, "x", x, ctx) || !setDoubleKey(store, n, "y", y, ctx)) return false;
    if (args.argc() == 5 && !setDoubleKey(store, n, "z", z, ctx)) return false;
  } else if (strcmp(action, "geo") == 0) {
    // The optional third value is the antenna height z in the tag's local
    // frame (the same as `height`), not a GNSS altitude: olat/olon carry no
    // altitude, so an ellipsoidal or sea-level height here would put the
    // beacon some hundred metres up and break the slant correction.
    geo::Geodetic g;
    double z = 0.0;
    if ((args.argc() != 4 && args.argc() != 5) || !cli::parseDouble(args.arg(2), &g.lat) ||
        !cli::parseDouble(args.arg(3), &g.lon) || (args.argc() == 5 && !cli::parseDouble(args.arg(4), &z)) ||
        g.lat < -90.0 || g.lat > 90.0 || g.lon < -180.0 || g.lon > 180.0) {
      ctx.reply.field("err", "usage: beacon <n> geo <lat> <lon> [z]");
      return false;
    }
    const config::Settings& s = store.settings();
    if (!config::originSet(s)) {
      ctx.reply.field("err", "set olat/olon first");
      return false;
    }
    geo::Origin origin;
    origin.lat = s.olat;
    origin.lon = s.olon;
    const geo::Enu local = geo::toEnu(origin, g);
    if (!setDoubleKey(store, n, "x", local.e, ctx) || !setDoubleKey(store, n, "y", local.n, ctx)) return false;
    if (args.argc() == 5 && !setDoubleKey(store, n, "z", z, ctx)) return false;
  } else {
    ctx.reply.field("err", "usage: beacon [n [on|off|pos|geo ...]]");
    return false;
  }
  writeBeacon(ctx.reply, store.settings(), n);
  ctx.reply.field("saved", false);
  return true;
}

bool cmdCalibrate(const cli::Args& args, cli::Context& ctx) {
  Locator& loc = *self(ctx);
  long n = 0;
  double metres = 0;
  long samples = kCalibrationSamples;
  if (args.argc() < 2 || args.argc() > 3) {
    ctx.reply.field("err", "usage: calibrate <n> <metres> [samples 1..32]");
    return false;
  }
  if (!parseBeaconNumber(args.arg(0), &n, ctx)) return false;
  if (!cli::parseDouble(args.arg(1), &metres) || metres < 0.0 ||
      (args.argc() == 3 && (!cli::parseLong(args.arg(2), &samples) || samples < 1 ||
                            samples > ranging::kMaxSamples))) {
    ctx.reply.field("err", "usage: calibrate <n> <metres> [samples 1..32]");
    return false;
  }
  if (!loc.poller().calibrate(n, config::beaconAddress(n), metres, static_cast<uint8_t>(samples))) {
    ctx.reply.field("err", "invalid arguments");
    return false;
  }
  ctx.reply.field("beacon", n).field("true", metres, 3).field("samples", samples).field("started", true);
  return true;
}

// ref <lat> <lon> [acc] [label]: a reference point (where the tag really
// is, e.g. from the phone's GNSS) for the test log. Emits a `ref` event with
// the point in local metres and its distance to the last fix.
bool cmdRef(const cli::Args& args, cli::Context& ctx) {
  Locator& loc = *self(ctx);
  geo::Geodetic g;
  double acc = -1.0;
  const char* label = nullptr;
  if (args.argc() < 2 || args.argc() > 4 || !cli::parseDouble(args.arg(0), &g.lat) ||
      !cli::parseDouble(args.arg(1), &g.lon) || g.lat < -90.0 || g.lat > 90.0 || g.lon < -180.0 ||
      g.lon > 180.0 || (args.argc() >= 3 && (!cli::parseDouble(args.arg(2), &acc) || acc < 0.0))) {
    ctx.reply.field("err", "usage: ref <lat> <lon> [acc_m] [label]");
    return false;
  }
  if (args.argc() == 4) {
    label = args.arg(3);
    if (strlen(label) > kMaxRefLabel) {
      ctx.reply.field("err", "label too long");
      return false;
    }
  }
  const config::Settings& s = loc.store().settings();
  telemetry::JsonLineBuf<256> j;
  j.field("type", "ref").field("lat", g.lat, 8).field("lon", g.lon, 8);
  if (acc >= 0.0) j.field("acc", acc, 1);
  if (label != nullptr) j.field("label", label);
  if (config::originSet(s)) {
    geo::Origin origin;
    origin.lat = s.olat;
    origin.lon = s.olon;
    const geo::Enu local = geo::toEnu(origin, g);
    j.field("x", local.e, 3).field("y", local.n, 3);
    const solver::Fix& f = loc.fix();
    if (loc.hasFix() && f.ok) {
      const double dx = f.x - local.e, dy = f.y - local.n;
      const double err = sqrt(dx * dx + dy * dy);
      j.field("fix_x", f.x, 3).field("fix_y", f.y, 3).field("err", err, 3);
      ctx.reply.field("err_m", err, 3);
    }
  }
  ctx.out.line(j.finish());
  return true;
}

}  // namespace

void Locator::applySettings() {
  const config::Settings& s = store_.settings();
  ranging::PollerConfig c;
  for (long n = 1; n <= config::kMaxBeaconId && c.count < ranging::kMaxTargets; ++n) {
    const config::BeaconEntry& b = s.beacon[n - 1];
    if (b.on == 0) continue;
    ranging::Target& t = c.targets[c.count++];
    t.id = n;
    t.address = config::beaconAddress(n);
    t.offsetM = b.offset;
  }
  c.samples = static_cast<uint8_t>(s.samples);
  c.bwKhz = config::bandwidthKhz(s.bw);
  c.periodMs = static_cast<uint32_t>(s.period);
  c.timeoutMs = ranging::exchangeTimeoutMs(static_cast<int>(s.sf), c.bwKhz);
  poller_.configure(c);
}

void Locator::registerCommands(cli::Shell& shell) {
  shell.add({"beacon", "beacon [n [on|off|pos x y [z]|geo lat lon [z]]]", "Beacon table of the tag",
             cmdBeacon, this});
  shell.add({"ref", "ref <lat> <lon> [acc_m] [label]", "Reference point for the test log (where the tag really is)",
             cmdRef, this});
  shell.add({"calibrate", "calibrate <n> <metres> [samples]", "Set a beacon's offset from a known distance",
             cmdCalibrate, this});
}

void Locator::poll(uint32_t nowMs, telemetry::Output& out) {
  switch (poller_.poll(nowMs, out)) {
    case ranging::PollEvent::Cycle: solveCycle(out); break;
    case ranging::PollEvent::Calibration: finishCalibration(out); break;
    case ranging::PollEvent::None: break;
  }
}

void Locator::solveCycle(telemetry::Output& out) {
  const config::Settings& s = store_.settings();
  solver::Anchor anchors[solver::kMaxAnchors];
  size_t n = 0;
  for (size_t i = 0; i < poller_.rangeCount() && n < solver::kMaxAnchors; ++i) {
    const ranging::BeaconRange& r = poller_.ranges()[i];
    if (!r.ok) continue;
    const config::BeaconEntry& b = s.beacon[r.id - 1];
    solver::Anchor& a = anchors[n++];
    a.id = r.id;
    a.x = b.x;
    a.y = b.y;
    a.z = b.z;
    a.range = r.meters;
  }
  solver::Options options;
  options.tagZ = s.height;
  options.maxRms = s.maxRms;
  fix_ = solver::solve(anchors, n, options);

  telemetry::JsonLineBuf<256> j;
  j.field("type", "position");
  if (fix_.ok) {
    ++fixes_;
    j.field("x", fix_.x, 3).field("y", fix_.y, 3).field("hdop", fix_.hdop, 2).field("rms", fix_.rms, 3);
    j.field("n", static_cast<unsigned>(fix_.used));
    if (fix_.excluded != 0) j.field("excluded", fix_.excluded);
    if (config::originSet(s)) {
      geo::Origin origin;
      origin.lat = s.olat;
      origin.lon = s.olon;
      geo::Enu local;
      local.e = fix_.x;
      local.n = fix_.y;
      local.u = s.height;
      const geo::Geodetic g = geo::fromEnu(origin, local);
      j.field("lat", g.lat, 7).field("lon", g.lon, 7);
    }
    j.field("ok", true);
  } else {
    ++failedFixes_;
    j.field("n", static_cast<unsigned>(n)).field("ok", false).field("err", fix_.err);
  }
  out.line(j.finish());
}

void Locator::finishCalibration(telemetry::Output& out) {
  const ranging::Calibration& c = poller_.calibration();
  telemetry::JsonLineBuf<256> j;
  j.field("type", "calibration").field("beacon", c.id);
  j.field("n", static_cast<unsigned>(c.good)).field("of", static_cast<unsigned>(c.tried));
  if (!c.ok) {
    j.field("ok", false).field("err", c.err);
    out.line(j.finish());
    return;
  }
  j.field("measured", c.measuredM, 3).field("true", c.trueM, 3).field("offset", c.offsetM, 3).field("spread", c.spread, 3);
  char key[8];
  beaconKey(key, sizeof(key), c.id, "off");
  const char* err = nullptr;
  // Triggers a settings change: the caller re-applies the settings.
  if (!store_.setDouble(key, c.offsetM, &err)) {
    j.field("ok", false).field("err", err);
  } else {
    j.field("saved", false).field("ok", true);
  }
  out.line(j.finish());
}

}  // namespace locator
