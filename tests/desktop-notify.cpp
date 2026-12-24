// SendDesktopNotification against a private D-Bus daemon: delivery to a stand-in notification
// server, and every way of having none. Never touches the user's own session bus.
#include <dlfcn.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

#include "tinto/app/services.hpp"

namespace fs = std::filesystem;
using tinto::app::Alert;
using tinto::app::SendDesktopNotification;
using namespace std::chrono_literals;

static int g_failures = 0;
#define CHECK(expr)                                                              \
  do {                                                                           \
    if (!(expr)) {                                                               \
      std::cerr << __FILE__ << ':' << __LINE__ << ": check failed: " #expr "\n"; \
      ++g_failures;                                                              \
    }                                                                            \
  } while (0)

namespace {

constexpr int kSkip = 77;
struct sd_bus;
struct sd_bus_message;

template <typename F>
F Symbol(void* library, const char* name) {
  return reinterpret_cast<F>(dlsym(library, name));
}

struct Received {
  std::string app, icon, summary, body;
  int calls = 0;
};

// Owns org.freedesktop.Notifications and answers Notify until told to stop.
void Serve(void* library, std::atomic<bool>& ready, std::atomic<bool>& stop, Received& received) {
  const auto open = Symbol<int (*)(sd_bus**)>(library, "sd_bus_open_user");
  const auto name = Symbol<int (*)(sd_bus*, const char*, std::uint64_t)>(library, "sd_bus_request_name");
  const auto process = Symbol<int (*)(sd_bus*, sd_bus_message**)>(library, "sd_bus_process");
  const auto wait = Symbol<int (*)(sd_bus*, std::uint64_t)>(library, "sd_bus_wait");
  const auto is_call = Symbol<int (*)(sd_bus_message*, const char*, const char*)>(
      library, "sd_bus_message_is_method_call");
  const auto read = Symbol<int (*)(sd_bus_message*, const char*, ...)>(library, "sd_bus_message_read");
  const auto reply = Symbol<int (*)(sd_bus_message*, const char*, ...)>(library, "sd_bus_reply_method_return");
  const auto unref = Symbol<sd_bus_message* (*)(sd_bus_message*)>(library, "sd_bus_message_unref");
  const auto close = Symbol<sd_bus* (*)(sd_bus*)>(library, "sd_bus_flush_close_unref");

  sd_bus* bus = nullptr;
  if (open(&bus) < 0 || name(bus, "org.freedesktop.Notifications", 0) < 0) return;
  ready = true;
  while (!stop) {
    sd_bus_message* message = nullptr;
    const int r = process(bus, &message);
    if (r < 0) break;
    if (message && is_call(message, "org.freedesktop.Notifications", "Notify") > 0) {
      const char *app = "", *icon = "", *summary = "", *body = "";
      std::uint32_t replaces = 0;
      if (read(message, "susss", &app, &replaces, &icon, &summary, &body) >= 0) {
        received.app = app;
        received.icon = icon;
        received.summary = summary;
        received.body = body;
        ++received.calls;
      }
      reply(message, "u", static_cast<std::uint32_t>(1));
    }
    if (message) unref(message);
    if (r == 0) wait(bus, 50000);
  }
  close(bus);
}

// A dbus-daemon with no activatable services, so nothing of the desktop can answer.
pid_t StartDaemon(const fs::path& dir, std::string& address) {
  const auto config = dir / "bus.conf";
  std::ofstream(config) << "<busconfig><type>session</type><listen>unix:dir=" << dir.string()
                        << "</listen><auth>EXTERNAL</auth><policy context=\"default\">"
                           "<allow send_destination=\"*\" eavesdrop=\"true\"/>"
                           "<allow eavesdrop=\"true\"/><allow own=\"*\"/></policy></busconfig>\n";
  int out[2];
  if (pipe(out) != 0) return -1;
  const pid_t pid = fork();
  if (pid == 0) {
    dup2(out[1], STDOUT_FILENO);
    close(out[0]);
    close(out[1]);
    const std::string option = "--config-file=" + config.string();
    execlp("dbus-daemon", "dbus-daemon", option.c_str(), "--nofork", "--print-address=1",
           static_cast<char*>(nullptr));
    _exit(127);
  }
  close(out[1]);
  for (char c = 0; read(out[0], &c, 1) == 1 && c != '\n';) address += c;
  close(out[0]);
  return pid;
}

}  // namespace

int main() {
  // A short path of its own: it holds Unix sockets, whose paths are limited.
  char pattern[] = "/tmp/tinto-notify-XXXXXX";
  if (!mkdtemp(pattern)) return 2;
  const fs::path dir = pattern;
  std::error_code ec;
  void* library = dlopen("libsystemd.so.0", RTLD_NOW);
  if (!library) {
    std::cout << "skipped: libsystemd.so.0 is not available\n";
    return kSkip;
  }

  const Alert alert{"tinto: job complete", "Q&A <draft>"};
  std::string error;

  // No session bus at all, and an address nothing listens on.
  unsetenv("DBUS_SESSION_BUS_ADDRESS");
  unsetenv("XDG_RUNTIME_DIR");
  CHECK(!SendDesktopNotification(alert, 2s, error));
  CHECK(!error.empty());
  setenv("DBUS_SESSION_BUS_ADDRESS", ("unix:path=" + (dir / "nothing").string()).c_str(), 1);
  error.clear();
  CHECK(!SendDesktopNotification(alert, 2s, error));
  CHECK(!error.empty());

  // A socket that accepts and never answers: the call ends at its deadline.
  {
    const auto path = (dir / "mute").string();
    sockaddr_un name{};
    name.sun_family = AF_UNIX;
    CHECK(path.size() < sizeof name.sun_path);
    std::strncpy(name.sun_path, path.c_str(), sizeof name.sun_path - 1);
    const int server = socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(bind(server, reinterpret_cast<sockaddr*>(&name), sizeof name) == 0);
    CHECK(listen(server, 4) == 0);
    setenv("DBUS_SESSION_BUS_ADDRESS", ("unix:path=" + path).c_str(), 1);
    const auto start = std::chrono::steady_clock::now();
    error.clear();
    CHECK(!SendDesktopNotification(alert, 500ms, error));
    const auto took = std::chrono::steady_clock::now() - start;
    CHECK(took >= 400ms && took < 3s);
    CHECK(!error.empty());
    close(server);
  }

  std::string address;
  const pid_t daemon = StartDaemon(dir, address);
  if (daemon <= 0 || address.empty()) {
    if (daemon > 0) waitpid(daemon, nullptr, 0);
    std::cout << "skipped: dbus-daemon is not available\n";
    return g_failures ? 1 : kSkip;
  }
  setenv("DBUS_SESSION_BUS_ADDRESS", address.c_str(), 1);

  // A bus without a notification service.
  error.clear();
  CHECK(!SendDesktopNotification(alert, 2s, error));
  CHECK(!error.empty());
  std::cout << "without a service: " << error << "\n";

  Received received;
  std::atomic<bool> ready{false}, stop{false};
  std::thread server([&] { Serve(library, ready, stop, received); });
  for (int i = 0; i < 100 && !ready; ++i) std::this_thread::sleep_for(20ms);
  CHECK(ready);
  error.clear();
  CHECK(SendDesktopNotification(alert, 3s, error));
  CHECK(error.empty());
  stop = true;
  server.join();
  CHECK(received.calls == 1);
  CHECK(received.app == "tinto");
  CHECK(received.summary == "tinto: job complete");
  CHECK(received.body == "Q&amp;A &lt;draft&gt;");
  CHECK(received.icon.empty());  // no tinto.png next to this test

  kill(daemon, SIGTERM);
  waitpid(daemon, nullptr, 0);
  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  fs::remove_all(dir, ec);
  std::cout << "desktop notification tests passed\n";
  return 0;
}
