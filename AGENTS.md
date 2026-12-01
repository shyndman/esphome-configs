# Repository Guidelines

ESPHome configurations for Home Assistant-connected ESP32/ESP8266 devices. Top-level `*.esp.yaml` files are deployable entrypoints; `packages/` holds shared configuration.

esp-idf source: ~/dev/github.com/esp-idf
esphome source: ~/dev/github.com/esphome 

## Validation & Deployment

- After changing a config, run `esphome config <device>.esp.yaml`.
- Compile and flash only with explicit approval. After configuration work, ask which the user wants:
  1. compile
  2. compile and flash over USB
  3. compile and flash over LAN (OTA)
- For OTA, run `esphome upload <device>.esp.yaml --device <ip>` to select the target non-interactively.
- After deployment, verify runtime behavior with `esphome logs <device>.esp.yaml`. For UI/sensor changes, capture short runtime logs and screenshots when visual behavior changes.
- Stage high-risk experiments in `scratch/` or `scratch-device.esp.yaml` before changing production configurations.

## Configuration Style

- Use two-space YAML indentation and explicit sections rather than anchors.
- Write GPIO pins as numeric values: `11`, not `GPIO11`.
- Use kebab-case device/package filenames and snake_case substitutions and IDs.
- Compose shared features through `packages:` + `!include`, parameterized with substitutions.
- Keep transient state in `globals`, transitions in `script` blocks (`mode: restart` / `single`), and triggers in callbacks or `interval`. Use ESPHome actions and callbacks for timing.
- In lambdas, guard invalid inputs, return early on bad state, and emit targeted logs with `ESP_LOGD/W/I` or `logger.log`.
- Reference sensitive values with `!secret`; store them only in `secrets.yaml`.

## Task References

- **Device networking:** Read `packages/device-ip-map.esp.yaml` when adding a device or choosing an OTA target. Every device's static IP is stored as `ip_<device_name>`; add the substitution before validating or building a new entrypoint.
- **Shared device services:** Read `packages/device-base.esp.yaml` when observing Wi-Fi, API, OTA, logging, time sync, diagnostics, or static-IP wiring.
  - For changing these things, consider whether you want a repo-wide change, or a device-specific override (almost always). For device-specific, you should change the setting, like log level for instance, in the device's specific configuration file using a declaration of the relevant section.

## 
