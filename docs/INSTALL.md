# Installation and updates

## Ubuntu 26.04 amd64

Use Ubuntu 26.04 amd64. Download the DEB and SHA256SUMS from the same [GitHub release](https://github.com/ashutosh-tanguria/prism-workspace/releases/tag/v0.1.1-experimental.2). Close PRISM and back up your documents, linked files and local workspace (normally ~/.local/share/prism). From the download directory run

```sh
sha256sum --check --ignore-missing SHA256SUMS
sudo apt install ./prism_0.1.1_amd64.deb qpdf poppler-utils
```

Proceed only if the DEB reports OK. The same command upgrades the older prism package. For Office previews and English OCR install the optional tools with `sudo apt install libreoffice bubblewrap tesseract-ocr tesseract-ocr-eng`. If isolation is unavailable, Office preview may fail. Leave system sandbox protections enabled.

Launch PRISM from Applications or run `/usr/bin/prism`. Check `/usr/bin/prism --version` for 0.1.1. A previous user installation in ~/.local/bin or a custom desktop shortcut can take precedence. Check its path with `command -v prism`.

To remove the system package use `sudo apt remove prism`. Keep your data directory and original files. An older build may not understand newer projects.

## Android

No public APK is supplied. See the [distribution review](ANDROID.md). Local testers should back up their files and install only a matching signed update over the existing app. A signature mismatch is a reason to stop. Uninstalling or clearing storage can erase private data.

## Additional platforms

Use the [distribution release](https://github.com/ashutosh-tanguria/prism-workspace/releases/tag/v0.1.1-experimental.2). Download the package and SHA256SUMS together. Check the exact filename and digest before installing. These are direct downloads without a package repository or automatic updates.

| Platform | Install from the download directory | Remove |
|---|---|---|
| Fedora 43 x86_64 | `sudo dnf install ./prism-workspace-0.1.1-1.fc43.x86_64.rpm` | `sudo dnf remove prism-workspace` |
| Arch Linux x86_64 | Run `sudo pacman -U ./prism-workspace-bin-0.1.1-1-x86_64.pkg.tar.zst` or review the [PKGBUILD](../packaging/arch/PKGBUILD) in an empty directory, then run `makepkg -si` as a normal user with base-devel installed | `sudo pacman -R prism-workspace-bin` |
| Windows x64 | Extract the complete preview ZIP and run PRISM.exe. Check the ZIP with `Get-FileHash .\PRISM-Windows-x64-preview.zip -Algorithm SHA256` in PowerShell | Close the viewer and remove the extracted folder |

Linux packages reuse the pinned 0.1.1 executable and notices. The minimum declared versions are glibc 2.42 and GTK 4.14. GtkSourceView 5, Poppler GLib ABI 8, libarchive ABI 13, OpenSSL 3, json-c ABI 5 and the other dependencies in the package metadata must also resolve. Install qpdf and Poppler utilities for PDF tools. A newer library version alone does not guarantee ABI compatibility. Do not replace system libraries to force installation.

The [RPM spec](../packaging/fedora/prism-workspace.spec) and Arch recipe verify the original DEB hash before extraction. The [container workflow](../.github/workflows/packages.yml) checks installed files, dynamic linkage, desktop entries, MIME cache, icons and a brief GTK launch with Xvfb. This does not test physical desktops, optional codecs or upgrades. The Windows workflow tests the viewer on Windows Server 2022. Interactive Windows 11 testing is pending.

Debian has no qualified binary yet. No AppImage is provided because a compatible base runtime, GTK resources, library redistribution and cross-host startup have not been validated. See [source build instructions](../CONTRIBUTING.md).
