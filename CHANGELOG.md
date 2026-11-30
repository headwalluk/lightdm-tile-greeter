# Changelog

All notable changes to this project are documented here. The format is based on
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [1.0.0] - 2026-11-30

The first release.

### Added

- The config file, `/etc/lightdm/lightdm-tile-greeter.conf`: a `[greeter]` group and one
  `[tile:<id>]` group per tile, with every problem reported at once
- `--check-config` to check a config before installing it
- The greeter window: a top bar with hostname, clock and power menu; a grid of tiles; a password
  prompt on the chosen tile; a banner listing config problems
- `--demo` and `--demo-no-password`, which run the greeter in a window without LightDM
- Keyboard use throughout: arrow keys, Tab, Enter, Escape, and type-to-find on the grid
- Theming through the GTK theme, the theme keys in the config, and an optional CSS file
- Fallback tiles, one per user, when no configured tile can be shown
- The connection to LightDM: logging in, PAM's prompts and messages, starting sessions, the
  running-session badge and power actions. LightDM starts a fresh greeter at each logout, so
  config changes and new builds apply then, without restarting LightDM
- `--check-config` also checks that each tile's user and session exist on this machine

### Known limitations

- The greeter and its background are on the primary monitor only; other monitors don't get the
  background
- Translations: strings are marked for translation, but no catalogue ships

[Unreleased]: https://github.com/headwalluk/lightdm-tile-greeter/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/headwalluk/lightdm-tile-greeter/releases/tag/v1.0.0
