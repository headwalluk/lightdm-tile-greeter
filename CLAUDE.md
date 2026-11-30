# CLAUDE.md

Repository: public

House style: the headwall-c-gtk skill.

## What this is

A LightDM greeter that shows a kiosk-style grid of tiles. Each tile is a user plus a session;
choosing one logs that user into that session, asking for a password only when PAM does. Tiles
come from a GKeyFile config in `/etc/lightdm`. C, GLib 2.84, GTK 3, liblightdm-gobject, meson.
GPL-3.0-or-later.

## Where things are

- Design and planning: `dev-notes/` (local and untracked; start at `00-project-tracker.md`).
  Nothing from it goes into tracked files without being made generic: this repo is public
- Long-lived documentation: `docs/`, indexed in `docs/README.md`. The code's layout and the
  backend interface are in `docs/development.md`
- `src/config.c` is the only reader of the config file and command-line settings;
  `src/backend.h` is the only route to LightDM (`TgBackend`; `TgLightdmBackend` is the only file
  that includes `lightdm.h`, and `TgDemoBackend` serves `--demo` and the tests); `src/tiles.c` decides which tiles are shown; `src/login.c` is the login state
  machine; `src/ui-*.c` are the GTK side, which never opens a second top-level window (no window
  manager under LightDM)

## Commands

```
meson setup build                    # once
meson compile -C build
meson test -C build --print-errorlogs
tools/check                          # the gate: build, tests, clang-format, clang-tidy, house-check
ninja -C build clang-format          # fix formatting
build/lightdm-tile-greeter --check-config --config data/lightdm-tile-greeter.conf.sample
build/lightdm-tile-greeter --demo --demo-no-password=rdp-office,games --config data/lightdm-tile-greeter.conf.sample
```

`tools/house-check` only reads files git knows about: `git add --intent-to-add` a new `.c` file.

## Dependencies

- `liblightdm-gobject-1` (LightDM's greeter library): the reason the project exists
- `gtk+-3.0`: the UI

## Exceptions to the house style

- **A bad config degrades instead of exiting.** A normal run never exits for config problems:
  `config_load()` returns a usable `Config` (defaults wherever a value is bad) together with the
  full problem list, the greeter shows every problem in a banner and the log, and offers fallback
  tiles. Only `--check-config` exits with `EXIT_CODE_CONFIG`. Reason: a greeter that refuses to
  start leaves a black screen and no way to log in to fix it. See `docs/configuration.md`
