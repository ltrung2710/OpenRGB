# Universal RGB: standards-first discovery (experimental, phase 1)

This branch starts from OpenRGB 1.1, not the VEGA108 experiment.

- Existing native and wrapped vendor detectors keep their original order and enable/disable settings.
- The existing generic HID LampArray driver supports the standard Lighting And Illumination collection (page 0x59, usage 0x01) without a product allowlist.
- Phase 1 adds a fallback for that advertised standard interface when a known VID/PID would otherwise suppress generic detection, provided no native or wrapped detector claims the actual interface. A disabled specific detector still counts as a claim. Safe detection mode is unchanged.
- The standard driver must still successfully recognize the device before an RGB controller is registered. No new vendor-defined reports are sent; unknown interfaces are logged at debug level only and are not presented as controllable RGB hardware.
- This is not a universal protocol inference or learning engine. Arbitrary proprietary devices, including devices with vendor-defined HID pages, remain unsupported unless there is a verified controller or a documented standard. It does not bundle the untested VEGA108 controller.
- No changes to firmware, SMBus/I2C, RAM, GPU, or other controller implementations.
- A successful policy test/build is not a hardware validation. Keep the original portable package and configuration, and test known and standard-only devices separately before distribution.

Future work: additional documented protocol adapters, independently verified compatibility profiles, and optional diagnostic export. No automatic guessing or replay of arbitrary firmware commands.

## Live inventory update

The Add Device discovery dialog now groups HID records by advertised model, VID/PID and bus. Identical units may share a group. It refreshes automatically while the dialog is open. It compares read-only metadata against registered HID detectors and snapshots registered controller paths under the existing list lock. A match is a candidate, not a verified protocol or an enabled detector. Normal detection remains responsible for actual control; the inventory never invokes detectors or sends reports. Existing hotplug behavior is unchanged. There is still no automatic inference of proprietary RGB protocols.
