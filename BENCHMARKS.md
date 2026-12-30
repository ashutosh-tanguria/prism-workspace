# Measurements

Ubuntu 26.04.1, Core i3-1115G4, 7 GiB RAM, Xvfb/X11, GSK Cairo. Pre-Liquid-Glass .dev/prism-before, tests/bench.py with xdotool --all PID and title matching. Six launches per case, process start to mapped window, including first launch. No cache flush or frame-ready claim. Raw .dev/bench-reference.

|Case|Median ms|Max ms|Last RSS / high water KiB|Idle ticks over 2s|
|---|---:|---:|---:|---:|
|Default|280|537|122368 / 128112|0|
|Two-page Orbit PDF|262.5|298|137988 / 138128|0|
|PNG, Markdown, PDF|277.5|418|163872 / 163872|0|

Discard .dev/bench-after and earlier OR-filter results. Current post-Genesis timings unmeasured. Last pre-Genesis Rust loopback 32 MiB per direction took 0.064 s each including polling granularity. No LAN throughput claim. Pocket release evaluation APK 2,144,767 bytes, installed size and runtime unmeasured.

## Ascension • 89e0618 application code

Ubuntu 26.04 amd64, same Xvfb/X11 Cairo setup, 2560×1440, isolated XDG profile. Executed the binary extracted from the DEB and checked it against release/prism. tests/bench.py sampled six launches per case, matching both PID and window title. First launch is a proxy only. Filesystem caches were not flushed. Mapping precedes document readiness.

|Case|First ms|Remaining five median ms|All six median ms|Last RSS / high water KiB|Idle ticks in 2 s|
|---|---:|---:|---:|---:|---:|
|Default|458|228|238|123120 / 129008|0|
|Orbit PDF|224|432|411|137668 / 139216|0|
|PNG, Markdown, PDF|201|249|327|164524 / 165812|0|

- Binary 1,095,080 bytes. DEB 440,940 bytes. Control Installed-Size 1,600 KiB including notices. Pocket evaluation APK 2,161,151 bytes. Installed Android footprint unknown.
- Optional tools already on host, direct dpkg Installed-Size only, Poppler utilities 856 KiB, qpdf 251 KiB, bubblewrap 133 KiB. Excludes shared libraries and optional missing engines.
- Orbit page 1 CLI render to fresh PNG, first 233.5 ms, median of next five 224.9 ms, includes worker launch and disk publication.
- tests/index.py on 400 generated Markdown files, 40 matches, first FTS5 query 1.637 ms, next 100 median 0.520 ms excluding GTK and debounce.
- PRISM_TEST_SOURCE=tests/paint.c bash tests/genesis on Xvfb. 1,000 note cards at unit scale, 1280×720 Cairo surface, one warmup then 60 pan paints. Mean 5.232 ms, maximum 7.935 ms. Excludes screen presentation, input events and edges.
- tests/connect.py, 32 MiB per direction on loopback from host approval through both process waits. Rust host send/receive 0.064/0.064 s (~500 MiB/s, coarse Python wait polling). With cached Kotlin JVM peer 0.467/0.516 s (~69/62 MiB/s). No wireless throughput measurement.

## Apex 1 • 2026-12-31

Installed optimized build, Ubuntu amd64, isolated XDG profile, persistent Xvfb (-noreset), X11, Cairo, 1600×1000. Six process launches per case in tests/bench.py. Times measure visible window, not content readiness. The earlier run during Android compilation timed out on mixed files and a resetting display also timed out. These numbers describe the successful persistent-display run only.

|Case|First ms|Median ms|Last RSS / peak KiB|Idle ticks over 2 s|
|---|---:|---:|---:|---:|
|Home|999|293|130656 / 135100|0|
|Two-page PDF|232|288|150164 / 152516|0|
|PNG, Markdown, PDF|267|227|174144 / 176500|0|

Debug worker under concurrent build load, 400 synthetic documents, 40 matches, first FTS query 5.45 ms and warm median 1.246 ms. Android 15 cold activity 841 ms, one sample. These observations do not establish a speedup.
