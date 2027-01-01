# Ubuntu installation and update

Use Ubuntu 26.04 amd64. Download the DEB and SHA256SUMS from the same [GitHub release](https://github.com/ashutosh-tanguria/prism-workspace/releases). Close PRISM and back up your documents, linked files and local workspace (normally ~/.local/share/prism). From the download directory run

```sh
sha256sum --check --ignore-missing SHA256SUMS
sudo apt install ./prism_0.1.1_amd64.deb qpdf poppler-utils
```

Proceed only if the DEB reports OK. The same command upgrades the older prism package. For Office previews and English OCR install the optional tools with `sudo apt install libreoffice bubblewrap tesseract-ocr tesseract-ocr-eng`. If isolation is unavailable, Office preview may fail. Leave system sandbox protections enabled.

Launch PRISM from Applications or run `/usr/bin/prism`. Check `/usr/bin/prism --version` for 0.1.1. A previous user installation in ~/.local/bin or a custom desktop shortcut can take precedence. Check its path with `command -v prism`.

To remove the system package use `sudo apt remove prism`. Keep your data directory and original files. An older build may not understand newer projects.

## Android

No public APK is supplied. Local testers should back up their files and install only a matching signed update over the existing app. A signature mismatch is a reason to stop. Uninstalling or clearing storage can erase private data.
