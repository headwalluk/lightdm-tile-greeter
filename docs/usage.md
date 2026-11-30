# Usage

LightDM starts the greeter itself, with no options. The options are for checking a config and for
development.

## Options

| Option | Meaning |
|---|---|
| `-c`, `--config FILE` | Read FILE instead of `/etc/lightdm/lightdm-tile-greeter.conf` |
| `--check-config` | Check the config, print every problem to stderr, and exit (code 0 or 2) without opening a window. It also checks that each tile's user and session exist on this machine; add `--demo` to check the file alone |
| `--demo` | Run without LightDM, with a fake backend in which every configured user and session exists, plus the current user. The password is `demo` |
| `--demo-no-password USER,USER` | With `--demo`: users the demo logs in without a password, like a `nopasswdlogin` account |
| `--version` | Print the version and exit |

`--demo` opens the greeter in an ordinary window, which is useful for trying a config and a
theme on a desktop. Choosing a tile shows the session that would have started, then returns to
the grid. Standard GTK options such as `--display` also work.

## Using it

Choose a tile by clicking or touching it, or with the keyboard. If PAM asks for a password, a
prompt opens on the tile, and the other tiles dim; choosing another tile cancels it and starts
again there. A wrong password says so and asks again. A tile whose account needs no password
goes straight to its session. The power button at the top right opens a menu of the actions the
system allows, each asking for confirmation in the menu itself.

## Keyboard

| Key | On the grid | In the password prompt |
|---|---|---|
| Arrow keys | Move between tiles | Edit the text |
| Tab, Shift+Tab | Next or previous tile, then the top bar | Next or previous control |
| Enter, Space | Choose the focused tile | Enter logs in |
| Escape | Nothing | Cancel and return to the grid |
| A letter or digit | Move to the next tile whose label starts with it | Type |

A prompt left unanswered for `prompt-timeout` seconds returns to the grid.

## Exit codes

| Code | Name | When |
|---|---|---|
| 0 | `EXIT_CODE_OK` | Normal end; `--check-config` found no problems |
| 1 | `EXIT_CODE_USAGE` | Bad command-line options |
| 2 | `EXIT_CODE_CONFIG` | `--check-config` found problems. A normal run never exits for config problems ([configuration.md](configuration.md)) |
| 3 | `EXIT_CODE_DISPLAY` | No X display to open |
| 4 | `EXIT_CODE_BACKEND` | Couldn't connect to the LightDM daemon |

## Logging

The greeter logs everything to stderr, which LightDM writes to
`/var/log/lightdm/seat0-greeter.log` (readable by root only; the previous run is in
`seat0-greeter.log.old`): start-up, the config problems, each login attempt's user and outcome,
and each session start. Passwords are never logged.

For more detail (state changes, keyboard focus, power-menu decisions), set
`G_MESSAGES_DEBUG=lightdm-tile-greeter`. For the installed greeter, change the `Exec` line in
`share/xgreeters/lightdm-tile-greeter.desktop` under the install prefix to

    Exec=env G_MESSAGES_DEBUG=lightdm-tile-greeter /usr/local/sbin/lightdm-tile-greeter

it takes effect at the next logout. A reinstall puts the original back.
