// jsbridge_wrapper.js — injected at link time via --pre-js.
//
// Builds Module.SimulIDEBridge.instance() on top of a single C export
// (_simulide_call) that dispatches by action name. Parent web pages can
// either call the dispatcher directly:
//
//   bridge.call('setCircuit', xml)
//   const xml = bridge.call('getCircuit')
//
// or use the legacy method-style API — a Proxy turns any unknown property
// access into a dispatcher call, so this still works unchanged:
//
//   bridge.setCircuit(xml)
//   const xml = bridge.getCircuit()
//
// Adding a new bridge method = one branch in jsbridge.cpp's dispatchCall().
// No changes here. No changes in SimulIDE.pri. Parents call it automatically.

// IMPORTANT: do not declare `var Module` here. We rely on the outer
// emscripten Module from the --pre-js context. Hoisting a `var Module`
// inside this IIFE would shadow the real Module with a fresh {} and
// every write below would silently land on a dead object.
(function () {
  'use strict';

  // Bumped when the wrapper's public surface changes. Parents can feature-
  // detect with Module.SimulIDEBridge.version.
  var BRIDGE_VERSION = '1';

  // Methods owned by the JS layer (not dispatched to wasm). Listed here so
  // the Proxy doesn't try to route them through _simulide_call.
  var JS_ONLY = { call: 1, on: 1 };

  var prevInit = Module.onRuntimeInitialized;
  Module.onRuntimeInitialized = function () {
    if (prevInit) prevInit();

    // Emscripten exposes these on Module because SimulIDE.pri sets
    // QT_WASM_EXTRA_EXPORTED_METHODS = UTF8ToString,stringToUTF8,
    // lengthBytesUTF8,HEAPU8,ccall,cwrap — see SimulIDE.pri wasm{} block
    // and Qt's mkspecs/features/wasm/wasm.prf for the integration point.

    function allocStr(s) {
      s = (s == null ? '' : String(s));
      var len = Module.lengthBytesUTF8(s) + 1;
      var ptr = Module._malloc(len);
      Module.stringToUTF8(s, ptr, len);
      return ptr;
    }

    function readStr(ptr) {
      return ptr ? Module.UTF8ToString(ptr) : '';
    }

    function call(action) {
      var fn = Module._simulide_call;
      if (!fn) throw new Error('SimulIDEBridge: missing export _simulide_call');
      var args = new Array(arguments.length - 1);
      for (var i = 1; i < arguments.length; i++) args[i - 1] = arguments[i];
      var actionPtr = allocStr(String(action));
      var argsPtr   = allocStr(JSON.stringify(args));
      var rawResult;
      try {
        rawResult = fn(actionPtr, argsPtr);
      } catch (e) {
        Module._free(actionPtr);
        Module._free(argsPtr);
        throw e;
      }

      // Under ASYNCIFY, a wasm function that *actually* suspended returns
      // a Promise instead of an integer pointer. Under our pthread+ASYNCIFY
      // build, those Promises never resolve, so treat this as a fatal
      // "this bridge method needs deferring" error and DO NOT try to read
      // memory or free the "pointer" — freeing a JS object as a heap
      // address corrupts the wasm malloc free-lists and the app spirals
      // into runaway memory growth and freezes.
      if (rawResult && typeof rawResult === 'object' && typeof rawResult.then === 'function') {
        Module._free(actionPtr);
        Module._free(argsPtr);
        throw new Error(
          'bridge method "' + action + '" suspended (returned a Promise). ' +
          'Wrap its body in jsbridge.cpp with QTimer::singleShot(0, [...]{...}) ' +
          'so it returns synchronously and the Qt work runs on the next event-loop tick.'
        );
      }

      // Sync path: rawResult is the malloc'd JSON envelope pointer.
      var resultPtr = rawResult | 0;   // coerce to integer
      try {
        if (!resultPtr) throw new Error('bridge call returned null for action "' + action + '"');
        var env = JSON.parse(readStr(resultPtr));
        if (!env.ok) throw new Error(env.error || ('bridge call failed: ' + action));
        return env.value;
      } finally {
        Module._free(actionPtr);
        Module._free(argsPtr);
        if (resultPtr) Module._free(resultPtr);
      }
    }

    // Single subscription primitive. Pass null/undefined to clear a listener.
    // The C++ side dispatches by event name via _simulide_emit, so any event
    // string the C++ chooses to emit reaches the matching listener here —
    // adding a new event needs no JS change.
    function on(event, cb) {
      var reg = Module.SimulIDEBridge._cb;
      if (typeof cb === 'function') reg[event] = cb;
      else delete reg[event];
    }

    var base = { call: call, on: on };

    // Proxy: bridge.<anything>(...args) -> call('<anything>', ...args), with
    // one shortcut for the legacy method-style subscriptions:
    //   bridge.onStateChange(cb)  -> on('stateChange', cb)
    //   bridge.onError(cb)        -> on('error', cb)
    //   bridge.onCompiled(cb)     -> on('compiled', cb)
    // This keeps test.html (and any existing parents) working unchanged.
    var bridge = (typeof Proxy === 'function')
      ? new Proxy(base, {
          get: function (target, prop) {
            if (prop in target || typeof prop === 'symbol' || prop in JS_ONLY) return target[prop];
            if (typeof prop === 'string' && prop.length > 2 && prop.slice(0,2) === 'on'
                && prop[2] >= 'A' && prop[2] <= 'Z') {
              var event = prop[2].toLowerCase() + prop.slice(3);
              target[prop] = function (cb) { return on(event, cb); };
              return target[prop];
            }
            // Cache the generated thunk so repeated access doesn't re-create it.
            target[prop] = function () {
              var args = [prop];
              for (var i = 0; i < arguments.length; i++) args.push(arguments[i]);
              return call.apply(null, args);
            };
            return target[prop];
          }
        })
      : base;

    // _cb starts empty — any event name the C++ side emits is welcome.
    // bridge.on('myNewEvent', cb) populates this registry; the EM_JS stub
    // in jsbridge.cpp reads cb[eventName] at emit time.
    Module.SimulIDEBridge = {
      version: BRIDGE_VERSION,
      _cb: {},
      instance: function () { return bridge; }
    };
  };
})();
