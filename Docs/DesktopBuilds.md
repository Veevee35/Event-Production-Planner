# Event Production Planner on macOS and Linux

Use a separate native host for each build. The desktop script runs Unreal Engine's Development and Shipping cooks, builds the model converter, generates example shows and the fixture gallery, and writes an archive with a SHA-256 sidecar. The [Windows release process](WindowsRelease.md) still produces the MSI.

## Prepare a build host

- Check out the same release commit as Windows, install Git LFS and run `git lfs pull`. Use a clean checkout without personal models or customer shows.
- Install Unreal Engine 5.9 with the host toolchain, Python 3.10 or newer, and the .NET 10 SDK. The first converter publish needs access to the matching .NET runtime packs. End users receive a self-contained converter.
- On a Mac, install the Xcode version and Metal tools required by your engine installation. Run natively on Apple silicon or Intel and use a matching engine architecture.
- On x86-64 Linux, install UE's matching Clang toolchain, a Vulkan SM6 driver, and either Zenity or KDialog under `/usr/bin` for the file picker.
- Use a graphical session with a GPU. The fixture review renders the picker thumbnails offscreen. Keep the two Unreal packages and their staging data on a disk with sufficient free space.

## Build

From the repository root, check the portable inputs on any host.

```sh
python3 Build/Package-Desktop.py --check-inputs
```

This check validates the shared version, map, planner files and icons. It reconstructs `Models.bin` from `Build/ShowFixtures/Geometry` in a temporary folder and checks each compressed block plus the completed file. It does not compile or launch the application.

On the target host, set `UE_ROOT` to the directory that contains `Engine` and run the build.

```sh
export UE_ROOT="/path/to/UE_5.9"
python3 Build/Package-Desktop.py --unreal-root "$UE_ROOT"
```

The default output folder is `Saved/DesktopRelease/<version>-<runtime>`. Runtime names are `osx-arm64`, `osx-x64` and `linux-x64`. For a retry, supply `--output` with a fresh directory. The script refuses to overwrite an existing build.

The native Development run tests OBJ, STL, GLB and glTF conversion and produces two canned shows plus the gallery. Inspect `Review/<test>/Runtime.log` for any failed Unreal checks. Shipping uses a separate cook. The script checks for the executable, cooked data, Epic Web Helper, NDI runtime, converter, planner, gallery and verified fixture geometry before archiving. Additional runtime files live inside the Mac app at `Contents/UE` or beside the Linux launcher.

## Verify and release

The archive is named `Event-Production-Planner-<version>-<runtime>.zip` on macOS or `Event-Production-Planner-<version>-linux-x64.tar.gz` on Linux. Run the matching commands from the build output directory.

### macOS

```sh
shasum -a 256 -c *.zip.sha256
ditto -x -k Event-Production-Planner-*.zip Test
open "Test/Event Production Planner.app"
```

The script applies an ad hoc signature for local testing after adding runtime files. Before public distribution, sign the final bundle and nested code with the release identity and follow [Apple's notarization process](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution/). Verify the stapled app on a separate Mac. Recreate the ZIP from the stapled app with `ditto -c -k --keepParent` and regenerate its checksum. Keep the original local test archive separate.

### Linux

```sh
sha256sum -c *.tar.gz.sha256
tar -xzf Event-Production-Planner-*.tar.gz
"./Event Production Planner/Event Production Planner.sh"
```

Keep the extracted folder together. The launcher accepts Unreal command-line arguments.

### Check on a clean user account

1. Create a show, open the planner and fixture thumbnails, import a GLB, save and reopen the project. For SKP, export GLB or OBJ from SketchUp first. The direct SketchUp converter is Windows-only.
2. Check tab dragging and groups between windows, the lighting patch and a distant gobo. Route a camera to program and check NDI output with a receiver.
3. Verify the launch name and icon, both practice shows, the offline guide and the gallery. Review notices and confirm the archive excludes local saves, private models and logs.
4. Attach only tested, distributable archives and matching checksums to the release for the same source revision. Keep downloads unpublished until native verification is complete.
