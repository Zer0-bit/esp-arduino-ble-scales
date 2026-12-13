#pragma once

#include "remote_scales.h"
#include "remote_scales_plugin_registry.h"

class MavoScales : public RemoteScales {
public:
  explicit MavoScales(const DiscoveredDevice& device) : RemoteScales(device) {}

  bool connect() override;
  void disconnect() override;
  bool isConnected() override;
  void update() override;
  bool tare() override;

private:
  NimBLERemoteCharacteristic* control = nullptr;
  uint32_t lastKeepAlive = 0;
  bool autoReconnect = false;

  bool initialise();
  bool writeCommand(const uint8_t* data, size_t length);
  void handleFrame(const uint8_t* data, size_t length);
};

class MavoScalesPlugin {
public:
  static void apply() {
    RemoteScalesPluginRegistry::getInstance()->registerPlugin({
      .id = "plugin-mavo",
      .handles = handles,
      .initialise = [](const DiscoveredDevice& device) -> std::unique_ptr<RemoteScales> {
        return std::make_unique<MavoScales>(device);
      },
    });
  }

private:
  static bool handles(const DiscoveredDevice& device);
};
