#!/bin/bash
set -euo pipefail
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
prism=$(realpath "$1")
cd "$tmp"
"$prism" convert pdf-create first.pdf '1|A4' 'PRISM DOCUMENT Alpha café π'
"$prism" convert pdf-create second.pdf '1|Letter' 'SECOND DOCUMENT Bravo'
pdftotext first.pdf - | grep -F 'café π'
"$prism" convert merge both.pdf first.pdf second.pdf
"$prism" convert searchable-pdf found.pdf both.pdf
qpdf --check found.pdf
test "$(qpdf --show-npages found.pdf)" = 2
pdftotext -f 1 -l 1 found.pdf - | grep Alpha
pdftotext -f 2 -l 2 found.pdf - | grep Bravo
"$prism" convert ocr found.txt both.pdf
grep Alpha found.txt
grep Bravo found.txt
for spec in '0|A4' '1|NaNx200' '1|72x72'; do
    if "$prism" convert pdf-create invalid.pdf "$spec" 'This paragraph must never be truncated when it is too long for a tiny page.'; then exit 1; fi
    test ! -e invalid.pdf
done
if "$prism" convert searchable-pdf missing.pdf both.pdf eng+missing_model; then exit 1; fi
test ! -e missing.pdf
"$prism" convert rotate turned.pdf both.pdf 2
"$prism" convert pdf-resize small.pdf turned.pdf 300x400
qpdf --check small.pdf
pdftotext -f 1 -l 1 small.pdf - | grep Alpha
pdftotext -f 2 -l 2 small.pdf - | grep Bravo
pdfinfo -f 1 -l 2 small.pdf | grep -E 'size:|rot:'
