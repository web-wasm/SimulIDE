# SimulIDE 

Electronic Circuit Simulator

**SimulIDE is a simple real time electronic circuit simulator**, intended for hobbyist or students to learn and experiment with analog and digital electronic circuits and microcontrollers.
It supports PIC, AVR, Arduino and other MCUs and MPUs.

**Simplicity, speed and ease of use** are the key features of this simulator.
You can create, simulate and interact with your circuits within minutes, just drag components from the list, drop into the circuit, connect them and push the “power button” to see how it works.

Simulation speed is one of the most relevant characteristics of this simulator.
It has been deeply optimized to achieve excellent speeds and low cpu usage.

SimulIDE also features a code Editor and Debugger for Arduino, GcBasic, PIC asm, AVR asm and others. It is possible to write, compile and do basic debugging with breakpoints, watch registers and global variables.

## Notice & License

This is a modified version of [SimulIDE](https://github.com/Arcachofo/SimulIDE-dev), modified by for web assembly port.

- **License:** AGPL-3.0 (see `COPYING` and `copyright.txt`).


## Containerized dev environment (recommended)

You do **not** need to install Qt, emscripten, or binutils on your host if you use a containerized WASM build toolchain. A Docker image baking emsdk, the prebuilt Qt for WebAssembly (`wasm_multithread`, which ships `-pthread` + `ASYNCIFY` — fetched via `aqtinstall`, the same component the Qt online installer provides), and the AVR binutils can bind-mount the SimulIDE source and run the build inside the container.

The WASM build compiles the static WebAssembly artifacts that can be served by any HTTP server (see *Run in a browser* below for local serving with `scripts/localwasmserve.py`). Typical workflow:

```
# Build the toolchain image once from your Dockerfile (installs Qt-for-wasm + emsdk + binutils).
# Compile SimulIDE → build_XX/executables/SimulIDE_2.0.0-i1/ (then the container exits).
```

The build output lands on the host under `build_XX/executables/` and can be served directly as static files. See the manual WebAssembly build sections below for exact toolchain versions and build options.

### Active development with Qt Creator (Docker device)

Qt Creator has no thin-client/server split like VS Code, but it can run the
containerised toolchain via a **Docker device** while the IDE stays native on
your host — the equivalent of a VS Code dev container. Install only Qt Creator on
the host (no SDK/emsdk/compiler needed); a custom `simulide-dev` Docker image
(built from a Dockerfile with emsdk, Qt for WebAssembly, and AVR binutils) backs
the IDE kit.

## Building SimulIDE:

Build dependencies:

 - Qt5 dev packages
 - Qt5Core
 - Qt5Gui
 - Qt5Xml
 - Qt5Widgets
 - Qt5Concurrent
 - Qt5svg dev
 - Qt5 Multimedia dev
 - Qt5 Serialport dev
 - Qt5 qmake

 
Once installed go to build_XX folder, then:

```
$ qmake
$ make
```

In folder build_XX/executables/SimulIDE_x.x.x you will find executable and all files needed to run SimulIDE.



## Running SimulIDE:

Run time dependencies:

 - Qt5Core
 - Qt5Gui
 - Qt5Xml
 - Qt5svg
 - Qt5Widgets
 - Qt5Concurrent
 - Qt5 Multimedia
 - Qt5 Multimedia Plugins
 - Qt5 Serialport


No need for installation, place SimulIDE folder wherever you want and run the executable.


## Building SimulIDE for WebAssembly (Qt 5.15.2 + emscripten)

SimulIDE can be built as a WebAssembly application that runs in the browser.
This requires a custom-built Qt 5.15.2 toolchain configured for the
`wasm-emscripten` platform with ASYNCIFY enabled. The patch
`qt5.15.2-wasm-asyncify.patch` (in the project root) applies the Qt source
fixes required for the WASM build to run reliably (nested event loops,
runtime exit, async IndexedDB callbacks).

### Prerequisites

- Python 3 (for the dev server)
- OS-specific Qt 5 build dependencies — install per your platform
  (Windows / Linux / macOS) following:
  https://wiki.qt.io/Building_Qt_5_from_Git

### Install emsdk (1.39.8 for Qt 5.15.2)

Qt 5.15.2 targets emscripten 1.39.8. Install and activate it via the
official emsdk:

```
# Install 1.39.8 emsdk for qt5.15.2
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk

./emsdk install 1.39.8
# to install latest version: ./emsdk install latest

./emsdk activate 1.39.8
# to activate latest version: ./emsdk activate latest
```

The `emsdk` directory you cloned here is what `<path-to-emsdk>` refers
to in the *Set up the build environment* section
(`source <path-to-emsdk>/emsdk_env.sh`).

### Get the Qt 5.15.2 source

```
git clone git://code.qt.io/qt/qt5.git
cd qt5
git checkout v5.15.2
./init-repository
```

### Apply the WASM/ASYNCIFY patch

The patch lives in the SimulIDE project root and targets `qtbase/`:

```
cd qtbase
git apply <path-to-simulide>/qt5.15.2-wasm-asyncify.patch
# or, outside git:
patch -p1 < <path-to-simulide>/qt5.15.2-wasm-asyncify.patch
cd ..
```

The patch covers six files under `qtbase/` (qmake.conf, two compile fixes,
the event-loop / dispatcher / settings WASM fixes). See the header inside
the patch file for the full description.

### Set up the build environment

Before configuring Qt, load the emsdk environment and export the
toolchain variables expected by `configure`:

```
# Load emsdk environment variables
source <path-to-emsdk>/emsdk_env.sh
export CXX=em++
export CC=emcc
export EM_CONFIG=$EMSDK/.emscripten
export EM_CACHE=$EMSDK/upstream/emscripten/cache
export PKG_CONFIG_PATH=$EMSDK/upstream/emscripten/system/lib/pkgconfig
export CXXFLAGS="--sysroot=$EMSDK/upstream/emscripten/cache/sysroot -O2 -std=c++17 -pthread"
export CFLAGS="--sysroot=$EMSDK/upstream/emscripten/cache/sysroot -O2 -pthread"
export NODE_JS=$EMSDK_NODE
export LLVM_ROOT=$EMSDK/upstream/emscripten
export BINARYEN_ROOT=$EMSDK/upstream
export EMCC_CFLAGS="-s USE_PTHREADS=1 -s WASM_MEM_MAX=512MB -s ALLOW_MEMORY_GROWTH=1"
export EMCC_CXXFLAGS="-s USE_PTHREADS=1 -s WASM_MEM_MAX=512MB -s ALLOW_MEMORY_GROWTH=1"
```

These need to be active in any shell that runs `configure`, `gmake`, or
the WASM-targeting `qmake` later.

### Configure and build Qt for WASM

From the top-level `qt5/` directory:

```
./configure -xplatform wasm-emscripten \
            -device-option EMSCRIPTEN_ASYNCIFY=1 \
            -nomake tests -nomake examples \
            -opensource -confirm-license \
            -prefix $HOME/qtinstall
gmake -j$(nproc)
gmake install
```

After this, the toolchain is installed at `$HOME/qtinstall` and
`$HOME/qtinstall/bin/qmake` is the WASM-targeting qmake.

### Fetch component sets (WASM only)

The dev tree no longer ships MCU / component data inline; the running
desktop app downloads it on demand from
`https://simulide.com/p/direct_downloads/components/`. A WASM build
can't make that fetch reliably from the browser (CORS / origin
restrictions), so the catalog and per-set zip archives must be
**bundled into the WASM data preload** at build time.

A helper script does this for you. Run it from the project root **before
building**:

```
# Download zips only — user clicks "Install" once per set in-app to expand them.
./scripts/fetch-components.sh

# Or, recommended for WASM: download AND extract each set in place,
# so every component is available immediately on first page load
# (no in-app Install step, no repeat after browser refresh).
./scripts/fetch-components.sh --extract
```

`fetch-components.sh` writes into `resources/data/components/`, which is
preloaded into the WASM virtual filesystem at `/data/components/`. The
runtime `Installer` is forced offline on WASM and reads exclusively
from that bundled directory; with `--extract`, it auto-detects the
expanded folders and treats each set as already installed.

Re-run the script whenever the upstream catalog changes (e.g. a new MCU
set is added) to keep the bundle in sync, then rebuild SimulIDE.

### Build SimulIDE for WASM

With the same environment from the *Set up the build environment*
section still active, put the installed Qt's `bin/` directory on
`PATH` so the WASM-targeting `qmake` is picked up without a full path:

Resetup environment from *Set up the build environment* step in case of new session

```
# Export path
export PATH=$HOME/qtinstall/bin:$PATH
```

```
# warm cache once
rm -rf "$EMSDK/upstream/emscripten/cache"
../scripts/warm-emcc-cache.sh
```

(Adjust the path if you used a different `-prefix` when configuring Qt.)

Then go into the build directory and run qmake + gmake:

```
cd <path-to-simulide>/build_XX
gmake clean
qmake -spec wasm-emscripten CONFIG+="release qtquickcompiler" SimulIDE_Build.pro
gmake -j$(nproc)
```

This produces the WASM artifacts in `build_XX/executables/simulIDE_XXX/`:

- `simulide.html`
- `simulide.js`
- `simulide.wasm`
- `simulide.data` (the bundled file system)
- `qtloader.js`

For a debug build replace `release` with `debug`:

```
qmake -spec wasm-emscripten CONFIG+="debug qtquickcompiler" SimulIDE_Build.pro
```

### Run in a browser

WASM cannot be loaded via `file://` — it must be served over HTTP. The
project ships a small Python server (`localwasmserve.py`) configured with the
correct MIME types and CORS headers. copy that script from scripts root folder 
to `build_XX/executables/simulIDE_XXX/` and from that run :

```
python3 localwasmserve.py
```

Then open the URL printed by the server (typically
`http://localhost:8000/simulide.html`) in a recent browser
(Chromium / Firefox).

### Rebuilding only SimulIDE

After the first successful build you only need to repeat the
*Build SimulIDE for WASM* section to pick up SimulIDE source changes.
You only need to rebuild Qt itself if you change the patch or update
the Qt source tree.

### Cleaning the Qt source tree before a fresh rebuild

If you want to rebuild Qt from a clean slate (for example, after pulling
new changes or re-applying the patch), run from the `qt5/` root:

```
# Deep clean: wipe all build artifacts in every submodule and the top tree
git submodule foreach --recursive "git clean -dfx" && git clean -dfx
```

Then re-apply the patch (*Apply the WASM/ASYNCIFY patch* section) and
continue from *Set up the build environment*.

## Building SimulIDE for WebAssembly (Qt 6.11.1 + emscripten)

> For most work, prefer the **Containerized dev environment** section above —
> it automates everything below. The manual host steps here are kept as a
> reference and for understanding what the container does.

SimulIDE can be built as a WebAssembly application that runs in the browser.
This requires a custom-built Qt 6.11.1 toolchain configured for the
`wasm-emscripten` platform with ASYNCIFY enabled.

### Prerequisites

- Python 3 (for the dev server)
- Prebuilt **Qt for WebAssembly** 6.11.1 (`wasm_multithread`). On a host, install
  it via the Qt online installer's "Qt for WebAssembly" component. The container
  fetches the same archives non-interactively with `aqtinstall` (no GUI, no Qt
  account); note that in current Qt, wasm lives under host `all_os`, target
  `wasm` — not `linux desktop`:

  ```
  aqt install-qt all_os wasm 6.11.1 wasm_multithread -m qtmultimedia --autodesktop
  ```

  `--autodesktop` also installs the matching `gcc_64` host Qt (host tools the
  wasm build needs). `qtsvg` is included in the base archives. There is no
  Qt-from-source build.

### Install emsdk (4.0.7 for Qt 6.11.1)

Qt 6.11.1 targets emscripten 4.0.7. Install and activate it via the
official emsdk:

```
# Install 4.0.7 emsdk for qt6.11.1
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk

./emsdk install 4.0.7
# to install latest version: ./emsdk install latest

./emsdk activate 4.0.7
# to activate latest version: ./emsdk activate latest
```

The `emsdk` directory you cloned here is what `<path-to-emsdk>` refers
to in the *Set up the build environment* section
(`source <path-to-emsdk>/emsdk_env.sh`).

### Get the Qt 6.11.1 source

```
git clone git://code.qt.io/qt/qt5.git qt6
cd qt6
git checkout v6.11.1
./init-repository
```
### Set up the build environment

Before configuring Qt, load the emsdk environment and export the
toolchain variables expected by `configure`:

```
# Load emsdk environment variables
source <path-to-emsdk>/emsdk_env.sh
```

These need to be active in any shell that runs `configure`, `cmake`.

### Configure and build Qt for WASM

From the top-level `qt6/` directory:

```

./configure -xplatform wasm-emscripten -feature-thread \
            -qt-host-path /home/ewings/Qt/6.11.1/gcc_64 \
            -nomake tests -nomake examples \
            -opensource -confirm-license \
            -prefix $HOME/qt6install \
            -submodules qtbase,qtsvg,qtmultimedia \
            -- -DQT_QMAKE_DEVICE_OPTIONS=QT_EMSCRIPTEN_ASYNCIFY=1

cmake --build . --parallel 10
cmake --install .
```

After this, the toolchain is installed at `$HOME/qt6install` and
`$HOME/qt6install/bin/qt-cmake` is the WASM-targeting qmake.

### Cleaning the Qt source tree before a fresh rebuild

If you want to rebuild Qt from a clean slate (for example, after pulling
new changes or re-applying the patch), run from the `qt6/` root:

```
# Deep clean: wipe all build artifacts in every submodule and the top tree
git submodule foreach --recursive "git clean -dfx" && git clean -dfx
```

Now follow same step for building from *Build SimulIDE for WASM* section.
just make sure you will use qt6install path instead of qtinstall for qt6.


## Building binutils of avr for wasm

`libbfd` / `libopcodes` / `libiberty`, cross-built to wasm. They are what the
in-process AVR debugger (`SIM_HAS_LIBBFD`) uses to disassemble and to read DWARF
out of an ELF.

### Just run the script

```
cd <workspace>/utils/binutils-avr
./build-avr-binutils-wasm.sh
```

It downloads the source, applies the patches described below, configures, builds
and verifies the result. `SimulIDE.pri` already defaults to the paths it
produces, so nothing else needs configuring:

```
BINUTILS_AVR_BUILD = utils/binutils-avr/build
BINUTILS_AVR_SRC   = utils/binutils-avr/binutils-2.46.0
```

Both stay overridable through the environment variables of those names (the dev
container sets them).

**binutils must be built with the SAME emsdk the app is linked against** —
objects from a different emsdk version will not link. Rebuild after changing
emsdk. The script uses your emsdk (`EMSDK`, else `~/emsdk`, `/opt/emsdk`) and
warns if it is not the 4.0.7 that Qt 6.11 expects.

The last line it prints is the one to read: it confirms `libbfd.a` carries the
`atomics+` target feature, without which the archives cannot enter a `-pthread`
link.

### What it does, and the two traps

Should you need to do it by hand, these are the steps — and the two places where
the obvious version is wrong.

**1. Get the source**

```
wget https://ftp.gnu.org/gnu/binutils/binutils-2.46.0.tar.zst
tar -I zstd -xf binutils-2.46.0.tar.zst
```

**2. Stub the host-libc replacements in `libiberty/` (and `gas/`)**

libiberty ships its own versions of libc functions for hosts that lack them.
Under emscripten those duplicate the ones in emscripten's libc and the link
fails, so each is replaced with an empty translation unit:

```
cd <path-to-binutils-2.46.0>/libiberty

for f in \
    strstr.c strchr.c strrchr.c strdup.c strndup.c \
    strncmp.c strncasecmp.c strcasecmp.c \
    strerror.c strsignal.c strtol.c strtoul.c strtoll.c strtoull.c \
    memcmp.c memcpy.c memmove.c memset.c memchr.c mempcpy.c \
    bcmp.c bcopy.c bzero.c \
    index.c rindex.c getcwd.c getpagesize.c \
    atexit.c setenv.c putenv.c \
    snprintf.c vsnprintf.c asprintf.c vasprintf.c \
    sigsetmask.c waitpid.c \
    pex-unix.c pex-common.c pex-one.c
do
    [ -f "$f" ] || continue
    [ -f "$f.orig" ] || cp "$f" "$f.orig"
    echo "/* stubbed for wasm build — provided by emscripten libc */" > "$f"
done
```

> **TRAP 1 — do NOT add `messages.c` to that list for `gas/`.**
> An earlier version of these instructions did. `gas/messages.c` is not a libc
> replacement: it defines gas's own diagnostics (`as_warn`, `as_bad`,
> `as_fatal`, `as_abort`, `signal_init`). Stubbing it makes linking `as-new`
> fail with exactly those undefined symbols, at the very end of a long build.

The same loop can be run in `gas/` (minus `messages.c`) if you want the
assembler; SimulIDE does not need it.

**3. Configure**

Load the emsdk environment first (see *Set up the build environment*), then:

```
cd <workspace>/utils/binutils-avr && mkdir -p build && cd build

emconfigure ../binutils-2.46.0/configure \
    --target=avr \
    --host=wasm32-unknown-emscripten \
    --prefix="$PWD/binutils-install" \
    --disable-shared --enable-static --disable-werror --disable-nls \
    --disable-gdb --disable-sim --disable-readline --disable-libdecnumber \
    --without-mpfr --without-mpc --without-gmp \
    --without-zstd --without-zlib --without-isl --disable-plugins \
    CFLAGS="-O2 -fno-exceptions -pthread -D_GNU_SOURCE \
            -include limits.h -include unistd.h -include fcntl.h \
            -include string.h -include stdint.h -include sys/wait.h \
            -Wno-error=implicit-function-declaration \
            -Wno-error=int-conversion" \
    CXXFLAGS="-O2 -fno-exceptions -pthread -D_GNU_SOURCE" \
    LDFLAGS="-pthread"
```

`-pthread` is not optional: the app links `-pthread` against Qt
`wasm_multithread`, so these objects must carry the `atomics` target feature or
`wasm-ld` rejects them.

**4. Build**

```
emmake make all-bfd all-opcodes all-libiberty
```

> **TRAP 2 — do NOT add `all-binutils`.**
> An earlier version of these instructions did. The generated Makefile has
> `all-binutils: maybe-all-gas`, so it drags in gas — which cannot link (see
> trap 1) — and everything else it builds (objdump, readelf, …) goes unused.
> SimulIDE links only the three libraries above.

Verify what you actually consume, rather than trusting make's exit status:

```
ls build/bfd/.libs/libbfd.a build/opcodes/.libs/libopcodes.a build/libiberty/libiberty.a
strings -n6 build/bfd/.libs/libbfd.a | grep -m1 '^atomics'      # must print atomics+
```
