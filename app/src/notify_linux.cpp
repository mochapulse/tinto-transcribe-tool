// Linux desktop notifications: org.freedesktop.Notifications.Notify on the session bus, through
// sd-bus loaded at run time so that libsystemd is not a dependency.
#include "tinto/app/services.hpp"

#ifdef __linux__
#include <dlfcn.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <system_error>
#endif

namespace tinto::app {

#ifdef __linux__
namespace {

struct sd_bus;
struct sd_bus_message;
struct sd_bus_slot;
struct sd_bus_error {
  const char* name;
  const char* message;
  int need_free;
};
using Handler = int (*)(sd_bus_message*, void*, sd_bus_error*);

struct SdBus {
  int (*open_user)(sd_bus**) = nullptr;
  int (*new_method_call)(sd_bus*, sd_bus_message**, const char*, const char*, const char*,
                         const char*) = nullptr;
  int (*append)(sd_bus_message*, const char*, ...) = nullptr;
  int (*call_async)(sd_bus*, sd_bus_slot**, sd_bus_message*, Handler, void*,
                    std::uint64_t) = nullptr;
  int (*process)(sd_bus*, sd_bus_message**) = nullptr;
  int (*wait)(sd_bus*, std::uint64_t) = nullptr;
  const sd_bus_error* (*get_error)(sd_bus_message*) = nullptr;
  sd_bus_slot* (*slot_unref)(sd_bus_slot*) = nullptr;
  sd_bus_message* (*message_unref)(sd_bus_message*) = nullptr;
  void (*close)(sd_bus*) = nullptr;
  sd_bus* (*unref)(sd_bus*) = nullptr;

  bool Load() {
    void* library = dlopen("libsystemd.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!library) return false;
    bool ok = true;
    const auto symbol = [&](auto& out, const char* name) {
      out = reinterpret_cast<std::decay_t<decltype(out)>>(dlsym(library, name));
      ok = ok && out != nullptr;
    };
    symbol(open_user, "sd_bus_open_user");
    symbol(new_method_call, "sd_bus_message_new_method_call");
    symbol(append, "sd_bus_message_append");
    symbol(call_async, "sd_bus_call_async");
    symbol(process, "sd_bus_process");
    symbol(wait, "sd_bus_wait");
    symbol(get_error, "sd_bus_message_get_error");
    symbol(slot_unref, "sd_bus_slot_unref");
    symbol(message_unref, "sd_bus_message_unref");
    symbol(close, "sd_bus_close");
    symbol(unref, "sd_bus_unref");
    return ok;
  }
};

struct Reply {
  const SdBus* api;
  bool received = false;
  std::string error;
};

int OnReply(sd_bus_message* message, void* data, sd_bus_error*) {
  auto* reply = static_cast<Reply*>(data);
  reply->received = true;
  if (const sd_bus_error* error = reply->api->get_error(message)) {
    reply->error = error->message ? error->message : error->name ? error->name : "bus error";
  }
  return 0;
}

// The body may be read as markup.
std::string Escape(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else out += c;
  }
  return out;
}

// file:// URI of tinto.png next to the running executable, or empty.
std::string IconUri() {
  std::error_code ec;
  const auto self = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (ec) return {};
  const auto icon = self.parent_path() / "tinto.png";
  if (!std::filesystem::is_regular_file(icon, ec)) return {};
  static const char* const digits = "0123456789ABCDEF";
  std::string uri = "file://";
  for (const unsigned char c : icon.string()) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
        std::strchr("/-_.~", c)) {
      uri += static_cast<char>(c);
    } else {
      uri += {'%', digits[c >> 4], digits[c & 15]};
    }
  }
  return uri;
}

}  // namespace

bool SendDesktopNotification(const Alert& alert, std::chrono::milliseconds timeout,
                             std::string& error) {
  SdBus api;
  if (!api.Load()) {
    error = "libsystemd.so.0 is not available";
    return false;
  }
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  sd_bus* bus = nullptr;
  if (const int r = api.open_user(&bus); r < 0) {
    error = std::string("no session bus: ") + std::strerror(-r);
    return false;
  }
  sd_bus_message* message = nullptr;
  sd_bus_slot* slot = nullptr;
  Reply reply{&api, false, {}};
  int r = api.new_method_call(bus, &message, "org.freedesktop.Notifications",
                              "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
                              "Notify");
  const std::string icon = IconUri();
  const std::string body = Escape(alert.body);
  // app_name, replaces_id, app_icon, summary, body, no actions, no hints, default expiry.
  if (r >= 0) {
    r = api.append(message, "susssasa{sv}i", "tinto", static_cast<std::uint32_t>(0), icon.c_str(),
                   alert.title.c_str(), body.c_str(), 0, 0, static_cast<std::int32_t>(-1));
  }
  const auto usec = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(timeout).count());
  if (r >= 0) r = api.call_async(bus, &slot, message, OnReply, &reply, usec);
  // Drive the connection here: sd_bus_call would wait much longer on a bus that never answers.
  while (r >= 0 && !reply.received) {
    r = api.process(bus, nullptr);
    if (r != 0) continue;
    const auto left = std::chrono::duration_cast<std::chrono::microseconds>(
        deadline - std::chrono::steady_clock::now());
    if (left.count() <= 0) break;
    r = api.wait(bus, static_cast<std::uint64_t>(left.count()));
  }
  if (r < 0) {
    error = std::string("notification service: ") + std::strerror(-r);
  } else if (!reply.received) {
    error = "notification service: no answer in time";
  } else {
    error = reply.error;
  }
  api.slot_unref(slot);
  api.message_unref(message);
  api.close(bus);  // without flushing: a stalled bus must not block the worker
  api.unref(bus);
  return error.empty();
}

#else

bool SendDesktopNotification(const Alert&, std::chrono::milliseconds, std::string& error) {
  error = "desktop notifications are sent by the tray on this platform";
  return false;
}

#endif

}  // namespace tinto::app
