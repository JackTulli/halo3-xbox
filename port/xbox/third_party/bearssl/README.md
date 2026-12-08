# BearSSL 0.6

The TLS library of the console's HTTPS (port/xbox/src/nx_tls.c: the client of the Live server, live.c, over
https://slopboxlive.com or a server of one's own). Unchanged sources of BearSSL 0.6 (inc/, src/, LICENSE.txt: MIT,
Copyright (c) 2016 Thomas Pornin), from https://bearssl.org/bearssl-0.6.tar.gz (SHA-256
6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14).

Built by port/xbox/build/xbox.cmake (halo3_bearssl) for the Pentium III with nxdk's C library: no AES-NI, SSE2,
RDRAND, /dev/urandom or system clock (the console's clock and entropy are nx_tls.c's), each function in a section of
its own so the link keeps only what nx_tls.c reaches.
