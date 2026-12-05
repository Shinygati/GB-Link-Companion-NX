/* SPDX-License-Identifier: GPL-3.0-only (this file's frame; the page code below is gblink.io's)
 * Pokemon TCG (tcg.gblink.io): the page's code taken from its bundle (tcg.js), with the React parts swapped for stand-ins:
 * the app component keeps its state and methods and never renders.
 */
const Pe = (o, k, v) => (Object.defineProperty(o, typeof k != "symbol" ? k + "" : k, { enumerable: true, configurable: true, writable: true, value: v }), v);
class GblComponent {
    constructor(props) { this.props = props || {}; this.state = {}; }
    setState(update, done) {
        const before = this.state;
        const part = typeof update === "function" ? update(this.state, this.props) : update;
        if (part) this.state = { ...this.state, ...part };
        Promise.resolve().then(() => {
            if (part && this.componentDidUpdate) { try { this.componentDidUpdate(this.props, before); } catch (e) { console.error(e); } }
            if (done) done();
        });
    }
    forceUpdate(done) { if (done) Promise.resolve().then(done); }
}
const xr = { Component: GblComponent, PureComponent: GblComponent };
const _ = { jsx: () => null, jsxs: () => null, Fragment: null };
const we = Pe;
const xf = 172,
    Ef = 202,
    Nf = 8,
    Bl = {
        usPerByte: 4e3,
        packetBytes: 64,
        maxPackets: 2
    };

function Pf(x) {
    const u = Math.max(0, Math.min(16777215, Math.round(x)));
    return new Uint8Array([48, u & 255, u >> 8 & 255, u >> 16 & 255, 1])
}
class Lf {
    constructor({
        write: u,
        read: l,
        onReply: a,
        log: d,
        now: v,
        opts: S
    }) {
        this.write = u, this.read = l, this.onReply = a, this.log = d || (() => {}), this.now = v || (() => performance.now()), this.o = {
            ...Bl,
            ...S || {}
        }, this.packetMs = this.o.packetBytes * this.o.usPerByte / 1e3 * 1.047, this.data = [], this.running = !1, this.inFlight = 0, this.written = 0, this.replied = 0, this.lastReplyAt = 0, this.writing = !1, this.stats = {
            writes: 0,
            maxReplyGapMs: 0,
            maxWriteMs: 0,
            starved: 0,
            maxStarvedMs: 0,
            raw00ff: 0,
            dryMs: 0,
            capHits: 0
        }
    }
    start(u) {
        this.running || (this.running = !0, u && u.length && this.data.push(...u), this.lastReplyAt = this.now(), this._readLoop(), this.fill())
    }
    stop() {
        this.running = !1
    }
    enqueue(u) {
        this.data.push(u & 255), this.fill()
    }
    get pendingData() {
        return this.data.length
    }
    get outstandingPackets() {
        return Math.ceil((this.written - this.replied) / this.o.packetBytes)
    }
    fill() {
        if (!(!this.running || this.writing)) {
            if (this.written - this.replied >= this.o.maxPackets * this.o.packetBytes) {
                const u = this.now() - this.lastReplyAt;
                if (u < 2 * this.packetMs + 100) return;
                this.stats.capHits += 1, this.log("stream_reply_missing", {
                    silentMs: Math.round(u),
                    outstanding: this.outstandingPackets
                }), this.replied = Math.max(this.replied, this.written - (this.o.maxPackets - 1) * this.o.packetBytes), this.lastReplyAt = this.now()
            }
            this._writePacket()
        }
    }
    _writePacket() {
        const u = this.o.packetBytes,
            l = new Uint8Array(u).fill(xf);
        let a = 0;
        for (; a < u && this.data.length;) {
            if (this.data[0] === Ef) {
                if (this.data.length < 2 || a + 1 >= u) break;
                l[a] = this.data.shift(), l[a + 1] = this.data.shift(), a += 2;
                continue
            }
            l[a] = this.data.shift(), a += 1
        }
        this.writing = !0, this.inFlight += 1;
        const d = this.now();
        this.written += u, this.stats.writes += 1, this.write(l).then(() => {
            const v = this.now() - d;
            this.firstWriteLogged || (this.firstWriteLogged = !0, this.log("stream_first_write", {
                ms: Math.round(v * 10) / 10
            })), v > this.stats.maxWriteMs && (this.stats.maxWriteMs = v), v > 30 && this.log("stream_slow_write", {
                ms: Math.round(v),
                outstanding: this.outstandingPackets
            })
        }, v => {
            this.log("stream_error", {
                where: "write",
                err: String(v && v.message || v)
            }), this.running = !1
        }).finally(() => {
            this.inFlight -= 1, this.writing = !1, this.fill()
        })
    }
    async _readLoop() {
        const u = [],
            l = () => {
                u.push(this.read().then(a => ({
                    bytes: a
                }), a => ({
                    err: a
                })))
            };
        for (let a = 0; a < Nf; a += 1) l();
        for (; this.running;) {
            const a = await u.shift();
            if (!this.running) return;
            if (a.err) {
                const L = a.err;
                this.log("stream_error", {
                    where: "read",
                    err: String(L && L.message || L)
                }), this.running = !1;
                return
            }
            l();
            const d = a.bytes;
            if (!d || !d.length) continue;
            const v = this.now(),
                S = v - this.lastReplyAt;
            S > this.stats.maxReplyGapMs && (this.stats.maxReplyGapMs = S);
            const P = S - this.packetMs;
            this.stats.writes > this.o.maxPackets && P > 40 && (this.stats.starved += 1, this.stats.maxStarvedMs = Math.max(this.stats.maxStarvedMs, P), this.log("stream_starved", {
                ms: Math.round(P),
                replyGapMs: Math.round(S),
                outstanding: this.outstandingPackets
            })), this.lastReplyAt = v, this.replied += d.length;
            for (let L = 0; L < d.length; L += 1)(d[L] === 0 || d[L] === 255) && (this.stats.raw00ff += 1), this.onReply(d[L]);
            this.fill()
        }
    }
}
const Dl = 71,
    bu = 66,
    Tf = 0,
    ec = 1,
    tc = 64,
    Il = {
        SET_MODE: 0,
        SET_VOLTAGE_5V: 65,
        SET_LED_COLOR: 66
    },
    Rf = {
        GB_LINK: 2
    };
class $l {
    constructor() {
        this.buffer = [], this.send_active = !1, this.isNewFirmware = !0, this.ready = !1, this.port = null, this.reader = null, this.writer = null, this._dataQueue = [], this._dataWaiters = [], this._rxState = "sync1", this._rxChannel = 0, this._rxLen = 0, this._rxBuf = null, this._rxPos = 0
    }
    static requestPort() {
        return navigator.serial.requestPort({
            filters: [{
                usbVendorId: 12259
            }, {
                usbVendorId: 4617,
                usbProductId: 45073
            }]
        })
    }
    async getDevice() {
        this.ready = !1, this.port = await $l.requestPort(), await this.port.open({
            baudRate: 115200
        }), this.writer = this.port.writable.getWriter(), this.reader = this.port.readable.getReader(), this._runReadLoop(), await this._enterGbLink(), this.ready = !0
    }
    async _enterGbLink() {
        await this._sendCommand(new Uint8Array([Il.SET_MODE, Rf.GB_LINK])), await this._sendCommand(new Uint8Array([Il.SET_VOLTAGE_5V])), await new Promise(u => setTimeout(u, 500))
    }
    async reopen() {
        if (!this.writer) throw new Error("no adapter");
        this.ready = !1, this._failWaiters("Adapter reopened"), await this._enterGbLink(), this._dataQueue = [], this.ready = !0
    }
    _failWaiters(u) {
        const l = this._dataWaiters;
        this._dataWaiters = [];
        for (const a of l) a.reject(u)
    }
    get canStream() {
        return !!this.writer
    }
    async sendCommand(u) {
        return await this._sendCommand(u), !0
    }
    writeData(u) {
        return this.send(u)
    }
    readData() {
        return this._awaitData(0)
    }
    async readBytes(u, l = 2e3) {
        return this._awaitData(l)
    }
    async _runReadLoop() {
        try {
            for (; this.reader;) {
                const {
                    value: u,
                    done: l
                } = await this.reader.read();
                if (l) break;
                if (!(!u || u.length === 0))
                    for (let a = 0; a < u.length; a++) this._feedByte(u[a])
            }
        } catch (u) {
            this.ready && console.warn("Read loop error:", u)
        }
    }
    _feedByte(u) {
        switch (this._rxState) {
            case "sync1":
                u === Dl && (this._rxState = "sync2");
                break;
            case "sync2":
                u === bu ? this._rxState = "channel" : u === Dl ? this._rxState = "sync2" : this._rxState = "sync1";
                break;
            case "channel":
                this._rxChannel = u, this._rxState = "lenLo";
                break;
            case "lenLo":
                this._rxLen = u, this._rxState = "lenHi";
                break;
            case "lenHi":
                if (this._rxLen |= u << 8, this._rxLen > tc) {
                    this._rxState = "sync1";
                    break
                }
                this._rxPos = 0, this._rxBuf = new Uint8Array(this._rxLen), this._rxLen === 0 ? (this._dispatchFrame(), this._rxState = "sync1") : this._rxState = "payload";
                break;
            case "payload":
                this._rxBuf[this._rxPos++] = u, this._rxPos >= this._rxLen && (this._dispatchFrame(), this._rxState = "sync1");
                break
        }
    }
    _dispatchFrame() {
        if (this._rxChannel !== ec) return;
        const u = this._rxBuf,
            l = this._dataWaiters.shift();
        l ? l.resolve(u) : this._dataQueue.push(u)
    }
    async _writeFrame(u, l) {
        if (!this.writer) throw new Error("Not connected");
        if (l.length > tc) throw new Error("Payload too large");
        const a = new Uint8Array(5 + l.length);
        a[0] = Dl, a[1] = bu, a[2] = u, a[3] = l.length & 255, a[4] = l.length >> 8 & 255, a.set(l, 5), await this.writer.write(a)
    }
    async _sendCommand(u) {
        const l = u instanceof Uint8Array ? u : new Uint8Array(u);
        await this._writeFrame(Tf, l)
    }
    _awaitData(u) {
        return this._dataQueue.length > 0 ? Promise.resolve(this._dataQueue.shift()) : new Promise((l, a) => {
            const d = {
                resolve: l,
                reject: a
            };
            this._dataWaiters.push(d), u > 0 && setTimeout(() => {
                const v = this._dataWaiters.indexOf(d);
                v !== -1 && (this._dataWaiters.splice(v, 1), a("Cannot connect to GB Link Cable Adapter. Please reconnect it to the PC."))
            }, u)
        })
    }
    async setLed(u, l, a, d = !0) {
        return this.ready ? (await this._sendCommand(new Uint8Array([Il.SET_LED_COLOR, u, l, a, d ? 1 : 0])), !0) : !1
    }
    async read(u, l = 2e3) {
        const a = await this._awaitData(l);
        return {
            data: new DataView(a.buffer, a.byteOffset, a.byteLength)
        }
    }
    readHex(u, l = 2e3) {
        return this.read(u, l).then(a => [...new Uint8Array(a.data.buffer, a.data.byteOffset, a.data.byteLength)].map(v => v.toString(16).padStart(2, "0")).join(""))
    }
    readString() {
        return this.read(64).then(u => new TextDecoder().decode(u.data))
    }
    sendString(u) {
        return this.send(new TextEncoder("utf-8").encode(u))
    }
    sendHex(u) {
        const l = new Uint8Array(u.match(/.{1,2}/g).map(a => parseInt(a, 16)));
        return this.send(l)
    }
    send(u) {
        return this._writeFrame(ec, u)
    }
    bufSendFunction() {
        if (this.send_active = !0, this.buffer.length === 0) {
            this.send_active = !1;
            return
        }
        const u = this.buffer.shift(),
            l = u[0],
            a = u[1];
        this.send(l).then(() => {
            setTimeout(() => this.bufSendFunction(), a)
        })
    }
    bufSend(u, l) {
        this.buffer.push([u, l]), this.send_active || this.bufSendFunction()
    }
    bufSendHex(u, l) {
        const a = new Uint8Array(u.match(/.{1,2}/g).map(d => parseInt(d, 16)));
        this.bufSend(a, l)
    }
    bufClear() {
        this.buffer = [], this.send_active = !1
    }
}
const Fl = "tcgserver.gblink.io",
    Ul = "443";
class dn {
    constructor(u, l, a) {
        this.ws = new WebSocket(u), this.ws.onmessage = (d => this.onMessage(d)).bind(this), this.ws.onerror = (d => {
            console.error("WebSocket error:", d), this.onerror(this, d)
        }).bind(this), this.ws.onclose = (d => this.onclose(this, d)).bind(this), this.onconnected = () => {}, this.onerror = () => {}, this.onclose = () => {}, this.oninfoupdate = () => {}, this.onuserinfo = () => {}, this.onrequesthandshake = () => {}, this.onbothready = () => {}, this.onstartduel = () => {}, this.onduelend = () => {}, this.onlinkbyte = () => {}, this.onmatchfound = () => {}, this.onopponentdisconnect = () => {}, this.admin = !1, this.name = l, this.cart = a, this.game_name = "", this.users = [], this.uuid = "", this.prize_count = 4, this.prizes_sent = !1, this.matchmaking = !1, this.waitForConnection()
    }
    sendRegisterMessage() {
        this.ws.send(JSON.stringify({
            type: "register",
            name: this.name,
            game: this.cart
        }))
    }
    waitForConnection() {
        this.ws.readyState === 1 ? (this.sendRegisterMessage(), this.onconnected(this)) : setTimeout(this.waitForConnection.bind(this), 100)
    }
    sendGbConnected() {
        this.ws.send(JSON.stringify({
            type: "gb_connected"
        }))
    }
    clientLog(u, l) {
        const a = JSON.stringify({
            type: "client_log",
            event: u,
            data: l === void 0 ? null : l
        });
        try {
            this.ws.readyState === 1 && this.ws.send(a)
        } catch {}
    }
    sendPresence() {
        try {
            this.ws.readyState === 1 && this.ws.send(JSON.stringify({
                type: "presence"
            }))
        } catch {}
    }
    sendLinkByte(u) {
        this.ws.send(JSON.stringify({
            type: "link_byte",
            byte: u & 255
        }))
    }
    sendCartLinkClosed(u) {
        this.ws.send(JSON.stringify({
            type: "cart_link_closed",
            ...u || {}
        }))
    }
    sendRematch() {
        this.ws.send(JSON.stringify({
            type: "rematch_ready"
        }))
    }
    sendSetPrizes(u) {
        this.ws.send(JSON.stringify({
            type: "set_prizes",
            count: u
        }))
    }
    static initiateGame(u, l) {
        const d = new dn(`wss://${Fl}:${Ul}/create`, u, l);
        return d.admin = !0, d
    }
    cancelMatchmaking() {
        this.onclose = () => {}, this.onerror = () => {}, this.ws.readyState === 1 && this.ws.send(JSON.stringify({
            type: "cancel_matchmaking"
        })), this.ws.close()
    }
    static findMatch(u, l) {
        const d = new dn(`wss://${Fl}:${Ul}/matchmake`, u, l);
        return d.matchmaking = !0, d
    }
    static joinGame(u, l, a) {
        return new dn(`wss://${Fl}:${Ul}/join/${l}`, u, a)
    }
    onMessage(u) {
        const l = JSON.parse(u.data);
        switch (l.type) {
            case "game_info":
                this.game_name = l.name, this.users = l.users, typeof l.prize_count == "number" && (this.prize_count = l.prize_count), this.prizes_sent = !!l.prizes_sent, typeof l.matchmaking == "boolean" && (this.matchmaking = l.matchmaking), l.admin_uuid && (this.admin = l.admin_uuid === this.uuid), Array.isArray(l.play_log) && (this.play_log = l.play_log), this.oninfoupdate(this);
                break;
            case "user_info":
                this.uuid = l.uuid, this.onuserinfo(this);
                break;
            case "request_handshake":
                this.onrequesthandshake(this);
                break;
            case "both_ready":
                typeof l.prize_count == "number" && (this.prize_count = l.prize_count), this.onbothready(this, l);
                break;
            case "start_duel":
                typeof l.prize_count == "number" && (this.prize_count = l.prize_count), this.onstartduel(this, l);
                break;
            case "duel_end":
                this.onduelend(this, l);
                break;
            case "play_log":
                this.onplaylog && typeof l.line == "string" && this.onplaylog(this, l.line, l.index, l.active);
                break;
            case "link_byte":
                typeof l.byte == "number" && this.onlinkbyte(this, l.byte);
                break;
            case "match_found":
                this.game_name = l.name, this.users = l.users || [], this.admin = l.admin_uuid === this.uuid, this.onmatchfound(this, l);
                break;
            case "opponent_disconnect":
                this.onopponentdisconnect(this, l);
                break;
            case "error":
                this.onerror(this, l);
                break;
            default:
                console.warn("Unknown message type:", l == null ? void 0 : l.type);
                break
        }
    }
}
class Mf extends xr.Component {
    constructor() {
        super(...arguments);
        we(this, "STATE_WAITING", 0);
        we(this, "STATE_READY", 1);
        we(this, "STATE_DUELING", 2);
        we(this, "STATE_WINNER", 3);
        we(this, "STATE_LOSER", 4)
    }
    statusLabel(l) {
        switch (l) {
            case this.STATE_READY:
                return "Ready";
            case this.STATE_DUELING:
                return "Dueling";
            case this.STATE_WINNER:
                return "Winner";
            case this.STATE_LOSER:
                return "Defeated";
            default:
                return this.props.user.gb_connected ? "Linked" : null
        }
    }
    markClass(l) {
        switch (l) {
            case this.STATE_READY:
                return "is-ready";
            case this.STATE_DUELING:
                return "is-dueling";
            case this.STATE_WINNER:
                return "is-winner";
            case this.STATE_LOSER:
                return "is-loser";
            default:
                return this.props.user.gb_connected ? "is-ready" : ""
        }
    }
    render() {
        const l = this.props.user,
            a = this.props.currentUserUuid != null && l.uuid === this.props.currentUserUuid,
            d = l.name || "Trainer",
            v = d === "Trainer" ? "…" : d,
            S = l.is_prize_master ? `Host · ${this.props.prizeCount||4} prizes` : "Challenger",
            P = l.state,
            L = this.statusLabel(P);
        return _.jsxs("div", {
            className: `player-card ${a?"is-me":""}`,
            children: [_.jsx("div", {
                className: `player-mark ${this.markClass(P)}`,
                "aria-hidden": "true"
            }), _.jsxs("div", {
                className: "player-name",
                children: [v, a ? _.jsx("span", {
                    className: "player-you",
                    children: "You"
                }) : null]
            }), _.jsx("div", {
                className: "player-role",
                children: S
            }), L ? _.jsx("div", {
                className: `player-status ${this.markClass(P)}`,
                children: L
            }) : null, l.rematch_ready ? _.jsx("div", {
                className: "player-status is-ready",
                children: "Ready for rematch"
            }) : null, _.jsxs("div", {
                className: "player-active",
                children: [_.jsx("span", {
                    className: "player-label",
                    children: "Active"
                }), _.jsx("span", {
                    "data-active-for": l.uuid,
                    children: l.active || "—"
                })]
            }), _.jsxs("div", {
                className: "player-wins",
                children: ["Wins ", _.jsx("b", {
                    children: l.num_wins ?? 0
                })]
            })]
        })
    }
}
const nc = [".", "..", "..."];
class zf extends xr.Component {
    constructor(u) {
        super(u), this.state = {
            copied: !1,
            ellipsisIndex: 0
        }
    }
    componentDidMount() {
        this.timer = setInterval(() => {
            this.setState(u => ({
                ellipsisIndex: (u.ellipsisIndex + 1) % nc.length
            }))
        }, 500)
    }
    componentWillUnmount() {
        this.timer && clearInterval(this.timer)
    }
    handleCopy() {
        navigator.clipboard.writeText(this.props.game_code).then(() => {
            this.setState({
                copied: !0
            }), setTimeout(() => this.setState({
                copied: !1
            }), 2e3)
        })
    }
    renderStatus() {
        const u = this.props.users || [],
            l = nc[this.state.ellipsisIndex];
        return u.length < 2 ? _.jsxs("p", {
            children: ["Waiting for the other player", l]
        }) : null
    }
    render() {
        const l = [...this.props.users || []].sort((a, d) => {
            const v = a.uuid === this.props.uuid,
                S = d.uuid === this.props.uuid;
            return v === S ? 0 : v ? -1 : 1
        });
        return this.props.isMatchmaking ? _.jsxs("div", {
            children: [_.jsx("div", {
                className: "screen-label",
                children: "Opponent found"
            }), _.jsx("div", {
                className: "code-badge is-static",
                children: this.props.game_code
            }), _.jsx("p", {
                className: "code-hint",
                children: "Matched with a random opponent"
            }), _.jsx(Wl, {
                users: l,
                uuid: this.props.uuid,
                prizeCount: this.props.prizeCount
            })]
        }) : _.jsxs("div", {
            children: [_.jsx("div", {
                className: "screen-label",
                children: "Lobby"
            }), _.jsx("button", {
                type: "button",
                className: "code-badge",
                onClick: () => this.handleCopy(),
                title: "Click to copy",
                children: this.props.game_code
            }), _.jsx("p", {
                className: "code-hint",
                children: this.state.copied ? "Copied!" : "Share this code with your opponent"
            }), _.jsx(Wl, {
                users: l,
                uuid: this.props.uuid,
                prizeCount: this.props.prizeCount
            }), _.jsx("div", {
                className: "lobby-status",
                children: this.renderStatus()
            })]
        })
    }
}

function Wl({
    users: x,
    uuid: u,
    prizeCount: l
}) {
    const a = [];
    return x.forEach((d, v) => {
        v > 0 && a.push(_.jsx("div", {
            className: "players-vs",
            "aria-hidden": "true",
            children: "VS"
        }, `vs${v}`)), a.push(_.jsx(Mf, {
            user: d,
            currentUserUuid: u,
            prizeCount: l
        }, d.uuid || d.name))
    }), _.jsx("div", {
        className: "players",
        children: a
    })
}
class jf extends xr.Component {
    constructor(u) {
        super(u), this.state = {
            game_code: "",
            prizes: 4,
            screen: "mode"
        }
    }
    renderModeSelect() {
        return _.jsxs("div", {
            className: "connect",
            children: [_.jsx("div", {
                className: "container",
                children: _.jsxs("div", {
                    className: "row justify-content-center",
                    children: [_.jsx("div", {
                        className: "col-12 col-sm-6 mb-3",
                        children: _.jsx("div", {
                            className: "card custom-card h-100",
                            children: _.jsxs("div", {
                                className: "card-body",
                                children: [_.jsx("div", {
                                    className: "card-title",
                                    children: _.jsx("h4", {
                                        children: "Find match"
                                    })
                                }), _.jsxs("div", {
                                    className: "card-text",
                                    children: [_.jsx("p", {
                                        children: "Duel a random opponent who is also looking for a match."
                                    }), _.jsx("button", {
                                        type: "button",
                                        className: "btn btn-lg btn-secondary",
                                        onClick: () => this.props.onFindMatch(),
                                        children: "Find Match"
                                    })]
                                })]
                            })
                        })
                    }), _.jsx("div", {
                        className: "col-12 col-sm-6 mb-3",
                        children: _.jsx("div", {
                            className: "card custom-card h-100",
                            children: _.jsxs("div", {
                                className: "card-body",
                                children: [_.jsx("div", {
                                    className: "card-title",
                                    children: _.jsx("h4", {
                                        children: "Private lobby"
                                    })
                                }), _.jsxs("div", {
                                    className: "card-text",
                                    children: [_.jsx("p", {
                                        children: "Create a lobby with a code, or join a friend’s."
                                    }), _.jsx("button", {
                                        type: "button",
                                        className: "btn btn-lg btn-secondary",
                                        onClick: () => this.setState({
                                            screen: "private"
                                        }),
                                        children: "Private Lobby"
                                    })]
                                })]
                            })
                        })
                    })]
                })
            }), _.jsx("hr", {}), _.jsx("p", {
                className: "lead",
                style: {
                    fontSize: "1rem"
                },
                children: "Your trainer name comes from the Game Boy after the link handshake."
            })]
        })
    }
    render() {
        return this.state.screen !== "private" ? this.renderModeSelect() : _.jsxs("div", {
            className: "connect",
            children: [_.jsx("div", {
                className: "container",
                children: _.jsxs("div", {
                    className: "row",
                    children: [_.jsx("div", {
                        className: "col-12 col-sm-6 mb-3",
                        children: _.jsx("div", {
                            className: "card custom-card",
                            children: _.jsxs("div", {
                                className: "card-body",
                                children: [_.jsx("div", {
                                    className: "card-title",
                                    children: _.jsx("h4", {
                                        children: "Create game"
                                    })
                                }), _.jsxs("div", {
                                    className: "card-text",
                                    children: [_.jsx("p", {
                                        children: "Host a lobby and share the code with your opponent."
                                    }), _.jsxs("div", {
                                        className: "prize-picker",
                                        children: [_.jsx("p", {
                                            className: "prize-picker-label",
                                            children: "Prize cards"
                                        }), _.jsx("div", {
                                            className: "prize-picker-row",
                                            role: "radiogroup",
                                            "aria-label": "Prize cards",
                                            children: [2, 3, 4, 5, 6].map(u => _.jsx("button", {
                                                type: "button",
                                                role: "radio",
                                                "aria-checked": this.state.prizes === u,
                                                className: `btn prize-btn ${this.state.prizes===u?"is-selected":""}`,
                                                onClick: () => this.setState({
                                                    prizes: u
                                                }),
                                                children: u
                                            }, u))
                                        })]
                                    }), _.jsx("button", {
                                        type: "button",
                                        className: "btn btn-lg btn-secondary create-btn",
                                        onClick: () => this.props.onCreateGame(this.state.prizes),
                                        children: "Create"
                                    })]
                                })]
                            })
                        })
                    }), _.jsx("div", {
                        className: "col-12 col-sm-6 mb-3",
                        children: _.jsx("div", {
                            className: "card custom-card",
                            children: _.jsxs("div", {
                                className: "card-body",
                                children: [_.jsx("div", {
                                    className: "card-title",
                                    children: _.jsx("h4", {
                                        children: "Join game"
                                    })
                                }), _.jsxs("div", {
                                    className: "card-text",
                                    children: [_.jsx("input", {
                                        type: "text",
                                        className: "form-control game-code-input",
                                        placeholder: "ABCD",
                                        maxLength: 4,
                                        value: this.state.game_code,
                                        onChange: u => this.setState({
                                            game_code: u.target.value.toUpperCase()
                                        }),
                                        onKeyUp: u => {
                                            u.key === "Enter" && this.props.onJoinGame(this.state.game_code)
                                        }
                                    }), _.jsx("button", {
                                        type: "button",
                                        className: "btn btn-lg btn-secondary",
                                        onClick: () => this.props.onJoinGame(this.state.game_code),
                                        children: "Join"
                                    })]
                                })]
                            })
                        })
                    })]
                })
            }), _.jsx("button", {
                type: "button",
                className: "btn btn-sm btn-outline-secondary",
                onClick: () => this.setState({
                    screen: "mode"
                }),
                children: "Back"
            })]
        })
    }
}
const Af = !1;
class Of extends xr.Component {
    render() {
        const u = this.props.currentUserUuid || this.props.uuid,
            l = [...this.props.users || []].sort((d, v) => {
                const S = d.uuid === u,
                    P = v.uuid === u;
                return S === P ? 0 : S ? -1 : 1
            }),
            a = Af;
        return _.jsxs("div", {
            children: [_.jsx("div", {
                className: "screen-label",
                children: "Link duel"
            }), _.jsx("div", {
                className: "code-badge is-static",
                children: this.props.game_code
            }), _.jsx(Wl, {
                users: l,
                uuid: u,
                prizeCount: this.props.prizeCount
            }), a]
        })
    }
}
const un = 172,
    Cr = {
        tcg: {
            key: "tcg",
            title: "Pokémon TCG",
            master: 41,
            slave: 18,
            nameAndDeck: 76
        },
        gb2: {
            key: "gb2",
            title: "Pokémon Card GB2",
            subtitle: "GR-dan Sanjou!",
            master: 146,
            slave: 33,
            nameAndDeck: 136
        }
    },
    Hl = "tcg";

function rc(x) {
    return (x & 255).toString(16).padStart(2, "0")
}
const Df = 1,
    ut = "games",
    cn = "roms",
    If = (() => {
        const x = new Uint32Array(256);
        for (let u = 0; u < 256; u++) {
            let l = u;
            for (let a = 0; a < 8; a++) l = l & 1 ? l >>> 1 ^ 3988292384 : l >>> 1;
            x[u] = l >>> 0
        }
        return x
    })();

function Ff(x) {
    let u = 4294967295;
    for (let l = 0; l < x.length; l++) u = If[(u ^ x[l]) & 255] ^ u >>> 8;
    return ((u ^ 4294967295) >>> 0).toString(16).padStart(8, "0")
}
class Jf {
    constructor(u) {
        this.dbName = u
    }
    _open() {
        return new Promise((u, l) => {
            const a = indexedDB.open(this.dbName, Df);
            a.onupgradeneeded = () => {
                a.result.createObjectStore(ut, {
                    keyPath: "id"
                }), a.result.createObjectStore(cn)
            }, a.onsuccess = () => u(a.result), a.onerror = () => l(a.error)
        })
    }
    async _run(u, l, a) {
        const d = await this._open();
        try {
            return await new Promise((v, S) => {
                const P = d.transaction(u, l);
                let L;
                a(P, B => {
                    L = B
                }), P.oncomplete = () => v(L), P.onerror = () => S(P.error), P.onabort = () => S(P.error)
            })
        } finally {
            d.close()
        }
    }
    async list() {
        try {
            return (await this._run([ut], "readonly", (l, a) => {
                l.objectStore(ut).getAll().onsuccess = d => a(d.target.result)
            }) ?? []).sort((l, a) => a.playedAt - l.playedAt)
        } catch {
            return []
        }
    }
    async get(u) {
        try {
            return await this._run([ut, cn], "readonly", (l, a) => {
                l.objectStore(ut).get(u).onsuccess = d => {
                    const v = d.target.result;
                    v && (l.objectStore(cn).get(u).onsuccess = S => a(S.target.result ? {
                        ...v,
                        rom: new Uint8Array(S.target.result)
                    } : null))
                }
            }) ?? null
        } catch {
            return null
        }
    }
    async put({
        id: u,
        name: l,
        title: a,
        rom: d,
        save: v,
        saveSize: S = 0,
        unsaved: P = !1,
        battery: L = !1,
        english: B = null
    }) {
        try {
            const W = Date.now();
            return await this._run([ut, cn], "readwrite", G => {
                const Q = G.objectStore(ut);
                Q.get(u).onsuccess = ie => {
                    const te = ie.target.result;
                    te || G.objectStore(cn).put(d.buffer.slice(d.byteOffset, d.byteOffset + d.byteLength), u), Q.put({
                        id: u,
                        name: l,
                        title: a,
                        romSize: d.length,
                        save: v,
                        saveSize: S,
                        unsaved: P,
                        battery: L,
                        english: B,
                        addedAt: (te == null ? void 0 : te.addedAt) ?? W,
                        playedAt: W
                    })
                }
            }), !0
        } catch {
            return !1
        }
    }
    async _change(u, l) {
        try {
            return await this._run([ut], "readwrite", a => {
                const d = a.objectStore(ut);
                d.get(u).onsuccess = v => {
                    const S = v.target.result;
                    S && (l(S), d.put(S))
                }
            }), !0
        } catch {
            return !1
        }
    }
    updateSave(u, l) {
        return this._change(u, a => {
            a.save = l, a.unsaved = !0
        })
    }
    markDownloaded(u) {
        return this._change(u, l => {
            l.unsaved = !1
        })
    }
    async remove(u) {
        try {
            return await this._run([ut, cn], "readwrite", l => {
                l.objectStore(ut).delete(u), l.objectStore(cn).delete(u)
            }), !0
        } catch {
            return !1
        }
    }
}
const Uf = "6c933a14",
    Bf = "patches/pokemon-card-gb2-english.ips";

function Wf(x) {
    return String.fromCharCode(...x.subarray(308, 323)).replace(/\0.*$/, "")
}

function Hf(x) {
    const u = Wf(x);
    return u.startsWith("POKECARD") ? {
        title: "Pokémon Trading Card Game",
        cart: "tcg"
    } : u.startsWith("POKEMON-CG2") ? Ff(x) === Uf ? {
        title: "Pokémon Card GB2 (Japanese)",
        cart: "gb2",
        english: {
            title: "Pokémon Card GB2 (English)",
            patch: `./${Bf}`
        }
    } : {
        title: "Pokémon Card GB2",
        cart: "gb2"
    } : u.startsWith("POKEMON CARD GB") ? {
        error: "The Japanese Pokémon Card GB isn't supported. Load Pokémon Trading Card Game (USA or Europe) or Pokémon Card GB2."
    } : null
}
const Gf = 18.5,
    ic = "gblink.pokemontcg.game";

function $f() {
    try {
        const x = localStorage.getItem(ic);
        return Cr[x] ? x : Hl
    } catch {
        return Hl
    }
}
const Vf = 8;
class Qf extends xr.Component {
    constructor(l) {
        super(l);
        we(this, "StateStart", "Start");
        we(this, "StateConnecting", "Connecting");
        we(this, "StateConnect", "Connect");
        we(this, "StateJoiningGame", "JoiningGame");
        we(this, "StateMatchmaking", "Matchmaking");
        we(this, "StateLobby", "Lobby");
        we(this, "StateHandshaking", "Handshaking");
        we(this, "StateReady", "Ready");
        we(this, "StateDueling", "Dueling");
        we(this, "StateBetween", "Between");
        we(this, "StateError", "Error");
        we(this, "EmulatorFreeStates", ["Start", "Connecting", "Connect", "Error"]);
        this.state = {
            state: this.StateStart,
            name: "",
            game_code: "",
            users: [],
            uuid: "",
            admin: !1,
            gbConnected: !1,
            errorMessage: "",
            prizeMasterUuid: null,
            prizeCount: 4,
            prizesSent: !1,
            prizesConfirmed: !1,
            statusHint: "",
            cart: $f()
        }, this.serial = null, this.gb = null, this.emulator = null, this.handshakeStarted = !1, this._linkReady = !1, this._slaveLocked = !1, this._relayActive = !1, this._relayShouldRun = !1, this._pendingFromServer = [], this._relayTicks = 0, this._relayForwarded = 0, this._peerHoldTicks = 0, this._queuedUi = null, this._nextClockAt = 0, this._announcedLink = !1, this._announcePending = !1, this._clockWorker = null, this._clockWaitId = 0, this._transferBusy = !1, this._idleStreak = 0, this._heldFromServer = [], this._clockGaps = 0, this._lastOutStarted = 0, this._relayEpoch = 0, this._clockAudio = null, this._audioNode = null, this._tickWaiting = !1, this._logicalSent = 0, this._wireEscaped = !1
    }
    _cart() {
        return Cr[this.state.cart] || Cr[Hl]
    }
    _pastNameAndDeck() {
        return this._logicalSent >= this._cart().nameAndDeck
    }
    handleChooseCart(l) {
        if (Cr[l]) {
            try {
                localStorage.setItem(ic, l)
            } catch {}
            this.setState({
                cart: l
            })
        }
    }
    componentDidMount() {
        this._startStallWatch(), this._startPresence()
    }
    _startPresence() {
        const a = () => {
            this.gb && document.visibilityState === "visible" && this.gb.sendPresence()
        };
        setInterval(a, 6e4), document.addEventListener("visibilitychange", () => {
            a(), this._syncWakeLock()
        })
    }
    _syncWakeLock() {
        if (!("wakeLock" in navigator)) return;
        const l = this.gb && this.gb.ws,
            a = !!l && l.readyState <= 1 && document.visibilityState === "visible";
        if (a && !this._wakeLock && !this._wakeLockPending) this._wakeLockPending = !0, navigator.wakeLock.request("screen").then(d => {
            this._wakeLock = d, d.addEventListener("release", () => {
                this._wakeLock === d && (this._wakeLock = null)
            }), this._syncWakeLock()
        }).catch(() => {}).finally(() => {
            this._wakeLockPending = !1
        });
        else if (!a && this._wakeLock) {
            const d = this._wakeLock;
            this._wakeLock = null, d.release().catch(() => {})
        }
    }
    componentDidUpdate(l, a) {
        this._syncWakeLock(), this.emulator && a.state !== this.state.state && (this.emulator.setLocked(!this.EmulatorFreeStates.includes(this.state.state)), this.state.state === this.StateStart && this.emulator.hasGame && this.serial && this.setState({
            state: this.StateConnect,
            gbConnected: !1
        })), this._recentEvents && this._relayShouldRun && (this._recentEvents.push(`${Math.round(performance.now())}:render`), this._recentEvents.length > 12 && this._recentEvents.shift())
    }
    _startStallWatch() {
        let l = performance.now();
        this._recentEvents = [], setInterval(() => {
            const a = performance.now(),
                d = a - l - 10;
            l = a, d > 40 && this._relayShouldRun && (this._mainStalls = (this._mainStalls || 0) + 1, this._mainStalls <= 30 && this._dlog("main_stall", {
                ms: Math.round(d),
                hidden: document.visibilityState,
                recent: this._recentEvents.slice(-6)
            }))
        }, 10)
    }
    async handleStartClick(l = "usb") {
        this._primeAudioClock(), this._useSerialNext && (l = "serial"), this._dlog("adapter_connect_click", {
            kind: l
        }), this.setState({
            state: this.StateConnecting,
            errorMessage: "",
            statusHint: ""
        });
        try {
            await this._openAdapter(l)
        } catch (a) {
            if (this._dlog("adapter_failed", {
                    kind: l,
                    err: String(a && a.message || a)
                }), !this._shouldTrySerial(l, a)) {
                this.setState({
                    state: this.StateStart,
                    errorMessage: "Failed to connect the USB adapter."
                });
                return
            }
            await this._closeFailedUsb(), this._dlog("adapter_fallback_serial", {});
            try {
                await this._openAdapter("serial")
            } catch (d) {
                this._dlog("adapter_failed", {
                    kind: "serial",
                    err: String(d && d.message || d)
                }), d && d.name === "SecurityError" ? (this._useSerialNext = !0, this.setState({
                    state: this.StateStart,
                    errorMessage: "Almost there: click Connect USB once more."
                })) : this.setState({
                    state: this.StateStart,
                    errorMessage: "Failed to connect the USB adapter."
                });
                return
            }
        }
        this._useSerialNext = !1, this.setState({
            state: this.StateConnect,
            gbConnected: !1
        })
    }
    handleEmulatorClick() {
        if (this._primeAudioClock(), this.emulator) {
            this.emulator.open();
            return
        }
        this.setState({
            emulatorLoading: !0,
            errorMessage: ""
        }), Promise.all([Wu(() => import("./EmulatorPanel-H-TeNVVI.js"), [], location.href), Wu(() => import("./EmulatedAdapter-Spu-Z7IS.js"), [], location.href)]).then(([{
            EmulatorPanel: l
        }, {
            EmulatedAdapter: a
        }]) => (this.emulator = new l(document.getElementById("emu-host"), {
            game: {
                name: "Pokémon TCG",
                files: ".gbc",
                saves: !0,
                hint: "The .gbc file of your Pokémon Trading Card Game or Pokémon Card GB2 cartridge, and its .sav if you have one. They stay on this device. Pokémon Card GB2 can play in English or Japanese.",
                identify: Hf
            },
            createAdapter: d => new a(d),
            emulatorUrl: "./emulator/",
            workletUrl: "./emulator/audio-worklet.js",
            storeName: "gblink-pokemontcg-emulator",
            buttonClass: "btn btn-secondary",
            onStart: (d, v) => this.handleEmulatorStart(d, v),
            onClose: () => this.handleEmulatorClose()
        }), this.emulator.setLocked(!this.EmulatorFreeStates.includes(this.state.state)), this.emulator.open())).catch(l => {
            console.error("Emulator unavailable:", l), this.setState({
                emulatorError: "The emulator could not be loaded in this browser."
            })
        }).finally(() => {
            this.setState({
                emulatorLoading: !1
            })
        })
    }
    async handleEmulatorStart(l, a) {
        this._dlog("emulator_start", {
            cart: a.cart
        });
        const d = new Di;
        this.serial = d, this.setState({
            state: this.StateConnecting,
            cart: a.cart,
            errorMessage: "",
            statusHint: ""
        });
        try {
            await d.useDevice(l), await this._configureAdapterTiming()
        } catch (v) {
            if (this.serial !== d) return;
            this._dlog("adapter_failed", {
                kind: "emulator",
                err: String(v && v.message || v)
            }), this.serial = null, this.setState({
                state: this.StateStart,
                errorMessage: "The emulated Game Boy could not be linked up."
            });
            return
        }
        this.serial === d && this.setState({
            state: this.StateConnect,
            gbConnected: !1
        })
    }
    handleEmulatorClose() {
        this.serial = null, this.setState({
            state: this.StateStart,
            gbConnected: !1
        })
    }
    async _openAdapter(l) {
        this.serial = l === "serial" ? new $l : new Di, await this.serial.getDevice(), await this._configureAdapterTiming(), this._dlog("adapter_ready", {
            kind: l
        })
    }
    _shouldTrySerial(l, a) {
        if (l !== "usb" || !("serial" in navigator) || a && a.name === "NotFoundError") return !1;
        const d = this.serial && this.serial.device;
        return !!(d && (d.vendorId === 12259 || d.vendorId === 4617 && d.productId === 45073))
    }
    async _closeFailedUsb() {
        const l = this.serial && this.serial.device;
        try {
            l && l.opened && await l.close()
        } catch {}
    }
    async _configureAdapterTiming() {
        const l = this.serial;
        if (l) try {
            await l.sendCommand(Pf(Bl.usPerByte)) ? this._dlog("adapter_timing", {
                usPerByte: Bl.usPerByte
            }) : this._dlog("adapter_timing_skipped", {
                newFirmware: !!l.isNewFirmware
            })
        } catch (a) {
            this._dlog("adapter_timing_failed", {
                err: String(a && a.message || a)
            })
        }
    }
    async _reopenAdapterAfterDuel() {
        const l = this.serial;
        if (!(!l || typeof l.reopen != "function")) try {
            await l.reopen(), await this._configureAdapterTiming(), this._dlog("adapter_reopened", {})
        } catch (a) {
            this._dlog("adapter_reopen_failed", {
                err: String(a && a.message || a)
            }), this.setState({
                statusHint: "Adapter needs reconnecting: reload the page and click Connect USB."
            })
        }
    }
    handleCreateGame(l = 4) {
        const a = Math.max(2, Math.min(6, Number(l) || 4));
        this._dlog("create_game_click", {
            prizes: a
        }), this._primeAudioClock(), this.setState({
            state: this.StateJoiningGame,
            admin: !0,
            name: "Trainer",
            prizeCount: a,
            isMatchmaking: !1
        }), this.gb = dn.initiateGame("Trainer", this.state.cart), this.setGbCallbacks()
    }
    handleFindMatch(l = "") {
        this._dlog("find_match_click", {}), this._primeAudioClock(), this.setState({
            state: this.StateMatchmaking,
            admin: !1,
            name: "Trainer",
            isMatchmaking: !0,
            prizeCount: 4,
            game_code: "",
            users: [],
            matchHint: l,
            errorMessage: ""
        }), this.gb = dn.findMatch("Trainer", this.state.cart), this.setGbCallbacks()
    }
    handleCancelMatchmaking() {
        this._dlog("find_match_cancel", {}), this.gb && (this.gb.cancelMatchmaking(), this.gb = null), this.setState({
            state: this.StateConnect,
            isMatchmaking: !1,
            matchHint: ""
        })
    }
    gbMatchFound(l) {
        this._dlog("match_found", {
            game: l.game_name,
            host: l.admin
        }), this.handshakeStarted = !1, this._slaveLocked = !1, this._linkReady = !1, this._relayShouldRun = !1, this._playLines = [], this.setState({
            game_code: l.game_name,
            users: l.users,
            admin: l.admin,
            state: this.StateLobby,
            isMatchmaking: !0,
            matchHint: "",
            statusHint: ""
        })
    }
    gbOpponentDisconnect() {
        if (this._dlog("opponent_left_queue_again", {}), this.stopRelay(), this.gb) {
            this.gb.onclose = () => {}, this.gb.onerror = () => {};
            try {
                this.gb.ws.close()
            } catch {}
            this.gb = null
        }
        this.handleFindMatch("Your opponent left. Finding a new one…")
    }
    handleJoinGame(l) {
        if (this._dlog("join_game_click", {
                game_code: l
            }), this._primeAudioClock(), !l || l.length !== 4) {
            this.setState({
                errorMessage: "Lobby code must be 4 letters"
            });
            return
        }
        this.setState({
            state: this.StateJoiningGame,
            admin: !1,
            name: "Trainer",
            game_code: l,
            isMatchmaking: !1
        }), this.gb = dn.joinGame("Trainer", l, this.state.cart), this.setGbCallbacks()
    }
    setGbCallbacks() {
        this.gb.onconnected = this.gbConnected.bind(this), this.gb.oninfoupdate = this.gbInfoUpdate.bind(this), this.gb.onuserinfo = this.gbUserInfo.bind(this), this.gb.onrequesthandshake = this.gbRequestHandshake.bind(this), this.gb.onbothready = this.gbBothReady.bind(this), this.gb.onstartduel = this.gbStartDuel.bind(this), this.gb.onduelend = this.gbDuelEnd.bind(this), this.gb.onlinkbyte = this.gbLinkByte.bind(this), this.gb.onplaylog = (l, a, d, v) => {
            this._addPlayLine(a, d), this._paintActive(v)
        }, this.gb.onerror = this.gbError.bind(this), this.gb.onclose = this.gbClosed.bind(this), this.gb.onmatchfound = this.gbMatchFound.bind(this), this.gb.onopponentdisconnect = this.gbOpponentDisconnect.bind(this)
    }
    gbConnected(l) {
        l.matchmaking && !l.game_name || (this.state.admin && this.gb && this.gb.sendSetPrizes(this.state.prizeCount || 4), this.handshakeStarted = !1, this._slaveLocked = !1, this._linkReady = !1, this._relayShouldRun = !1, this.setState({
            game_code: l.game_name,
            users: l.users,
            state: this.StateLobby,
            statusHint: ""
        }))
    }
    gbUserInfo(l) {
        this.setState({
            uuid: l.uuid
        })
    }
    _paintPlayerInfo(l) {
        try {
            for (const a of l || []) a.active !== void 0 && this._setInfo("active", a.uuid, a.active || "—")
        } catch {}
    }
    _paintActive(l) {
        if (l)
            for (const [a, d] of Object.entries(l)) this._setInfo("active", a, d || "—")
    }
    _setInfo(l, a, d) {
        for (const v of document.querySelectorAll(`[data-${l}-for="${a}"]`)) v.textContent !== d && (v.textContent = d)
    }
    _addPlayLine(l, a) {
        if (this._playLines = this._playLines || [], Number.isInteger(a) && a >= 0) {
            if (a < this._playLines.length) return;
            this._playLines[a] = l
        } else this._playLines.push(l);
        this._paintPlayLog()
    }
    _paintPlayLog() {
        const l = this._playEl;
        if (!l) return;
        const a = this._playLines || [];
        l.style.display = a.length ? "" : "none";
        const d = l.querySelector("ol");
        if (d) {
            for (; d.children.length > a.length;) d.removeChild(d.lastChild);
            for (let v = d.children.length; v < a.length; v += 1) {
                const S = document.createElement("li");
                S.textContent = a[v], a[v].startsWith("—") && (S.className = "play-turn"), d.appendChild(S)
            }
            d.scrollTop = d.scrollHeight
        }
    }
    _playLogPanel() {
        return _.jsxs("div", {
            className: "play-log",
            style: {
                display: "none"
            },
            ref: l => {
                this._playEl = l, l && this._paintPlayLog()
            },
            children: [_.jsx("div", {
                className: "screen-label",
                children: "Play log"
            }), _.jsx("ol", {})]
        })
    }
    gbInfoUpdate(l) {
        const a = Array.isArray(l.users) ? [...l.users] : [];
        this._paintPlayerInfo(a), Array.isArray(l.play_log) && l.play_log.length > (this._playLines || []).length && (this._playLines = [...l.play_log], this._paintPlayLog());
        const d = {
            game_code: l.game_name,
            users: a
        };
        typeof l.prize_count == "number" && (d.prizeCount = l.prize_count), d.prizesSent = !!l.prizes_sent;
        const v = a.find(S => S.uuid === this.state.uuid);
        if (v && v.name && v.name !== "Trainer" && (d.name = v.name), this.handshakeStarted || this._relayShouldRun || this._slaveLocked) {
            this._queuedUi = {
                ...this._queuedUi || {},
                ...d
            };
            const S = d.name && d.name !== this.state.name,
                P = a.length !== (this.state.users || []).length || a.some((L, B) => {
                    const W = (this.state.users || [])[B];
                    return !W || W.name !== L.name || W.uuid !== L.uuid
                });
            (S || P) && this.setState({
                name: d.name || this.state.name,
                users: a
            });
            return
        }
        this.setState(d)
    }
    gbClosed(l, a) {
        l === this.gb && (this._dlog("server_closed", {
            code: a && a.code,
            state: this.state.state
        }), this.stopRelay(), this._syncWakeLock(), !(this.state.state === this.StateError || this.state.state === this.StateBetween) && this.setState({
            state: this.StateError,
            errorMessage: "Connection to the server was lost."
        }))
    }
    gbError(l, a) {
        this._dlog("server_error", {
            msg: a && a.msg
        }), this.stopRelay(), this.setState({
            state: this.StateError,
            errorMessage: a && a.msg || "Connection error"
        })
    }
    _dlog(l, a) {
        try {
            this._recentEvents && l !== "main_stall" && (this._recentEvents.push(`${Math.round(performance.now())}:${l}`), this._recentEvents.length > 12 && this._recentEvents.shift());
            const d = Math.round(performance.now());
            window.GB_DLOG_CONSOLE && console.debug(`[dlog +${d}ms] ${l}`, a === void 0 ? "" : a);
            const v = {
                t: d,
                ...a && typeof a == "object" ? a : a === void 0 ? {} : {
                    v: a
                }
            };
            if (this._dlogPending = this._dlogPending || [], this.gb && this.gb.ws && this.gb.ws.readyState === 1) {
                for (; this._dlogPending.length;) {
                    const S = this._dlogPending.shift();
                    this.gb.clientLog(S.event, S.payload)
                }
                this.gb.clientLog(l, v)
            } else this._dlogPending.length < 300 && this._dlogPending.push({
                event: l,
                payload: v
            });
            this._dlogErrHooked || (this._dlogErrHooked = !0, window.addEventListener("error", S => this._dlog("window_error", {
                msg: String(S.message),
                at: `${S.filename}:${S.lineno}`
            })), window.addEventListener("unhandledrejection", S => this._dlog("unhandled_rejection", {
                reason: String(S.reason && S.reason.message || S.reason)
            })), document.addEventListener("visibilitychange", () => this._dlog("visibility", {
                state: document.visibilityState
            })))
        } catch {}
    }
    gbRequestHandshake() {
        this.handshakeStarted || (this.handshakeStarted = !0, this._playLines = [], this._paintPlayLog(), this._pulseCount = 0, this._pulseErrors = 0, this._pulseReopens = 0, this._pulseLast = performance.now(), this._dlog("request_handshake", {
            appState: this.state.state,
            serial: !!this.serial
        }), this.setState({
            state: this.StateHandshaking,
            prizesConfirmed: !0,
            prizeCount: this.state.prizeCount || 4,
            statusHint: ""
        }, () => this.attemptSlaveHandshake()))
    }
    async _readPulseReply() {
        let l = new Uint8Array(0);
        for (let a = 0; a < 6; a += 1) {
            if (l = await this.serial.readBytes(64, 3e3), l && l.length === 1) return l;
            this._dlog("pulse_stale", {
                len: l ? l.length : 0,
                first: Array.from((l || []).slice(0, 4)).map(d => d.toString(16).padStart(2, "0"))
            })
        }
        return l
    }
    attemptSlaveHandshake() {
        if (!this.serial || !this.gb) return;
        const {
            master: l,
            slave: a
        } = this._cart(), d = () => {
            if (!this.handshakeStarted || this._slaveLocked || this.state.gbConnected || this.state.state !== this.StateHandshaking) return;
            const v = performance.now();
            this.serial.sendHex(rc(l)).then(() => (this._pulseSentAt = performance.now(), this._pulseWriteMs = this._pulseSentAt - v, this._readPulseReply())).then(S => {
                const P = Array.from(S || []),
                    L = P.includes(a) ? a : P[0];
                this._pulseCount += 1;
                const B = performance.now();
                if ((this._pulseCount <= 25 || this._pulseCount % 10 === 0 || P.length !== 1 || L !== 172) && this._dlog("pulse", {
                        n: this._pulseCount,
                        in: P.map(W => W.toString(16).padStart(2, "0")),
                        dt: Math.round(B - this._pulseLast)
                    }), this._pulseLast = B, this._pulseCount === 30 && L !== a && (this._dlog("cart_not_answering", {
                        lastIn: P,
                        hint: "carts must be on Press START before pulses; re-enter the Battle Center if they errored"
                    }), this.setState({
                        statusHint: 'Game Boy is not answering. It must be on "Press START when ready". If it showed a communication error, back out to the Club and rejoin.'
                    })), L === a) {
                    this._slaveLocked = !0, this._dlog("slave_locked", {
                        pulses: this._pulseCount
                    }), this._armSlaveRelay();
                    return
                }
                Number.isFinite(L) && console.debug(`Handshake pulse: got $${L.toString(16).padStart(2,"0")}, want $12`), setTimeout(d, 120)
            }).catch(async S => {
                this._pulseErrors = (this._pulseErrors || 0) + 1, this._pulseErrors <= 10 && this._dlog("pulse_error", {
                    n: this._pulseErrors,
                    err: String(S && S.message || S)
                });
                const P = this.serial;
                if (P && typeof P.reopen == "function" && (this._pulseReopens || 0) < 3) {
                    this._pulseReopens = (this._pulseReopens || 0) + 1;
                    try {
                        await P.reopen(), await this._configureAdapterTiming(), this._dlog("pulse_reopen", {
                            n: this._pulseReopens
                        })
                    } catch (L) {
                        this._dlog("pulse_reopen_failed", {
                            n: this._pulseReopens,
                            err: String(L && L.message || L)
                        })
                    }
                } else(this._pulseReopens || 0) >= 3 && this.setState({
                    statusHint: "The adapter is not answering. Unplug it, plug it back in, reload the page and click Connect USB."
                });
                setTimeout(d, 200)
            })
        };
        d()
    }
    _armSlaveRelay() {
        if (!this.handshakeStarted || !this.serial || !this.gb || !this._slaveLocked) return;
        if (this._armedAt = performance.now(), this._batchMode = "probe", this._batchBad = 0, this._batchCount = 0, this._maxGap = 0, this._xferLogged = 0, this._rxCount = 0, this._dlog("relay_armed", {}), this._pendingFromServer = [], this._linkReady = !0, this._heldFromServer = [], this._relayTicks = 0, this._relayForwarded = 0, this._peerHoldTicks = 0, this._queuedUi = {
                gbConnected: !0,
                statusHint: ""
            }, this._clockStartedAt = 0, this._relayEpoch += 1, this._transferBusy = !1, this._idleStreak = 0, this._heldFromServer = [], this._clockGaps = 0, this._lastOutStarted = 0, this._announcedLink = !1, this._logicalSent = 0, this._wireEscaped = !1, this._raw00ffRun = 0, this._linkClosedSent = !1, this._primeAudioClock(), this.serial && this.serial.canStream) {
            const v = this._pulseSentAt || performance.now(),
                P = Math.min(5, Math.max(1, this._pulseWriteMs || 3)) + 1,
                L = v + Gf - P,
                B = performance.now() - L;
            for (; performance.now() < L;);
            this._dlog("quiet_gap", {
                stream: !0,
                leadMs: Math.round(P * 10) / 10,
                sincePulseMs: Math.round((performance.now() - v) * 10) / 10,
                lateMs: Math.round(Math.max(0, B) * 10) / 10
            }), this._batchMode = "on", this._startStream(), this._nextClockAt = performance.now(), this.startRelayLoop();
            return
        }
        const a = 9,
            d = performance.now() + a;
        for (; performance.now() < d;);
        this._dlog("quiet_gap", {
            ms: a
        }), this._nextClockAt = performance.now(), this.startRelayLoop()
    }
    _deferUi(l) {
        if (this._relayShouldRun || this._slaveLocked) {
            this._queuedUi = {
                ...this._queuedUi || {},
                ...l
            };
            return
        }
        this.setState(l)
    }
    handleSetPrizes(l) {
        const a = Number(l),
            d = this.state.prizesSent && this.state.state !== this.StateBetween;
        a < 2 || a > 6 || d || (this.setState({
            prizeCount: a,
            prizesConfirmed: !0
        }), this.gb && this.gb.sendSetPrizes(a))
    }
    gbBothReady(l, a) {
        this._dlog("both_ready", {
            relay: this._relayShouldRun
        });
        const d = typeof a.prize_count == "number" ? a.prize_count : this.state.prizeCount;
        this._deferUi({
            state: this.StateReady,
            prizeMasterUuid: a.prize_master_uuid,
            prizeCount: d,
            statusHint: ""
        }), this.startRelayLoop()
    }
    gbStartDuel(l, a) {
        this._dlog("start_duel", {
            relay: this._relayShouldRun
        });
        const d = typeof a.prize_count == "number" ? a.prize_count : this.state.prizeCount;
        this._deferUi({
            state: this.StateDueling,
            prizeMasterUuid: a.prize_master_uuid,
            prizeCount: d,
            statusHint: ""
        }), this.startRelayLoop()
    }
    gbDuelEnd(l, a) {
        this._dlog("duel_end", {
            result: a.result,
            ticks: this._relayTicks,
            forwarded: this._relayForwarded,
            gaps: this._clockGaps,
            logicalSent: this._logicalSent
        }), this.stopRelay(), this._reopenAdapterAfterDuel(), this.handshakeStarted = !1, this._slaveLocked = !1, this._linkReady = !1, this.setState({
            state: this.StateBetween,
            gbConnected: !1,
            rematchReady: !1,
            statusHint: a.result === "win" ? "You won the duel!" : a.result === "lose" ? "You lost the duel." : `Duel ended (transmission error). Relay forwarded ${this._relayForwarded}/${this._relayTicks} bytes.`
        })
    }
    gbLinkByte(l, a) {
        if (!this._linkReady) {
            this._dlog("rx_ignored", {
                wire: a & 255,
                why: "link not ready"
            });
            return
        }
        if (this._stream) {
            this._stream.enqueue(a & 255), this._rxCount = (this._rxCount || 0) + 1, this._rxCount <= 4e3 && this._dlog("rx_server", {
                n: this._rxCount,
                wire: (a & 255).toString(16).padStart(2, "0"),
                q: this._stream.pendingData,
                stream: !0
            });
            return
        }
        this._rxCount = (this._rxCount || 0) + 1, this._rxCount <= 4e3 && this._dlog("rx_server", {
            n: this._rxCount,
            wire: (a & 255).toString(16).padStart(2, "0"),
            q: this._pendingFromServer.length
        }), this._pendingFromServer.push(a & 255)
    }
    startRelayLoop() {
        this._relayShouldRun = !0, !this._relayActive && (this._relayActive = !0, this._primeAudioClock(), this._ensureClockWorker(), performance.now() + 1 >= (this._nextClockAt || 0) ? this.relayTick() : this._scheduleClock())
    }
    _menuIdleClock() {
        return this._pastNameAndDeck() && this._idleStreak >= 8
    }
    _primeAudioClock() {
        const l = window.AudioContext || window.webkitAudioContext;
        if (l) {
            if (!this._clockAudio) {
                const a = new l;
                let d;
                try {
                    d = a.createScriptProcessor(256, 1, 1)
                } catch {
                    return
                }
                d.onaudioprocess = v => {
                    if (v.outputBuffer.getChannelData(0).fill(this._menuIdleClock() ? 5e-5 : 0), !(!this._relayShouldRun || !this._relayActive)) {
                        if (this._transferBusy) {
                            this._tickWaiting = !0;
                            return
                        }
                        performance.now() < (this._nextClockAt || 0) || this.relayTick()
                    }
                }, d.connect(a.destination), this._clockAudio = a, this._audioNode = d
            }
            this._clockAudio.state === "suspended" && this._clockAudio.resume()
        }
    }
    _ensureClockWorker() {
        if (this._clockWorker) return;
        const l = `
      self.onmessage = (e) => {
        const until = performance.now() + e.data.delay;
        while (performance.now() < until) {}
        self.postMessage(e.data.id);
      };
    `,
            a = URL.createObjectURL(new Blob([l], {
                type: "text/javascript"
            }));
        this._clockWorker = new Worker(a), URL.revokeObjectURL(a), this._clockWorker.onmessage = d => {
            d.data !== this._clockWaitId || !this._relayShouldRun || this.relayTick()
        }
    }
    _scheduleClock() {
        if (!this._relayShouldRun) {
            this._relayActive = !1;
            return
        }
        if (this._transferBusy) return;
        let l = (this._nextClockAt || 0) - performance.now();
        if (this._menuIdleClock() && l > 8 && (l = 8), l <= 0) {
            this.relayTick();
            return
        }
        this._ensureClockWorker(), this._clockWaitId += 1, this._clockWorker.postMessage({
            delay: l,
            id: this._clockWaitId
        })
    }
    stopRelay() {
        this._stream && (this._stream.stop(), this._stream = null), this._streamDeadLogged = !1, this._dlog("stop_relay", {
            ticks: this._relayTicks,
            forwarded: this._relayForwarded,
            gaps: this._clockGaps,
            logicalSent: this._logicalSent
        }), this._relayShouldRun = !1, this._relayActive = !1, this._relayEpoch += 1, this._transferBusy = !1, this._heldFromServer = [], this._tickWaiting = !1, this._pendingFromServer = [], this._logicalSent = 0, this._wireEscaped = !1, this._clockWorker && (this._clockWorker.terminate(), this._clockWorker = null), this._audioNode && (this._audioNode.disconnect(), this._audioNode.onaudioprocess = null, this._audioNode = null), this._clockAudio && (this._clockAudio.close(), this._clockAudio = null)
    }
    _armNextClock() {
        if (!this._relayShouldRun) {
            this._relayActive = !1;
            return
        }
        const l = performance.now(),
            a = this._menuIdleClock();
        let d = a ? 3.5 : 4.2;
        this._relayForwarded === 0 && this._relayTicks < 24 && (d = 1.2);
        const v = (this._clockStartedAt || l) + d;
        if (this._nextClockAt = v > l ? v : l, this._tickWaiting && (this._tickWaiting = !1, a && !this._transferBusy)) {
            this._nextClockAt = l, this.relayTick();
            return
        }
        this._scheduleClock(), this._announcePending && this.gb && (this._announcePending = !1, this._announcedLink = !0, this.gb.sendGbConnected())
    }
    _releaseHeldBytes() {
        this._heldFromServer.length && (this._pendingFromServer.push(...this._heldFromServer), this._heldFromServer = [])
    }
    _noteLogicalSent(l) {
        const a = l & 255;
        if (this._wireEscaped) {
            this._wireEscaped = !1, this._logicalSent += 1;
            return
        }
        if (!(a === un || a === 0 || a === 255)) {
            if (a === 202) {
                this._wireEscaped = !0;
                return
            }
            this._logicalSent += 1
        }
    }
    _noteRelayWire(l) {
        if (!(l === un || l === 0 || l === 255)) {
            this._idleStreak = 0, this._heldFromServer.length && (this._pendingFromServer.unshift(...this._heldFromServer), this._heldFromServer = []), this._relayForwarded += 1, this._relayForwarded <= 4e3 && this._dlog("cart_tx", {
                n: this._relayForwarded,
                wire: (l & 255).toString(16).padStart(2, "0"),
                logical: this._logicalSent,
                tick: this._relayTicks
            }), this.gb && this.gb.sendLinkByte(l), this._noteLogicalSent(l);
            return
        }
        if (l === 0 || l === 255) {
            if (this._raw00ffRun = (this._raw00ffRun || 0) + 1, this._raw00ffRun === 64 && this._logicalSent > 347 && !this._linkClosedSent && this.gb) {
                this._linkClosedSent = !0, this._dlog("cart_link_closed", {
                    logicalSent: this._logicalSent
                });
                try {
                    this.gb.sendCartLinkClosed({
                        logicalSent: this._logicalSent
                    })
                } catch {}
            }
        } else this._raw00ffRun = 0;
        this._idleStreak < 8 && (this._idleStreak += 1), this._idleStreak >= 8 && this._releaseHeldBytes()
    }
    relayTick() {
        if (!this._relayShouldRun || !this.serial || !this.gb) {
            this._relayActive = !1, this._transferBusy = !1;
            return
        }
        if (this._transferBusy) {
            this._tickWaiting = !0;
            return
        }
        if (this._stream) {
            this._streamHousekeeping(), this._stream.fill(), this._clockStartedAt = performance.now(), this._armNextClock();
            return
        }
        if (this._batchMode === "on" && this._pastNameAndDeck() && this.serial.canStream) {
            this._startStream(), this._clockStartedAt = performance.now(), this._armNextClock();
            return
        }
        let l = un,
            a = !1;
        this._peerHoldTicks > 0 ? this._peerHoldTicks -= 1 : this._pendingFromServer.length > 0 && (l = this._pendingFromServer.shift(), a = !0);
        const d = performance.now();
        if (this._lastOutStarted) {
            const B = d - this._lastOutStarted;
            this._maxGap = Math.max(this._maxGap || 0, B), B > 15 && (this._clockGaps += 1, this._clockGaps <= 60 && this._dlog("clock_gap", {
                ms: Math.round(B),
                tick: this._relayTicks,
                gaps: this._clockGaps,
                prev: this._prevUsb,
                lateNowMs: Math.round(d - (this._nextClockAt || d)),
                busy: this._transferBusy,
                hidden: document.visibilityState
            }))
        } else this._dlog("first_tick", {
            sinceArmMs: Math.round(d - (this._armedAt || d))
        });
        const v = this._nextClockAt ? d - this._nextClockAt : 0;
        this._curLateMs = v;
        const S = d;
        this._lastOutStarted = d, this._clockStartedAt = d, this._transferBusy = !0;
        const P = this._relayEpoch;
        let L = 1;
        l === un && !a && this._batchMode === "probe" && this._menuIdleClock() && this._pendingFromServer.length === 0 && this.serial.canStream && (L = Vf), (L > 1 ? this.serial.send(new Uint8Array(L).fill(un)) : this.serial.sendHex(rc(l))).then(() => P !== this._relayEpoch || !this._relayShouldRun ? null : (this._relayTicks += 1, this._sendMs = performance.now() - S, L > 1 ? this._readBatch(L) : this.serial.readBytes(64, 2e3))).then(B => {
            const W = performance.now() - S;
            if (this._prevUsb = {
                    usbMs: Math.round(W * 10) / 10,
                    sendMs: Math.round((this._sendMs || 0) * 10) / 10,
                    lateMs: Math.round(this._curLateMs || 0)
                }, this._maxUsbMs = Math.max(this._maxUsbMs || 0, W), W > 12 && (this._slowUsb = (this._slowUsb || 0) + 1, this._slowUsb <= 60 && this._dlog("slow_usb", {
                    tick: this._relayTicks,
                    usbMs: Math.round(W),
                    sendMs: Math.round(this._sendMs || 0),
                    lateMs: Math.round(this._curLateMs || 0)
                })), P !== this._relayEpoch || !this._relayShouldRun) return;
            const G = B ? Array.from(B) : [],
                Q = this._relayTicks <= 60 || l !== un || G.some(ie => ie !== un && ie !== 0 && ie !== 255) || L === 1 && G.length !== 1;
            if (this._xferLogged = (this._xferLogged || 0) + (Q ? 1 : 0), Q && this._xferLogged <= 500 && this._dlog("xfer", {
                    tick: this._relayTicks,
                    ms: Math.round(performance.now() - this._armedAt),
                    out: l.toString(16).padStart(2, "0"),
                    in: G.map(ie => ie.toString(16).padStart(2, "0"))
                }), this._relayTicks % 250 === 0 && this._dlog("relay_summary", {
                    ticks: this._relayTicks,
                    forwarded: this._relayForwarded,
                    gaps: this._clockGaps,
                    maxGapMs: Math.round(this._maxGap || 0),
                    maxUsbMs: Math.round(this._maxUsbMs || 0),
                    slowUsb: this._slowUsb || 0,
                    batch: this._batchMode,
                    q: this._pendingFromServer.length,
                    held: this._heldFromServer.length,
                    idleStreak: this._idleStreak
                }), B && B.length > 0)
                for (let ie = 0; ie < B.length; ie += 1) this._noteRelayWire(B[ie]);
            this._announcePending = !this._announcedLink && this._pastNameAndDeck() && this._idleStreak >= 8
        }).catch(B => {
            P === this._relayEpoch && (a && this._pendingFromServer.unshift(l), console.warn("Relay transfer error", B), this._dlog("relay_error", {
                err: String(B && B.message || B),
                tick: this._relayTicks,
                out: l.toString(16).padStart(2, "0")
            }))
        }).finally(() => {
            P === this._relayEpoch && (this._transferBusy = !1, this._armNextClock())
        })
    }
    _startStream() {
        const l = this.serial,
            a = [...this._heldFromServer, ...this._pendingFromServer];
        this._heldFromServer = [], this._pendingFromServer = [], this._stream = new Lf({
            write: d => l.writeData(d),
            read: () => l.readData(),
            onReply: d => this._noteRelayWire(d),
            log: (d, v) => this._dlog(d, v)
        }), this._streamStatsAt = performance.now(), this._dlog("stream_start", {
            pendingData: a.length,
            logicalSent: this._logicalSent,
            opts: this._stream.o,
            newFirmware: !!l.isNewFirmware
        }), this._stream.start(a)
    }
    _streamHousekeeping() {
        const l = this._stream;
        if (!l.running) {
            this._streamDeadLogged || (this._streamDeadLogged = !0, this._dlog("stream_stopped", {
                stats: l.stats
            }));
            return
        }
        this._announcePending = !this._announcedLink && this._pastNameAndDeck() && this._idleStreak >= 8;
        const a = performance.now();
        a - this._streamStatsAt > 2e3 && (this._streamStatsAt = a, this._dlog("stream_stats", {
            ...l.stats,
            maxReplyGapMs: Math.round(l.stats.maxReplyGapMs),
            maxWriteMs: Math.round(l.stats.maxWriteMs),
            dryMs: Math.round(l.stats.dryMs),
            maxStarvedMs: Math.round(l.stats.maxStarvedMs),
            unread: l.written - l.replied,
            outstanding: l.outstandingPackets,
            inFlight: l.inFlight,
            pendingData: l.pendingData,
            forwarded: this._relayForwarded
        }), l.stats.maxReplyGapMs = 0, l.stats.maxWriteMs = 0, l.stats.dryMs = 0)
    }
    async _readBatch(l) {
        const a = [],
            d = [],
            v = performance.now();
        for (; a.length < l && performance.now() - v < 60;) {
            const S = await this.serial.readBytes(64, 2e3);
            d.push([Math.round(performance.now() - v), S.length]);
            for (let P = 0; P < S.length; P += 1) a.push(S[P]);
            if (!S.length) break
        }
        return this._batchAccount(l, a.length, performance.now() - v, d), a
    }
    _batchAccount(l, a, d, v) {
        const S = Math.round(d * 10) / 10;
        if (this._batchMode === "probe") {
            const P = a === l && d >= l * .4 && d <= l * 4 + 20;
            this._batchMode = P ? "on" : "off", this._batchBad = 0, this._dlog("batch_probe", {
                n: l,
                got: a,
                elapsedMs: S,
                chunks: v,
                result: this._batchMode
            });
            return
        }
        this._batchCount = (this._batchCount || 0) + 1, a !== l ? (this._batchBad = (this._batchBad || 0) + 1, this._batchBad <= 5 && this._dlog("batch_mismatch", {
            n: l,
            got: a,
            elapsedMs: S,
            chunks: v
        }), this._batchBad >= 3 && (this._batchMode = "off", this._dlog("batch_disabled", {
            after: this._batchCount
        }))) : this._batchBad = 0, this._batchCount % 200 === 0 && this._dlog("batch_stats", {
            count: this._batchCount,
            lastElapsedMs: S
        })
    }
    handleRematch() {
        this._dlog("rematch_ready_click", {}), this.stopRelay(), this._primeAudioClock(), this.handshakeStarted = !1, this._slaveLocked = !1, this._linkReady = !1, this.setState({
            rematchReady: !0,
            prizesSent: !1,
            prizesConfirmed: !1,
            statusHint: ""
        }, () => {
            this.gb && this.gb.sendRematch()
        })
    }
    render() {
        const {
            state: l
        } = this.state, a = "usb" in navigator ? "usb" : "serial" in navigator ? "serial" : null;
        if (!a && typeof WebAssembly != "object") return _.jsxs("div", {
            className: "connect",
            children: [_.jsx("h2", {
                children: "Sorry, your browser supports neither WebUSB nor WebSerial!"
            }), _.jsx("p", {
                children: "Use Chrome/Edge (WebUSB or WebSerial) or Firefox 151+ (WebSerial)."
            })]
        });
        if (l === this.StateStart) return _.jsxs("div", {
            className: "connect",
            children: [_.jsx("h2", {
                className: "cover-heading tcg-banner",
                children: _.jsx("span", {
                    children: "Pokemon TCG Online"
                })
            }), _.jsx("p", {
                className: "lead",
                children: "Connect your Game Boy, enter the Battle Center, and duel Pokemon TCG with your friends online!"
            }), _.jsx("hr", {}), _.jsxs("div", {
                className: "connect-hardware",
                children: [_.jsx("h4", {
                    children: "Choose your game"
                }), _.jsx("div", {
                    className: "cart-picker",
                    role: "radiogroup",
                    "aria-label": "Game",
                    children: Object.values(Cr).map(d => _.jsxs("button", {
                        type: "button",
                        role: "radio",
                        "aria-checked": this.state.cart === d.key,
                        className: `btn cart-btn ${this.state.cart===d.key?"is-selected":""}`,
                        onClick: () => this.handleChooseCart(d.key),
                        children: [_.jsx("span", {
                            children: d.title
                        }), d.subtitle && _.jsx("span", {
                            className: "cart-subtitle",
                            children: d.subtitle
                        })]
                    }, d.key))
                }), _.jsx("h4", {
                    children: "Connect your Game Boy"
                }), a ? _.jsxs(_.Fragment, {
                    children: [_.jsx("p", {
                        children: 'Connect your Game Boy with the USB to Game Link adapter and click "Connect USB".'
                    }), _.jsx("button", {
                        type: "button",
                        className: "btn btn-lg btn-secondary",
                        onClick: () => this.handleStartClick(a),
                        children: "Connect USB"
                    })]
                }) : _.jsx("p", {
                    children: "This browser can't use the USB adapter (Chrome, Edge or Firefox 151 and later can)."
                })]
            }), _.jsxs("div", {
                className: "emu-offer",
                children: [_.jsx("p", {
                    children: this.state.emulatorError || (a ? "No Game Boy at hand? Play in your browser with your own ROM." : "You can still play in your browser with your own ROM.")
                }), _.jsx("button", {
                    type: "button",
                    className: "btn btn-lg btn-secondary",
                    disabled: !!this.state.emulatorLoading,
                    onClick: () => this.handleEmulatorClick(),
                    children: "Use emulator"
                })]
            }), _.jsxs("div", {
                className: "emu-waiting",
                children: [_.jsx("h4", {
                    children: "Load your ROM"
                }), _.jsx("p", {
                    children: "Pokémon Trading Card Game or Pokémon Card GB2. Once it's running in the emulator, it links up here just like a Game Boy on the adapter."
                })]
            }), this.state.errorMessage && _.jsxs(_.Fragment, {
                children: [_.jsx("br", {}), _.jsx("br", {}), _.jsx("p", {
                    children: this.state.errorMessage
                })]
            })]
        });
        if (l === this.StateConnecting) return _.jsx("div", {
            className: "connect",
            children: _.jsx("h2", {
                children: "Connecting..."
            })
        });
        if (l === this.StateConnect) return _.jsxs("div", {
            className: "connect",
            children: [_.jsx("h2", {
                className: "cover-heading",
                children: this._cart().title
            }), _.jsxs("p", {
                className: "lead",
                children: ["Play ", this._cart().title, " with your friends online!"]
            }), _.jsx("hr", {}), _.jsx(jf, {
                onFindMatch: () => this.handleFindMatch(),
                onCreateGame: this.handleCreateGame.bind(this),
                onJoinGame: this.handleJoinGame.bind(this)
            })]
        });
        if (l === this.StateMatchmaking) return _.jsxs("div", {
            className: "connect",
            children: [_.jsx("div", {
                className: "screen-label",
                children: "Find match"
            }), _.jsx("h2", {
                children: "Finding an opponent…"
            }), this.state.matchHint && _.jsx("p", {
                className: "status-hint",
                children: this.state.matchHint
            }), _.jsx("div", {
                className: "spinner-border text-light my-3",
                role: "status",
                "aria-label": "Finding opponent"
            }), _.jsxs("p", {
                children: ["Meanwhile, on your Game Boy talk to the Battle Center clerk and pick a deck.", _.jsx("br", {}), "Wait on “Press START when ready” (don’t press START)."]
            }), _.jsx("button", {
                type: "button",
                className: "btn btn-lg btn-outline-secondary",
                onClick: () => this.handleCancelMatchmaking(),
                children: "Cancel"
            })]
        });
        if (l === this.StateJoiningGame) return _.jsx("div", {
            className: "connect",
            children: _.jsx("h2", {
                children: "Connecting to game server..."
            })
        });
        if (l === this.StateLobby || l === this.StateHandshaking) return _.jsxs("div", {
            className: "connect",
            children: [_.jsx("p", {
                id: "relay-status",
                className: "status-hint",
                children: this.state.statusHint
            }), _.jsx(zf, {
                game_code: this.state.game_code,
                users: this.state.users,
                uuid: this.state.uuid,
                admin: this.state.admin,
                gbConnected: this.state.gbConnected,
                canStart: !1,
                prizeCount: this.state.prizeCount,
                prizesSent: this.state.prizesSent,
                prizesConfirmed: this.state.prizesConfirmed,
                onSetPrizes: this.handleSetPrizes.bind(this),
                isMatchmaking: !!this.state.isMatchmaking
            }), this._playLogPanel()]
        });
        if (l === this.StateReady || l === this.StateDueling || l === this.StateBetween) {
            const d = l === this.StateBetween ? "between" : l === this.StateReady ? "prizes" : "dueling";
            return _.jsxs("div", {
                className: "connect",
                children: [_.jsx("p", {
                    id: "relay-status",
                    className: "status-hint",
                    children: this.state.statusHint
                }), _.jsx(Of, {
                    game_code: this.state.game_code,
                    users: this.state.users,
                    uuid: this.state.uuid,
                    admin: this.state.admin,
                    prizeMasterUuid: this.state.prizeMasterUuid,
                    prizeCount: this.state.prizeCount,
                    prizesSent: this.state.prizesSent,
                    prizesConfirmed: this.state.prizesConfirmed,
                    phase: d,
                    onSetPrizes: this.handleSetPrizes.bind(this),
                    onRematch: this.handleRematch.bind(this),
                    rematchReady: !!this.state.rematchReady
                }), this._playLogPanel()]
            })
        }
        return l === this.StateError ? _.jsxs("div", {
            className: "connect",
            children: [_.jsx("h2", {
                children: "Error"
            }), _.jsx("h3", {
                children: this.state.errorMessage || "Something went wrong."
            }), _.jsx("p", {
                children: " "
            }), _.jsx("button", {
                type: "button",
                className: "btn btn-lg btn-secondary",
                onClick: () => this.setState({
                    state: this.StateStart,
                    errorMessage: ""
                }),
                children: "Back to Start"
            })]
        }) : _.jsxs("div", {
            children: ["Invalid state ", l]
        })
    }
}
