
VERSION = "2.0.0"
RELEASE = "i1"

TEMPLATE = app
TARGET = circuitsim

QT += svg
QT += xml
QT += widgets
QT += network
QT += concurrent
!wasm: QT += serialport

# Compile-time toggle: hide non-essential menu/toolbar actions and the
# Libraries / Files sidebar tabs. Used by the WASM-targeted distribution
# where local file browsing and component-library management aren't
# applicable. To restore the full UI, comment this out (or wrap it in a
# `wasm { ... }` block to make it WASM-only).
DEFINES += HIDE_SOME_ACTIONS
QT += multimedia widgets

SOURCES      = $$files( $$PWD/src/*.cpp, true )
HEADERS      = $$files( $$PWD/src/*.h, true )

wasm {
    SOURCES -= $$files( $$PWD/src/angel/JIT/*.cpp )

    # ASYNCIFY: required for QEventLoop::exec() / QDrag::exec() in WASM.
    # Use two-token "-s ASYNCIFY" — emscripten 1.39.x does not support "-sASYNCIFY=1".
    QMAKE_LFLAGS       += -s ASYNCIFY
    QMAKE_LFLAGS_DEBUG += -Os   # ASYNCIFY emits broken WASM without optimizations.

    # Default ASYNCIFY stack (4096 bytes) overflows on Qt's deep call chains
    # (context menu -> QFileDialog -> QDialog::exec -> processEvents -> emscripten_sleep).
    QMAKE_LFLAGS += -s ASYNCIFY_STACK_SIZE=1048576

    # Embed component data in the WASM package; applicationDirPath() returns "/" on WASM,
    # so CircuitSim looks for "/data".
    QMAKE_LFLAGS += --preload-file $$PWD/resources/data@/data

    # Enable emscripten_fetch (used by Compiler::remoteCompile to bypass
    # QNetworkAccessManager — under Qt 5.15 + ASYNCIFY, QNAM holds the
    # WASM stack suspended and the finished signal never fires even when
    # the HTTP response (200 OK) is already in hand. emscripten_fetch is
    # truly callback-driven and avoids the trap.
    QMAKE_LFLAGS += -s FETCH=1

    # Same-origin JavaScript control bridge (src/wasm/jsbridge.{h,cpp}).
    #
    # The bridge is exposed to JS as plain C functions (extern "C" +
    # EMSCRIPTEN_KEEPALIVE) rather than via embind, because embind's
    # Promise wrapper hangs forever under Qt6's wasm_multithread build
    # (-pthread + -s ASYNCIFY). Direct module exports return values
    # synchronously, matching the bridge's "sync calls" contract.
    #
    # src/wasm/jsbridge_wrapper.js is injected via --pre-js so parent
    # pages keep the same Module.SimulIDEBridge.instance().<method>() API.
    INCLUDEPATH  += $$PWD/src/wasm
    QMAKE_LFLAGS += --pre-js $$PWD/src/wasm/jsbridge_wrapper.js

    # Export malloc/free (used by the JS shim to round-trip strings) and
    # the single bridge dispatcher. New bridge APIs are added as branches
    # in jsbridge.cpp's dispatchCall() — this export list never changes.
    QMAKE_LFLAGS += -s EXPORTED_FUNCTIONS=_main,_malloc,_free,_simulide_call

    # Ask Qt's wasm mkspec (mkspecs/features/wasm/wasm.prf) to add UTF8
    # marshalling helpers + ccall/cwrap on top of its default export set
    # (UTF16ToString, stringToUTF16, JSEvents, specialHTMLTargets, FS,
    # callMain). The JS shim uses these to round-trip strings without
    # needing to know about wasm memory internals. This is the proper
    # extension hook — don't set EXPORTED_RUNTIME_METHODS directly,
    # because Qt's mkspec appends its own flag later on the link line
    # and would override yours.
    QT_WASM_EXTRA_EXPORTED_METHODS = UTF8ToString,stringToUTF8,lengthBytesUTF8,HEAPU8,ccall,cwrap

    # ------------------------------------------------------------------
    #  WASM release optimization & memory tuning (lightweight build)
    # ------------------------------------------------------------------
    # Per-translation-unit compile optimization. Qt's wasm.prf already adds -O2
    # to compile flags when qtConfig(sse2) is set; we make it explicit so the
    # release build is optimized regardless. This level is SAFE.
    QMAKE_CFLAGS_RELEASE   += -O2
    QMAKE_CXXFLAGS_RELEASE += -O2
    QMAKE_LFLAGS_RELEASE   += -O2

    #QMAKE_CFLAGS_RELEASE   += -g0
    #QMAKE_CXXFLAGS_RELEASE += -g0
    #QMAKE_LFLAGS_RELEASE   += -g0

    # !!! DO NOT enable --closure 1. Qt's wasm platform layer is not Closure-safe. !!!
    #
    # First: Closure does NOT touch the .wasm at all -- it only minifies the JS
    # glue. In this build that is 228 KB of JS against a 47.8 MB .wasm, so the
    # absolute best case is ~0.2% off the payload. It is not a wasm size lever.
    #
    # Second: emcc maps "--closure 1" to ADVANCED_OPTIMIZATIONS (there is no
    # gentler setting -- link.py rejects "--closure 2" for wasm outright), which
    # renames every property name not declared in an externs file. Qt writes its
    # JS interop objects with *unquoted* dot access inside EM_ASM bodies that get
    # compiled into the glue, then reads them back from C++ through embind's
    # *runtime string* lookups. Closure renames the write side and cannot see the
    # read side, so the two stop matching. Concretely, in Qt 6.11.0's
    # qtbase/src/corelib/platform/wasm/qwasmsuspendresumecontrol.cpp:
    #
    #     EM_ASM({ Module.qtSuspendResumeControl = ({ resume: null,
    #                                                 asyncifyEnabled: false, ... }); });
    #     ...
    #     val::module_property("qtSuspendResumeControl").set("asyncifyEnabled", ...);
    #
    # Closure renames Module.qtSuspendResumeControl, module_property() looks up
    # the original literal name, gets undefined, and the app dies at startup with
    # "Cannot set properties of undefined (setting 'asyncifyEnabled')".
    #
    # That one is at least loud. The rest of the surface is not: Qt's wasm layer
    # reaches ~162 distinct property names by runtime string across qstdweb,
    # qwasmwindow and qwasmaccessibility. An externs file could pin the names,
    # but every one missed is a SILENT runtime failure in whatever feature owns it
    # (clipboard, drag/drop, file dialogs, accessibility, screen resize) -- found
    # only by exercising that feature by hand. Not worth 0.2%.
    #
    # If you ever revisit this, note that our own JS was already made
    # Closure-safe (quoted property access in src/wasm/jsbridge_wrapper.js,
    # _simulide_emit in jsbridge.cpp, and window.localStorage in circuit.cpp) --
    # it is Qt's code, which we do not control without rebuilding Qt, that blocks it.
    #QMAKE_LFLAGS_RELEASE   += "--closure 1"   # BREAKS Qt startup (see above)

    # WASM SIMD (128-bit). Lets the compiler vectorize hot loops (matrix solve,
    # display/oscope pixel loops). Applied to C++ + link only -- deliberately NOT
    # to QMAKE_CFLAGS, to keep SIMD codegen off the binutils/AVR *C* sources that
    # the whole-module-opt warning below blames for MCU-sim miscompiles. Supported
    # by all current browsers. NOTE: regression-test an MCU circuit (Arduino blink)
    # after enabling -- the link-stage flag is the first suspect if Start hangs.
    QMAKE_CXXFLAGS += -msimd128
    QMAKE_LFLAGS   += -msimd128

    # !!! DO NOT enable link-time -O2 / -Oz / -O3, or -flto. !!!
    # Those make wasm-opt/Binaryen (and LTO) run a *whole-module* optimization
    # pass over the ASYNCIFY-instrumented binary. That pass exposes latent
    # undefined behaviour in the AVR core + binutils (libbfd/libopcodes) and
    # MISCOMPILES the MCU simulation: clicking "Start" on any microcontroller
    # circuit (e.g. an Arduino Uno blink) hangs the tab at 100% CPU forever.
    # Per-TU compile -O2 above is fine; it is specifically the link-line /
    # whole-module optimization that breaks it. Hours were spent finding this —
    # leave these commented. (If you ever want to reclaim .wasm size, the only
    # thing worth trying is link -O1, and ONLY with a full MCU regression test.)
    #QMAKE_LFLAGS_RELEASE   += -O2     # BREAKS MCU sim (see above)
    #QMAKE_CFLAGS_RELEASE   += -flto   # BREAKS MCU sim (see above)
    #QMAKE_CXXFLAGS_RELEASE += -flto   # BREAKS MCU sim (see above)
    #QMAKE_LFLAGS_RELEASE   += -flto   # BREAKS MCU sim (see above)

    # ---- Heap size: sized so TWO instances fit in one browser tab ----------
    #
    # The embed loads two SimulIDE instances in a single tab. Each instance gets
    # its own wasm memory, so the old fixed 1.5GB heap meant 3GB of
    # SharedArrayBuffer per tab: the first instance loaded, the second failed to
    # allocate and showed "Not enough memory to run the simulator".
    #
    # Now: start at 768MB and grow on demand to at most 1GB. What matters for a
    # second instance is COMMITTED memory, and with growth on that is only the
    # initial 768MB until a circuit actually needs more (the maximum is reserved
    # as address space, which is free on 64-bit). Two instances therefore start
    # at ~1.5GB committed instead of 3GB, and a heavy circuit can still reach
    # 1GB instead of dying at a hard ceiling.
    QT_WASM_INITIAL_MEMORY = 768MB
    QT_WASM_MAXIMUM_MEMORY = 1GB

    # Memory growth is ON, and that is a deliberate trade against speed: under
    # -pthread a shared+growable heap costs on every JS<->wasm heap access
    # (Qt's canvas blits included), even when it never grows
    # (WebAssembly/design#1271). It is enabled anyway because the alternative --
    # a fixed heap big enough for the heaviest circuit -- is what stopped the
    # second instance from loading at all, and "slightly slower" beats
    # "doesn't start". Re-check an MCU circuit's frame rate after changing this.
    #
    # To go back to a fixed heap: set this to 0 and raise INITIAL to the size of
    # the heaviest circuit (MAXIMUM is ignored when growth is off).
    #
    # wasm.prf appends -sALLOW_MEMORY_GROWTH to QMAKE_LFLAGS *after* this file, so
    # we can't set it via QMAKE_LFLAGS (it would lose the last-wins race).
    # But emcc gets LIBS *after* LFLAGS on the link line, and honors the LAST -s
    # value -- so putting it here wins deterministically, with no Qt edit and no
    # feature-load-order guesswork.
    LIBS += -s ALLOW_MEMORY_GROWTH=1
}
TRANSLATIONS = $$files( $$PWD/resources/translations/*.ts )
FORMS       += $$files( $$PWD/src/*.ui, true )
RESOURCES    = $$PWD/src/application.qrc

INCLUDEPATH += $$PWD/src \
    $$PWD/src/wasm \
    $$PWD/src/components \
    $$PWD/src/components/active \
    $$PWD/src/components/connectors \
    $$PWD/src/components/graphical \
    $$PWD/src/components/logic \
    $$PWD/src/components/meters \
    $$PWD/src/components/micro \
    $$PWD/src/components/other \
    $$PWD/src/components/other/truthtable \
    $$PWD/src/components/outputs \
    $$PWD/src/components/outputs/displays \
    $$PWD/src/components/outputs/leds \
    $$PWD/src/components/outputs/motors \
    $$PWD/src/components/passive \
    $$PWD/src/components/passive/reactive \
    $$PWD/src/components/passive/resistors \
    $$PWD/src/components/passive/resist_sensors \
    $$PWD/src/components/sources \
    $$PWD/src/components/subcircuits \
    $$PWD/src/components/switches \
    $$PWD/src/gui \
    $$PWD/src/gui/appdialogs \
    $$PWD/src/gui/circuitwidget \
    $$PWD/src/gui/componentlist \
    $$PWD/src/gui/dataplotwidget \
    $$PWD/src/gui/editorwidget \
    $$PWD/src/gui/editorwidget/debuggers \
    $$PWD/src/gui/editorwidget/dialogs \
    $$PWD/src/gui/filebrowser \
    $$PWD/src/gui/memory \
    $$PWD/src/gui/properties \
    $$PWD/src/gui/serial \
    $$PWD/src/gui/testing \
    $$PWD/src/simulator \
    $$PWD/src/simulator/elements \
    $$PWD/src/simulator/elements/active \
    $$PWD/src/simulator/elements/outputs \
    $$PWD/src/simulator/elements/passive \
    $$PWD/src/simulator/spice \
    $$PWD/src/microsim \
    $$PWD/src/microsim/cores \
    $$PWD/src/microsim/cores/avr \
    $$PWD/src/microsim/cores/i51 \
    $$PWD/src/microsim/cores/pic \
    $$PWD/src/microsim/cores/mcs65 \
    $$PWD/src/microsim/cores/z80 \
    $$PWD/src/microsim/cores/scripted \
    $$PWD/src/microsim/cores/qemu \
    $$PWD/src/microsim/cores/qemu/esp32 \
    $$PWD/src/microsim/cores/qemu/stm32 \
    $$PWD/src/microsim/modules \
    $$PWD/src/microsim/modules/memory \
    $$PWD/src/microsim/modules/usart \
    $$PWD/src/microsim/modules/onewire\
    $$PWD/src/microsim/modules/twi \
    $$PWD/src/microsim/modules/tcp\
    $$PWD/src/microsim/modules/spi\
    $$PWD/src/microsim/modules/script\
    $$PWD/src/angel/include \
    $$PWD/src/angel/JIT \
    $$PWD/src/angel/src

QMAKE_CXXFLAGS += -Wno-unused-parameter
#QMAKE_CXXFLAGS += -Wno-deprecated-declarations
QMAKE_CXXFLAGS += -Wno-implicit-fallthrough
QMAKE_CXXFLAGS += -fno-strict-aliasing      #AngelScript
QMAKE_CXXFLAGS += -Wno-cast-function-type   #AngelScript
QMAKE_CXXFLAGS += -Wno-deprecated-copy      #AngelScript
QMAKE_CXXFLAGS += -Wno-invalid-offsetof     #AngelScript
!wasm: QMAKE_CXXFLAGS += -Ofast
QMAKE_CXXFLAGS_DEBUG += -D_GLIBCXX_ASSERTIONS
QMAKE_CXXFLAGS_DEBUG -= -O
QMAKE_CXXFLAGS_DEBUG -= -O1
QMAKE_CXXFLAGS_DEBUG -= -O2
QMAKE_CXXFLAGS_DEBUG -= -O3
QMAKE_CXXFLAGS_DEBUG += -O0

!wasm: LIBS += -lz
wasm {
    # emscripten's zlib port: provides headers at compile time and links zlib.
    QMAKE_CFLAGS    += -s USE_ZLIB=1
    QMAKE_CXXFLAGS  += -s USE_ZLIB=1
    QMAKE_LFLAGS    += -s USE_ZLIB=1
}

wasm {
    # binutils-avr libraries (libbfd/libopcodes/libiberty), cross-built to wasm,
    # used by the in-process AVR debugger (SIM_HAS_LIBBFD).
    #
    # Built by utils/binutils-avr/build-avr-binutils-wasm.sh, which produces
    # exactly the two paths defaulted to below. The location stays overridable
    # through the BINUTILS_AVR_BUILD / BINUTILS_AVR_SRC environment variables,
    # which the dev container's runtime stage sets (see
    # containers/apps/simulide/dev/README.md).
    #
    # NOTE: binutils must be built with the SAME emsdk as the app — objects from
    # another emsdk version will not link. Rebuild after changing emsdk.
    BINUTILS_BUILD = $$(BINUTILS_AVR_BUILD)
    BINUTILS_SRC   = $$(BINUTILS_AVR_SRC)

    isEmpty(BINUTILS_BUILD) {
        BINUTILS_BUILD = $$PWD/../../utils/binutils-avr/build
    }
    isEmpty(BINUTILS_SRC) {
        BINUTILS_SRC   = $$PWD/../../utils/binutils-avr/binutils-2.46.0
    }

    INCLUDEPATH += $$BINUTILS_BUILD/bfd \
                   $$BINUTILS_SRC/include

    LIBS += -L$$BINUTILS_BUILD/opcodes/.libs   -lopcodes \
            -L$$BINUTILS_BUILD/bfd/.libs       -lbfd     \
            -L$$BINUTILS_BUILD/libiberty       -liberty  \
            -lz

    DEFINES += SIM_HAS_LIBBFD
}

# ---------------------------------------------------------------------------
# libngspice — Engine B (frequency domain). Optional: without it the app builds
# and runs exactly as before, and the SPICE analysis entry points report that no
# engine is available.
#
# ngspice is a git submodule of the workspace at utils/ngspice, and its own repo
# carries the builder (emcc/build-ngspice-wasm.sh) that produces this archive.
#
# MUST be the STATIC archive built with -pthread. The prebuilt
# libngspice.so.0.0.15 does NOT work here: it is a fully-linked wasm module
# carrying its own single-threaded libc pieces, so against our -pthread build
# wasm-ld fails with
#   duplicate symbol: __pthread_exit / _emscripten_yield
# Verified with emsdk 4.0.7; see the script header for the full explanation.
NGSPICE_DIR = $$(NGSPICE_WASM_DIR)
isEmpty(NGSPICE_DIR) {
    NGSPICE_DIR = $$PWD/../../utils/ngspice/emcc/build
}
exists( $$NGSPICE_DIR/libngspice.a ) {
    INCLUDEPATH += $$NGSPICE_DIR
    LIBS        += $$NGSPICE_DIR/libngspice.a
    DEFINES     += SIM_HAS_LIBNGSPICE
    message( "libngspice: linking $$NGSPICE_DIR/libngspice.a" )
} else {
    message( "libngspice: not found at $$NGSPICE_DIR/libngspice.a - SPICE analyses disabled." )
    message( "            build it with utils/ngspice/emcc/build-ngspice-wasm.sh" )
}

win32 {
    OS = Windows
    QMAKE_LIBS += -lwsock32
    RC_ICONS += $$PWD/resources/icons/simulide.ico
}
linux {
    OS = Linux
}
macx {
    OS = MacOs
    ICON = $$PWD/resources/icons/simulide.icns

    QMAKE_CXXFLAGS -= -stdlib=libc++
    QMAKE_LFLAGS   -= -stdlib=libc++

# To use gcc in MacOs you must force it.
# Edit to match your system:
    QMAKE_CC   = /usr/local/Cellar/gcc@7/7.5.0_4/bin/gcc-7
    QMAKE_CXX  = /usr/local/Cellar/gcc@7/7.5.0_4/bin/g++-7
    QMAKE_LINK = /usr/local/Cellar/gcc@7/7.5.0_4/bin/g++-7
}

contains( QMAKE_HOST.arch, arm64|aarch64 ) | contains( QMAKE_CC, .*aarch64.* ){
    macx {
        SOURCES += $$PWD/src/angel/src/as_callfunc_arm64_xcode.S
    } else {
        SOURCES += $$PWD/src/angel/src/as_callfunc_arm64_gcc.S
    }
}

contains( QMAKE_HOST.os, Windows ) {
    REV_NO = $$system("powershell -Command get-date -format yy-MM-dd")     # year-month-day
    BUILD_DATE = $$system("powershell -Command get-date -format dd-MM-yy") # day-month-year
}
else {
    REV_NO = $$system($(which date) +\"\\\"%y%m%d\\\"\")
    BUILD_DATE = $$system($(which date) +\"\\\"%d-%m-%y\\\"\")
}

CONFIG += qt 
CONFIG += warn_on
CONFIG += no_qml_debug
CONFIG *= c++11

DEFINES += REVNO=\\\"$$REV_NO\\\"
DEFINES += APP_VERSION=\\\"$$VERSION-$$RELEASE\\\"
DEFINES += BUILDDATE=\\\"$$BUILD_DATE\\\"

# Build-type-segregated output layout. Without this, a Release build and a
# Debug build write to the same executables/ and build/ folders and clobber
# each other's artifacts. Derive a lowercase "debug"/"release" token from the
# active CONFIG (Qt Creator adds "debug" or "release" per kit) and nest every
# generated path under it so the two build types coexist side by side.
CONFIG(debug, debug|release) {
    BUILD_TYPE = debug
} else {
    BUILD_TYPE = release

    # Strip qDebug() output from release builds. QT_NO_DEBUG_OUTPUT compiles
    # every qDebug() call out to a no-op so the console stays clean in release;
    # qWarning()/qCritical() are left intact. (qInfo() can be silenced too with
    # QT_NO_INFO_OUTPUT if desired.)
    DEFINES += QT_NO_DEBUG_OUTPUT
}

TARGET_NAME   = $${TARGET}_$$VERSION-$$RELEASE
TARGET_PREFIX = $$BUILD_DIR/executables/$$TARGET_NAME/$$BUILD_TYPE

OBJECTS_DIR *= $$OUT_PWD/build/objects/$$BUILD_TYPE
MOC_DIR     *= $$OUT_PWD/build/moc/$$BUILD_TYPE
INCLUDEPATH += $$MOC_DIR

DESTDIR = $$TARGET_PREFIX

# Resolve lrelease via the Qt host bin dir ($$[QT_HOST_BINS]) rather than a bare
# PATH lookup: under the wasm build, only the wasm Qt bin (wasm_multithread/bin)
# is on PATH, while lrelease ships in the host Qt (gcc_64/bin). A bare `lrelease`
# is therefore "not found" in the container / Qt Creator build.
# Fall back to bare `lrelease` for native machine installs where it's in the PATH.
LRELEASE = lrelease
exists($$[QT_HOST_BINS]/lrelease) {
    LRELEASE = $$[QT_HOST_BINS]/lrelease
}

runLrelease.commands = \
    $$LRELEASE $$PWD/resources/translations/*.ts; \
    $$LRELEASE $$PWD/resources/translations/qt/*.ts; \
    $(MOVE) $$PWD/resources/translations/*.qm $$PWD/resources/qm; \
    $(MOVE) $$PWD/resources/translations/qt/*.qm $$PWD/resources/qm;

QMAKE_EXTRA_TARGETS += runLrelease
PRE_TARGETDEPS      += runLrelease

# Regenerate the Qt themes (light.qss / dark.qss) from the single token
# source before the resources are compiled. Non-fatal: the generated .qss
# files are committed, so a missing Python interpreter just falls back to
# them. Edit resources/themes/tokens.json, not the .qss files.
contains( QMAKE_HOST.os, Windows ) {
    genThemes.commands = python $$PWD/scripts/gen-themes.py || ver > nul
} else {
    genThemes.commands = python3 $$PWD/scripts/gen-themes.py || true
}
QMAKE_EXTRA_TARGETS += genThemes
PRE_TARGETDEPS      += genThemes

# Deploy custom WASM files (for WASM builds only)
# This ensures our custom wasm_shell.html and qtloader.js are used instead of Qt's defaults
# ALL generated files are versioned with build date/revision to enable cache-busting on deployment
wasm {
    # Create versioned filenames for cache-busting: TARGET_v2.0.0-i1_12-05-26
    WASM_VERSION_SUFFIX = _v$$VERSION-$$RELEASE
    WASM_BUILD_SUFFIX = $$system($(which date) +%y%m%d-%H%M%S)
    WASM_FILE_SUFFIX = $$WASM_VERSION_SUFFIX$$WASM_BUILD_SUFFIX
    WASM_MODULE_NAME = $$TARGET$$WASM_FILE_SUFFIX
    QTLOADER_VERSIONED = qtloader$${WASM_FILE_SUFFIX}.js

    # Pick template based on Qt major version:
    #  - Qt5: wasm_shell.html        (uses old QtLoader API, canvas element)
    #  - Qt6: wasm_shell_qt6.html    (uses new qtLoad API, div container)
    lessThan(QT_MAJOR_VERSION, 6) {
        WASM_SHELL_TEMPLATE   = $$PWD/wasm_shell.html
        WASM_LOADER_TEMPLATE  = $$PWD/qtloader.js
    } else {
        WASM_SHELL_TEMPLATE   = $$PWD/wasm_shell_qt6.html
        WASM_LOADER_TEMPLATE  = $$PWD/qtloader_qt6.js
    }

    # emcc EXPORT_NAME used in the link step (matches -s EXPORT_NAME=...). The
    # Qt6 template references this as window.<APPEXPORTNAME> to start the wasm
    # module. Qt5 template ignores it — harmless if substituted there too.
    WASM_EXPORT_NAME = $${TARGET}_entry

    # Post-link command to deploy and version all WASM files:
    # 0. Clean any previously-deployed versioned artifacts so stale builds don't
    #    accumulate in the deploy dir. Globs are intentionally unquoted so the
    #    shell expands them; rm -f swallows the case where nothing matches.
    # 1. Substitute placeholders in the html template (writes versioned .html):
    #      @APPNAME@        -> versioned module name (e.g., circuitsim_v2.0.0-i1_140526)
    #      @APPEXPORTNAME@  -> emcc EXPORT_NAME (Qt6 only; ignored by Qt5 template)
    #      @QTLOADER@       -> versioned qtloader filename
    #      @PRELOAD@        -> empty (Qt6 only; ignored by Qt5 template)
    # 2. Rewrite .data and .wasm filename references inside the .js (saved as versioned .js)
    # 3. Rename .wasm and .data files to versioned names
    # 4. Copy the chosen qtloader template to the versioned name in target dir
    # 5. Remove the original (un-versioned) emcc-produced .js and Qt-installed qtloader.js
    QMAKE_POST_LINK = rm -f $$TARGET_PREFIX/$${TARGET}_v*.js \
                            $$TARGET_PREFIX/$${TARGET}_v*.wasm \
                            $$TARGET_PREFIX/$${TARGET}_v*.data \
                            $$TARGET_PREFIX/qtloader_v*.js \
                            $$TARGET_PREFIX/*.br \
                            $$TARGET_PREFIX/*.gz ; \
                      sed -e s/@APPNAME@/$$WASM_MODULE_NAME/g \
                          -e s/@APPEXPORTNAME@/$$WASM_EXPORT_NAME/g \
                          -e s/@QTLOADER@/$$QTLOADER_VERSIONED/g \
                          -e s/@PRELOAD@//g \
                          $$shell_quote($$WASM_SHELL_TEMPLATE) > $$shell_quote($$TARGET_PREFIX/$${TARGET}.html) ; \
                      sed -e s/$${TARGET}\.data/$${WASM_MODULE_NAME}\.data/g \
                          -e s/$${TARGET}\.wasm/$${WASM_MODULE_NAME}\.wasm/g \
                          $$shell_quote($$TARGET_PREFIX/$${TARGET}.js) > $$shell_quote($$TARGET_PREFIX/$${WASM_MODULE_NAME}.js) ; \
                      $(MOVE) $$shell_quote($$TARGET_PREFIX/$${TARGET}.wasm) $$shell_quote($$TARGET_PREFIX/$${WASM_MODULE_NAME}.wasm) ; \
                      $(MOVE) $$shell_quote($$TARGET_PREFIX/$${TARGET}.data) $$shell_quote($$TARGET_PREFIX/$${WASM_MODULE_NAME}.data) ; \
                      $(COPY_FILE) $$shell_quote($$WASM_LOADER_TEMPLATE) $$shell_quote($$TARGET_PREFIX/$$QTLOADER_VERSIONED) ; \
                      $(DEL_FILE) $$shell_quote($$TARGET_PREFIX/$${TARGET}.js) ; \
                      $(DEL_FILE) $$shell_quote($$TARGET_PREFIX/qtloader.js) ;
}

message( "-----------------------------------")
message( "    "                               )
message( "    "$$TARGET_NAME for $$OS         )
message( "    "                               )
message( "    Host:      "$$QMAKE_HOST.os     )
message( "    Date:      "$$BUILD_DATE        )
message( "    Qt version: "$$QT_VERSION       )
message( "    Build type: "$$BUILD_TYPE       )
message( "    "                               )
message( "    Destination Folder:"            )
message( $$TARGET_PREFIX                      )
message( "-----------------------------------")
