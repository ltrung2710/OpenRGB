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


## Experimental report learner (Windows)
The inventory now reads output-report layout from Windows metadata-only HID handles (no input reports, feature commands, or output writes). Windows reconstructs its HID descriptor; its fingerprint is specific to that representation. This is not automatic USB traffic capture. For proprietary devices, Add Device > Learn RGB Protocol from Capture imports a bounded JSON capture containing the exact device identity, descriptor SHA256 and labeled output reports. "Copy capture metadata" gives the identity and fingerprint; no serial/path are exported. Capture only verified live RGB output reports for the selected external device, never input or unrelated traffic. A HIDAPI output report includes a report ID byte (zero for unnumbered reports). Use black and pure red/green/blue first, and two different mixed colors last (all three channels distinct, between 1 and 254). Example sample entry: {"rgb":[17,83,149],"output_report":"07 A5 95 11 53 00"}; bytes are illustrative only, not device commands.

The algorithm identifies fixed bytes and direct RGB byte positions (including repeated color components), checks writable output fields, and predicts two held-out reports. Rejects changing headers, report IDs, lengths, unsupported checksums, counters, feature-only devices and missing samples. A matching template does not prove volatility or hardware safety. Only explicit local approval after independent verification enables a real one-zone RGBController. Profiles are stored in UniversalRGB-LocalProfiles.json, tied to the exact identity, reconstructed descriptor and serial or local path; no online profile execution, firmware commands, input capture or automatic learning from unrelated USB traffic. Native detector claims and HID safe mode always take precedence. Reconnect/re-scan loads approved matching profiles, rate-limits writes to 10/s, stops on error. Remove the local profile file while OpenRGB is closed to disable learned profiles. Back up existing settings.

No verified TC3218 or VEGA108 capture is included. Devices requiring feature reports, multi-packet sequences, initialization, checksum/counter logic, or undocumented commands are not supported by this limited learner. Synthetic tests and a Windows build are not physical validation.
