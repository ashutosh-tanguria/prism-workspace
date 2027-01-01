Name: prism-workspace
Version: 0.1.1
Release: 1%{?dist}
Summary: Local PDF reader and GTK workspace (experimental)
License: GPL-3.0-or-later
URL: https://github.com/ashutosh-tanguria/prism-workspace
Source0: %{url}/releases/download/v%{version}-experimental/prism_%{version}_amd64.deb
ExclusiveArch: x86_64
BuildRequires: binutils, tar, xz, desktop-file-utils
Requires: glibc >= 2.42
Requires: gtk4 >= 4.14
Requires: gtksourceview5, poppler-utils, qpdf, shared-mime-info, hicolor-icon-theme
Requires: python3, python3-gobject, libsecret, qrencode-libs, zenity, openssl
Recommends: bubblewrap
%global debug_package %{nil}
%global __strip /usr/bin/true

%description
Experimental PRISM desktop workspace. Repackages the pinned Linux executable
and dependency notices. Requires a compatible system GTK and Poppler runtime.

%prep
echo 'af5339745ad6dcefc846d075b1781ec301b0a84d1ef00179a4c740135d1c4d4b  %{SOURCE0}' | sha256sum -c -

%install
mkdir -p %{buildroot}
ar p %{SOURCE0} data.tar.xz | tar -xJf - -C %{buildroot} ./usr
sed -i '1c#!/usr/bin/python3' %{buildroot}/usr/bin/prism-sync

%check
desktop-file-validate %{buildroot}/usr/share/applications/*.desktop
test -s %{buildroot}/usr/share/doc/prism/cargo-sbom.txt

%files
/usr/bin/prism*
/usr/share/applications/io.prism.*.desktop
/usr/share/icons/hicolor/*/apps/io.prism.Workspace.*
/usr/share/mime/packages/io.prism.Workspace.xml
%license /usr/share/doc/prism
