Netatalk Client AFP helpers cross-compile verification
Date: 22 Dec 2026
VM only. No repo, PC, card, or GitHub touched. Nothing committed, pushed, packaged, installed, or merged.

Source
- Netatalk Client 1.0.0, git tag 1.0.0, commit ce4440959729ddcdd0fb926b650ea7bda45a907f
- Source URL: https://github.com/Netatalk/netatalk-client.git (clone --depth 1 --branch 1.0.0)
- Licence: GPLv2, COPYING copied from source root.
- Source tree: ~/workspace/wingmanqol-helpers-prebuilt/afp-src/netatalk-client
- Build tree: ~/workspace/wingmanqol-helpers-prebuilt/afp-build
- Cross file: ~/workspace/wingmanqol-helpers-prebuilt/afp-cross.ini

Toolchain and build commands
- zig 0.17.1 at ~/workspace/tools/zig-x86_64-linux-0.17.1/zig
- Compiler wrapper afp-tools/aarch64-cc: zig cc -target aarch64-linux-gnu.2.31
- meson 1.13.0, ninja 1.13.2, venv at ~/workspace/wingmanqol-helpers-prebuilt/venv
- PKG_CONFIG_LIBDIR=afp-sysroot/usr/lib/aarch64-linux-gnu/pkgconfig:afp-sysroot/usr/share/pkgconfig
- PKG_CONFIG_SYSROOT_DIR=afp-sysroot
- meson setup afp-build afp-src/netatalk-client --cross-file afp-cross.ini -Dbuildtype=release -Denable-fuse=false -Denable-docs=false -Dzeroconf=disabled -Dwerror=false --prefix=/usr/local
- ninja -C afp-build -j2  (130/130 targets, exit 0)
- Meson summary: AFP command line client YES, Encrypted UAMs YES, AFP FUSE client NO, Zeroconf NO (stub).

Dependencies fetched (Debian bullseye arm64, SHA256 verified against Debian Packages index, extracted to afp-sysroot, .deb files in afp-debs2/)
- libgcrypt20 1.8.7-6, libgcrypt20-dev 1.8.7-6 (pkg-config reports libgcrypt 1.8.8)
- libgpg-error0 1.38-2, libgpg-error-dev 1.38-2
- libreadline-dev 8.1-1 (runtime libreadline8 8.1-1 already in root/)
- libncurses-dev 6.2+20201114-2+deb11u2, libtinfo-dev 6.2+20201114-2+deb11u2
- libbsd-dev 0.11.3-1+deb11u1 (runtime libbsd0 0.11.3-1+deb11u1 already in root/)
- Existing root/ used for runtime libraries: libgmp10, libreadline8, libtinfo6, libbsd0, libc6 2.31.

Build failures encountered and resolved during this run
1. strlcpy undeclared: libbsd not found because libbsd.so dev symlink missing. Fixed by fetching libbsd-dev.
2. gcrypt.h fatal: gpg-error.h not found (multiarch include dir). Fixed by adding -I afp-sysroot/usr/include/aarch64-linux-gnu to cross file c_args.
3. afpcmd link undefined tputs/tgoto: static libreadline.a pulled in. Fixed by adding -ltinfo to cross file c_link_args. Note: readline and libbsd ended up statically linked into afpcmd/libafpclient (no DT_NEEDED entry), which removes those runtime dependencies.

Outputs in this folder
- afpcmd 749,384 bytes sha256 49b111013754d8c131747741b733083524d3d33fb9e95e285076ddf2e1c96f43
- afpsld 199,704 bytes sha256 fcd807a26578c1aab4061ebc8cf8dba0e3250a50d657c004c8e258bcd7c84053
- libafpclient.so.1.0.0 897,912 bytes sha256 1c06dcce0dc015ac50b4d92d0efef192a94bc80f1605fb7637dae917b38dff5a (symlinks libafpclient.so.1, libafpclient.so)
- libafpsl.so.1.0.0 328,664 bytes sha256 114ff0846f89c8529b81d19a0d68b139a578cf3ee563fc6977f7dbf21032074e (symlinks libafpsl.so.1, libafpsl.so)
- COPYING 18,011 bytes sha256 e6d6a009505e345fe949e1310334fcb0747f28dae2856759de102ab66b722cb4
- runtime-deps/libgcrypt.so.20 785,432 bytes, runtime-deps/libgpg-error.so.0 141,296 bytes (Debian bullseye arm64, stripped)
- Outputs are not stripped (debug_info present). Strip at packaging time if wanted.

Verification (file / readelf)
- afpcmd: ELF 64-bit LSB executable, ARM aarch64, dynamically linked, interpreter /lib/ld-linux-aarch64.so.1. DT_NEEDED: libafpsl.so.1, libafpclient.so.1, libc.so.6, ld-linux-aarch64.so.1. RUNPATH $ORIGIN/../daemon:$ORIGIN/../lib (build-tree layout; packaging must set library path, e.g. LD_LIBRARY_PATH to WingmanQOL/bin, or rebuild with install rpath).
- afpsld: ELF 64-bit LSB executable, ARM aarch64, interpreter /lib/ld-linux-aarch64.so.1. DT_NEEDED: libafpclient.so.1, libc.so.6, libpthread.so.0. RUNPATH $ORIGIN/../lib.
- libafpclient.so.1.0.0: ELF aarch64 shared object, SONAME libafpclient.so.1. DT_NEEDED: libgcrypt.so.20, libc.so.6, libpthread.so.0.
- libafpsl.so.1.0.0: ELF aarch64 shared object, SONAME libafpsl.so.1. DT_NEEDED: libafpclient.so.1, libc.so.6. RUNPATH $ORIGIN/../lib.
- runtime-deps/libgcrypt.so.20: aarch64, SONAME libgcrypt.so.20, DT_NEEDED libgpg-error.so.0, libc.so.6.
- runtime-deps/libgpg-error.so.0: aarch64, SONAME libgpg-error.so.0, DT_NEEDED libc.so.6.

Known packaging issues, stated plainly
1. BINDIR compiled in as /usr/local/bin (meson --prefix=/usr/local). libafpsl start_afpsld() execs BINDIR/afpsld with no fallback (daemon/stateless.c:344). On card, afpcmd will fail to spawn afpsld unless afpsld exists at /usr/local/bin/afpsld, or build is redone with --prefix set to the exact card WingmanQOL folder and --bindir=bin, or source is patched to try executable directory / PATH. This must be decided before packaging; current binaries are build-verified only, not card-ready for daemon spawn.
2. RUNPATH points at build-tree relative layout ($ORIGIN/../daemon, $ORIGIN/../lib), not a flat WingmanQOL/bin layout. Packaging must either keep bin/lib layout matching RUNPATH, set LD_LIBRARY_PATH in subprocess environment, or rebuild/patchelf rpath to $ORIGIN.
3. Not run on MPC Sample hardware. No AFP server list/download test done. glibc target 2.31 matches WingmanQOL aarch64 target; actual MPC loader/libc presence unproven in this run.
4. Zeroconf discovery disabled (stub). afpcmd --browse discovery will not find services; direct afp:// URL use unaffected.
5. FUSE client not built (enable-fuse=false), by design for helper use.

WingmanQOL patch after first build (22 Dec 2026)
- daemon/stateless.c start_afpsld(): try afpsld beside running executable (/proc/self/exe directory) first, then compiled BINDIR fallback. Rebuilt ninja exit 0.
- libafpsl.so.1.0.0 new size 329,304 bytes sha256 a3420770b83629370295457d7142dac6f924bcca9d947ab99d6f537b2e34f601
- RUNPATH still build-tree layout; packaging must set LD_LIBRARY_PATH to WingmanQOL/bin/lib or matching layout. Antigravity wires subprocess environment.
