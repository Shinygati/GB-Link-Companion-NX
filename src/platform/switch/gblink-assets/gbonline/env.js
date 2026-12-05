/* SPDX-License-Identifier: GPL-3.0-only
 * GB-Link Companion: just enough of a browser for the gblink.io games' own scripts. The natives come
 * from gblink-js.c (__native); the event loop calls the __host* functions at the bottom.
 */
'use strict';
(() => {
const N = __native;
const G = globalThis;
G.window = G;
G.self = G;
G.top = G;
G.parent = G;

// ------------------------------------------------------------------ console
const show = (v) => {
    if (typeof v === 'string') return v;
    if (v instanceof Error) return `${v.name}: ${v.message}`;
    if (v instanceof Uint8Array) return `[${Array.from(v.slice(0, 16)).map((b) => b.toString(16).padStart(2, '0')).join(' ')}${v.length > 16 ? ' ...' : ''}]`;
    try { return JSON.stringify(v); } catch (_) { return String(v); }
};
const say = (level) => (...args) => {
    if ((level === 'debug' || level === 'log') && !G.gblOptions?.verbose) return;
    N.log(`${level === 'log' ? '' : level + ': '}${args.map((a) => (typeof a === 'string' ? a.replace(/%c/g, '') : show(a))).filter((a, i) => !(i > 0 && typeof args[i] === 'string' && args[0].includes('%c') && /color:/.test(a))).join(' ')}`);
};
G.console = { log: say('log'), info: say('log'), warn: say('warn'), error: say('error'), debug: say('debug'), trace: say('debug') };

// ------------------------------------------------------------------ time
G.performance = { now: () => N.now(), timeOrigin: Date.now() - N.now() };
let nextTimerId = 1;
const timers = new Map();
const later = (fn, ms, args, repeat) => {
    const id = nextTimerId++;
    const delay = Math.max(0, Number(ms) || 0);
    timers.set(id, { fn, args, due: N.now() + delay, every: repeat ? Math.max(1, delay) : 0 });
    return id;
};
G.setTimeout = (fn, ms, ...args) => later(fn, ms, args, false);
G.setInterval = (fn, ms, ...args) => later(fn, ms, args, true);
G.clearTimeout = G.clearInterval = (id) => { timers.delete(id); };
G.queueMicrotask = (fn) => { Promise.resolve().then(fn); };
G.requestAnimationFrame = (fn) => later(() => fn(N.now()), 16, [], false);
G.cancelAnimationFrame = G.clearTimeout;
G.requestIdleCallback = (fn) => later(() => fn({ timeRemaining: () => 10, didTimeout: false }), 1, [], false);

// ------------------------------------------------------------------ text and bytes
G.TextEncoder = class TextEncoder {
    get encoding() { return 'utf-8'; }
    encode(s = '') {
        s = String(s);
        const out = [];
        for (let i = 0; i < s.length; i++) {
            let c = s.codePointAt(i);
            if (c > 0xFFFF) i++;
            if (c < 0x80) out.push(c);
            else if (c < 0x800) out.push(0xC0 | (c >> 6), 0x80 | (c & 63));
            else if (c < 0x10000) out.push(0xE0 | (c >> 12), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
            else out.push(0xF0 | (c >> 18), 0x80 | ((c >> 12) & 63), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
        }
        return new Uint8Array(out);
    }
};
G.TextDecoder = class TextDecoder {
    constructor(label = 'utf-8') { this.label = String(label).toLowerCase(); }
    get encoding() { return this.label; }
    decode(input) {
        if (!input) return '';
        const b = input instanceof Uint8Array ? input : ArrayBuffer.isView(input) ? new Uint8Array(input.buffer, input.byteOffset, input.byteLength) : new Uint8Array(input);
        if (this.label !== 'utf-8' && this.label !== 'utf8') return String.fromCharCode(...b);
        let s = '';
        for (let i = 0; i < b.length;) {
            const c = b[i++];
            let cp = c;
            if (c >= 0xF0 && i + 2 < b.length + 1) { cp = ((c & 7) << 18) | ((b[i++] & 63) << 12) | ((b[i++] & 63) << 6) | (b[i++] & 63); }
            else if (c >= 0xE0) { cp = ((c & 15) << 12) | ((b[i++] & 63) << 6) | (b[i++] & 63); }
            else if (c >= 0xC0) { cp = ((c & 31) << 6) | (b[i++] & 63); }
            s += String.fromCodePoint(cp);
        }
        return s;
    }
};
const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
G.btoa = (s) => {
    let out = '';
    for (let i = 0; i < s.length; i += 3) {
        const n = (s.charCodeAt(i) << 16) | ((s.charCodeAt(i + 1) || 0) << 8) | (s.charCodeAt(i + 2) || 0);
        out += B64[n >> 18] + B64[(n >> 12) & 63] + (i + 1 < s.length ? B64[(n >> 6) & 63] : '=') + (i + 2 < s.length ? B64[n & 63] : '=');
    }
    return out;
};
G.atob = (s) => {
    s = String(s).replace(/[^A-Za-z0-9+/]/g, '');
    let out = '';
    for (let i = 0; i < s.length; i += 4) {
        const n = (B64.indexOf(s[i]) << 18) | (B64.indexOf(s[i + 1]) << 12) | ((B64.indexOf(s[i + 2]) & 63) << 6) | (B64.indexOf(s[i + 3]) & 63);
        out += String.fromCharCode(n >> 16);
        if (i + 2 < s.length) out += String.fromCharCode((n >> 8) & 255);
        if (i + 3 < s.length) out += String.fromCharCode(n & 255);
    }
    return out;
};
G.crypto = {
    getRandomValues(a) {
        const b = new Uint8Array(a.buffer, a.byteOffset, a.byteLength);
        for (let i = 0; i < b.length; i++) b[i] = Math.floor(Math.random() * 256);
        return a;
    },
    randomUUID() {
        const b = G.crypto.getRandomValues(new Uint8Array(16));
        b[6] = (b[6] & 15) | 64;
        b[8] = (b[8] & 63) | 128;
        const h = [...b].map((x) => x.toString(16).padStart(2, '0')).join('');
        return `${h.slice(0, 8)}-${h.slice(8, 12)}-${h.slice(12, 16)}-${h.slice(16, 20)}-${h.slice(20)}`;
    },
};
G.structuredClone = G.structuredClone || ((v) => JSON.parse(JSON.stringify(v)));

// ------------------------------------------------------------------ storage (kept on the microSD card)
let store = {};
try { store = JSON.parse(N.storeRead() || '{}') || {}; } catch (_) { store = {}; }
const keep = () => N.storeWrite(JSON.stringify(store));
G.localStorage = {
    getItem: (k) => (Object.prototype.hasOwnProperty.call(store, k) ? store[k] : null),
    setItem: (k, v) => { store[k] = String(v); keep(); },
    removeItem: (k) => { delete store[k]; keep(); },
    clear: () => { store = {}; keep(); },
    key: (i) => Object.keys(store)[i] ?? null,
    get length() { return Object.keys(store).length; },
};
G.sessionStorage = { getItem: () => null, setItem() {}, removeItem() {}, clear() {}, key: () => null, length: 0 };

// ------------------------------------------------------------------ a page with nothing on it
const listeners = new Map();
const addListener = (target) => (type, fn) => {
    if (!listeners.has(target)) listeners.set(target, new Map());
    const m = listeners.get(target);
    if (!m.has(type)) m.set(type, new Set());
    m.get(type).add(fn);
};
const removeListener = (target) => (type, fn) => { listeners.get(target)?.get(type)?.delete(fn); };
const fire = (target, type, event = {}) => {
    for (const fn of listeners.get(target)?.get(type) || []) {
        try { (typeof fn === 'function' ? fn : fn.handleEvent).call(target, { type, target, preventDefault() {}, stopPropagation() {}, ...event }); } catch (e) { console.error(e); }
    }
};
G.addEventListener = addListener(G);
G.removeEventListener = removeListener(G);
G.dispatchEvent = (e) => { fire(G, e.type, e); return true; };

const elements = new Map();
const makeElement = (id = '', tag = 'div') => {
    const el = {
        id, tagName: tag.toUpperCase(), nodeName: tag.toUpperCase(), nodeType: 1,
        style: {}, dataset: {}, attributes: {}, children: [], childNodes: [], options: [],
        textContent: '', innerText: '', value: '', checked: false, disabled: false, hidden: false,
        className: '', title: '', href: '', src: '', selectedIndex: 0, scrollTop: 0, scrollHeight: 0, offsetWidth: 0, offsetHeight: 0,
        parentNode: null, parentElement: null, firstChild: null, lastChild: null,
        classList: {
            _s: new Set(),
            add(...c) { c.forEach((x) => this._s.add(x)); },
            remove(...c) { c.forEach((x) => this._s.delete(x)); },
            toggle(c, f) { const on = f === undefined ? !this._s.has(c) : !!f; on ? this._s.add(c) : this._s.delete(c); return on; },
            contains(c) { return this._s.has(c); },
            replace(a, b) { this._s.delete(a); this._s.add(b); },
        },
        addEventListener(type, fn) { addListener(el)(type, fn); },
        removeEventListener(type, fn) { removeListener(el)(type, fn); },
        dispatchEvent(e) { fire(el, e.type, e); return true; },
        click() { fire(el, 'click'); },
        focus() {}, blur() {}, select() {}, scrollIntoView() {}, scrollTo() {}, remove() {}, reset() {},
        setAttribute(k, v) { el.attributes[k] = String(v); if (k === 'id') el.id = String(v); },
        getAttribute(k) { return el.attributes[k] ?? null; },
        removeAttribute(k) { delete el.attributes[k]; },
        hasAttribute(k) { return k in el.attributes; },
        appendChild(c) { el.children.push(c); el.lastChild = c; el.firstChild = el.children[0]; if (c) c.parentNode = el; return c; },
        append(...c) { c.forEach((x) => el.appendChild(x)); },
        prepend(...c) { c.forEach((x) => el.children.unshift(x)); },
        insertBefore(c) { return el.appendChild(c); },
        removeChild(c) { el.children = el.children.filter((x) => x !== c); el.lastChild = el.children[el.children.length - 1] || null; return c; },
        replaceChildren(...c) { el.children = [...c]; },
        replaceWith() {}, cloneNode() { return makeElement('', tag); },
        querySelector() { return makeElement(); },
        querySelectorAll() { return []; },
        getElementsByTagName() { return []; },
        getElementsByClassName() { return []; },
        closest() { return null; },
        matches() { return false; },
        contains() { return false; },
        getBoundingClientRect() { return { x: 0, y: 0, top: 0, left: 0, right: 0, bottom: 0, width: 0, height: 0 }; },
        getContext() { return null; },
        animate() { return { finished: Promise.resolve(), cancel() {} }; },
        showModal() {}, close() {}, play() { return Promise.resolve(); }, pause() {},
    };
    let html = '';
    Object.defineProperty(el, 'innerHTML', {
        get: () => html,
        set: (v) => { html = String(v); if (!html) { el.children.length = 0; el.firstChild = el.lastChild = null; } },
    });
    return el;
};
const docEl = makeElement('', 'html');
G.document = {
    readyState: 'complete', visibilityState: 'visible', hidden: false, title: '', cookie: '',
    documentElement: docEl, body: makeElement('', 'body'), head: makeElement('', 'head'),
    getElementById(id) {
        if (!elements.has(id)) elements.set(id, makeElement(id));
        return elements.get(id);
    },
    querySelector(sel) { return sel && sel[0] === '#' ? G.document.getElementById(sel.slice(1)) : makeElement(); },
    querySelectorAll() { return []; },
    getElementsByClassName() { return []; },
    getElementsByTagName() { return []; },
    createElement(tag) { return makeElement('', tag); },
    createElementNS(_, tag) { return makeElement('', tag); },
    createTextNode(t) { return { textContent: t, nodeType: 3 }; },
    createDocumentFragment() { return makeElement('', 'fragment'); },
    addEventListener: addListener('document'),
    removeEventListener: removeListener('document'),
    dispatchEvent(e) { fire('document', e.type, e); return true; },
    hasFocus: () => true,
    fonts: { ready: Promise.resolve(), load: () => Promise.resolve([]) },
};
G.getComputedStyle = () => ({ getPropertyValue: () => '' });
G.matchMedia = () => ({ matches: false, addEventListener() {}, removeEventListener() {}, addListener() {}, removeListener() {} });
G.alert = (m) => console.warn('alert:', m);
G.confirm = () => true;
G.prompt = () => null;
G.open = () => null;
G.scrollTo = () => {};
G.location = { origin: G.gblOptions?.origin || 'https://gblink.io', href: (G.gblOptions?.origin || 'https://gblink.io') + '/', protocol: 'https:', host: '', hostname: '', pathname: '/', search: '', hash: '', reload() {}, assign() {}, replace() {} };
G.location.host = G.location.hostname = G.location.origin.replace(/^https?:\/\//, '');
G.history = { pushState() {}, replaceState() {}, back() {}, state: null, length: 1 };
G.screen = { width: 1280, height: 720 };
G.innerWidth = 1280;
G.innerHeight = 720;
G.devicePixelRatio = 1;

// ------------------------------------------------------------------ fetch: the page's own files
class Response {
    constructor(bytes, status, url) { this._b = bytes; this.status = status; this.ok = status >= 200 && status < 300; this.url = url; this.headers = { get: () => null }; }
    async arrayBuffer() { return this._b ? this._b.slice(0) : new ArrayBuffer(0); }
    async text() { return this._b ? new TextDecoder().decode(new Uint8Array(this._b)) : ''; }
    async json() { return JSON.parse(await this.text()); }
    async blob() { return new Blob([this._b]); }
}
G.Response = Response;
G.fetch = async (input) => {
    let url = typeof input === 'string' ? input : input?.url ? input.url : String(input);
    url = url.replace(/^https?:\/\/[^/]+/, '').replace(/^file:\/\/\/[^/]+\//, '');
    const bytes = N.readFile(url);
    if (!bytes) console.warn(`fetch: no file for ${url}`);
    return new Response(bytes, bytes ? 200 : 404, url);
};
G.Blob = class Blob {
    constructor(parts = [], opts = {}) { this.parts = parts; this.type = opts.type || ''; this.size = parts.reduce((n, p) => n + (typeof p === 'string' ? new TextEncoder().encode(p).length : p?.byteLength ?? 0), 0); }
    async text() { return this.parts.map((p) => (typeof p === 'string' ? p : new TextDecoder().decode(p))).join(''); }
    async arrayBuffer() {
        const out = new Uint8Array(this.size);
        let at = 0;
        for (const p of this.parts) {
            const b = typeof p === 'string' ? new TextEncoder().encode(p) : p instanceof ArrayBuffer ? new Uint8Array(p) : new Uint8Array(p.buffer, p.byteOffset, p.byteLength);
            out.set(b, at);
            at += b.length;
        }
        return out.buffer;
    }
};
G.URL = G.URL || class URL {
    constructor(u, base) {
        const s = /^[a-z]+:/i.test(String(u)) ? String(u) : String(base || G.location.href).replace(/[^/]*$/, '') + String(u).replace(/^\.\//, '');
        const m = s.match(/^([a-z]+:)\/\/([^/?#]*)([^?#]*)(\?[^#]*)?(#.*)?$/i) || [];
        this.href = s; this.protocol = m[1] || ''; this.host = this.hostname = m[2] || ''; this.pathname = m[3] || '/'; this.search = m[4] || ''; this.hash = m[5] || '';
        this.origin = `${this.protocol}//${this.host}`;
        this.searchParams = { get: (k) => (this.search.match(new RegExp(`[?&]${k}=([^&]*)`)) || [])[1] ?? null, has: (k) => new RegExp(`[?&]${k}(=|&|$)`).test(this.search) };
    }
    toString() { return this.href; }
};
G.URL.createObjectURL = () => 'blob:gblink';
G.URL.revokeObjectURL = () => {};
// a worker that only answers after a delay: what the TCG page's clock worker does
G.Worker = class Worker {
    constructor() { this.onmessage = null; }
    postMessage(m) {
        const delay = m && typeof m.delay === 'number' ? m.delay : 0;
        setTimeout(() => this.onmessage && this.onmessage({ data: m && 'id' in m ? m.id : m }), delay);
    }
    terminate() {}
    addEventListener(t, fn) { if (t === 'message') this.onmessage = fn; }
};

// ------------------------------------------------------------------ websockets
const sockets = new Map();
G.WebSocket = class WebSocket {
    static CONNECTING = 0; static OPEN = 1; static CLOSING = 2; static CLOSED = 3;
    constructor(url) {
        this.url = String(url);
        this.readyState = 0;
        this.binaryType = 'blob';
        this.protocol = '';
        this.bufferedAmount = 0;
        this.onopen = this.onmessage = this.onclose = this.onerror = null;
        this._id = N.wsOpen(this.url, G.location.origin);
        if (this._id < 0) setTimeout(() => this._gone('error', 'Could not open the connection'), 0);
        else sockets.set(this._id, this);
    }
    get CONNECTING() { return 0; } get OPEN() { return 1; } get CLOSING() { return 2; } get CLOSED() { return 3; }
    send(data) {
        if (this.readyState !== 1) throw new Error('WebSocket is not open');
        if (typeof data !== 'string') data = data instanceof Uint8Array ? data : ArrayBuffer.isView(data) ? new Uint8Array(data.buffer, data.byteOffset, data.byteLength) : new Uint8Array(data);
        if (!N.wsSend(this._id, data)) setTimeout(() => this._gone('close'), 0);
    }
    close(code = 1000) {
        if (this.readyState >= 2) return;
        this.readyState = 2;
        N.wsClose(this._id);
        sockets.delete(this._id);
        setTimeout(() => { this.readyState = 3; this._emit('close', { code, reason: '', wasClean: true }); }, 0);
    }
    addEventListener(t, fn) { addListener(this)(t, fn); }
    removeEventListener(t, fn) { removeListener(this)(t, fn); }
    _emit(type, event) {
        const e = { type, target: this, ...event };
        try { this['on' + type]?.(e); } catch (err) { console.error(err); }
        fire(this, type, e);
    }
    _gone(how, message) {
        if (this.readyState === 3) return;
        sockets.delete(this._id);
        const wasOpen = this.readyState === 1;
        this.readyState = 3;
        if (how === 'error') this._emit('error', { message: message || 'error' });
        this._emit('close', { code: wasOpen ? 1006 : 1006, reason: message || '', wasClean: false });
    }
};
G.__hostWs = (id, type, data) => {
    const ws = sockets.get(id);
    if (!ws) {
        if (type === 'open') N.wsClose(id); // closed while it was opening
        return;
    }
    if (type === 'open') { ws.readyState = 1; ws._emit('open', {}); }
    else if (type === 'message') ws._emit('message', { data });
    else if (type === 'binary') ws._emit('message', { data: ws.binaryType === 'arraybuffer' ? data : new Blob([data]) });
    else ws._gone(type, data);
};

// ------------------------------------------------------------------ the GB-Link: WebSerial over the bridge's stream
const link = N.linkInfo();
const serialReads = [];
const serialChunks = [];
let serialGone = false;
G.__hostSerial = (bytes) => {
    const w = serialReads.shift();
    if (w) w({ value: bytes, done: false });
    else serialChunks.push(bytes);
};
G.__hostSerialGone = () => {
    serialGone = true;
    while (serialReads.length) serialReads.shift()({ value: undefined, done: true });
    G.gbo?.linkLost?.();
};
const port = {
    async open() { if (link.kind !== 'stream') throw new Error('No GB-Link'); },
    async close() {},
    getInfo: () => ({ usbVendorId: link.vid, usbProductId: link.pid }),
    async setSignals() {},
    async forget() {},
    addEventListener() {},
    readable: {
        getReader: () => ({
            read: () => (serialChunks.length ? Promise.resolve({ value: serialChunks.shift(), done: false }) :
                serialGone ? Promise.resolve({ value: undefined, done: true }) : new Promise((r) => serialReads.push(r))),
            async cancel() { while (serialReads.length) serialReads.shift()({ value: undefined, done: true }); },
            releaseLock() {},
            closed: new Promise(() => {}),
        }),
    },
    writable: {
        getWriter: () => ({
            write: async (data) => {
                const b = data instanceof Uint8Array ? data : new Uint8Array(data);
                if (!N.serialWrite(b)) throw new Error('The GB-Link is gone');
            },
            releaseLock() {},
            async close() {},
            ready: Promise.resolve(),
        }),
    },
};
G.navigator = {
    userAgent: 'Mozilla/5.0 (Nintendo Switch; GB-Link Companion) AppleWebKit/537.36 Chrome/120 Safari/537.36',
    language: 'en-US', languages: ['en-US', 'en'], platform: 'Switch', onLine: true, hardwareConcurrency: 4,
    clipboard: { writeText: async () => {}, readText: async () => '' },
    serial: link.kind === 'stream' ? { requestPort: async () => port, getPorts: async () => [port], addEventListener() {}, removeEventListener() {} } : undefined,
};
if (!G.navigator.serial) delete G.navigator.serial;

// ------------------------------------------------------------------ the screen (see the adapters)
G.gbo = {
    _last: '',
    show(view) {
        const text = JSON.stringify(view);
        if (text !== this._last) { this._last = text; N.setView(text); }
    },
    onAction: null,
    linkLost: null,
};
// loads the page's scripts in order, like its <script> tags
G.include = (...paths) => { for (const p of paths) N.include(p); };
// the page has loaded
G.pageLoaded = () => { fire('document', 'DOMContentLoaded'); fire(G, 'load'); };
G.__hostAction = (json) => {
    let a;
    try { a = JSON.parse(json); } catch (_) { return; }
    try { G.gbo.onAction?.(a); } catch (e) { console.error('action', e); }
};

// ------------------------------------------------------------------ the loop's timer step
G.__hostTimers = () => {
    const now = N.now();
    let ran = 0;
    for (;;) {
        let first = null;
        for (const [id, t] of timers) if (t.due <= now && (!first || t.due < first[1].due)) first = [id, t];
        if (!first || ran > 500) break;
        const [id, t] = first;
        if (t.every) t.due = Math.max(t.due + t.every, now); else timers.delete(id);
        ran++;
        try { typeof t.fn === 'function' ? t.fn(...t.args) : (0, eval)(String(t.fn)); } catch (e) { console.error('timer', e); }
    }
    let next = -1;
    for (const t of timers.values()) {
        const d = t.due - N.now();
        if (next < 0 || d < next) next = d;
    }
    return next < 0 ? -1 : Math.max(0, next);
};
G.onerror = null;
G.onunhandledrejection = null;
})();
