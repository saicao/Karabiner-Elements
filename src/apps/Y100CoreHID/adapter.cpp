// Local Karabiner-Elements 17 v7 keyboard output adapter for one Y100 configuration.
// The official Core Service does all input processing. No keyboard taps or key logs.
#include "report_health.hpp"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <libproc.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <os/log.h>
#include <poll.h>
#include <pqrs/karabiner/driverkit/client_protocol_version.hpp>
#include <pqrs/karabiner/driverkit/virtual_hid_device_driver.hpp>
#include <pqrs/karabiner/driverkit/virtual_hid_device_service/constants.hpp>
#include <pqrs/karabiner/driverkit/virtual_hid_device_service/parameters.hpp>
#include <pqrs/karabiner/driverkit/virtual_hid_device_service/request.hpp>
#include <pqrs/karabiner/driverkit/virtual_hid_device_service/response.hpp>
#include <pqrs/karabiner/virtual_hid_device_service/corehid.hpp>
#include <pqrs/osx/autorelease_pool.hpp>
#include <pqrs/unix_domain_stream/impl/protocol.hpp>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Bytes = std::vector<uint8_t>;
namespace wire = pqrs::unix_domain_stream::impl::protocol;
namespace ch = pqrs::karabiner::virtual_hid_device_service::corehid;
namespace dk = pqrs::karabiner::driverkit;
namespace v7 = dk::virtual_hid_device_service;
namespace oldhid = dk::virtual_hid_device_driver::hid_report;
namespace hid = ch::hid_report;
using json = nlohmann::json;
using Request = v7::request;
using Reply = v7::response;
using Msg = wire::message_type;
static_assert(Y100_UID > 0);
static std::string settings;
static const char* cfg = nullptr;
static constexpr const char* sender = "/Applications/Karabiner-Elements.app/Contents/Helpers/Karabiner-Core-Service.app/Contents/MacOS/Karabiner-Core-Service";
static volatile sig_atomic_t done = 0;
void stop(int) { done = 1; }
void note(const char* s) { os_log(OS_LOG_DEFAULT, "Y100 CoreHID: %{public}s", s); }
struct FD {
  int fd;
  explicit FD(int f) : fd(f) {}
  ~FD() {
    if (fd >= 0) {
      close(fd);
    }
  }
  FD(const FD&) = delete;
};
static bool allowed(const json& config) {
  try {
    const auto& profiles = config.at("profiles");
    if (!profiles.is_array()) {
      return false;
    }
    bool found = false;
    for (const auto& p : profiles) {
      if (!p.value("selected", false)) {
        continue;
      }
      if (found || p.at("name") != "Windows Keyboard for Mac" || p.at("virtual_hid_keyboard").at("keyboard_type_v2") != "ansi" ||
          !p.value("ignore_pointing_device_events_by_default", true)) {
        return false;
      }
      found = true;
      bool output = false, mouse = false, y100 = false;
      for (const auto& d : p.at("devices")) {
        const auto& i = d.at("identifiers");
        if (i == json{{"vendor_id", 1452}, {"product_id", 591}, {"is_keyboard", true}}) {
          if (output || !d.value("ignore", false)) {
            return false;
          }
          output = true;
        } else if (i == json{{"vendor_id", 9741}, {"product_id", 4227}, {"is_keyboard", true}}) {
          if (mouse || !d.value("ignore", false)) {
            return false;
          }
          mouse = true;
        } else if (i == json{{"vendor_id", 6493}, {"product_id", 8310}, {"is_keyboard", true}}) {
          if (y100 || d.value("ignore", false)) {
            return false;
          }
          y100 = true;
        } else if (!d.value("ignore", false)) {
          return false;
        }
      }
      if (!output || !mouse || !y100) {
        return false;
      }
    }
    return found;
  } catch (...) { return false; }
}
static bool scopeOK() {
  struct stat console{}, s{};
  if (stat("/dev/console", &console) != 0 || console.st_uid != Y100_UID || lstat(cfg, &s) != 0 ||
      !S_ISREG(s.st_mode) || s.st_uid != Y100_UID || s.st_nlink != 1 || s.st_size > 2097152 || s.st_size <= 0) {
    return false;
  }
  static ino_t accepted = 0;
  static timespec change{};
  if (accepted && s.st_ino == accepted && change.tv_sec == s.st_ctimespec.tv_sec && change.tv_nsec == s.st_ctimespec.tv_nsec) {
    return true;
  }
  FD f(open(cfg, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
  if (f.fd < 0) {
    return false;
  }
  struct stat t{};
  if (fstat(f.fd, &t) || t.st_uid != Y100_UID || !S_ISREG(t.st_mode) || t.st_ino != s.st_ino || t.st_size != s.st_size) {
    return false;
  }
  std::string data(s.st_size, ' ');
  if (read(f.fd, data.data(), data.size()) != s.st_size) {
    return false;
  }
  try {
    auto j = json::parse(data, [](int depth, json::parse_event_t, json&) {
      if (depth > 80){ throw std::runtime_error("profile nesting limit");
}
      return true; }, false);
    if (!allowed(j)) {
      return false;
    }
  } catch (...) { return false; }
  accepted = s.st_ino;
  change = s.st_ctimespec;
  return true;
}
// The upstream signed daemon handles the AX prompt and its own permission check.
// Confirm that macOS actually created an event service for this exact output.
struct Keyboard {
  io_registry_entry_t parent = 0;
  Keyboard() = default;
  Keyboard(const Keyboard&) = delete;
  ~Keyboard() { reset(); }
  void reset() {
    if (parent) {
      IOObjectRelease(parent);
    }
    parent = 0;
  }
  bool locate() {
    reset();
    auto match = IOServiceMatching("IOHIDEventService");
    if (!match) {
      return false;
    }
    auto props = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!props) {
      CFRelease(match);
      return false;
    }
    CFDictionarySetValue(props, CFSTR("Product"), CFSTR("Karabiner CoreHID VirtualHIDKeyboard"));
    CFDictionarySetValue(props, CFSTR("SerialNumber"), CFSTR("pqrs.org:Karabiner-CoreHID-VirtualHIDKeyboard"));
    int vendor = 0x05ac, product = 0x024f;
    auto vid = CFNumberCreate(nullptr, kCFNumberIntType, &vendor);
    auto pid = CFNumberCreate(nullptr, kCFNumberIntType, &product);
    CFDictionarySetValue(props, CFSTR("VendorID"), vid);
    CFDictionarySetValue(props, CFSTR("ProductID"), pid);
    CFRelease(vid);
    CFRelease(pid);
    CFDictionarySetValue(match, CFSTR("IOPropertyMatch"), props);
    CFRelease(props);
    auto service = IOServiceGetMatchingService(kIOMainPortDefault, match);
    if (!service) {
      return false;
    }
    for (int depth = 0; depth < 7; ++depth) {
      if (IOObjectConformsTo(service, "IOHIDResourceDeviceUserClient")) {
        parent = service;
        return true;
      }
      io_registry_entry_t next = 0;
      auto rc = IORegistryEntryGetParentEntry(service, kIOServicePlane, &next);
      IOObjectRelease(service);
      if (rc != KERN_SUCCESS) {
        return false;
      }
      service = next;
    }
    IOObjectRelease(service);
    return false;
  }
  std::optional<y100::counts> counters() const {
    if (!parent) {
      return {};
    }
    auto raw = IORegistryEntryCreateCFProperty(parent, CFSTR("IOHIDUserDeviceDebugState"), nullptr, 0);
    if (!raw) {
      return {};
    }
    if (CFGetTypeID(raw) != CFDictionaryGetTypeID()) {
      CFRelease(raw);
      return {};
    }
    auto field = [&](CFStringRef k) -> uint64_t {
      auto v = CFDictionaryGetValue((CFDictionaryRef)raw, k);
      int64_t n = 0;
      if (v && CFGetTypeID(v) == CFNumberGetTypeID()) {
        CFNumberGetValue((CFNumberRef)v, kCFNumberSInt64Type, &n);
      }
      return n > 0 ? uint64_t(n) : 0;
    };
    y100::counts sample{field(CFSTR("SetReportCount")), field(CFSTR("SetReportCompletedCount")),
                        field(CFSTR("SetReportTimeoutCount")), field(CFSTR("SetReportDroppedCount")),
                        field(CFSTR("HandleReportCount"))};
    CFRelease(raw);
    return sample;
  }
};
// The CoreHID 2.2.0 worker can keep the device alive after its client has
// disconnected. Only restart our dedicated launchd job, never the input service.
static bool recoverWorker() {
  char program[] = "/bin/launchctl", operation[] = "kickstart", option[] = "-k";
  char job[] = "system/org.pqrs.Karabiner-CoreHID-VirtualHIDDevice-Daemon";
  char path[] = "PATH=/usr/bin:/bin:/usr/sbin:/sbin";
  char* args[] = {program, operation, option, job, nullptr};
  char* env[] = {path, nullptr};
  pid_t pid = 0;
  if (posix_spawn(&pid, program, nullptr, nullptr, args, env) != 0) {
    return false;
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) {
      return false;
    }
  }
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
static bool karabiner(int fd) {
  uid_t uid;
  gid_t gid;
  pid_t peer = 0;
  socklen_t size = sizeof(peer);
  char executable[PROC_PIDPATHINFO_MAXSIZE] = {};
  return !getpeereid(fd, &uid, &gid) && uid == 0 &&
         !getsockopt(fd, SOL_LOCAL, LOCAL_PEERPID, &peer, &size) && peer > 0 &&
         proc_pidpath(peer, executable, sizeof(executable)) > 0 && !strcmp(executable, sender);
}
bool sendAll(int fd, const Bytes& b) {
  size_t p = 0;
  while (p < b.size() && !done) {
    auto n = write(fd, b.data() + p, b.size() - p);
    if (n <= 0) {
      return false;
    }
    p += n;
  }
  return p == b.size();
}
bool receive(int fd, void* dst, size_t size) {
  size_t p = 0;
  while (p < size && !done) {
    auto n = read(fd, (uint8_t*)dst + p, size - p);
    if (n <= 0) {
      return false;
    }
    p += n;
  }
  return p == size;
}
struct Channel {
  std::atomic_bool connected = false, ready = false, failed = false;
  ch::client api;
  pqrs::signal_slot::scoped_connection events = api.connect({.warning_reported = [](auto&) { note("CoreHID warning"); },
                                                             .connected = [this] { connected = true; },
                                                             .connect_failed = [this](auto&) { failed = true; },
                                                             .closed = [this] {ready=false;connected=false;failed=true; },
                                                             .error_occurred = [this](auto&) { failed = true; },
                                                             .virtual_hid_keyboard_ready = [this](bool r) { ready = r; }});
  template <typename Old, typename New>
  bool post(const uint8_t* b, size_t n) {
    static_assert(sizeof(Old) == sizeof(New) && std::is_trivially_copyable_v<New>);
    New r;
    if (sizeof(r) != n || b[0] != *(const uint8_t*)&r) {
      return false;
    }
    if (!ready) {
      return true;
    }
    memcpy(&r, b, n);
    api.async_post_report(r);
    return true;
  }
  bool handle(Request op, const uint8_t* b, size_t n) {
    switch (op) {
      case Request::virtual_hid_keyboard_initialize: {
        v7::virtual_hid_keyboard_parameters p;
        if (n != sizeof(p)) {
          return false;
        }
        memcpy(&p, b, n);
        if (type_safe::get(p.get_vendor_id()) != 1452 || type_safe::get(p.get_product_id()) != 591) {
          return false;
        }
        api.async_virtual_hid_keyboard_initialize({p.get_vendor_id(), p.get_product_id(), p.get_country_code()});
        return true;
      }
      case Request::virtual_hid_keyboard_terminate:
        ready = false;
        api.async_virtual_hid_keyboard_terminate();
        return true;
      case Request::virtual_hid_keyboard_reset:
        api.async_virtual_hid_keyboard_reset();
        return true;
      case Request::virtual_hid_pointing_terminate:
      case Request::virtual_hid_pointing_reset:
        return true;
      case Request::post_keyboard_input_report:
        return post<oldhid::keyboard_input, hid::keyboard_input>(b, n);
      case Request::post_consumer_input_report:
        return post<oldhid::consumer_input, hid::consumer_input>(b, n);
      case Request::post_apple_vendor_keyboard_input_report:
        return post<oldhid::apple_vendor_keyboard_input, hid::apple_vendor_keyboard_input>(b, n);
      case Request::post_apple_vendor_top_case_input_report:
        return post<oldhid::apple_vendor_top_case_input, hid::apple_vendor_top_case_input>(b, n);
      case Request::post_generic_desktop_input_report:
        return post<oldhid::generic_desktop_input, hid::generic_desktop_input>(b, n);
      default:
        return false; // No virtual mouse on this installation.
    }
  }
  // Protocol v7 calls the virtual device backend "driver". Only report real CoreHID status.
  Bytes state(bool isReady) {
    bool ok = connected && !failed;
    return {std::to_underlying(Reply::driver_activated), uint8_t(ok), std::to_underlying(Reply::driver_connected), uint8_t(ok),
            std::to_underlying(Reply::driver_version_mismatched), 0, std::to_underlying(Reply::virtual_hid_keyboard_ready), uint8_t(ok && isReady),
            std::to_underlying(Reply::virtual_hid_pointing_ready), 0};
  }
  bool serve(int fd) {
    api.async_start();
    for (int i = 0; i < 100 && !failed && !connected && !done; ++i) {
      std::this_thread::sleep_for(30ms);
    }
    if (!connected || failed) {
      return false;
    }
    note("Karabiner v7 to CoreHID v1 connected");
    std::optional<bool> last;
    auto tick = Clock::now(), guard = tick, lastRx = tick;
    uint64_t serial = 1;
    bool visible = false;
    auto nextCheck = tick;
    Keyboard device;
    y100::health health;
    bool wedged = false;
    auto recheck = tick;
    while (!done && connected && !failed) {
      auto now = Clock::now();
      if (now >= guard) {
        if (!scopeOK()) {
          note("profile changed; releasing keyboard");
          break;
        }
        guard = now + 300ms;
      }
      if (now - lastRx > 25s) {
        break;
      }
      if (now >= tick) {
        if (!sendAll(fd, wire::make_heartbeat_frame())) {
          break;
        }
        tick = now + 2500ms;
      }
      if (!ready) {
        visible = false;
        device.reset();
        health = {};
        nextCheck = now;
      } else if (now >= nextCheck) {
        nextCheck = now + 45ms;
        if (!device.parent || now >= recheck) {
          if (!device.locate()) {
            if (visible) {
              break;
            }
            nextCheck = now + 125ms;
            continue;
          }
          recheck = now + 2s;
        }
        auto sample = device.counters();
        if (!sample) {
          note("no device counters, keeping native input");
          break;
        }
        const auto decision = health.observe(now, *sample);
        if (decision == y100::decision::release) {
          note("stalled output, releasing physical keyboard");
          wedged = true;
          break;
        }
        if (health.needs_probe()) {
          health.mark_sent(now, *sample);
          api.async_post_report(hid::keyboard_input{});
        }
        visible = decision == y100::decision::healthy;
      }
      bool active = ready && visible;
      if (last != active) {
        if (!sendAll(fd, wire::make_request_frame(serial++, state(active)))) {
          break;
        }
        last = active;
        note(active ? "CoreHID keyboard ready" : "CoreHID keyboard pending");
      }
      pollfd p{fd, POLLIN, 0};
      if (poll(&p, 1, 50) < 0) {
        break;
      }
      if (p.revents & (POLLHUP | POLLERR | POLLNVAL)) {
        break;
      }
      if (!(p.revents & POLLIN)) {
        continue;
      }
      std::array<uint8_t, 4> head;
      if (!receive(fd, head.data(), 4)) {
        break;
      }
      size_t n = wire::decode_uint32(head);
      if (n == 0 || n > v7::constants::unix_domain_stream_max_message_size + wire::type_size + wire::request_id_size) {
        break;
      }
      Bytes msg(n);
      if (!receive(fd, msg.data(), n)) {
        break;
      }
      lastRx = Clock::now();
      auto t = Msg(msg[0]);
      if (t == Msg::heartbeat || t == Msg::response) {
        continue;
      }
      if (t == Msg::health_check) {
        if (!sendAll(fd, wire::make_health_check_response_frame())) {
          break;
        }
        continue;
      }
      if (t != Msg::request || n < 12) {
        break;
      }
      auto id = wire::decode_uint64(msg, 1);
      auto op = Request(msg[11]);
      if (msg[9] != type_safe::get(dk::client_protocol_version::embedded_client_protocol_version) || msg[10] != 0 ||
          !handle(op, msg.data() + 12, n - 12)) {
        note("unsupported v7 request; releasing keyboard");
        break;
      }
      if (!sendAll(fd, wire::make_response_frame(id, {}))) {
        break;
      }
    }
    shutdown(fd, SHUT_RDWR);
    if (connected && !wedged) {
      api.async_virtual_hid_keyboard_reset();
      api.async_virtual_hid_keyboard_terminate();
    }
    note("Karabiner session ended");
    return wedged;
  }
};
// Acknowledge v7 requests even while the user has selected a blank profile.
// Leave keyboard_ready false and discard all reports. Never replay typed keys.
static void nativeMode(int fd, bool& paused) {
  auto next = Clock::now();
  auto guard = next;
  while (!done) {
    auto now = Clock::now();
    if (now >= guard) {
      bool ok = scopeOK();
      if (!ok) {
        paused = false;
      }
      if (ok && !paused) {
        return;
      }
      guard = now + 300ms;
    }
    if (now >= next) {
      if (!sendAll(fd, wire::make_heartbeat_frame())) {
        return;
      }
      next = now + 2500ms;
    }
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, 300) < 0 || p.revents & (POLLHUP | POLLERR | POLLNVAL)) {
      return;
    }
    if (!(p.revents & POLLIN)) {
      continue;
    }
    std::array<uint8_t, 4> head;
    if (!receive(fd, head.data(), 4)) {
      return;
    }
    size_t n = wire::decode_uint32(head);
    if (n == 0 || n > 1033) {
      return;
    }
    Bytes msg(n);
    if (!receive(fd, msg.data(), n)) {
      return;
    }
    if (Msg(msg[0]) == Msg::request && n >= 9) {
      if (!sendAll(fd, wire::make_response_frame(wire::decode_uint64(msg, 1), {}))) {
        return;
      }
    } else if (Msg(msg[0]) == Msg::health_check) {
      if (!sendAll(fd, wire::make_health_check_response_frame())) {
        return;
      }
    }
  }
}
int run() {
  auto dir = v7::constants::get_rootonly_directory();
  auto socketPath = v7::constants::get_server_socket_file_path();
  struct stat s{};
  if (lstat(dir.c_str(), &s) && errno == ENOENT) {
    mkdir(dir.c_str(), 0700);
  }
  if (lstat(dir.c_str(), &s) || s.st_uid != 0 || !S_ISDIR(s.st_mode) || (s.st_mode & 0077)) {
    return 11;
  }
  FD lock(open((dir / "y100-corehid.lock").c_str(), O_CREAT | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0600));
  if (lock.fd < 0 || flock(lock.fd, LOCK_EX | LOCK_NB)) {
    return 12;
  }
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  addr.sun_len = sizeof(addr);
  if (strlcpy(addr.sun_path, socketPath.c_str(), sizeof(addr.sun_path)) >= sizeof(addr.sun_path)) {
    return 13;
  }
  if (!lstat(addr.sun_path, &s)) {
    if (!S_ISSOCK(s.st_mode) || s.st_uid != 0) {
      return 14;
    }
    FD test(socket(AF_UNIX, SOCK_STREAM, 0));
    if (test.fd < 0 || connect(test.fd, (sockaddr*)&addr, sizeof(addr)) == 0 || errno != ECONNREFUSED) {
      return 15;
    }
    if (unlink(addr.sun_path)) {
      return 16;
    }
  }
  FD listener(socket(AF_UNIX, SOCK_STREAM, 0));
  if (listener.fd < 0 || bind(listener.fd, (sockaddr*)&addr, sizeof(addr)) || listen(listener.fd, 4)) {
    return 17;
  }
  fcntl(listener.fd, F_SETFD, FD_CLOEXEC);
  if (lstat(addr.sun_path, &s)) {
    return 18;
  }
  auto inode = s.st_ino;
  note("ready for original Karabiner Core Service");
  bool paused = false;
  y100::retry_window restarts;
  while (!done) {
    pollfd p{listener.fd, POLLIN, 0};
    if (poll(&p, 1, 1000) <= 0) {
      if (lstat(addr.sun_path, &s) || s.st_ino != inode) {
        break;
      }
      continue;
    }
    FD peer(accept(listener.fd, nullptr, nullptr));
    if (peer.fd < 0 || !karabiner(peer.fd)) {
      continue;
    }
    fcntl(peer.fd, F_SETFD, FD_CLOEXEC);
    timeval deadline{2, 0};
    setsockopt(peer.fd, SOL_SOCKET, SO_RCVTIMEO, &deadline, sizeof(deadline));
    setsockopt(peer.fd, SOL_SOCKET, SO_SNDTIMEO, &deadline, sizeof(deadline));
    if (paused || !scopeOK()) {
      note("native input until scoped profile selected");
      nativeMode(peer.fd, paused);
      continue;
    }
    if (Channel{}.serve(peer.fd) && !done && scopeOK()) {
      // The socket is already closed and physical input is returned to macOS.
      if (!restarts.allow(Clock::now()) || !recoverWorker()) {
        paused = true;
        note("automatic recovery paused, native input retained");
      } else {
        note("restarted dedicated CoreHID worker");
      }
    }
  }
  if (!lstat(addr.sun_path, &s) && s.st_ino == inode) {
    unlink(addr.sun_path);
  }
  return 0;
}
int main(int argc, char** argv) {
  if (geteuid() != 0 && argc == 3 && std::string(argv[1]) == "--validate") {
    std::ifstream f(argv[2]);
    auto j = json::parse(f);
    printf("v7 params=%zu keyboard=%zu valid=%d\n", sizeof(v7::virtual_hid_keyboard_parameters), sizeof(hid::keyboard_input), int(allowed(j)));
    return allowed(j) ? 0 : 1;
  }
  if (geteuid() != 0 || argc != 1) {
    return 77;
  }
  const auto* user = getpwuid(Y100_UID);
  if (!user || !user->pw_dir || user->pw_dir[0] != '/') {
    return 78;
  }
  settings = std::string(user->pw_dir) + "/.config/karabiner/karabiner.json";
  cfg = settings.c_str();
  umask(0077);
  signal(SIGTERM, stop);
  signal(SIGINT, stop);
  signal(SIGPIPE, SIG_IGN);
  pqrs::dispatcher::extra::initialize_shared_dispatcher(pqrs::osx::autorelease_pool::execute_with_autorelease_pool);
  int rc = run();
  if (rc) {
    os_log_error(OS_LOG_DEFAULT, "Y100 CoreHID: service stopped with status %d", rc);
  }
  pqrs::dispatcher::extra::terminate_shared_dispatcher();
  return rc;
}
