# CoreHID keyboard output for a Blasoul Y100

Experimental local build for **Karabiner-Elements 17.0.0**, protocol v7, ANSI, and **Karabiner-CoreHID-VirtualHIDDevice 2.2.0**. The original Karabiner Core Service still processes the physical keyboard and applies the configured rules. The adapter forwards keyboard HID reports to the signed upstream CoreHID service over XPC. It does not create a virtual mouse.

## Build and check

Build on Apple silicon as the desktop account that will use the keyboard. From this repository's root, obtain the pinned DriverKit headers and the [CoreHID source](https://github.com/pqrs-org/Karabiner-CoreHID-VirtualHIDDevice).

```sh
git submodule update --init vendor/Karabiner-DriverKit-VirtualHIDDevice
git clone https://github.com/pqrs-org/Karabiner-CoreHID-VirtualHIDDevice.git ../corehid
git -C ../corehid switch --detach 344e0c4c6d821f82346d67502eb5c7b2a1e408ae
cd src/apps/Y100CoreHID
./build.sh
```

The build creates an ad hoc signed adapter bundle and a standalone foreground shortcut test in `build/`. It runs 13 synthetic configuration checks. Set `COREHID_SRC` to an absolute path to reuse a local clone at the same revision. The build does not install anything.

## Integration

The 17.0.0 service manager re-registers the v3 output job on launch. Use a single instance of the adapter as the external virtual HID service that this job starts. Preserve the original bundle intact before deployment. The executable filename is fixed by the v3 job. The adapter's own bundle identifier is `local.y100.Karabiner-CoreHID-Adapter`. The adapter and the stock DriverKit output daemon must never compete for the same socket.

The upstream CoreHID daemon runs separately with its original signature and its own launchd Mach service. It handles permission prompts and virtual keyboard creation. Only the root Karabiner Core Service at the installed path can connect to the adapter through the root-only socket. The v7 backend status reflects the CoreHID connection. Keyboard readiness also requires an active matching macOS HID event service.

## Expected profile

Use the **Windows Keyboard for Mac** ANSI profile with default pointing device exclusion enabled. Scope every remap to the Y100 keyboard. The profile must include these keyboard entries.

| Vendor | Product | Purpose |
| --- | --- | --- |
| 6493 | 8310 | Blasoul Y100 keyboard, enabled |
| 9741 | 4227 | USB mouse keyboard interface, ignored |
| 1452 | 591 | CoreHID ANSI output keyboard, ignored to prevent feedback |

These exclusions match model IDs. A physical Apple keyboard with the same ANSI IDs will also be ignored. The adapter checks device entries and the selected profile, while `check.command` verifies the expected rule scope as well. Other users, another selected profile, or changes to these exclusions can stop remapping. The adapter reads the standard per-user configuration path. No profile, backup, or user input is included in this repository.

## Verification and limitations

Run `./check.command` on an installed system. Launch `build/Y100-Verify`, focus the test window, and press Ctrl+A, Ctrl+C, Ctrl+V, and Ctrl+Left on the physical Y100. The test checks the delivered macOS shortcuts without reading or writing the pasteboard. It monitors only its own window. Terminal and remote desktop exceptions are separate application-specific rules.

This deployment was tested on macOS 26.7. Updates of Karabiner or its DriverKit package may replace the external bundle or change the protocol. Recheck the installed bundle and the live keyboard after updates.
