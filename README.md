# wine-sg

Wine built for [Stained Glass OS](https://github.com/Stained-Glass-OS/stained-glass).
This fork's releases also run **Microsoft Teams** and **Apple Music** from the
Microsoft Store on an ordinary Linux desktop.

## Getting started

### 1. Install wine-sg

Download the package for your distribution from the
[latest release](https://github.com/gbrohammer/wine-sg/releases/latest)
(Ubuntu 26.04 or Fedora 45) and install it:

```sh
sudo apt install ./wine-sg_*_amd64.deb      # Ubuntu
sudo dnf install ./wine-sg-*.x86_64.rpm     # Fedora
```

Each release is this Wine with the application fixes (`patches/teams/`),
DXVK for Direct3D, and a Microsoft account sign-in helper. Everything goes
into `/opt/wine-sg`, plus the commands `wine-sg`, `wine-sg-install` and
`wine-sg-update` in `/usr/bin`.

### 2. Install an application

```sh
wine-sg-install teams          # Microsoft Teams
wine-sg-install apple-music    # Apple Music
```

`wine-sg-install` downloads the application and what it needs (WebView2,
the Visual C++ runtime) from Microsoft, installs it into the prefix, adds it
to your application menu and starts it. From then on, start it from the
menu like any other application. Sign in as you would on Windows: Teams
opens your default browser for a Microsoft account.

Options:

| Option | What it does |
|---|---|
| `--no-start` | install without starting the application |
| `--reinstall` | install an application that is already there again, keeping its data and sign-in (in a terminal, `wine-sg-install` asks) |
| `--updates` / `--no-updates` | turn the daily update check on or off (see below) |

### 3. Updates

- **Teams** updates itself, as on Windows: it shows **Update and restart**
  when a new version is ready.
- **Apple Music** and other Microsoft Store applications are checked once a
  day by `wine-sg-update` (a systemd user timer; on by default for them). A
  new version is offered with **Update and restart**, **Skip this version**
  (that version is not offered again) and **Later** (asked again at the next
  check): in a notification on desktops whose notifications have buttons
  (KDE, GNOME, Xfce, Cinnamon, mako, dunst...), else in a zenity, kdialog or
  yad dialog. Run `wine-sg-update` to check at once.
- **wine-sg** itself updates with your distribution's packages. The next
  `wine-sg` or `wine-sg-install` command brings the prefix up to date.

### Where things are

Each application gets its own prefix: `~/.local/share/wine-sg/teams` and
`~/.local/share/wine-sg/apple-music` (set `WINEPREFIX` to choose another).
wine-sg leaves a distribution's Wine and `~/.wine` alone, so both can be
installed side by side. Wine's own tools (Registry Editor, the administrative
tools) stay out of the application menu.

To run any other Windows program, use `wine-sg PROGRAM.exe`, as you would use
`wine`; its prefix is `~/.local/share/wine-sg/prefix`.

Without root (on an image-based system such as Fedora Atomic), unpack the
Fedora package instead of installing it, and the commands work from there:

```sh
mkdir -p ~/.local/opt && cd ~/.local/opt
rpm2cpio /path/to/wine-sg-*.x86_64.rpm | cpio -idm --quiet './opt/wine-sg/*'
mv opt/wine-sg . && rmdir opt
ln -sf ~/.local/opt/wine-sg/bin/wine-sg* ~/.local/bin/
```

## New WoW64

One property the packaged Wine builds do not have:

> **A single amd64 installation runs 32-bit Windows applications, with no i386
> Linux libraries and no multiarch.**

That is Wine's "new WoW64" mode, enabled by building with
`--enable-archs=i386,x86_64`. Neither Debian's nor WineHQ's Wine is built that
way — both ship the WoW64 thunk DLLs in their amd64 package while keeping the
32-bit PE set in a separate i386 package, so an amd64-only install appears
capable and then cannot run a 32-bit binary.

Verified, not assumed:

```
PASS  no i386-unix tree (new WoW64, no 32-bit Linux side)
PASS  syswow64 populated (834 files)
PASS  syswow64/cmd.exe is PE32 i386
PASS  32-bit Windows binary executed
PASS  no i386 Linux libraries mapped while running 32-bit code
```

The last line is the one that matters, and it is measured from
`/proc/<pid>/maps` of the live 32-bit process.

## Releases

A tag `v*` pushed to this fork builds a release with
[`packaging/build.sh`](packaging/build.sh) (workflow `release.yml`).
[`packaging/sources`](packaging/sources) pins the DXVK and sign-in helper
commits; `packaging/update-sources.sh` moves the pins to the forks' latest
commits.

## Build

```sh
make deps && make build && sudo make install && make test
```

Installs to `/opt/wine-sg`, alongside a distribution Wine rather than over it.

## It is also smaller than the Wine it replaces

| | installed |
|---|---|
| Debian `wine`, amd64 tree | 717 MB |
| Debian `wine`, i386 tree (needed for 32-bit) | 601 MB |
| **`wine-sg`, both architectures** | **454 MB** |

Debian does not strip its Wine; `build.sh` does, using the matching mingw
`strip` per architecture. Unstripped this is 1.5 GB, roughly 1.1 GB of it DWARF.
The cost is symbolised `winedbg` backtraces — build with `STRIP=0` when chasing
a crash inside Wine.

## A patch series, not a fork

There is no copy of Wine's history here. The build fetches the Wine 12.0-rc2
release tarball named in `wine-version`, checks its SHA-256, and applies the
patches in `patches/` in the order `patches/series` gives:

- `patches/fixes/`: a few fixes carried from Debian's Wine packaging, with
  their original authors' attribution intact. `binutils2.44.patch` is
  load-bearing: without it, Wine built on Debian trixie faults during module
  load and cannot start a process at all (WineHQ bug 57819).
- `patches/sg/<group>/`: Stained Glass OS's own work, about 3,200 patches, one
  change each with its reason in the patch header, grouped by the part of Wine
  they change (`ntdll/`, `server/`, `shell32/`, `explorer/`, ...; one section
  of `patches/series` per group). They cover the desktop shell's needs,
  multiple users on one machine, the elevation broker, installers and
  applications that did not run, and stubs implemented. `patches/INDEX.tsv`
  lists every patch with its purpose, what it touches and the gate that proves
  it.

Because each change is its own patch on an unmodified release, what differs
from upstream Wine is always visible and reviewable patch by patch. Moving to
a newer Wine release means changing `wine-version` and re-checking the series
against it.

## License

LGPL-2.1+, Wine's license. The Wine source is fetched at build time and is not
redistributed here.
