# JBIG-KIT 2.1

The four files `jbig.c`, `jbig.h`, `jbig_ar.c` and `jbig_ar.h` are unchanged from the [Debian foo2zjs 20200505dfsg0 source archive](https://deb.debian.org/debian/pool/main/f/foo2zjs/foo2zjs_20200505dfsg0.orig.tar.xz). The original notices credit Markus Kuhn. The library is distributed under GPL-2.0-or-later. See [COPYING](COPYING).

The project includes `jbig_ar.c` directly in `../band.c` for the fixed two-line template. Do not separately compile the arithmetic coder. The general encoder in `jbig.c` is used as a test reference only. The decoder is unused. See the [firmware licensing notes](../../LICENSING.md).
