#include "store.h"

namespace config {

namespace {

Store* self(cli::Context& ctx) { return static_cast<Store*>(ctx.user); }

bool cmdGet(const cli::Args& args, cli::Context& ctx) {
  Store& store = *self(ctx);
  if (args.argc() == 0) {
    // The beacon table has its own command (`beacon`), it would not fit here.
    for (size_t i = 0; i < fieldCount(); ++i) {
      if (store.applies(field(i)) && field(i).beacon == 0) store.writeField(ctx.reply, field(i));
    }
    ctx.reply.field("dirty", store.dirty());
    return true;
  }
  const Field* f = findField(args.arg(0));
  if (f == nullptr || !store.applies(*f)) {
    ctx.reply.field("err", "unknown key");
    return false;
  }
  store.writeField(ctx.reply, *f);
  return true;
}

bool cmdSet(const cli::Args& args, cli::Context& ctx) {
  Store& store = *self(ctx);
  if (args.argc() != 2) {
    ctx.reply.field("err", "usage: set <key> <value>");
    return false;
  }
  const char* err = nullptr;
  if (!store.set(args.arg(0), args.arg(1), &err)) {
    ctx.reply.field("key", args.arg(0)).field("err", err);
    return false;
  }
  store.writeField(ctx.reply, *findField(args.arg(0)));
  ctx.reply.field("saved", false);
  return true;
}

bool cmdSave(const cli::Args&, cli::Context& ctx) {
  if (!self(ctx)->save()) {
    ctx.reply.field("err", "flash write failed");
    return false;
  }
  return true;
}

bool cmdDefaults(const cli::Args&, cli::Context& ctx) {
  self(ctx)->resetToDefaults();
  ctx.reply.field("saved", false);
  return true;
}

}  // namespace

Store::Store(RoleMask role, Storage& storage) : role_(role), storage_(storage) {
  setDefaults(settings_);
}

size_t Store::load() {
  setDefaults(settings_);
  size_t loaded = 0;
  for (size_t i = 0; i < fieldCount(); ++i) {
    const Field& f = field(i);
    if (!applies(f)) continue;
    bool ok = false;
    switch (f.kind) {
      case Kind::Int:
      case Kind::Choice: {
        long v = 0;
        ok = storage_.readInt(f.key, &v) && putInt(settings_, f, v);
        break;
      }
      case Kind::Double: {
        double v = 0;
        ok = storage_.readDouble(f.key, &v) && putDouble(settings_, f, v);
        break;
      }
      case Kind::Text: {
        char text[kNameLength + 2] = {0};
        ok = storage_.readText(f.key, text, sizeof(text)) && putText(settings_, f, text);
        break;
      }
    }
    if (ok) ++loaded;
  }
  dirty_ = false;
  return loaded;
}

bool Store::save() {
  bool ok = true;
  for (size_t i = 0; i < fieldCount(); ++i) {
    const Field& f = field(i);
    if (!applies(f)) continue;
    switch (f.kind) {
      case Kind::Int:
      case Kind::Choice: ok = storage_.writeInt(f.key, getInt(settings_, f)) && ok; break;
      case Kind::Double: ok = storage_.writeDouble(f.key, getDouble(settings_, f)) && ok; break;
      case Kind::Text: ok = storage_.writeText(f.key, getText(settings_, f)) && ok; break;
    }
  }
  if (ok) dirty_ = false;
  return ok;
}

bool Store::set(const char* key, const char* text, const char** err) {
  const Field* f = findField(key);
  if (f == nullptr || !applies(*f)) {
    if (err != nullptr) *err = "unknown key";
    return false;
  }
  if (!setFromText(settings_, *f, text, err)) return false;
  dirty_ = true;
  notify(f);
  return true;
}

bool Store::setDouble(const char* key, double value, const char** err) {
  const Field* f = findField(key);
  if (f == nullptr || !applies(*f) || f->kind != Kind::Double) {
    if (err != nullptr) *err = "unknown key";
    return false;
  }
  if (!putDouble(settings_, *f, value)) {
    if (err != nullptr) *err = "out of range";
    return false;
  }
  dirty_ = true;
  notify(f);
  return true;
}

void Store::resetToDefaults() {
  setDefaults(settings_);
  dirty_ = true;
  notify(nullptr);
}

void Store::onChange(ChangeHandler handler, void* user) {
  handler_ = handler;
  handlerUser_ = user;
}

void Store::notify(const Field* f) {
  if (handler_ != nullptr) handler_(f, handlerUser_);
}

void Store::writeField(telemetry::JsonLine& json, const Field& f) const {
  switch (f.kind) {
    case Kind::Int: json.field(f.key, getInt(settings_, f)); break;
    case Kind::Double: json.field(f.key, getDouble(settings_, f), 6); break;
    case Kind::Text: json.field(f.key, getText(settings_, f)); break;
    case Kind::Choice: json.field(f.key, f.choices[getInt(settings_, f)]); break;
  }
}

void Store::registerCommands(cli::Shell& shell) {
  shell.add({"get", "get [key]", "Show settings", cmdGet, this});
  shell.add({"set", "set <key> <value>", "Change a setting (until reboot unless saved)", cmdSet,
             this});
  shell.add({"save", "save", "Store settings in flash", cmdSave, this});
  shell.add({"defaults", "defaults", "Factory settings (save to keep)", cmdDefaults, this});
}

}  // namespace config
