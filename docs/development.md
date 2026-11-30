# Development

## Layout

```
src/main.c              options, config, backend, tiles, exit code
src/config.c/.h         the only reader of the config file and the command-line settings
src/power-action.c/.h   the power actions and their config names
src/backend.c/.h        TgBackend: the abstract interface to LightDM, with its signals
src/backend-demo.c/.h   TgDemoBackend: a fake backend for --demo and the tests
src/backend-lightdm.c/.h  TgLightdmBackend: the real one, over liblightdm-gobject
src/tiles.c/.h          which configured tiles are shown, why others aren't, fallback tiles
src/login.c/.h          the login state machine for one tile at a time
src/ui-window.c/.h      the window: top bar, banner, grid, notice, keyboard handling
src/ui-tile.c/.h        one tile widget
src/ui-prompt.c/.h      the password prompt, a popover on the chosen tile
src/ui-power.c/.h       the power menu and its confirmation
src/ui-style.c/.h       theme settings and stylesheets
data/style.css          the built-in stylesheet, compiled into a GResource
tests/test-<module>.c   GTest, one executable per module
tests/*.in, tests/bin/  what lightdm --test-mode needs (below)
data/                   the sample config and LightDM's greeter entry
tools/                  the check and the house-check
```

`config.c`, `tiles.c`, `login.c` and the backends don't use GTK, so the tests run without a
display or a LightDM daemon. The `ui-*` files turn their state into widgets and user input into
calls.

## The backend

The UI talks to LightDM only through `TgBackend` (`src/backend.h`), an abstract GObject with one
virtual function per request (authenticate, respond, cancel, start a session, the user and
session queries, power actions, timers). Answers come back as signals, mirroring LightDM's own:
`show-prompt`, `show-message`, `authentication-complete` and `reset`, plus `user-changed` when a
user logs in or out, which keeps the running badges current.

`TgDemoBackend` implements it in-process (and is derivable, so `test-login` can subclass it with a
fake clock): every configured user and session exists, users listed
in `--demo-no-password` log straight in, everyone else is asked for the password `demo`, and its
events arrive from the main loop as LightDM's would. Timers go through the backend too, so a test
can replace the clock and fire a timeout on demand.

`TgLightdmBackend` is the only file that includes `lightdm.h`. It connects to the daemon
asynchronously at start-up; until that finishes the grid is insensitive, and if it fails the
greeter exits with code 4 (LightDM then decides what to do with the seat). A tile's user exists
if LightDM's user list has it or the system's account database does, since LightDM's list leaves
out accounts below its minimum UID and those with a `nologin` shell. Fallback tiles use LightDM's
list alone.

The greeter doesn't call `lightdm_greeter_set_resettable()`, so LightDM stops it when a session
starts and starts a fresh one at logout: config changes and new builds apply at the next logout,
and every greeter begins with current running badges, at the cost of about a second's start-up
on a Raspberry Pi 4. (A resettable greeter is instead idled and reused; with LightDM 1.32 it came
back without a `reset` signal.) The `reset` handler stays, in case LightDM sends one. The greeter
still returns itself to the grid as soon as a session starts.

All logging goes to stderr (`g_log_writer_default_set_use_stderr()` in `main()`): GLib otherwise
sends info and debug to stdout, which LightDM doesn't capture.

## Logging in

`login.c` drives one login at a time through four states:

```
IDLE --choose--> AUTHENTICATING --show-prompt--> PROMPTING --respond--> AUTHENTICATING
AUTHENTICATING --authenticated--> STARTING --session started or failed--> IDLE
cancel, Escape, the prompt timeout or LightDM's reset: any state --> IDLE
```

- A failed answer shows "Wrong password" and authenticates the same user again, so PAM starts a
  fresh conversation without leaving the tile. A failure before any prompt was answered (an
  account PAM refuses outright) ends the attempt instead, so it can't loop
- Choosing another tile cancels the current attempt first
- The prompt timeout runs only while PROMPTING, and typing restarts it
- A message that arrives while IDLE belongs on the grid (the notice); otherwise it belongs on the
  chosen tile's prompt

## The UI

- **No window manager.** LightDM runs the greeter without one, so the greeter never opens a
  second top-level window: the password prompt and the power confirmation are popovers inside the
  main window, where keyboard focus and placement are under the greeter's control
- **Passwords.** The prompt hands the entry's text straight to `login_respond()`, which passes it
  to LightDM, then clears the entry in the same handler. The greeter never copies it. GTK 3's
  `GtkEntry` keeps its own copy in ordinary memory until it is cleared, which is outside the
  greeter's control
- **The config's CSS file** is loaded with no `GError` (a `house-allow: null_gerror`). Given a
  `GError`, GTK 3's `gtk_css_provider_load_from_path()` empties the provider at the first error,
  so one typo would discard a whole theme. Without one it keeps every rule it can parse and
  reports each error, a missing file included, through `parsing-error`, which `ui-style.c` turns
  into problems for the banner
- **Keyboard.** `GtkFlowBox` provides arrow keys and Enter; the window's key handler adds Tab
  between tiles, type-to-find and Escape. `G_MESSAGES_DEBUG=lightdm-tile-greeter` logs each focus
  change, which helps when checking keyboard paths

## Build, test, check

    meson setup build
    meson compile -C build
    meson test -C build --print-errorlogs
    tools/check

`tools/check` is the gate before calling work done: the build (warnings are errors), the tests,
clang-format, clang-tidy, and `tools/house-check`, which looks for a `return` inside a loop,
`goto`, banned C library functions, exiting outside `main()` and `NULL` passed for a `GError **`.
It needs `clang-format`, `clang-tidy` and `clang-tools`. `ninja -C build clang-format` fixes
formatting.

The house-check only reads files git knows about. A new `.c` file needs `git add` (or
`git add --intent-to-add`) before it is checked.

Before a release, also run the tests under AddressSanitizer and UndefinedBehaviorSanitizer:

    meson setup build-asan -Db_sanitize=address,undefined -Db_lundef=false
    meson test -C build-asan --print-errorlogs

## Trying it with LightDM

`lightdm --test-mode` runs LightDM as a normal user, with the greeter in a nested X server. The
build generates what it needs in `build/tests/`: a LightDM config and a greeter entry that runs the
build-tree binary, so nothing has to be installed.

    sudo apt install lightdm xserver-xephyr        # once
    cp data/lightdm-tile-greeter.conf.sample build/tests/test-greeter.conf   # optional
    PATH="${PWD}/tests/bin:${PATH}" /usr/sbin/lightdm --test-mode --debug \
        --config "${PWD}/build/tests/lightdm-test.conf"

Test mode runs `Xephyr` from `PATH` and ignores `xserver-command`, so `tests/bin/Xephyr`, a
wrapper that sets a 1280x720 screen, goes first on `PATH`.

Test mode needs an X display to open Xephyr in: run it from a desktop session (or with
`DISPLAY` set to one). The greeter entry sets `G_MESSAGES_DEBUG`, and its log is
`~/.cache/lightdm/log/seat0-greeter.log`. Without `test-greeter.conf` the greeter shows a
fallback tile for each user.

What test mode can and can't show, as found on LightDM 1.32:

- It connects, resolves users and sessions, and shows the running badges for real
- It authenticates the user running it with the real PAM prompt, wrong passwords included. Every
  other user, passwordless accounts too, fails at once with no prompt
- Logging in as yourself returns to your existing session (the one hosting Xephyr), so a fresh
  session start can't be seen; nothing visible happens and the greeter returns to the grid
- Power actions are reported as not allowed, so the power menu is hidden

Passwordless tiles, session starts and the power menu are checked on a real seat.

## Trying it in demo mode

    build/lightdm-tile-greeter --check-config --demo --config data/lightdm-tile-greeter.conf.sample
    build/lightdm-tile-greeter --demo --demo-no-password=rdp-office,games \
        --config data/lightdm-tile-greeter.conf.sample

The sample's users don't exist on most machines, so `--check-config` without `--demo` would
report them.
