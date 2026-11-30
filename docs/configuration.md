# Configuration

The greeter reads `/etc/lightdm/lightdm-tile-greeter.conf`, or the file given with `--config`.
It uses the same INI format as LightDM's own files: one `[greeter]` group for the screen, and one
`[tile:<id>]` group per tile. A documented sample is installed as
`share/lightdm-tile-greeter/lightdm-tile-greeter.conf.sample` under the install prefix.

The greeter runs as the `lightdm` user, so the config file and everything it names must be
available to that user: in practice, under `/etc`, `/usr/share` or `/usr/local/share`, not in a
home directory. That includes the GTK theme, icon theme, cursor theme and font, which must be
installed system-wide (`/usr/share/themes`, `/usr/share/icons`, `/usr/share/fonts`): one in
`~/.themes` or `~/.icons` works when you try the greeter as yourself, in demo or test mode, but
not at the real login screen. A `theme-name` GTK can't find falls back to GTK's built-in Adwaita
(the light variant) without any warning, so if the login screen looks plain, check the name.

The greeter reads the file once, at start-up. LightDM keeps the greeter running across logins, so
after changing the file, restart LightDM ([installation.md](installation.md)).

## `[greeter]`

| Key | Type | Default | Meaning |
|---|---|---|---|
| `theme-name` | string | the system's | GTK theme, by its directory name in `/usr/share/themes` |
| `icon-theme-name` | string | the system's | Icon theme, for tile icons given by name and the greeter's own icons |
| `cursor-theme-name` | string | the system's | Cursor theme |
| `font-name` | string | the system's | Pango font description, such as `Sans 11` |
| `background` | string | `#1c1c1c` | An absolute path to an image, scaled to cover the greeter's screen, or a `#rrggbb` colour. An image that can't be read is reported, and the default colour used |
| `css-file` | string | none | An absolute path to extra CSS, loaded after the built-in stylesheet |
| `columns` | 0 to 12 | `0` | The most tiles per row; `0` picks from the number of tiles (at most five per row, rows as even as possible). A screen too narrow for them gets fewer per row |
| `tile-size` | 96 to 512 | `200` | Tile width and height in pixels, before GTK's scaling; a tile grows if its contents need more. Icons are about half of it |
| `show-hostname` | `true` or `false` | `true` | Show the hostname in the top bar |
| `clock-format` | string | `%a %d %b  %H:%M` | A [`g_date_time_format()`](https://docs.gtk.org/glib/method.DateTime.format.html) format; empty hides the clock |
| `power-actions` | list | `shutdown;restart` | Power menu entries in order, separated by `;`: any of `shutdown`, `restart`, `suspend`, `hibernate`. Each is shown only when the system allows it. Empty hides the menu |
| `prompt-timeout` | 0 to 3600 | `60` | Seconds before an unanswered password prompt returns to the grid; `0` never |

An empty theme or font key means the system's own, as if the key weren't there. For example, to
match a login screen that used lightdm-gtk-greeter:

```ini
[greeter]
theme-name=Adwaita-dark
icon-theme-name=Adwaita
font-name=Sans 11
background=/usr/share/backgrounds/login.jpg
```

## `[tile:<id>]`

One group per tile, shown in the order they appear in the file. `<id>` is lower-case letters,
digits and `-`; it names the tile in problem reports.

| Key | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | required | Text on the tile |
| `user` | string | required | The user name to log in: any account on the system, including ones LightDM's own user list leaves out |
| `session` | string | required | The session: the name of a `.desktop` file in one of LightDM's session directories (usually `/usr/share/xsessions`), without `.desktop` |
| `icon` | string | a generic icon | An absolute path to an image (PNG, SVG, JPEG), or an icon name from the icon theme. An image that can't be loaded is logged, and the generic icon used |
| `description` | string | none | One short line under the label |

There is no setting for whether a tile needs a password. The greeter asks whatever PAM asks, so an
account that PAM lets in without a password (LightDM's `nopasswdlogin` group, for example) goes
straight to its session.

A tile whose user already has a running session shows "● Running", and choosing it returns to
that session rather than starting another: that is LightDM's behaviour, whatever the tile's
`session`.

## Theming

The greeter follows the GTK theme set by `theme-name` (or the system's). Its own built-in
stylesheet handles layout and tile states using the theme's colours, so it suits any theme.
`css-file` loads after it and can override any rule. The classes it can target:

| Selector | What |
|---|---|
| `window.greeter` | The whole screen; carries the background |
| `.greeter-top-bar`, `.greeter-clock` | The bar along the top, and its clock |
| `.greeter-banner` | The collapsed list of config problems |
| `.greeter-notice`, `.greeter-notice.error` | Short messages at the foot of the screen |
| `flowboxchild.tile` | A tile. States: `:hover`, `:focus`, `:disabled`, and the classes `.chosen` (logging in), `.dimmed` (another tile is chosen), `.error` (the last attempt failed), `.running` (its user is logged in) |
| `.tile-box`, `.tile-label`, `.tile-description`, `.tile-running` | A tile's contents |
| `.prompt`, `.prompt-title`, `.prompt-entry`, `.prompt-message`, `.prompt-message.error` | The password prompt |
| `.power-question` | The power menu's confirmation |

For example, square tiles with no rounding and a stronger focus ring:

```css
flowboxchild.tile { border-radius: 0; }
flowboxchild.tile:focus { border-color: #ffb000; }
```

## When the config is wrong

Every problem is reported together. A problem in the file names the file, the group and key,
what was expected and what was found:

```
/etc/lightdm/lightdm-tile-greeter.conf: [tile:office] icon must be an absolute path or an icon name; got "office.svg".
```

The checks are: unknown groups and keys (likely typos); missing or empty required keys; numbers
out of range; booleans that aren't `true` or `false`; backgrounds that are neither a path nor a
colour; relative paths; unknown or repeated power actions; clock formats GLib can't use; two tiles
with the same user and session (likely a copy-and-paste slip); and files that can't be read.

**A bad config never stops the greeter.** A greeter that refused to start would leave a black
screen and no way to log in and fix it. Instead:

- A bad value takes its default; a tile with a missing required key is left out
- The problems are written to the greeter's log and shown in a banner above the tiles
- A tile whose user doesn't exist or whose session isn't installed is left out, with a problem
  saying which
- When no configured tile can be shown, or there is no config file at all, the greeter shows a
  **fallback tile** for each user LightDM lists, in that user's last session (or LightDM's
  default session), with a generic icon. Fallback tiles ignore LightDM's `greeter-hide-users`
  setting, since hiding them would leave nothing to choose
- Each error in a `css-file` is reported the same way, with its line number; the rules GTK can
  parse are still applied

To check a config strictly before installing it, run `lightdm-tile-greeter --check-config
--config FILE` on the machine it is for ([usage.md](usage.md)). It prints every problem, including
tiles whose user or session doesn't exist there, and exits with code 2 if there is one. On another
machine, add `--demo` to check the file alone. Run as yourself, it can't prove that the `lightdm`
user can read the files the config names; check their permissions too.
