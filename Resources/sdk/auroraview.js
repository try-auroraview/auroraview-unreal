// @auroraview/sdk — MIT License; browser build (Chromium 59+).
"use strict";
var AuroraViewSDK = (() => {
  var __defProp = Object.defineProperty;
  var __getOwnPropDesc = Object.getOwnPropertyDescriptor;
  var __getOwnPropNames = Object.getOwnPropertyNames;
  var __hasOwnProp = Object.prototype.hasOwnProperty;
  var __export = (target, all) => {
    for (var name in all)
      __defProp(target, name, { get: all[name], enumerable: true });
  };
  var __copyProps = (to, from, except, desc) => {
    if (from && typeof from === "object" || typeof from === "function") {
      for (let key of __getOwnPropNames(from))
        if (!__hasOwnProp.call(to, key) && key !== except)
          __defProp(to, key, { get: () => from[key], enumerable: !(desc = __getOwnPropDesc(from, key)) || desc.enumerable });
    }
    return to;
  };
  var __toCommonJS = (mod) => __copyProps(__defProp({}, "__esModule", { value: true }), mod);

  // src/browser.ts
  var browser_exports = {};
  __export(browser_exports, {
    EventEmitter: () => EventEmitter,
    createAuroraView: () => createAuroraView,
    getAuroraView: () => getAuroraView,
    getGlobalEmitter: () => getGlobalEmitter
  });

  // src/core/realm.ts
  function getRealm() {
    return typeof globalThis === "undefined" ? window : globalThis;
  }

  // src/core/events.ts
  var EventEmitter = class {
    constructor() {
      this.handlers = /* @__PURE__ */ new Map();
    }
    /**
     * Subscribe to an event
     * @param event - Event name
     * @param handler - Event handler function
     * @returns Unsubscribe function
     */
    on(event, handler) {
      if (!this.handlers.has(event)) {
        this.handlers.set(event, /* @__PURE__ */ new Set());
      }
      const handlers = this.handlers.get(event);
      handlers.add(handler);
      return () => {
        handlers.delete(handler);
        if (handlers.size === 0 && this.handlers.get(event) === handlers) {
          this.handlers.delete(event);
        }
      };
    }
    /**
     * Subscribe to an event once
     * @param event - Event name
     * @param handler - Event handler function
     * @returns Unsubscribe function
     */
    once(event, handler) {
      const wrapper = (data) => {
        unsubscribe();
        handler(data);
      };
      const unsubscribe = this.on(event, wrapper);
      return unsubscribe;
    }
    /**
     * Emit an event to all handlers
     * @param event - Event name
     * @param data - Event data
     */
    emit(event, data) {
      const handlers = this.handlers.get(event);
      if (!handlers) return;
      [...handlers].forEach((handler) => {
        if (!handlers.has(handler)) return;
        try {
          handler(data);
        } catch (e) {
          console.error('[AuroraView] Error in event handler for "'.concat(event, '":'), e);
        }
      });
    }
    /**
     * Remove event handler(s)
     * @param event - Event name
     * @param handler - Optional specific handler to remove
     */
    off(event, handler) {
      var _a;
      if (handler) {
        (_a = this.handlers.get(event)) == null ? void 0 : _a.delete(handler);
      } else {
        this.handlers.delete(event);
      }
    }
    /**
     * Check if event has handlers
     * @param event - Event name
     */
    hasHandlers(event) {
      const handlers = this.handlers.get(event);
      return handlers !== void 0 && handlers.size > 0;
    }
    /**
     * Get handler count for an event
     * @param event - Event name
     */
    handlerCount(event) {
      var _a, _b;
      return (_b = (_a = this.handlers.get(event)) == null ? void 0 : _a.size) != null ? _b : 0;
    }
    /**
     * Remove all handlers
     */
    clear() {
      this.handlers.clear();
    }
  };
  var EMITTER_KEY = /* @__PURE__ */ Symbol.for("@auroraview/sdk.events.v1");
  function getGlobalEmitter() {
    var _a;
    const root = getRealm();
    return (_a = root[EMITTER_KEY]) != null ? _a : root[EMITTER_KEY] = new EventEmitter();
  }

  // src/core/signals.ts
  function createSignal(client, event) {
    if (!event.trim()) throw new TypeError("Signal name must be non-empty");
    const connections = /* @__PURE__ */ new Map();
    return {
      connect(slot, options = {}) {
        var _a, _b, _c;
        if ((_a = options.signal) == null ? void 0 : _a.aborted) return () => {
        };
        let active = true;
        const owned = (_b = connections.get(slot)) != null ? _b : /* @__PURE__ */ new Set();
        connections.set(slot, owned);
        const unsubscribe = client.on(event, (data) => {
          if (!active) return;
          if (options.once) disconnect();
          slot(data);
        });
        const disconnect = () => {
          var _a2;
          if (!active) return;
          active = false;
          unsubscribe();
          (_a2 = options.signal) == null ? void 0 : _a2.removeEventListener("abort", disconnect);
          owned.delete(disconnect);
          if (owned.size === 0 && connections.get(slot) === owned) connections.delete(slot);
        };
        owned.add(disconnect);
        (_c = options.signal) == null ? void 0 : _c.addEventListener("abort", disconnect, { once: true });
        return disconnect;
      },
      disconnect(slot) {
        const owned = slot ? connections.get(slot) : void 0;
        const subscriptions = slot ? [...owned != null ? owned : []] : [];
        if (!slot) connections.forEach((set) => set.forEach((disconnect) => subscriptions.push(disconnect)));
        subscriptions.forEach((disconnect) => disconnect());
      },
      async emit(data) {
        await client.whenReady();
        if (!client.isReady()) throw new Error("AuroraView bridge not ready");
        client.emit(event, data);
      }
    };
  }

  // src/core/readiness.ts
  function waitForBridge(options = {}) {
    var _a;
    const timeout = (_a = options.timeoutMs) != null ? _a : 3e4;
    if (!Number.isFinite(timeout) || timeout < 0) {
      return Promise.reject(new RangeError("timeoutMs must be finite and non-negative"));
    }
    if (typeof window === "undefined") {
      return Promise.reject(new Error("AuroraView bridge requires a browser window"));
    }
    return new Promise((resolve, reject) => {
      var _a2, _b;
      let settled = false;
      let candidate;
      let poll;
      let deadline;
      const finish = (error, failed = false) => {
        var _a3;
        if (settled) return;
        settled = true;
        clearInterval(poll);
        clearTimeout(deadline);
        (_a3 = options.signal) == null ? void 0 : _a3.removeEventListener("abort", abort);
        if (failed) reject(error);
        else resolve();
      };
      const abort = () => {
        const error = new Error("AuroraView bridge wait aborted");
        error.name = "AbortError";
        finish(error, true);
      };
      const check = () => {
        const bridge = window.auroraview;
        if ((bridge == null ? void 0 : bridge._ready) === true) {
          finish();
        } else if (bridge && bridge !== candidate) {
          candidate = bridge;
          Promise.resolve().then(() => bridge.whenReady()).then(() => {
            if (window.auroraview === bridge) finish();
          }, (error) => {
            if (window.auroraview === bridge) finish(error, true);
          });
        }
      };
      if ((_a2 = options.signal) == null ? void 0 : _a2.aborted) {
        abort();
        return;
      }
      (_b = options.signal) == null ? void 0 : _b.addEventListener("abort", abort, { once: true });
      deadline = setTimeout(() => {
        const error = new Error("AuroraView bridge readiness timed out");
        error.name = "TimeoutError";
        finish(error, true);
      }, timeout);
      poll = setInterval(check, 10);
      check();
    });
  }

  // src/core/bridge.ts
  var AuroraViewClientImpl = class {
    constructor() {
      this.interceptInstalled = false;
      this.watchingBridge = false;
      this.events = getGlobalEmitter();
      this.installTriggerIntercept();
    }
    /**
     * Install intercept on window.auroraview.trigger to forward events
     */
    installTriggerIntercept() {
      if (typeof window === "undefined") return;
      const self = this;
      const install = () => {
        var _a;
        const bridge = window.auroraview;
        if (!bridge) return;
        if ((_a = bridge.trigger) == null ? void 0 : _a._sdkWrapped) {
          self.interceptInstalled = true;
          return;
        }
        const originalTrigger = bridge.trigger;
        const wrappedTrigger = function(event, detail) {
          originalTrigger == null ? void 0 : originalTrigger.call(bridge, event, detail);
          self.events.emit(event, detail);
        };
        wrappedTrigger._sdkWrapped = true;
        bridge.trigger = wrappedTrigger;
        self.interceptInstalled = true;
      };
      if (window.auroraview) {
        install();
      }
      if (this.watchingBridge) return;
      this.watchingBridge = true;
      window.addEventListener("auroraviewready", () => {
        install();
      });
      if (!this.interceptInstalled) {
        const checkInterval = setInterval(() => {
          if (window.auroraview) {
            install();
            if (self.interceptInstalled) {
              clearInterval(checkInterval);
            }
          }
        }, 50);
        setTimeout(() => clearInterval(checkInterval), 1e4);
      }
    }
    call(method, params) {
      const bridge = window.auroraview;
      if (!bridge) {
        return Promise.reject(new Error("AuroraView bridge not available"));
      }
      return bridge.call(method, params);
    }
    invoke(cmd, args) {
      const bridge = window.auroraview;
      if (!bridge) {
        return Promise.reject(new Error("AuroraView bridge not available"));
      }
      return bridge.invoke(cmd, args);
    }
    emit(event, data) {
      const bridge = window.auroraview;
      if (bridge) {
        bridge.send_event(event, data);
      }
    }
    command(cmd, payload) {
      var _a, _b;
      (_b = (_a = window.auroraview) == null ? void 0 : _a.command) == null ? void 0 : _b.call(_a, cmd, payload);
    }
    startResize(direction) {
      var _a, _b;
      (_b = (_a = window.auroraview) == null ? void 0 : _a.startResize) == null ? void 0 : _b.call(_a, direction);
    }
    on(event, handler) {
      return this.events.on(event, handler);
    }
    once(event, handler) {
      return this.events.once(event, handler);
    }
    off(event, handler) {
      this.events.off(event, handler);
    }
    isReady() {
      var _a;
      return typeof window !== "undefined" && ((_a = window.auroraview) == null ? void 0 : _a._ready) === true;
    }
    async whenReady(options) {
      await waitForBridge(options);
      this.installTriggerIntercept();
      return this;
    }
    signal(event) {
      return createSignal(this, event);
    }
    setConfig(config) {
      const bridge = window.auroraview;
      if (bridge == null ? void 0 : bridge.setConfig) {
        bridge.setConfig(config);
      }
    }
    getRawBridge() {
      return window.auroraview;
    }
    get fs() {
      var _a;
      return (_a = window.auroraview) == null ? void 0 : _a.fs;
    }
    get dialog() {
      var _a;
      return (_a = window.auroraview) == null ? void 0 : _a.dialog;
    }
    get clipboard() {
      var _a;
      return (_a = window.auroraview) == null ? void 0 : _a.clipboard;
    }
    get shell() {
      var _a;
      return (_a = window.auroraview) == null ? void 0 : _a.shell;
    }
    get state() {
      var _a;
      return (_a = window.auroraview) == null ? void 0 : _a.state;
    }
  };
  var CLIENT_KEY = /* @__PURE__ */ Symbol.for("@auroraview/sdk.client.v1");
  function createAuroraView() {
    var _a;
    const root = getRealm();
    return (_a = root[CLIENT_KEY]) != null ? _a : root[CLIENT_KEY] = new AuroraViewClientImpl();
  }
  function getAuroraView() {
    return createAuroraView();
  }
  return __toCommonJS(browser_exports);
})();
