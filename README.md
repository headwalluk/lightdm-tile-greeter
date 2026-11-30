# lightdm-tile-greeter

A LightDM greeter that shows a kiosk-style grid of large tiles, one for each thing the machine is
used for. Each tile is a user plus a session: "Desktop" logs a person into their own desktop,
"Remote desktop" logs a passwordless account into an RDP client, "Games" starts a games session.
Choosing a tile starts its session straight away, or asks for a password first if PAM asks for
one.

It suits machines whose login screen is a menu of activities rather than a list of people: thin
clients, media and games machines, kiosks, family computers. The tiles come from a config file in
`/etc/lightdm`; nothing about the machine is built in.

Status: early development, before a first release. It is in use on a Raspberry Pi 4 running
Raspberry Pi OS (Debian 13) with LightDM 1.32.

## Documentation

For administrators:

- [Installation](docs/installation.md): build dependencies, building, installing, switching LightDM to it
- [Configuration](docs/configuration.md): every key in the config file
- [Usage](docs/usage.md): command-line options and exit codes

For developers:

- [Development](docs/development.md): the code's layout, the build, tests and checks
- [CHANGELOG.md](CHANGELOG.md)

## Licence

GNU General Public License v3.0 or later ([LICENSE](LICENSE)). Copyright (c) 2026 Paul Faulkner.
