#include "mavo.h"
#include <cctype>
#include <cstring>

static const uint8_t KEEP_ALIVE[] = {0x10, 0x00};

bool MavoScalesPlugin::handles(const DiscoveredDevice& device) {
  std::string name = device.getName();
  for (char& c : name) c = std::toupper(static_cast<unsigned char>(c));
  if (name.find("MAVO") != std::string::npos || name.find("LUMICURVE") != std::string::npos ||
      name.find("CK850") != std::string::npos) {
    return true;
  }

  // Some CK850 scales advertise a short name such as LC-3F2A.
  const auto pos = name.find("LC-");
  if (pos == std::string::npos || name.size() < pos + 7) return false;
  for (size_t i = pos + 3; i < pos + 7; ++i) {
    if (!std::isxdigit(static_cast<unsigned char>(name[i]))) return false;
  }
  return name.size() == pos + 7 || !std::isalnum(static_cast<unsigned char>(name[pos + 7]));
}

bool MavoScales::connect() {
  if (isConnected()) return true;
  if (!clientConnect() || !initialise()) {
    control = nullptr;
    clientCleanup();
    return false;
  }
  autoReconnect = true;
  lastKeepAlive = millis();
  return true;
}

void MavoScales::disconnect() {
  autoReconnect = false;
  control = nullptr;
  clientCleanup();
}

bool MavoScales::isConnected() { return clientIsConnected(); }

bool MavoScales::initialise() {
  auto* service = clientGetService(NimBLEUUID("FFF0"));
  if (!service) return false;
  control = service->getCharacteristic(NimBLEUUID("FFF1"));
  if (!control || (!control->canWriteNoResponse() && !control->canWrite())) return false;

  auto callback = [this](NimBLERemoteCharacteristic*, uint8_t* data, size_t length, bool) {
    handleFrame(data, length);
  };
  auto subscribe = [&callback](NimBLERemoteCharacteristic* ch) {
    if (!ch) return false;
    if (ch->canNotify() && ch->subscribe(true, callback, true)) return true;
    return ch->canIndicate() && ch->subscribe(false, callback, true);
  };

  // FFF3 carries live readings. FFF2 can also deliver real-time frames.
  bool data = subscribe(service->getCharacteristic(NimBLEUUID("FFF2")));
  bool realtime = subscribe(service->getCharacteristic(NimBLEUUID("FFF3")));
  if (!data && !realtime) return false;

  static const uint8_t setGrams[] = {0x64, 0x02, 0x01, 0x00};
  return writeCommand(KEEP_ALIVE, sizeof(KEEP_ALIVE)) && writeCommand(setGrams, sizeof(setGrams));
}

bool MavoScales::writeCommand(const uint8_t* data, size_t length) {
  return control && isConnected() && control->writeValue(data, length, !control->canWriteNoResponse());
}

bool MavoScales::tare() {
  static const uint8_t command[] = {0x6C, 0x02, 0x03, 0x00};
  return writeCommand(command, sizeof(command));
}

void MavoScales::update() {
  if (!autoReconnect) return;
  if (!isConnected()) {
    connect();
    return;
  }
  if (millis() - lastKeepAlive >= 10000) {
    lastKeepAlive = millis();
    if (!writeCommand(KEEP_ALIVE, sizeof(KEEP_ALIVE))) log("Keep-alive failed\n");
  }
}

void MavoScales::handleFrame(const uint8_t* data, size_t length) {
  // One complete frame per notification. Ignore command replies and the 10 00 heartbeat.
  if (length != 14 && length != 16 && length != 18) return;
  if (data[1] != length - 2 || (data[0] != 0x01 && data[0] != 0x10)) return;
  if (data[2] & 0x40) return; // Overload

  // Signed little-endian tenths, unaligned at offset 6 on the ESP32.
  int32_t raw;
  std::memcpy(&raw, data + 6, sizeof(raw));
  float grams = raw / 10.f;
  if (data[2] & 0x80) grams *= 28.349523f; // Display is still in ounces
  setWeight(grams);
}
