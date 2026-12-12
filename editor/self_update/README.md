# GodotGit self-updater

The editor checks the GitHub releases of `IkerPlays/GodotGit` and can download
and install a newer build without any user action.

## Behavior

- Controlled by the editor setting `network/connection/check_for_updates`:
  `Disabled`, `Notify only`, `Install automatically` (default).
- Requires `network/connection/network_mode` to be `Online` (the default in
  this fork).
- A check runs 5 seconds after start and then every 6 hours. The Project
  Manager footer and the editor toasts show the state. `Project > Tools >
  Check for GodotGit Updates` forces a check.
- Builds with build id `0` (local development builds) never update.

## Releases

- Each push to `main` runs `.github/workflows/release.yml`, which builds the
  editors with `GODOTGIT_BUILD_ID=<run number>` and publishes the release
  `build-<N>`.
- Assets: `GodotGit-windows-x86_64.zip`, `GodotGit-linux-x86_64.zip`,
  `GodotGit-android-editor.apk` and `SHA256SUMS.txt`.
- The updater only installs a release whose number is higher than its own, and
  refuses any file whose SHA-256 is missing from or differs from
  `SHA256SUMS.txt`.

## Installing

- Desktop: the zip is extracted (paths outside the install folder are
  rejected), the running executable is renamed to `.old`, the new one takes
  its place, and the editor restarts. `.old` files are deleted at a later
  start.
- Android: the APK is downloaded and handed to the system installer, which
  always asks the user to confirm.
- macOS: no asset is published yet, so the updater reports that no file is
  available for this platform.

## Testing overrides

`GODOT_SELF_UPDATE_API_URL`, `GODOT_SELF_UPDATE_REPO` and
`GODOT_SELF_UPDATE_BUILD` point the updater at a mock server. Never run your
development binary against a real release with a non-zero build id.
