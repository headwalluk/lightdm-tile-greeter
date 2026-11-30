# Installation

## Build dependencies

On Debian 13 or Raspberry Pi OS based on it:

    sudo apt install build-essential meson ninja-build pkg-config \
        libglib2.0-dev libgtk-3-dev liblightdm-gobject-dev

## Build and install

Build as yourself, then install as root without rebuilding, so root writes nothing into the
build directory:

    meson setup build
    meson compile -C build
    sudo meson install -C build --no-rebuild

With the default prefix, `/usr/local`, that installs:

| File | Where |
|---|---|
| The greeter | `/usr/local/sbin/lightdm-tile-greeter` |
| LightDM's greeter entry | `/usr/local/share/xgreeters/lightdm-tile-greeter.desktop` |
| The sample config | `/usr/local/share/lightdm-tile-greeter/lightdm-tile-greeter.conf.sample` |

The config file is read from `/etc/lightdm` whatever the prefix, because that's where LightDM's
own configuration lives. The build sets `sysconfdir` to `/etc` for this; override it with
`meson setup build -Dsysconfdir=...` if you need to.

## Configure and switch

1. Write `/etc/lightdm/lightdm-tile-greeter.conf`, starting from the sample
   ([configuration.md](configuration.md)). It must be readable by the `lightdm` user, as must
   every theme, icon, font and image it names. Then check it on this machine (`/usr/local/sbin`
   isn't on an ordinary user's `PATH`):

       sudo install -m 644 my-tiles.conf /etc/lightdm/lightdm-tile-greeter.conf
       /usr/local/sbin/lightdm-tile-greeter --check-config

   No output and exit code 0 means no problems.

2. Point LightDM at the greeter with a drop-in file, then restart LightDM, which reads its
   configuration only when it starts. The restart ends any session running on the display:

       printf '[Seat:*]\ngreeter-session=lightdm-tile-greeter\n' |
           sudo tee /etc/lightdm/lightdm.conf.d/60-tile-greeter.conf
       sudo systemctl restart lightdm

Keep another way in, such as ssh, the first time. The greeter's log is
`/var/log/lightdm/seat0-greeter.log` (root only); the previous greeter's is in `seat0-greeter.log.old`.

## Update

LightDM stops the greeter when a session starts and starts a fresh one at each logout, so a new
build, or a change to `/etc/lightdm/lightdm-tile-greeter.conf`, takes effect at the next logout:

    meson compile -C build
    sudo meson install -C build --no-rebuild

The greeter already on screen keeps running the old build until then. With nobody logged in,
`sudo systemctl restart lightdm` applies it at once.

## Roll back

    sudo rm /etc/lightdm/lightdm.conf.d/60-tile-greeter.conf
    sudo systemctl restart lightdm

Restarting LightDM ends any session running on the display. Your previous greeter is used again.

## Uninstall

Roll back first, then (compiling first, so root doesn't rebuild anything):

    meson compile -C build
    sudo ninja -C build uninstall
    sudo rm /etc/lightdm/lightdm-tile-greeter.conf
