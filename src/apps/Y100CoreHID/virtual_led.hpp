#pragma once
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <dispatch/dispatch.h>

namespace y100 {
// The filter reads the initial LED mode as the event service opens. A later
// property update can be stored successfully without changing the open filter.
// Install the listener before asking CoreHID to create the keyboard.
class virtual_led {
public:
  static CFMutableDictionaryRef match_keyboard() {
    auto match = IOServiceMatching("IOHIDEventService");
    if (!match) {
      return nullptr;
    }
    auto props = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!props) {
      CFRelease(match);
      return nullptr;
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
    return match;
  }

  static bool configured(io_service_t e) {
    auto props = IORegistryEntryCreateCFProperty(e, CFSTR("HIDEventServiceProperties"), nullptr, 0);
    if (!props) {
      return false;
    }
    auto mode = CFGetTypeID(props) == CFDictionaryGetTypeID()
                    ? CFDictionaryGetValue(static_cast<CFDictionaryRef>(props), CFSTR("HIDCapsLockLED"))
                    : nullptr;
    bool ok = mode && CFEqual(mode, CFSTR("Inhibit"));
    CFRelease(props);
    return ok;
  }

private:
  IONotificationPortRef port = nullptr;
  io_iterator_t it = 0;
  dispatch_queue_t queue = nullptr;
  static void publish(void*, io_iterator_t devices) {

    while (auto e = IOIteratorNext(devices)) {
      // This match includes the CoreHID product AND serial, not just the
      // Apple vendor and product IDs shared with real keyboards.
      IORegistryEntrySetCFProperty(e, CFSTR("HIDCapsLockLED"), CFSTR("Inhibit"));
      IOObjectRelease(e);
    }
  }

public:
  virtual_led() = default;
  virtual_led(const virtual_led&) = delete;
  bool start() {
    port = IONotificationPortCreate(kIOMainPortDefault);
    if (!port) {
      return false;
    }
    queue = dispatch_queue_create("local.y100.light", dispatch_queue_attr_make_with_qos_class(
                                                          DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
    if (!queue) {
      return false;
    }
    auto match = match_keyboard();
    if (!match) {
      return false;
    }
    auto rc = IOServiceAddMatchingNotification(port, kIOFirstPublishNotification, match, publish, nullptr, &it);
    if (rc != KERN_SUCCESS) {
      return false;
    }
    // Do not apply a late setting to a keyboard that already exists.
    while (auto s = IOIteratorNext(it)) {
      IOObjectRelease(s);
    }
    IONotificationPortSetDispatchQueue(port, queue);
    dispatch_sync_f(queue, nullptr, [](void*) {});
    return true;
  }
  ~virtual_led() {
    if (port) {
      IONotificationPortDestroy(port);
    }
    if (queue) {
      dispatch_sync_f(queue, nullptr, [](void*) {});
    }
    if (it) {
      IOObjectRelease(it);
    }
    if (queue) {
      dispatch_release(queue);
    }
  }
};
} // namespace y100
