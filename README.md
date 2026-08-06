# Aria Mail

A minimal, accessible, secure email client for Linux, written in C++ with
GTK 4. Aria Mail is designed first for screen-reader users (it speaks AT-SPI,
so it works with Orca) and keeps a deliberately small feature set — reading
and writing mail, nothing more.

## Design goals

- **Accessible by default.** Every control is labelled, keyboard-reachable,
  and announced through AT-SPI. Status changes (refreshing, sending, errors,
  new mail) are spoken via the screen reader.
- **Secure.** IMAP and SMTP run over TLS with certificate verification
  enforced. Credentials live in the system keyring (GNOME Keyring via
  libsecret), never on disk. No HTML is rendered and no remote content is
  ever fetched, so there is no web-engine attack surface.
- **Simple.** No calendar, contacts, chat, feeds, or plugins. Mail in, mail
  out.
- **No bloat.** A single IMAP/SMTP library (libetpan) and the system keyring
  are the only non-GUI dependencies.

## Dependencies

| Runtime        | Build          |
|----------------|----------------|
| gtk4           | meson          |
| gtkmm-4.0      | ninja          |
| libetpan       | pkgconf        |
| libsecret      | gcc (C++17)    |
| glib2          |                |

## Build from source

```sh
meson setup build
ninja -C build
./build/src/ariamail      # run uninstalled
```

## Install

```sh
ninja -C build install
```

## Arch Linux package

The package recipe lives in `pkgs/ARCH/PKGBUILD`:

```sh
cd pkgs/ARCH
makepkg -si
```

`makepkg` resolves the dependencies listed in the PKGBUILD, compiles the app
with meson/ninja, and installs the binary, desktop entry, GSettings schema,
icon, and AppStream metainfo.

## Accessibility notes

- The message list, folder list, and message body are all exposed to AT-SPI
  with appropriate roles and labels.
- Icon-only buttons carry accessible names so the screen reader announces
  their purpose.
- Use `Tab` / `Shift+Tab` to move between panes, arrow keys within lists,
  and `Enter` to open a message. Menu accelerators: `Ctrl+N` (new mail),
  `Ctrl+R` (refresh), `Ctrl+Shift+S` (settings), `Ctrl+Q` (quit).

## License

MIT. See `LICENSE`.