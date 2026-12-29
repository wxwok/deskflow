/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2024, 2026 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2022, 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/EiComputer.h"

#include "base/IEventQueue.h"
#include "base/Log.h"
#include "common/Constants.h"
#include "common/PhoneEdgeLink.h"
#include "common/Settings.h"
#include "deskflow/App.h"
#include "deskflow/IComputer.h"
#include "deskflow/KeyTypes.h"
#include "deskflow/OptionTypes.h"
#include "platform/EiBackendReconnect.h"
#include "platform/EiClipboard.h"
#include "platform/EiEventQueueBuffer.h"
#include "platform/EiKeyState.h"
#include "platform/EiRelativePointer.h"
#include "platform/PortalInputCapture.h"
#include "platform/PortalRemoteDesktop.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>
#if defined(__linux__)
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif
#include <cstring>
#include <unistd.h>
#include <vector>

// Values are in fractional wheel-click units (1.0 == one full 120-unit click) for trackpad
// and pixels in scroll wheel events.
struct ScrollRemainder
{
  double x;
  double y;
};

namespace deskflow {

EiComputer::EiComputer(bool isPrimary, IEventQueue *events, bool usePortal)
    : PlatformComputer{events},
      m_isPrimary{isPrimary},
      m_events{events},
      m_w{1},
      m_h{1},
      m_isOnComputer{isPrimary}
{
  initEi();
  m_keyState = new EiKeyState(this, events);
  // install event handlers
  m_events->addHandler(EventTypes::System, m_events->getSystemTarget(), [this](const auto &e) {
    handleSystemEvent(e);
  });

  if (usePortal) {
    m_events->addHandler(EventTypes::EIConnected, getEventTarget(), [this](const auto &e) {
      handleConnectedToEisEvent(e);
    });
    if (isPrimary) {
      m_events->addHandler(EventTypes::InputCaptureRecreate, getEventTarget(), [this](const auto &) {
        onInputCaptureRecreate();
      });
      // Portal input capture manages its own clipboard
      m_portalInputCapture = new PortalInputCapture(this, m_events);
      PhoneEdgeHub::instance().setChangedHandler([this] {
        if (m_portalInputCapture != nullptr) {
          m_portalInputCapture->setSwitchEdges(m_switchEdges);
        }
      });
      PhoneEdgeHub::instance().setShiftQuery([this] { return shiftHeld(); });
#ifdef HAVE_LIBPORTAL_SHORTCUTS
      m_portalGlobalShortcuts = new PortalGlobalShortcuts(this, m_events);
#endif
    } else {
      m_events->addHandler(EventTypes::EISessionClosed, getEventTarget(), [this](const auto &) {
        handlePortalSessionClosed();
      });
      m_portalRemoteDesktop = new PortalRemoteDesktop(this, m_events);
      // Create clipboard for remote desktop (secondary computer)
      m_clipboard = new EiClipboard(kClipboardClipboard);
    }
  } else {
    // Note: socket backend does not support reconnections
    if (auto rc = ei_setup_backend_socket(m_ei, nullptr); rc != 0) {
      LOG_ERR("ei init error: %s", strerror(-rc));
      throw std::runtime_error("failed to init ei context");
    }
    // libei set the backend before returning. A later ei_setup_backend_fd
    // on this context would abort.
    m_eiBackendAttached = true;
    // Create clipboard for socket backend
    m_clipboard = new EiClipboard(kClipboardClipboard);
  }

  // disable sleep if the flag is set
  if (Settings::value(Settings::Core::PreventSleep).toBool()) {
    m_powerManager.disableSleep();
  }
}

EiComputer::~EiComputer()
{
  cancelCaptureReleaseWatch();
  m_events->adoptBuffer(nullptr);
  m_events->removeHandler(EventTypes::System, m_events->getSystemTarget());
  m_events->removeHandler(EventTypes::InputCaptureRecreate, getEventTarget());

  cancelIdleEmulationTimer();

  cleanupEi();

  delete m_keyState;
  delete m_clipboard;

#ifdef HAVE_LIBPORTAL_SHORTCUTS
  delete m_portalGlobalShortcuts;
#endif
  PhoneEdgeHub::instance().setChangedHandler({});
  PhoneEdgeHub::instance().setShiftQuery({});
  delete m_portalInputCapture;
  delete m_portalRemoteDesktop;
}

void EiComputer::eiLogEvent(ei_log_priority priority, const char *message) const
{
  switch (priority) {
  case EI_LOG_PRIORITY_DEBUG:
    LOG_VERBOSE("ei: %s", message);
    break;
  case EI_LOG_PRIORITY_INFO:
    LOG_INFO("ei: %s", message);
    break;
  case EI_LOG_PRIORITY_WARNING:
    LOG_WARN("ei: %s", message);
    break;
  case EI_LOG_PRIORITY_ERROR:
    LOG_ERR("ei: %s", message);
    break;
  default:
    LOG_PRINT("ei: %s", message);
    break;
  }
}

void EiComputer::initEi()
{
  if (m_isPrimary) {
    m_ei = ei_new_receiver(nullptr); // we receive from the display server
  } else {
    m_ei = ei_new_sender(nullptr); // we send to the display server
  }
  ei_set_user_data(m_ei, this);
  ei_log_set_priority(m_ei, EI_LOG_PRIORITY_DEBUG);
  ei_log_set_handler(m_ei, handleEiLogEvent);
  std::string configName = kAppId;
  ei_configure_name(m_ei, configName.append(" client").c_str());

  // install the platform event queue
  m_events->adoptBuffer(nullptr);
  m_events->adoptBuffer(new EiEventQueueBuffer(m_ei, m_events));
}

void EiComputer::cleanupEi()
{
  for (auto device : m_eiDevices) {
    delete static_cast<ScrollRemainder *>(ei_device_get_user_data(device));
    ei_device_set_user_data(device, nullptr);
  }

  if (m_eiPointer) {
    m_eiPointer = ei_device_unref(m_eiPointer);
  }
  if (m_eiKeyboard) {
    m_eiKeyboard = ei_device_unref(m_eiKeyboard);
  }
  if (m_eiAbs) {
    m_eiAbs = ei_device_unref(m_eiAbs);
  }
  m_eiSeat = ei_seat_unref(m_eiSeat);
  for (auto device : m_eiDevices) {
    ei_device_unref(device);
  }
  m_eiDevices.clear();
  m_ei = ei_unref(m_ei);
  m_eiBackendAttached = false;
}

void *EiComputer::getEventTarget() const
{
  return const_cast<void *>(static_cast<const void *>(this));
}

bool EiComputer::getClipboard(ClipboardID id, IClipboard *clipboard) const
{
  // If using portal input capture, get clipboard from there
  if (m_portalInputCapture) {
    const auto sourceClipboard = m_portalInputCapture->getClipboard(id);
    if (!sourceClipboard) {
      return false;
    }
    return IClipboard::copy(clipboard, sourceClipboard);
  }

  // Otherwise use our own clipboard
  if (!m_clipboard) {
    return false;
  }

  return IClipboard::copy(clipboard, m_clipboard);
}

void EiComputer::getShape(int32_t &x, int32_t &y, int32_t &w, int32_t &h) const
{
  x = m_x;
  y = m_y;
  w = m_w;
  h = m_h;
}

std::vector<deskflow::MonitorRect> EiComputer::getMonitors() const
{
  if (deskflow::hasUsableMonitors(m_monitors)) {
    return m_monitors;
  }
  return {};
}

void EiComputer::setMonitorSwitchEdges(const std::vector<deskflow::EdgeSpan> &edges)
{
  m_switchEdges = edges;
  if (m_portalInputCapture != nullptr) {
    m_portalInputCapture->setSwitchEdges(edges);
  }
}

void EiComputer::getCursorPos(int32_t &x, int32_t &y) const
{
  x = m_cursorX;
  y = m_cursorY;
}

void EiComputer::reconfigure(uint32_t activeSides)
{
  const static auto sidesText = sidesMaskToString(activeSides);
  LOG_DEBUG("active sides: %s (0x%02x)", sidesText.c_str(), activeSides);
  m_activeSides = activeSides;
}

std::uint32_t EiComputer::activeSides()
{
  return m_activeSides;
}

void EiComputer::warpCursor(int32_t x, int32_t y)
{
  m_cursorX = x;
  m_cursorY = y;
}

std::uint32_t EiComputer::registerHotKey(KeyID key, KeyModifierMask mask)
{
  static std::uint32_t next_id;
  std::uint32_t id = std::max(++next_id, 1u);

  // Bug: id rollover means duplicate hotkey ids. Oh well.

  auto set = m_hotkeys.find(key);
  if (set == m_hotkeys.end()) {
    m_hotkeys.try_emplace(key, HotKeySet{key});
    set = m_hotkeys.find(key);
  }
  set->second.addItem(HotKeyItem(mask, id));

  updatePortalGlobalShortcuts();

  return id;
}

void EiComputer::unregisterHotKey(uint32_t id)
{
  for (auto it = m_hotkeys.begin(); it != m_hotkeys.end(); ++it) {
    if (it->second.removeById(id)) {
      if (it->second.empty())
        m_hotkeys.erase(it);
      updatePortalGlobalShortcuts();
      break;
    }
  }
}

void EiComputer::updatePortalGlobalShortcuts()
{
#ifdef HAVE_LIBPORTAL_SHORTCUTS
  if (!m_portalGlobalShortcuts) {
    return;
  }

  if (!m_activated) {
    return;
  }

  std::vector<PortalGlobalShortcuts::HotKey> hotkeys;

  for (const auto &[key, set] : m_hotkeys) {
    (void)key;

    const auto setHotKeys = set.getPortalHotKeys();
    hotkeys.insert(hotkeys.end(), setHotKeys.begin(), setHotKeys.end());
  }

  m_portalGlobalShortcuts->setHotKeys(std::move(hotkeys));
#endif
}

void EiComputer::fakeInputBegin()
{
  // FIXME -- not implemented
}

void EiComputer::fakeInputEnd()
{
  // FIXME -- not implemented
}

std::int32_t EiComputer::getJumpZoneSize() const
{
  return 1;
}

bool EiComputer::isAnyMouseButtonDown(uint32_t &buttonID) const
{
  if (m_buttons.none())
    return false;

  buttonID = std::countr_zero(m_buttons.to_ulong());
  return true;
}

void EiComputer::getCursorCenter(int32_t &x, int32_t &y) const
{
  x = m_x + m_w / 2;
  y = m_y + m_h / 2;
}

void EiComputer::fakeMouseButton(ButtonID button, bool press)
{
  uint32_t code;

  if (!m_eiPointer)
    return;

  switch (button) {
  case kButtonLeft:
    code = 0x110; // BTN_LEFT
    break;
  case kButtonMiddle:
    code = 0x112; // BTN_MIDDLE
    break;
  case kButtonRight:
    code = 0x111; // BTN_RIGHT
    break;
  default:
    code = 0x110 + (button - 1);
    break;
  }

  ensureEmulating();
  ei_device_button_button(m_eiPointer, code, press);
  ei_device_frame(m_eiPointer, ei_now(m_ei));
}

void EiComputer::fakeMouseMove(int32_t x, int32_t y)
{
  // We get one motion event before enter() with the target position
  if (!m_isOnComputer) {
    m_cursorX = x;
    m_cursorY = y;
    return;
  }

  if (!m_eiAbs)
    return;

  ensureEmulating();
  ei_device_pointer_motion_absolute(m_eiAbs, x, y);
  ei_device_frame(m_eiAbs, ei_now(m_ei));
}

void EiComputer::fakeMouseRelativeMove(int32_t dx, int32_t dy) const
{
  if (!m_eiPointer)
    return;

  ensureEmulating();
  ei_device_pointer_motion(m_eiPointer, dx, dy);
  ei_device_frame(m_eiPointer, ei_now(m_ei));
}

void EiComputer::fakeMouseWheel(ScrollDelta delta) const
{
  if (!m_eiPointer)
    return;

  delta = applyScrollModifier(delta);
  // libei and deskflow seem to use opposite directions, so we have
  // to send EI the opposite of the value received if we want to remain
  // compatible with other platforms (including X11).
  ensureEmulating();
  ei_device_scroll_discrete(m_eiPointer, -delta.x, -delta.y);
  ei_device_frame(m_eiPointer, ei_now(m_ei));
}

void EiComputer::fakeKey(uint32_t keycode, bool isDown) const
{
  if (!m_eiKeyboard)
    return;

  auto xkbKeycode = keycode + 8;
  m_keyState->updateXkbState(xkbKeycode, isDown);
  ensureEmulating();
  ei_device_keyboard_key(m_eiKeyboard, keycode, isDown);
  ei_device_frame(m_eiKeyboard, ei_now(m_ei));
}

void EiComputer::enable()
{
  m_activated = true;
  updatePortalGlobalShortcuts();
}

void EiComputer::disable()
{
  m_activated = false;
}

void EiComputer::cancelIdleEmulationTimer() const
{
  if (m_idleEmulationTimer) {
    m_events->removeHandler(EventTypes::Timer, m_idleEmulationTimer);
    m_events->deleteTimer(m_idleEmulationTimer);
    m_idleEmulationTimer = nullptr;
  }
}

void EiComputer::ensureEmulating() const
{
  if (m_isPrimary || !m_isOnComputer)
    return;

  if (!m_isEmulating) {
    ++m_sequenceNumber;
    if (m_eiPointer)
      ei_device_start_emulating(m_eiPointer, m_sequenceNumber);
    if (m_eiKeyboard)
      ei_device_start_emulating(m_eiKeyboard, m_sequenceNumber);
    if (m_eiAbs)
      ei_device_start_emulating(m_eiAbs, m_sequenceNumber);
    m_isEmulating = true;
  }

  cancelIdleEmulationTimer();
  if (Settings::value(Settings::Core::PreventSleep).toBool())
    return;

  m_idleEmulationTimer = m_events->newOneShotTimer(s_idleEmulationTimeout, nullptr);
  m_events->addHandler(EventTypes::Timer, m_idleEmulationTimer, [this](const auto &) { stopEmulating(); });
}

void EiComputer::stopEmulating() const
{
  cancelIdleEmulationTimer();
  if (!m_isEmulating)
    return;
  if (m_eiPointer)
    ei_device_stop_emulating(m_eiPointer);
  if (m_eiKeyboard)
    ei_device_stop_emulating(m_eiKeyboard);
  if (m_eiAbs)
    ei_device_stop_emulating(m_eiAbs);
  m_isEmulating = false;
}

void EiComputer::enter()
{
  // Relative samples accumulate only while the pointer is on another computer.
  // Clear them on the way in so a bad sample cannot outlive the switch.
  m_bufferDX = 0;
  m_bufferDY = 0;
  m_isOnComputer = true;
  if (!m_isPrimary && m_eiAbs) {
    // Emulation is started lazily by ensureEmulating() on the first injected
    // input and released again after a short idle, so this computer can DPMS-sleep
    // while the cursor sits here with no relayed activity.
    fakeMouseMove(m_cursorX, m_cursorY);
  } else if (m_isPrimary) {
    // Buttons and modifiers observed while the grab was active are not the
    // local keyboard's state. Drop them so a dead client cannot leave a click
    // or Shift logically held.
    resetLocalInputState();
    if (m_recreateCaptureOnEnter) {
      m_recreateCaptureOnEnter = false;
      LOG_INFO("recreating input capture session now the pointer is back on this computer");
      recreateInputCapture();
      return;
    }
    if (m_portalInputCapture != nullptr) {
      LOG_DEBUG("releasing input capture at x=%i y=%i", m_cursorX, m_cursorY);
      // A bounce can activate a new grab before this runs. release() keys off
      // that id, so a Release already sent for the previous grab is not reused.
      // Arm the watch even when this call is a no-op: the new grab's
      // start_emulating can arrive a few milliseconds later, and without the
      // watch that grab stays held and local clicks never land.
      m_portalInputCapture->release(m_cursorX, m_cursorY);
      m_captureReleaseNeedsRecreate = false;
      armCaptureReleaseWatch();
    }
  }
}

void EiComputer::resetLocalInputState()
{
  updateButtons();
  if (m_keyState != nullptr) {
    m_keyState->updateKeyState();
  }
}

namespace {

#if defined(__linux__)
bool bitIsSet(const unsigned long *bits, int bit)
{
  return (bits[bit / (8 * sizeof(unsigned long))] >> (bit % (8 * sizeof(unsigned long)))) & 1UL;
}

struct EvdevShiftCache
{
  std::mutex mutex;
  std::vector<int> fds;
  bool scanned = false;
};

EvdevShiftCache &evdevShiftCache()
{
  static EvdevShiftCache cache;
  return cache;
}

void closeEvdevShiftCache(EvdevShiftCache &cache)
{
  for (const int fd : cache.fds) {
    if (fd >= 0) {
      close(fd);
    }
  }
  cache.fds.clear();
  cache.scanned = false;
}

void refreshEvdevShiftCache(EvdevShiftCache &cache)
{
  closeEvdevShiftCache(cache);
  DIR *dir = opendir("/dev/input");
  if (dir == nullptr) {
    cache.scanned = true;
    return;
  }
  while (const dirent *entry = readdir(dir)) {
    if (std::strncmp(entry->d_name, "event", 5) != 0) {
      continue;
    }
    const std::string path = std::string("/dev/input/") + entry->d_name;
    const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
      continue;
    }
    unsigned long keybits[(KEY_MAX + 1) / (8 * sizeof(unsigned long)) + 1] = {};
    unsigned long evbits[(EV_MAX + 1) / (8 * sizeof(unsigned long)) + 1] = {};
    const bool keyboard = ioctl(fd, EVIOCGBIT(0, sizeof(evbits)), evbits) >= 0 && bitIsSet(evbits, EV_KEY) &&
                          ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybits)), keybits) >= 0 &&
                          (bitIsSet(keybits, KEY_LEFTSHIFT) || bitIsSet(keybits, KEY_RIGHTSHIFT));
    if (keyboard) {
      cache.fds.push_back(fd);
    } else {
      close(fd);
    }
  }
  closedir(dir);
  cache.scanned = true;
}

bool evdevShiftHeld()
{
  auto &cache = evdevShiftCache();
  std::lock_guard lock(cache.mutex);
  if (!cache.scanned) {
    refreshEvdevShiftCache(cache);
  }
  bool held = false;
  bool stale = false;
  for (const int fd : cache.fds) {
    unsigned long keys[(KEY_MAX + 1) / (8 * sizeof(unsigned long)) + 1] = {};
    if (ioctl(fd, EVIOCGKEY(sizeof(keys)), keys) < 0) {
      stale = true;
      break;
    }
    if (bitIsSet(keys, KEY_LEFTSHIFT) || bitIsSet(keys, KEY_RIGHTSHIFT)) {
      held = true;
      break;
    }
  }
  if (stale) {
    refreshEvdevShiftCache(cache);
    for (const int fd : cache.fds) {
      unsigned long keys[(KEY_MAX + 1) / (8 * sizeof(unsigned long)) + 1] = {};
      if (ioctl(fd, EVIOCGKEY(sizeof(keys)), keys) >= 0 &&
          (bitIsSet(keys, KEY_LEFTSHIFT) || bitIsSet(keys, KEY_RIGHTSHIFT))) {
        return true;
      }
    }
  }
  return held;
}
#endif

} // namespace

bool EiComputer::shiftHeld() const
{
  if (m_keyState != nullptr && (m_keyState->pollActiveModifiers() & KeyModifierShift) != 0) {
    return true;
  }
#if defined(__linux__)
  // Native Wayland has no X11 keymap. GNOME InputCapture also does not send
  // EI_EVENT_KEYBOARD_MODIFIERS, and portal Activated carries no modifier mask.
  // The seat user can usually read EVIOCGKEY, which still reports a held Shift.
  return evdevShiftHeld();
#else
  return false;
#endif
}

void EiComputer::armCaptureReleaseWatch()
{
  cancelCaptureReleaseWatch();
  if (m_events == nullptr || m_portalInputCapture == nullptr) {
    return;
  }
  m_captureReleaseWatch = m_events->newOneShotTimer(s_captureReleaseWatchTimeout, nullptr);
  m_events->addHandler(EventTypes::Timer, m_captureReleaseWatch, [this](const auto &) { onCaptureReleaseWatch(); });
}

void EiComputer::cancelCaptureReleaseWatch()
{
  if (m_captureReleaseWatch == nullptr) {
    return;
  }
  m_events->removeHandler(EventTypes::Timer, m_captureReleaseWatch);
  m_events->deleteTimer(m_captureReleaseWatch);
  m_captureReleaseWatch = nullptr;
}

void EiComputer::onCaptureReleaseWatch()
{
  cancelCaptureReleaseWatch();
  if (!m_isPrimary || !m_isOnComputer || m_portalInputCapture == nullptr) {
    return;
  }
  if (!m_portalInputCapture->isActive() && !m_portalInputCapture->isEmulating()) {
    return;
  }
  // Devices already stopped. The portal state can still say "captured" when
  // Deactivated has not arrived. Rebuilding the session here is what called
  // ei_setup_backend_fd on the live context and abort()ed the core. Clicks
  // are not on the EIS socket anymore, so leave that connection up.
  if (!m_portalInputCapture->isEmulating()) {
    LOG_INFO("input capture is marked held after returning, but no device is emulating; leaving the eis connection up");
    m_portalInputCapture->recoverStaleHold();
    return;
  }
  // The return already asked for a Release. If that id is still held, one
  // more try; the try after that rebuilds the session. A bounce that changed
  // the activation id makes release() send the new one instead. A Release
  // that is already on the glib queue is not a failure yet.
  if (!m_captureReleaseNeedsRecreate) {
    if (m_portalInputCapture->release()) {
      LOG_INFO("input capture still held after returning to this computer; releasing it again");
      m_captureReleaseNeedsRecreate = true;
      armCaptureReleaseWatch();
      return;
    }
    if (m_portalInputCapture->releaseInFlight()) {
      LOG_INFO("input capture release is still in flight after returning to this computer; waiting once more");
      m_captureReleaseNeedsRecreate = true;
      armCaptureReleaseWatch();
      return;
    }
  }
  LOG_INFO("input capture was not released after returning to this computer; recreating the session");
  m_captureReleaseNeedsRecreate = false;
  recreateInputCapture();
}

void EiComputer::scheduleInputCaptureRecreate()
{
  if (!m_isPrimary || m_events == nullptr || m_recreateScheduled) {
    return;
  }
  m_recreateScheduled = true;
  m_events->addEvent(Event(EventTypes::InputCaptureRecreate, getEventTarget()));
}

void EiComputer::onInputCaptureRecreate()
{
  m_recreateScheduled = false;
  if (!m_isPrimary || m_portalInputCapture == nullptr) {
    return;
  }
  if (!m_isOnComputer) {
    m_recreateCaptureOnEnter = true;
    LOG_INFO("deferring input capture recreate until the pointer is back on this computer");
    return;
  }
  LOG_INFO("recreating input capture session so local clicks and pointer barriers work");
  recreateInputCapture();
}

void EiComputer::recreateInputCapture()
{
  if (!m_isPrimary || m_portalInputCapture == nullptr) {
    return;
  }
  // ei_dispatch() is still walking events on this context. Destroying it
  // here is a use-after-free; the caller finishes the dispatch and retries.
  if (m_handlingEiEvents) {
    m_recreateAfterEiDispatch = true;
    LOG_INFO("deferring input capture recreate until libei finishes the current dispatch");
    return;
  }
  LOG_INFO("recreating input capture session so local clicks work again");
  cancelCaptureReleaseWatch();
  const auto edges = m_switchEdges;
  // Stop the old portal before touching libei. Its glib thread must not
  // deliver another EIS fd into the context we are about to destroy, and
  // Close has to reach the compositor before the new session is created.
  delete m_portalInputCapture;
  m_portalInputCapture = nullptr;
  replaceEiReceiver();
  m_portalInputCapture = new PortalInputCapture(this, m_events);
  m_portalInputCapture->setSwitchEdges(edges);
  resetLocalInputState();
}

void EiComputer::replaceEiReceiver()
{
  LOG_INFO("replacing libei context so a new eis connection can attach");
  cleanupEi();
  initEi();
}

void EiComputer::attachEisBackend(int fd)
{
  if (fd < 0) {
    return;
  }
  if (m_handlingEiEvents) {
    if (m_pendingEisFd >= 0) {
      close(m_pendingEisFd);
    }
    m_pendingEisFd = fd;
    LOG_INFO("deferring eis fd=%d until libei finishes the current dispatch", fd);
    return;
  }
  if (m_ei == nullptr) {
    LOG_WARN("dropping eis fd=%d; there is no libei context", fd);
    close(fd);
    return;
  }
  // Never call ei_setup_backend_fd on a context that already has a backend.
  // libei asserts and abort()s, which is the exit code 6 after a recreate.
  if (decideEiBackendReconnect(m_eiBackendAttached) == EiBackendReconnect::ReplaceThenAttach) {
    LOG_WARN("eis fd=%d arrived while a libei backend is still attached; replacing the context", fd);
    replaceEiReceiver();
  }
  if (m_ei == nullptr) {
    LOG_WARN("dropping eis fd=%d; replacing the libei context failed", fd);
    close(fd);
    return;
  }
  const auto rc = ei_setup_backend_fd(m_ei, fd);
  // The backend pointer is installed before ei_setup_backend_fd returns,
  // including when the socket setup fails. A later call must replace.
  m_eiBackendAttached = true;
  if (rc != 0) {
    LOG_WARN("failed to set up ei: %s", strerror(-rc));
  }
}

bool EiComputer::canLeave()
{
  return true;
}

void EiComputer::leave()
{
  if (!m_isPrimary) {
    stopEmulating();
  }

  // The pointer is leaving again. A pending "did the grab actually drop?"
  // check would otherwise recreate the session under the new computer.
  // A Release queued by the return must not run either: it would drop the
  // grab this switch just started.
  cancelCaptureReleaseWatch();
  m_captureReleaseNeedsRecreate = false;
  if (m_isPrimary && m_portalInputCapture != nullptr) {
    m_portalInputCapture->cancelPendingRelease();
  }

  m_bufferDX = 0;
  m_bufferDY = 0;
  m_isOnComputer = false;
}

bool EiComputer::setClipboard(ClipboardID id, const IClipboard *clipboard)
{
  if (!clipboard) {
    return false;
  }

  // If using portal input capture, set clipboard there
  if (m_portalInputCapture) {
    IClipboard *targetClipboard = m_portalInputCapture->getClipboard(id);
    if (!targetClipboard) {
      return false;
    }
    return IClipboard::copy(targetClipboard, clipboard);
  }

  // Otherwise use our own clipboard
  if (!m_clipboard) {
    return false;
  }

  bool ok = IClipboard::copy(m_clipboard, clipboard);

  if (ok && m_portalRemoteDesktop && id == kClipboardClipboard) {
    m_portalRemoteDesktop->claimClipboard();
  }

  return ok;
}

void EiComputer::checkClipboards()
{
  // For portal-based input capture, clipboard changes come via portal events
  // For socket-based, clipboard is passive and changes are sent explicitly
  // Nothing to do here
}

void EiComputer::openScreensaver(bool notify)
{
  // FIXME
}

void EiComputer::closeScreensaver()
{
  // FIXME
}

void EiComputer::screensaver(bool activate)
{
  // FIXME
}

void EiComputer::resetOptions()
{
  // Should reset options to neutral, see setOptions().
  // We don't have ei-specific options, nothing to do here
}

void EiComputer::setOptions(const OptionsList &options)
{
  for (auto it = options.begin(); it != options.end(); ++it) {
    if (*it == kOptionClipboardSharingSize) {
      ++it;
      if (it == options.end())
        break;
      m_maximumClipboardSize = *it;
      LOG_DEBUG("computer received clipboard size limit: %zu KB", m_maximumClipboardSize);
    }
  }
}

bool EiComputer::isPrimary() const
{
  return m_isPrimary;
}

void EiComputer::updateShape()
{
  std::uint32_t newW = 1;
  std::uint32_t newH = 1;
  std::uint32_t newX = std::numeric_limits<uint32_t>::max();
  std::uint32_t newY = std::numeric_limits<uint32_t>::max();
  bool foundRegion = false;
  std::vector<deskflow::MonitorRect> monitors;
  for (auto it = m_eiDevices.begin(); it != m_eiDevices.end(); it++) {
    auto idx = 0;
    struct ei_region *r;
    while ((r = ei_device_get_region(*it, idx++)) != nullptr) {
      foundRegion = true;
      const auto rx = static_cast<int32_t>(ei_region_get_x(r));
      const auto ry = static_cast<int32_t>(ei_region_get_y(r));
      const auto rw = static_cast<int32_t>(ei_region_get_width(r));
      const auto rh = static_cast<int32_t>(ei_region_get_height(r));
      newX = std::min(ei_region_get_x(r), newX);
      newY = std::min(ei_region_get_y(r), newY);
      newW = std::max(ei_region_get_x(r) + ei_region_get_width(r), newW);
      newH = std::max(ei_region_get_y(r) + ei_region_get_height(r), newH);
      if (rw > 0 && rh > 0) {
        monitors.push_back(deskflow::MonitorRect{"output-" + std::to_string(monitors.size() + 1), rx, ry, rw, rh});
      }
    }
  }
  if (!foundRegion || !deskflow::hasUsableMonitors(monitors)) {
    LOG_DEBUG("logical output size: unchanged (no region-reporting device present)");
    return;
  }

  const bool monitorsChanged = monitors != m_monitors;
  m_monitors = std::move(monitors);

  LOG_DEBUG("logical output size: %dx%d@%d.%d", newW, newH, newX, newY);

  const bool changed = newX != m_x || newY != m_y || newW != m_w || newH != m_h;

  if (!m_isShapeInitialized) {
    m_cursorX = newX + newW / 2;
    m_cursorY = newY + newH / 2;
    m_isShapeInitialized = true;
  } else if (changed) {
    m_cursorX = std::clamp(m_cursorX, static_cast<int32_t>(newX), static_cast<int32_t>(newX + newW - 1));
    m_cursorY = std::clamp(m_cursorY, static_cast<int32_t>(newY), static_cast<int32_t>(newY + newH - 1));
  }

  m_x = newX;
  m_y = newY;
  m_w = newW;
  m_h = newH;

  if (changed || monitorsChanged) {
    sendEvent(EventTypes::ComputerShapeChanged, nullptr);
  }
}

void EiComputer::addDevice(struct ei_device *device)
{
  LOG_DEBUG("adding device %s", ei_device_get_name(device));

  // Noteworthy: EI in principle supports multiple devices with multiple
  // capabilities, so there may be more than one logical pointer (or even
  // multiple seats). Supporting this is ... tricky so for now we go the easy
  // route: one device for each capability. Note this may be the same device
  // if the first device comes with multiple capabilities.

  if (!m_eiPointer && ei_device_has_capability(device, EI_DEVICE_CAP_POINTER) &&
      ei_device_has_capability(device, EI_DEVICE_CAP_BUTTON) &&
      ei_device_has_capability(device, EI_DEVICE_CAP_SCROLL)) {
    m_eiPointer = ei_device_ref(device);
  }

  if (!m_eiKeyboard && ei_device_has_capability(device, EI_DEVICE_CAP_KEYBOARD)) {
    m_eiKeyboard = ei_device_ref(device);

    if (auto keymap = ei_device_keyboard_get_keymap(device);
        keymap && ei_keymap_get_type(keymap) == EI_KEYMAP_TYPE_XKB) {
      int fd = ei_keymap_get_fd(keymap);
      size_t len = ei_keymap_get_size(keymap);
      m_keyState->init(fd, len);
    } else {
      // We rely on the EIS implementation to give us a keymap, otherwise we
      // really have no idea what a keycode means (other than it's linux/input.h
      // code) Where the EIS implementation does not tell us, we just default to
      // whatever libxkbcommon thinks is default. At least this way we can
      // influence with env vars what we get
      LOG_WARN("keyboard device %s does not have a keymap, we are guessing", ei_device_get_name(device));
      m_keyState->initDefaultKeymap();
    }
    m_keyState->updateKeyMap();
  }

  if (!m_eiAbs && ei_device_has_capability(device, EI_DEVICE_CAP_POINTER_ABSOLUTE) &&
      ei_device_has_capability(device, EI_DEVICE_CAP_BUTTON) &&
      ei_device_has_capability(device, EI_DEVICE_CAP_SCROLL)) {
    m_eiAbs = ei_device_ref(device);
  }

  m_eiDevices.emplace_back(ei_device_ref(device));

  updateShape();
}

void EiComputer::removeDevice(struct ei_device *device)
{
  LOG_DEBUG("removing device %s", ei_device_get_name(device));

  bool wasTracked = false;
  if (device == m_eiPointer) {
    m_eiPointer = ei_device_unref(m_eiPointer);
    wasTracked = true;
  }
  if (device == m_eiKeyboard) {
    m_eiKeyboard = ei_device_unref(m_eiKeyboard);
    wasTracked = true;
  }
  if (device == m_eiAbs) {
    m_eiAbs = ei_device_unref(m_eiAbs);
    wasTracked = true;
  }

  if (wasTracked) {
    m_isEmulating = false;
    cancelIdleEmulationTimer();
    // same as for a paused device: no release events follow a removal
    updateButtons();
  }

  delete static_cast<ScrollRemainder *>(ei_device_get_user_data(device));
  ei_device_set_user_data(device, nullptr);

  for (auto it = m_eiDevices.begin(); it != m_eiDevices.end();) {
    if (*it == device) {
      it = m_eiDevices.erase(it);
      ei_device_unref(device);
    } else {
      ++it;
    }
  }

  updateShape();
}

void EiComputer::sendEvent(EventTypes type, void *data)
{
  m_events->addEvent(Event(type, getEventTarget(), data));
}

void EiComputer::sendClipboardEvent(EventTypes type, ClipboardID id) const
{
  auto *info = static_cast<ClipboardInfo *>(malloc(sizeof(ClipboardInfo)));
  if (info == nullptr) {
    LOG_ERR("malloc failed for ClipboardInfo");
    return;
  }
  info->m_id = id;
  info->m_sequenceNumber = m_sequenceNumber;

  // Use const_cast to call non-const sendEvent from const method
  const_cast<EiComputer *>(this)->sendEvent(type, info);
}

void EiComputer::setSequenceNumber(uint32_t seqNum)
{
  m_sequenceNumber = seqNum;
}

ButtonID EiComputer::mapButtonFromEvdev(ei_event *event) const
{
  switch (ei_event_button_get_button(event)) {
  case 0x110:
    return kButtonLeft;
  case 0x111:
    return kButtonRight;
  case 0x112:
    return kButtonMiddle;
  case 0x113:
    return kButtonExtra0;
  case 0x114:
    return kButtonExtra1;
  default:
    return kButtonNone;
  }

  return kButtonNone;
}

bool EiComputer::onHotkey(KeyID keyid, bool isPressed, KeyModifierMask mask)
{
  // Check if the keyid is registered as a hotkey
  // This is the implementation if InputCapture is active. If InputCapture is not active,
  // the hotkey is handled by the portal and we don't get here.

  auto it = m_hotkeys.find(keyid);

  if (it == m_hotkeys.end()) {
    return false;
  }

  // Note: our mask (see on_key_event) only contains some modifiers
  // but we don't put a limitation on modifiers in the hotkeys. So some
  // key combinations may not work correctly, more effort is needed here.
  if (auto id = it->second.findByMask(mask); id != 0) {
    EventTypes type = isPressed ? EventTypes::PrimaryComputerHotkeyDown : EventTypes::PrimaryComputerHotkeyUp;
    sendEvent(type, HotKeyInfo::alloc(id));
    return true;
  }
  return false;
}

void EiComputer::onKeyEvent(ei_event *event)
{
  auto keycode = ei_event_keyboard_get_key(event);
  uint32_t keyval = keycode + 8;
  bool pressed = ei_event_keyboard_get_key_is_press(event);
  KeyID keyid = m_keyState->mapKeyFromKeyval(keyval);
  auto keybutton = static_cast<KeyButton>(keyval);
  bool repeat;

  m_keyState->updateXkbState(keyval, pressed);
  KeyModifierMask mask = m_keyState->pollActiveModifiers();

  repeat = pressed && m_lastPressed == keyid && keyid != kKeyNone;

  m_lastPressed = pressed ? keyid : kKeyNone;

  LOG_VERBOSE(
      "event: key %s%s keycode=%d keyid=%d mask=0x%x", pressed ? "press" : "release", repeat ? " (repeat)" : "",
      keycode, keyid, mask
  );

  if (m_isPrimary && onHotkey(keyid, pressed, mask)) {
    return;
  }

  if (m_portalInputCapture != nullptr && m_portalInputCapture->phoneEdgePending() && pressed && keyid == kKeyEscape) {
    m_portalInputCapture->notePhoneEdgeCancel();
    return;
  }
  if (m_portalInputCapture != nullptr && m_portalInputCapture->phoneEdgePending() &&
      (keyid == kKeyShift_L || keyid == kKeyShift_R) && pressed) {
    m_portalInputCapture->notePhoneEdgeShift();
    return;
  }

  if (keyid != kKeyNone) {
    m_keyState->sendKeyEvent(getEventTarget(), pressed, repeat, keyid, mask, 1, keybutton);
  }
}

void EiComputer::onButtonEvent(ei_event *event)
{
  assert(m_isPrimary);

  auto buttonID = mapButtonFromEvdev(event);
  bool pressed = ei_event_button_get_is_press(event);
  KeyModifierMask mask = m_keyState->pollActiveModifiers();

  LOG_VERBOSE("event: button %s button=%d mask=0x%x", pressed ? "press" : "release", buttonID, mask);

  // While the portal grab is still held, button events are delivered here
  // instead of to the focused application. PrimaryClient ignores them, so a
  // click would vanish. Release the grab and do not treat the event as input.
  if (m_portalInputCapture != nullptr && m_portalInputCapture->phoneEdgePending()) {
    m_portalInputCapture->notePhoneEdgeCancel();
    return;
  }

  if (m_isOnComputer && m_portalInputCapture != nullptr &&
      (m_portalInputCapture->isActive() || m_portalInputCapture->isEmulating())) {
    if (m_portalInputCapture->release()) {
      LOG_INFO("button event while input capture is still held; releasing capture so local clicks work");
    } else if (m_portalInputCapture->isEmulating()) {
      LOG_INFO("button event while input capture is still held; recreating the session");
      recreateInputCapture();
    } else {
      LOG_INFO("button event while input capture is marked held, but no device is emulating");
    }
    resetLocalInputState();
    return;
  }

  if (buttonID == kButtonNone) {
    LOG_DEBUG("event: button not recognized");
    return;
  }

  m_buttons.set(buttonID, pressed);

  auto eventType = pressed ? EventTypes::PrimaryComputerButtonDown : EventTypes::PrimaryComputerButtonUp;

  sendEvent(eventType, ButtonInfo::alloc(buttonID, mask));
}

void EiComputer::onPointerScrollEvent(ei_event *event)
{
  // Smooth scroll deltas are in pixels. We accumulate them as fractional
  // wheel-click units and only send full wheel clicks (120 units each)
  // to the client. Sub-120 fractional clicks are silently ignored by
  // compositors on the receiving end, so accumulating full clicks avoids
  // flooding the network with events that the client drops anyway.
  static const double s_wheelClicksPerPixel = 0.1; // 10 pixels == 1 full wheel click

  assert(m_isPrimary);

  auto dx = ei_event_scroll_get_dx(event);
  auto dy = ei_event_scroll_get_dy(event);
  struct ei_device *device = ei_event_get_device(event);

  LOG_VERBOSE("event: scroll (%.2f, %.2f)", dx, dy);

  auto *remainder = static_cast<struct ScrollRemainder *>(ei_device_get_user_data(device));
  if (!remainder) {
    remainder = new ScrollRemainder();
    ei_device_set_user_data(device, remainder);
  }

  // Accumulate smooth scroll as fractional wheel clicks (1.0 == 120 units)
  double accX = remainder->x + dx * s_wheelClicksPerPixel;
  double accY = remainder->y + dy * s_wheelClicksPerPixel;

  // Only dispatch full wheel clicks. Use trunc (toward zero) not floor,
  // because floor(-0.3) == -1 which would fire a spurious click.
  double fullClicksX = std::trunc(accX);
  double fullClicksY = std::trunc(accY);

  // libei and deskflow seem to use opposite directions, so we have
  // to send the opposite of the value reported by EI if we want to
  // remain compatible with other platforms (including X11).
  if (fullClicksX != 0 || fullClicksY != 0) {
    sendEvent(
        EventTypes::PrimaryComputerWheel,
        WheelInfo::alloc(
            static_cast<int32_t>(-fullClicksX) * s_scrollDelta, static_cast<int32_t>(-fullClicksY) * s_scrollDelta
        )
    );
    accX -= fullClicksX;
    accY -= fullClicksY;
  }

  remainder->x = accX;
  remainder->y = accY;
}

void EiComputer::onPointerScrollDiscreteEvent(ei_event *event)
{
  // both libei and deskflow use multiples of 120 to represent
  // one scroll wheel click event

  assert(m_isPrimary);

  auto dx = ei_event_scroll_get_discrete_dx(event);
  auto dy = ei_event_scroll_get_discrete_dy(event);

  LOG_VERBOSE("event: scroll discrete (%d, %d)", dx, dy);

  // accumulate fractional ticks, then emit 120 units at a time
  struct ei_device *device = ei_event_get_device(event);
  auto *remainder = static_cast<struct ScrollRemainder *>(ei_device_get_user_data(device));
  if (!remainder) {
    remainder = new ScrollRemainder();
    ei_device_set_user_data(device, remainder);
  }

  double ax = remainder->x + dx;
  double ay = remainder->y + dy;
  auto cx = static_cast<int32_t>(ax / s_scrollDelta) * s_scrollDelta;
  auto cy = static_cast<int32_t>(ay / s_scrollDelta) * s_scrollDelta;
  remainder->x = ax - cx;
  remainder->y = ay - cy;

  // libei and deskflow seem to use opposite directions, so we have
  // to send the opposite of the value reported by EI if we want to
  // remain compatible with other platforms (including X11).
  if (cx != 0 || cy != 0)
    sendEvent(EventTypes::PrimaryComputerWheel, WheelInfo::alloc(-cx, -cy));
}

void EiComputer::onMotionEvent(ei_event *event)
{
  assert(m_isPrimary);

  auto dx = ei_event_pointer_get_dx(event);
  auto dy = ei_event_pointer_get_dy(event);

  if (m_portalInputCapture != nullptr && m_portalInputCapture->phoneEdgePending()) {
    m_portalInputCapture->notePhoneEdgeMotion(dx, dy);
    return;
  }

  if (m_isOnComputer) {
    // On this computer the relative sample is unused; the portal reports the
    // cursor position directly. A non-finite delta must not swallow that event.
    LOG_DEBUG("event: motion on primary x=%i y=%i", m_cursorX, m_cursorY);
    sendEvent(EventTypes::PrimaryComputerMotionOnPrimary, MotionInfo::alloc(m_cursorX, m_cursorY));
    // Do not Release here. This motion is often the barrier hit that should
    // switch to the client. Releasing it before the server leaves drops the
    // new grab, and the following return then has nothing it is allowed to
    // release. enter() and the return watch own that.
    return;
  }

  const auto motion = accumulateRelativePointer(m_bufferDX, m_bufferDY, dx, dy);
  if (motion.droppedX || motion.droppedY) {
    LOG_WARN("dropping relative pointer delta x=%g y=%g", dx, dy);
  } else if (motion.reset) {
    LOG_WARN("reset poisoned relative pointer accumulator");
  }
  if (motion.x || motion.y) {
    LOG_VERBOSE("event: motion on secondary x=%d y=%d", motion.x, motion.y);
    sendEvent(EventTypes::PrimaryComputerMotionOnSecondary, MotionInfo::alloc(motion.x, motion.y));
  }
}

void EiComputer::onAbsMotionEvent(const ei_event *) const
{
  assert(m_isPrimary);
}

void EiComputer::handleConnectedToEisEvent(const Event &event)
{
  int fd = static_cast<EiConnectInfo *>(event.getData())->m_fd;
  LOG_DEBUG("eis connection established, fd=%d", fd);
  attachEisBackend(fd);
}

void EiComputer::handlePortalSessionClosed()
{
  // Portal may or may not EI_EVENT_DISCONNECT us before sending the DBus Closed
  // signal. Let's clean up either way.
  LOG_DEBUG("eis handling portal session closed");
  cleanupEi();
  initEi();
}

void EiComputer::handleSystemEvent(const Event &)
{
  bool recreate = false;
  int pendingFd = -1;
  {
    std::scoped_lock lock{m_mutex};

    // Only one ei_dispatch per system event, see the comment in
    // EiEventQueueBuffer::addEvent
    m_handlingEiEvents = true;
    if (m_ei != nullptr) {
      ei_dispatch(m_ei);
    }
    struct ei_event *event;

    while (m_ei != nullptr && (event = ei_get_event(m_ei)) != nullptr) {
      auto type = ei_event_get_type(event);
      auto seat = ei_event_get_seat(event);
      auto device = ei_event_get_device(event);

      switch (type) {
      case EI_EVENT_CONNECT:
        LOG_DEBUG("connected to eis");
        break;
      case EI_EVENT_SEAT_ADDED:
        if (!m_eiSeat) {
          m_eiSeat = ei_seat_ref(seat);
          ei_seat_bind_capabilities(
              m_eiSeat, EI_DEVICE_CAP_POINTER, EI_DEVICE_CAP_POINTER_ABSOLUTE, EI_DEVICE_CAP_KEYBOARD,
              EI_DEVICE_CAP_BUTTON, EI_DEVICE_CAP_SCROLL, nullptr
          );
          LOG_DEBUG("ei: using seat %s", ei_seat_get_name(m_eiSeat));
          // we don't care about touch
        }
        break;
      case EI_EVENT_DEVICE_ADDED:
        if (seat == m_eiSeat) {
          addDevice(device);
        } else {
          LOG_INFO("seat %s is ignored", ei_seat_get_name(m_eiSeat));
        }
        break;
      case EI_EVENT_DEVICE_REMOVED:
        removeDevice(device);
        break;
      case EI_EVENT_SEAT_REMOVED:
        if (seat == m_eiSeat) {
          m_eiSeat = ei_seat_unref(m_eiSeat);
        }
        break;
      case EI_EVENT_DISCONNECT:
        // We're using libei which emulates the various seat/device remove events
        // so by the time we get here our EiComputer should be in a neutral state.
        //
        // We must release the xdg-portal InputCapture in case it is still active
        // so that the cursor is usable and not stuck on the deskflow server.
        LOG_WARN("disconnected from eis, will afterwards commence attempt to reconnect");
        if (m_isPrimary && m_portalInputCapture) {
          LOG_DEBUG("re-allocating portal input capture connection and releasing active captures");
          m_portalInputCapture->releaseSynchronously();
        }
        // cleanupEi() would free the context ei_dispatch() is still using.
        m_recreateAfterEiDispatch = true;
        break;
      case EI_EVENT_DEVICE_PAUSED:
        LOG_DEBUG("device %s is paused", ei_device_get_name(device));
        m_isEmulating = false;
        // a paused device is reset to neutral by the EIS side and sends no
        // further events, so the releases for held buttons never arrive
        updateButtons();
        cancelIdleEmulationTimer();
        break;
      case EI_EVENT_DEVICE_RESUMED:
        LOG_DEBUG("device %s is resumed", ei_device_get_name(device));
        if (!m_isPrimary && m_isOnComputer) {
          ensureEmulating();
        }
        break;
      case EI_EVENT_KEYBOARD_MODIFIERS:
        LOG_VERBOSE(
            "event: keyboard modifiers depressed=0x%x latched=0x%x locked=0x%x",
            ei_event_keyboard_get_xkb_mods_depressed(event), ei_event_keyboard_get_xkb_mods_latched(event),
            ei_event_keyboard_get_xkb_mods_locked(event)
        );
        m_keyState->updateModifiers(
            ei_event_keyboard_get_xkb_mods_depressed(event), ei_event_keyboard_get_xkb_mods_latched(event),
            ei_event_keyboard_get_xkb_mods_locked(event)
        );
        break;

      // events below are for a receiver context (barriers)
      case EI_EVENT_FRAME:
        break;
      case EI_EVENT_DEVICE_START_EMULATING:
        LOG_DEBUG(
            "device %s started emulating, sequence=%u", ei_device_get_name(device),
            ei_event_emulating_get_sequence(event)
        );
        if (m_isPrimary && m_portalInputCapture != nullptr) {
          m_portalInputCapture->noteEmulating(ei_event_emulating_get_sequence(event));
        }
        break;
      case EI_EVENT_DEVICE_STOP_EMULATING:
        // stop_emulating has no sequence. libei rejects reading one here.
        LOG_DEBUG("device %s stopped emulating", ei_device_get_name(device));
        if (m_isPrimary && m_portalInputCapture != nullptr) {
          m_portalInputCapture->noteStoppedEmulating();
        }
        break;
      case EI_EVENT_KEYBOARD_KEY:
        onKeyEvent(event);
        break;
      case EI_EVENT_BUTTON_BUTTON:
        onButtonEvent(event);
        break;
      case EI_EVENT_POINTER_MOTION:
        onMotionEvent(event);
        break;
      case EI_EVENT_POINTER_MOTION_ABSOLUTE:
        onAbsMotionEvent(event);
        break;
      case EI_EVENT_TOUCH_UP:
        break;
      case EI_EVENT_TOUCH_MOTION:
        break;
      case EI_EVENT_TOUCH_DOWN:
        break;
      case EI_EVENT_SCROLL_DELTA:
        onPointerScrollEvent(event);
        break;
      case EI_EVENT_SCROLL_DISCRETE:
        onPointerScrollDiscreteEvent(event);
        break;
      case EI_EVENT_SCROLL_STOP:
      case EI_EVENT_SCROLL_CANCEL:
        break;
      default:
        break;
      }
      ei_event_unref(event);
    }
    m_handlingEiEvents = false;
    recreate = m_recreateAfterEiDispatch;
    m_recreateAfterEiDispatch = false;
    pendingFd = m_pendingEisFd;
    m_pendingEisFd = -1;
  }
  if (recreate) {
    if (pendingFd >= 0) {
      // The replacement session opens its own EIS fd.
      close(pendingFd);
      pendingFd = -1;
    }
    if (m_isPrimary && m_portalInputCapture != nullptr) {
      recreateInputCapture();
    } else {
      handlePortalSessionClosed();
    }
  }
  if (pendingFd >= 0) {
    attachEisBackend(pendingFd);
  }
}

void EiComputer::updateButtons()
{
  // libei relies on the EIS implementation to keep our button count correct,
  // and the held buttons cannot be polled, so resyncing means assuming that
  // everything is released.
  m_buttons.reset();
}

IKeyState *EiComputer::getKeyState() const
{
  return m_keyState;
}

std::string EiComputer::getSecureInputApp() const
{
  throw std::runtime_error("get security input app not implemented");
}

EiComputer::HotKeyItem::HotKeyItem(std::uint32_t mask, std::uint32_t id) : mask(mask), id(id)
{
  // Todo: Implement
}

EiComputer::HotKeySet::HotKeySet(KeyID key) : m_id(key)
{
  // Todo: Implement
}

bool EiComputer::HotKeySet::removeById(std::uint32_t id)
{
  for (auto it = m_set.begin(); it != m_set.end(); ++it) {
    if (it->id == id) {
      m_set.erase(it);
      return true;
    }
  }
  return false;
}

void EiComputer::HotKeySet::addItem(HotKeyItem item)
{
  m_set.push_back(item);
}

std::uint32_t EiComputer::HotKeySet::findByMask(std::uint32_t mask) const
{
  for (const auto &item : m_set) {
    if (item.mask == mask) {
      return item.id;
    }
  }
  return 0;
}

#ifdef HAVE_LIBPORTAL_SHORTCUTS
const std::vector<PortalGlobalShortcuts::HotKey> EiComputer::HotKeySet::getPortalHotKeys() const
{
  std::vector<PortalGlobalShortcuts::HotKey> portalHotKeys;
  portalHotKeys.reserve(m_set.size());

  for (const auto &item : m_set) {
    portalHotKeys.push_back({
        .id = item.id,
        .key = m_id,
        .mask = item.mask,
    });
  }
  return portalHotKeys;
}
#endif

} // namespace deskflow
