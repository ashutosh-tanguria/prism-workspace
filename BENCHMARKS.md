# Measurements

Ubuntu 26.04.1, Core i3-1115G4, 7 GiB RAM, Xvfb/X11, GSK Cairo. Pre-Liquid-Glass .dev/prism-before, tests/bench.py with xdotool --all PID and title matching. Six launches per case, process start to mapped window, including first launch. No cache flush or frame-ready claim. Raw .dev/bench-reference.

|Case|Median ms|Max ms|Last RSS / high water KiB|Idle ticks over 2s|
|---|---:|---:|---:|---:|
|Default|280|537|122368 / 128112|0|
|Two-page Orbit PDF|262.5|298|137988 / 138128|0|
|PNG, Markdown, PDF|277.5|418|163872 / 163872|0|

Discard .dev/bench-after and earlier OR-filter results. Current post-Genesis timings unmeasured. Last pre-Genesis Rust loopback 32 MiB per direction took 0.064 s each including polling granularity. No LAN throughput claim. Pocket release evaluation APK 2,144,767 bytes, installed size and runtime unmeasured.
