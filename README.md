# Mobile Power Saver

Mobile Power Saver enables power saving on mobile devices:
- Provides power-profile-daemon basic API compatibility
- Puts devices in low power when screen is off
- Suspends services/processes when screen is off
- Freezes applications (only when screen is off for now)

## Settings

https://gitlab.gnome.org/gnumdk/mobile-power-saver-ui

![Screenshot](https://gitlab.gnome.org/gnumdk/mobile-power-saver-ui/-/raw/main/data/screenshot.png){width=300}

## Depends on

- `glib2`
- `meson`
- `ninja`

## Building from Git

```bash
$ meson builddir --prefix=/usr

$ sudo ninja -C builddir install
```
