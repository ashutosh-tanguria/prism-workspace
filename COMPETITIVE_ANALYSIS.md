# Evidence and decisions

Source samples pinned below. License column uses GitHub repository license detection or the indicated manifest, not a clearance of vendored assets. No competing application code copied. Performance and defects unknown unless specified. Trade-offs are PRISM engineering judgments. No comparative speed claims.

|Project and sampled source|Module and verified design strength|Trade-off / decision|License signal|
|---|---|---|---|
|[Artefact](https://github.com/ArtefactApp/Artefact/blob/da4a92942/engine/Cargo.toml)|Rust engine separates annotation and rendering, includes deckcraft and vendored Word engine. Android manifest omits Internet.|Reference picker-first access. Full engine and font audit required before reuse.|Engine MIT OR Apache-2.0|
|[Gander](https://github.com/mokshablr/gander/blob/f795c0117/app/src/main/AndroidManifest.xml)|Multiple isolated services. PdfRenderClient handles service lifecycle. No Internet grant in sampled manifest.|Adapt isolation design. Its advertised ~6 MB is not measured here. Pocket needs network permission.|MIT|
|[Nautilus](https://github.com/GNOME/nautilus/blob/f2185349f/src/nautilus-thumbnails.c)|Hash queue, thumbnail thread cap based on CPUs.|Adapt bounded work, measure duplicate renders separately.|GPL-3.0|
|[Sushi](https://github.com/GNOME/sushi/blob/7bad3e5ec/src/viewers/pdf.js)|Schedules a Papers load job.|Reference asynchronous previews, prefer isolated Poppler worker.|Unresolved|
|[Loupe](https://github.com/GNOME/loupe/blob/f5339b276/src/widgets/image.rs)|Separate rendering and drag thumbnails.|Reference smaller drag representations.|GPL-3.0|
|[Yazi](https://github.com/sxyazi/yazi/blob/adeca3459/yazi-core/src/tab/mod.rs)|Separates selection, history and preview locks.|Reference keyboard workflows only.|MIT|
|[Okular](https://github.com/KDE/okular/blob/f69df8cd9/core/document.cpp)|Undo commands and search state in document core.|Reference, Qt integration cost in GTK.|Unresolved per file|
|[PDF Arranger](https://github.com/pdfarranger/pdfarranger/blob/c651b7c0d/pdfarranger/core.py)|Poppler renderer and page model.|Reference visual page workflow, avoid Python runtime.|GPL-3.0|
|[QPDF](https://github.com/qpdf/qpdf/blob/f09fc6833/libqpdf/QPDFJob.cc)|Page ranges and page label handling.|Adopt CLI, guard empty outputs observed locally.|Apache-2.0|
|[Rnote](https://github.com/flxzt/rnote/blob/cc487bb38/crates/rnote-engine/src/store/mod.rs)|Render components separate from history deque.|Adapt bounded history. Avoid copying raster previews.|GPL-3.0|
|[JSON Canvas](https://jsoncanvas.org/spec/1.0/)|Spec defines file and text nodes and ordered stacking.|Adapt coordinates and IDs, isolate ink extension.|Spec only|
|[LocalSend](https://github.com/localsend/protocol/tree/62bd3406e)|Protocol documentation covers multicast fallback and TLS certificate fingerprints.|Reference. Require out-of-band pin before sharing.|No license inferred|
|[Iroh](https://github.com/n0-computer/iroh/blob/8c8b4be4f/iroh/src/endpoint.rs)|Configurable relay transport on endpoint.|Defer until Android binding, size and infrastructure review. Direct TLS fits LAN.|Apache-2.0 signal|
|[Syncthing](https://github.com/syncthing/syncthing/blob/522e01711/lib/protocol/bep_fileinfo.go)|Explicit block sizes in file metadata.|Reference for future resume. Whole-file transfer simpler initially.|MPL-2.0|

Remaining comparative work includes alternative Office fidelity, larger file-manager, media, sync and drawing surveys, dependency and advisory audits, mobile rendering benchmarks and physical accessibility tests.

## Genesis decisions
- [LibreOffice Writer flow frames](https://github.com/LibreOffice/core/blob/master/sw/source/core/layout/flowfrm.cxx) (MPL-2.0 file header) and [Scribus text frames](https://github.com/scribusproject/scribus/blob/master/scribus/pageitem_textframe.cpp) (mixed historical GPL notices) separate frame layout from text content. Reference only. Avoid claiming their page fidelity.
- [Pango Layout](https://docs.gtk.org/Pango/class.Layout.html) documents paragraph layout and line measurement. [Cairo PDF](https://www.cairographics.org/manual/cairo-PDF-Surfaces.html) supports page sizing and streaming. Adopt installed libraries for the same typographic layout on screen and in export.
- [IronCalc](https://github.com/ironcalc/IronCalc) advertises MIT and Apache licensing. Consider after a size and interoperability audit. The initial sheet evaluator has deliberately limited syntax. [pyHanko](https://github.com/py-pdf/pyHanko) would add a Python toolchain and a trust-policy dependency. No cryptographic signing UI until validated. No benchmarks or broad compatibility conclusions from this survey.
