/* SPDX-License-Identifier: GPL-3.0-only (this file's frame; the page code below is gblink.io's)
 * Dr. Mario (drmario.gblink.io): the page's code taken from its bundle (drmario.js), with the React parts swapped for stand-ins:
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
const On = { Component: GblComponent, PureComponent: GblComponent };
const p = { jsx: () => null, jsxs: () => null, Fragment: null };
const Ha = N => new Uint8Array(N.match(/.{1,2}/g).map(a => parseInt(a, 16)));

function df(N) {
    return [...new Uint8Array(N)].map(a => a.toString(16).padStart(2, "0")).join("")
}

function Wa(N, a, o, f) {
    if (!N) return !1;
    const g = N.deviceVersionMajor || 0,
        _ = N.deviceVersionMinor || 0,
        E = N.deviceVersionSubminor || 0;
    return g !== a ? g > a : _ !== o ? _ > o : E >= f
}
const ff = new Uint8Array([202, 254, 202, 254, 202, 254, 202, 254, 202, 254, 202, 254, 202, 254, 202, 254, 222, 173, 190, 239, 222, 173, 190, 239, 222, 173, 190, 239, 222, 173, 190, 239]);

function hf(N) {
    const a = new Uint8Array(36);
    return a.set(ff), a.set(new TextEncoder().encode(N), 32), a
}
const pf = hf("V5V0"),
    mf = new Uint8Array([202, 254, 202, 254, 202, 254, 202, 254, 202, 254, 202, 254, 202, 254, 202, 254, 222, 173, 190, 239, 222, 173, 190, 239, 222, 173, 190, 239, 222, 173, 190, 239, 76, 69, 68, 83]);

function gf(N, a, o, f) {
    const g = new Uint8Array(40);
    return g.set(mf), g[36] = N, g[37] = a, g[38] = o, g[39] = f ? 1 : 0, g
}
const Tl = {
        SET_MODE: 0,
        SET_VOLTAGE_5V: 65,
        SET_LED_COLOR: 66
    },
    vf = {
        GB_LINK: 2
    };
class zl {
    constructor() {
        this.buffer = [], this.send_active = !1, this.isNewFirmware = !1, this.cmdEpOut = 0
    }
    async setLed(a, o, f, g = !0) {
        if (!this.ready) return !1;
        if (this.isNewFirmware) await this.device.transferOut(this.cmdEpOut, new Uint8Array([Tl.SET_LED_COLOR, a, o, f, g ? 1 : 0]));
        else {
            if (!Wa(this.device, 1, 0, 6)) return !1;
            const _ = gf(a, o, f, g);
            await this.device.transferOut(this.epOut, _);
            try {
                await Promise.race([this.device.transferIn(this.epIn, 64), new Promise((E, M) => setTimeout(() => M(new Error("timeout")), 500))])
            } catch {}
        }
        return !0
    }
    static requestPort() {
        const a = [{
            vendorId: 9114
        }, {
            vendorId: 51966
        }, {
            vendorId: 12259
        }, {
            vendorId: 4617,
            productId: 45073
        }];
        return navigator.usb.requestDevice({
            filters: a
        }).then(o => o)
    }
    getEndpoints(a) {
        this.isNewFirmware = this.device.vendorId === 12259 || this.device.vendorId === 4617 && this.device.productId === 45073, a.forEach(o => {
            var f = o.alternates;
            f.forEach(g => {
                if (g.interfaceClass === 255) {
                    this.ifNum = o.interfaceNumber;
                    const _ = g.endpoints.filter(M => M.direction === "in").sort((M, L) => M.endpointNumber - L.endpointNumber),
                        E = g.endpoints.filter(M => M.direction === "out").sort((M, L) => M.endpointNumber - L.endpointNumber);
                    this.isNewFirmware && E.length >= 2 && _.length >= 2 ? (this.cmdEpOut = E[0].endpointNumber, this.epOut = E[E.length - 1].endpointNumber, this.epIn = _[_.length - 1].endpointNumber, console.log("New firmware: cmd EP" + this.cmdEpOut + ", data EP" + this.epOut + "/" + this.epIn)) : (E.length > 0 && (this.epOut = E[E.length - 1].endpointNumber), _.length > 0 && (this.epIn = _[_.length - 1].endpointNumber), console.log("Old firmware: EP" + this.epOut + "/" + this.epIn))
                }
            })
        })
    }
    async getDevice() {
        let a = null;
        this.ready = !1;
        try {
            const o = await navigator.usb.getDevices();
            for (const f of o)
                if (f.opened) {
                    console.log("Found stale device, closing...");
                    try {
                        await f.close()
                    } catch (g) {
                        console.log("Could not close stale device:", g)
                    }
                }
        } catch (o) {
            console.log("Cleanup error:", o)
        }
        return new Promise((o, f) => {
            zl.requestPort().then(g => (console.log("Opening device..."), a = g, this.device = a, g.open())).then(() => (console.log("Resetting device to clear stale state..."), a.reset ? a.reset().catch(g => {
                console.warn("Device reset failed, continuing anyway:", g)
            }) : Promise.resolve())).then(() => (console.log("Selecting configuration"), a.selectConfiguration(1))).then(() => {
                console.log("Getting endpoints"), this.getEndpoints(a.configuration.interfaces)
            }).then(() => (console.log("Claiming interface"), a.claimInterface(this.ifNum))).then(() => (console.log("Select alt interface"), a.selectAlternateInterface(this.ifNum, 0))).then(() => this.isNewFirmware ? (console.log("New firmware: setting GB Link mode + 5V"), this.device.transferOut(this.cmdEpOut, new Uint8Array([Tl.SET_MODE, vf.GB_LINK])).then(() => this.device.transferOut(this.cmdEpOut, new Uint8Array([Tl.SET_VOLTAGE_5V]))).then(() => new Promise(g => setTimeout(g, 500)))) : (console.log("Control Transfer Out"), a.controlTransferOut({
                requestType: "class",
                recipient: "interface",
                request: 34,
                value: 1,
                index: this.ifNum
            }).then(async () => {
                if (Wa(a, 1, 0, 6)) {
                    console.log("Switching to 5V mode for Game Boy"), await a.transferOut(this.epOut, pf);
                    try {
                        await a.transferIn(this.epIn, 64)
                    } catch {}
                }
            }))).then(() => {
                console.log("Ready!"), this.ready = !0, this.device = a, o()
            }).catch(g => {
                console.error("Device connection error:", g), f(g)
            })
        })
    }
    read(a, o = 2e3) {
        return new Promise((f, g) => {
            const _ = setTimeout(() => {
                g("Cannot connect to GB Link Cable Adapter. Please reconnect it to the PC.")
            }, o);
            this.device.transferIn(this.epIn, a).then(E => {
                clearTimeout(_), f(E)
            }).catch(E => {
                clearTimeout(_), console.error(E), g(E)
            })
        })
    }
    readHex(a, o = 2e3) {
        return new Promise((f, g) => {
            this.read(a, o).then(_ => {
                f(df(_.data.buffer))
            }).catch(_ => {
                g(_)
            })
        })
    }
    readString() {
        this.device.transferIn(this.epIn, 64).then(a => new TextDecoder().decode(a.data), a => {
            console.error(a)
        })
    }
    sendString(a) {
        return this.send(new TextEncoder("utf-8").encode(a))
    }
    sendHex(a) {
        return this.send(Ha(a))
    }
    send(a) {
        return this.device.transferOut(this.epOut, a)
    }
    bufSendFunction() {
        if (this.send_active = !0, this.buffer.length === 0) {
            this.send_active = !1;
            return
        }
        var a = this.buffer.shift(),
            o = a[0],
            f = a[1];
        this.send(o).then(() => {
            setTimeout(() => {
                this.bufSendFunction()
            }, f)
        })
    }
    bufSend(a, o) {
        this.buffer.push([a, o]), this.send_active || this.bufSendFunction()
    }
    bufSendHex(a, o) {
        var f = Ha(a);
        this.bufSend(f, o)
    }
    bufClear() {
        this.buffer = [], this.send_active = !1
    }
}
const Ll = 71,
    $a = 66,
    yf = 0,
    Qa = 1,
    Ka = 64,
    Rl = {
        SET_MODE: 0,
        SET_VOLTAGE_5V: 65,
        SET_LED_COLOR: 66
    },
    Sf = {
        GB_LINK: 2
    };
class Dl {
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
        this.ready = !1, this.port = await Dl.requestPort(), await this.port.open({
            baudRate: 115200
        }), this.writer = this.port.writable.getWriter(), this.reader = this.port.readable.getReader(), this._runReadLoop(), await this._sendCommand(new Uint8Array([Rl.SET_MODE, Sf.GB_LINK])), await this._sendCommand(new Uint8Array([Rl.SET_VOLTAGE_5V])), await new Promise(a => setTimeout(a, 500)), this.ready = !0
    }
    async _runReadLoop() {
        try {
            for (; this.reader;) {
                const {
                    value: a,
                    done: o
                } = await this.reader.read();
                if (o) break;
                if (!(!a || a.length === 0))
                    for (let f = 0; f < a.length; f++) this._feedByte(a[f])
            }
        } catch (a) {
            this.ready && console.warn("Read loop error:", a)
        }
    }
    _feedByte(a) {
        switch (this._rxState) {
            case "sync1":
                a === Ll && (this._rxState = "sync2");
                break;
            case "sync2":
                a === $a ? this._rxState = "channel" : a === Ll ? this._rxState = "sync2" : this._rxState = "sync1";
                break;
            case "channel":
                this._rxChannel = a, this._rxState = "lenLo";
                break;
            case "lenLo":
                this._rxLen = a, this._rxState = "lenHi";
                break;
            case "lenHi":
                if (this._rxLen |= a << 8, this._rxLen > Ka) {
                    this._rxState = "sync1";
                    break
                }
                this._rxPos = 0, this._rxBuf = new Uint8Array(this._rxLen), this._rxLen === 0 ? (this._dispatchFrame(), this._rxState = "sync1") : this._rxState = "payload";
                break;
            case "payload":
                this._rxBuf[this._rxPos++] = a, this._rxPos >= this._rxLen && (this._dispatchFrame(), this._rxState = "sync1");
                break
        }
    }
    _dispatchFrame() {
        if (this._rxChannel !== Qa) return;
        const a = this._rxBuf,
            o = this._dataWaiters.shift();
        o ? o.resolve(a) : this._dataQueue.push(a)
    }
    async _writeFrame(a, o) {
        if (!this.writer) throw new Error("Not connected");
        if (o.length > Ka) throw new Error("Payload too large");
        const f = new Uint8Array(5 + o.length);
        f[0] = Ll, f[1] = $a, f[2] = a, f[3] = o.length & 255, f[4] = o.length >> 8 & 255, f.set(o, 5), await this.writer.write(f)
    }
    async _sendCommand(a) {
        const o = a instanceof Uint8Array ? a : new Uint8Array(a);
        await this._writeFrame(yf, o)
    }
    _awaitData(a) {
        return this._dataQueue.length > 0 ? Promise.resolve(this._dataQueue.shift()) : new Promise((o, f) => {
            const g = {
                resolve: o,
                reject: f
            };
            this._dataWaiters.push(g), a > 0 && setTimeout(() => {
                const _ = this._dataWaiters.indexOf(g);
                _ !== -1 && (this._dataWaiters.splice(_, 1), f("Cannot connect to GB Link Cable Adapter. Please reconnect it to the PC."))
            }, a)
        })
    }
    async setLed(a, o, f, g = !0) {
        return this.ready ? (await this._sendCommand(new Uint8Array([Rl.SET_LED_COLOR, a, o, f, g ? 1 : 0])), !0) : !1
    }
    async read(a, o = 2e3) {
        const f = await this._awaitData(o);
        return {
            data: new DataView(f.buffer, f.byteOffset, f.byteLength)
        }
    }
    readHex(a, o = 2e3) {
        return this.read(a, o).then(f => [...new Uint8Array(f.data.buffer, f.data.byteOffset, f.data.byteLength)].map(_ => _.toString(16).padStart(2, "0")).join(""))
    }
    readString() {
        return this.read(64).then(a => new TextDecoder().decode(a.data))
    }
    sendString(a) {
        return this.send(new TextEncoder("utf-8").encode(a))
    }
    sendHex(a) {
        const o = new Uint8Array(a.match(/.{1,2}/g).map(f => parseInt(f, 16)));
        return this.send(o)
    }
    send(a) {
        return this._writeFrame(Qa, a)
    }
    bufSendFunction() {
        if (this.send_active = !0, this.buffer.length === 0) {
            this.send_active = !1;
            return
        }
        const a = this.buffer.shift(),
            o = a[0],
            f = a[1];
        this.send(o).then(() => {
            setTimeout(() => this.bufSendFunction(), f)
        })
    }
    bufSend(a, o) {
        this.buffer.push([a, o]), this.send_active || this.bufSendFunction()
    }
    bufSendHex(a, o) {
        const f = new Uint8Array(a.match(/.{1,2}/g).map(g => parseInt(g, 16)));
        this.bufSend(f, o)
    }
    bufClear() {
        this.buffer = [], this.send_active = !1
    }
}
const Il = "drmarioserver.gblink.io",
    Ol = "443",
    Ya = N => new Uint8Array(N.match(/.{1,2}/g).map(a => parseInt(a, 16)));
class un {
    constructor(a, o, f = null) {
        this.ws = new WebSocket(a), this.ws.onmessage = (function(g) {
            this.onMessage(g)
        }).bind(this), this.ws.onerror = (function(g) {
            console.error("WebSocket error:", g), this.onerror(this, g)
        }).bind(this), this.onconnected = function() {}, this.onerror = function() {}, this.oninfoupdate = function() {}, this.ongamestart = function() {}, this.onuserinfo = function() {}, this.onstartsettings = function() {}, this.onsettingssync = function() {}, this.onnavigate = function() {}, this.onmusicsync = function() {}, this.onsettingstimer = function() {}, this.onwin = function() {}, this.onlose = function() {}, this.onlinkbyte = function() {}, this.onrequesthandshake = function() {}, this.onmatchfound = function() {}, this.onopponentdisconnect = function() {}, this.oncountdownstarted = function() {}, this.admin = !1, this.name = o, this.selectionTime = f, this.game_name = "YOU SHOULD NEVER SEE THIS", this.users = [], this.uuid = "", this.match_over = !1, this.waitForConnection()
    }
    sendRegisterMessage() {
        var a = {
            type: "register",
            name: this.name
        };
        this.selectionTime != null && (a.selection_time = this.selectionTime), this.ws.send(JSON.stringify(a))
    }
    waitForConnection() {
        this.ws.readyState === 1 ? (this.sendRegisterMessage(), this.onconnected(this)) : setTimeout(this.waitForConnection.bind(this), 100)
    }
    sendVirusCount(a) {
        this.ws.send(JSON.stringify({
            type: "virus_update",
            virus_count: a
        }))
    }
    sendStartSettings() {
        this.ws.send(JSON.stringify({
            type: "start_settings"
        }))
    }
    sendSettingsUpdate(a, o, f) {
        this.ws.send(JSON.stringify({
            type: "settings_update",
            virus_level: a,
            speed: o,
            music: f
        }))
    }
    sendMusicSelect(a) {
        this.ws.send(JSON.stringify({
            type: "music_select",
            music: a
        }))
    }
    sendStart() {
        this.ws.send(JSON.stringify({
            type: "start"
        }))
    }
    sendDead() {
        this.ws.send(JSON.stringify({
            type: "dead"
        }))
    }
    sendWin() {
        this.ws.send(JSON.stringify({
            type: "win"
        }))
    }
    sendLinkByte(a) {
        this.ws.send(JSON.stringify({
            type: "link_byte",
            byte: a
        }))
    }
    sendGbConnected() {
        this.ws.send(JSON.stringify({
            type: "gb_connected"
        }))
    }
    sendReadyNext() {
        this.ws.send(JSON.stringify({
            type: "ready_next"
        }))
    }
    cancelMatchmaking() {
        this.ws.readyState === 1 && this.ws.send(JSON.stringify({
            type: "cancel_matchmaking"
        })), this.ws.close()
    }
    static initiateGame(a, o = 5) {
        var g = new un(`wss://${Il}:${Ol}/create`, a, o);
        return g.admin = !0, g
    }
    static joinGame(a, o) {
        return new un(`wss://${Il}:${Ol}/join/` + o, a)
    }
    static findMatch(a) {
        return new un(`wss://${Il}:${Ol}/matchmake`, a)
    }
    onMessage(a) {
        var o = JSON.parse(a.data);
        switch (o.type) {
            case "game_info":
                this.game_name = o.name, this.users = o.users, this.match_over = !!o.match_over, this.ready_uuids = Array.isArray(o.ready_uuids) ? o.ready_uuids : [], this.countdown_active = !!o.countdown_active, o.admin_uuid && (this.admin = o.admin_uuid === this.uuid), this.oninfoupdate(this);
                break;
            case "request_handshake":
                this.onrequesthandshake(this);
                break;
            case "user_info":
                this.uuid = o.uuid, this.onuserinfo(this);
                break;
            case "start_settings":
                this.onstartsettings(this, o);
                break;
            case "settings_sync":
                this.onsettingssync(this, o);
                break;
            case "settings_timer":
                this.onsettingstimer(this, o);
                break;
            case "navigate_menu":
                this.onnavigate(this, o);
                break;
            case "music_sync":
                this.onmusicsync(this, o.music);
                break;
            case "bottle":
                this.bottle = Ya(String(o.bottle));
                break;
            case "start_game":
                this.rng_sequence = Ya(String(o.rng_sequence)), this.ongamestart(this);
                break;
            case "error":
                console.warn("Server error:", o.msg);
                break;
            case "win":
                this.onwin(this);
                break;
            case "lose":
                this.onlose(this);
                break;
            case "link_byte":
                typeof o.byte == "number" && this.onlinkbyte(this, o.byte);
                break;
            case "match_found":
                this.game_name = o.name, this.users = o.users, o.admin_uuid && (this.admin = o.admin_uuid === this.uuid), this.onmatchfound(this, o);
                break;
            case "opponent_disconnect":
                this.onopponentdisconnect(this);
                break;
            case "player_ready":
                break;
            case "countdown_started":
                this.oncountdownstarted(this, o.seconds);
                break;
            default:
                console.warn("Unknown message type:", o == null ? void 0 : o.type);
                break
        }
    }
}
const wf = "./".replace(/\/$/, "") + "/images";
class qa extends On.Component {
    constructor() {
        super(...arguments);
        Pe(this, "STATE_ALIVE", 0);
        Pe(this, "STATE_DEAD", 1);
        Pe(this, "STATE_WINNER", 2)
    }
    render() {
        const f = this.props.currentUserUuid != null && this.props.user.uuid === this.props.currentUserUuid ? `${this.props.user.name} (You)` : this.props.user.name;
        let g = "animation.gif",
            _ = `Virus Total: ${this.props.user.virus_count}`;
        return this.props.user.state === this.STATE_DEAD ? (g = "dead.png", _ = "Game Over") : this.props.user.state === this.STATE_WINNER && (g = "win.png", _ = "Winner!!!"), p.jsxs("div", {
            className: "col-3 player-card",
            children: [p.jsx("img", {
                src: wf + `/${g}`,
                className: "gameboy"
            }), p.jsxs("p", {
                className: "player-card-text",
                children: [p.jsx("b", {
                    children: f
                }), p.jsx("br", {}), _, p.jsx("br", {}), "Wins: ", this.props.user.num_wins]
            })]
        })
    }
}
const Ja = [".", "..", "..."];
class kf extends On.Component {
    constructor(a) {
        super(a), this.state = {
            copied: !1,
            ellipsisIndex: 0
        }
    }
    componentDidMount() {
        this.ellipsisInterval = setInterval(() => {
            this.setState(a => ({
                ellipsisIndex: (a.ellipsisIndex + 1) % Ja.length
            }))
        }, 500)
    }
    componentWillUnmount() {
        this.ellipsisInterval && clearInterval(this.ellipsisInterval)
    }
    handleCopyCode() {
        navigator.clipboard.writeText(this.props.game_code).then(() => {
            this.setState({
                copied: !0
            }), setTimeout(() => {
                this.setState({
                    copied: !1
                })
            }, 2e3)
        }).catch(a => {
            console.error("Failed to copy: ", a)
        })
    }
    render() {
        var E;
        var a;
        const o = this.props.users && this.props.users.length >= 2,
            f = [...this.props.users || []].sort((M, L) => {
                const W = M.uuid === this.props.uuid,
                    z = L.uuid === this.props.uuid;
                return W === z ? 0 : W ? -1 : 1
            });
        o ? this.props.users.length >= 2 && ((E = this.props.users.find(L => L.uuid !== this.props.uuid)) == null ? void 0 : E.gb_connected) ? a = p.jsx("p", {
            children: "Both players ready! Settings phase will start automatically..."
        }) : a = p.jsx("p", {
            children: "Waiting for opponent to connect their Game Boy..."
        }) : a = p.jsxs("div", {
            children: [p.jsxs("p", {
                children: ["Waiting for other player to join", Ja[this.state.ellipsisIndex]]
            }), p.jsx("p", {
                children: "Ensure your Game Boy is turned on and in the Dr. Mario main menu."
            })]
        });
        const g = this.props.isMatchmaking ? "Matchmaking" : this.props.game_code,
            _ = !this.props.isMatchmaking;
        return p.jsxs("div", {
            children: [p.jsxs("h2", {
                children: ["In Lobby:", " ", _ ? p.jsx("span", {
                    onClick: () => this.handleCopyCode(),
                    style: {
                        cursor: "pointer",
                        textDecoration: "underline"
                    },
                    title: "Click to copy",
                    children: g
                }) : p.jsx("span", {
                    children: g
                })]
            }), this.state.copied && p.jsx("p", {
                children: "Copied to clipboard!"
            }), p.jsx("h4", {
                children: "Players:"
            }), p.jsx("div", {
                className: "container",
                children: p.jsx("div", {
                    className: "row justify-content-center",
                    children: f.map(M => p.jsx(qa, {
                        user: M,
                        currentUserUuid: this.props.uuid
                    }, `lobby-${M.uuid}`))
                })
            }), a]
        })
    }
}
class _f extends On.Component {
    generateName() {
        var a = ["Black", "Gray", "White", "Red", "Blue", "Yellow"],
            o = ["Virus", "Doctor", "Capsule", "Bottle", "Fever", "Chill"];
        return a[Math.floor(Math.random() * a.length)] + " " + o[Math.floor(Math.random() * o.length)]
    }
    constructor(a) {
        super(a), this.state = {
            name: this.generateName(),
            game_code: "",
            selectionTime: 5,
            screen: "mode"
        }
    }
    handleNameChanged(a) {
        this.setState({
            name: a.target.value
        })
    }
    handleGameCodeChanged(a) {
        this.setState({
            game_code: a.target.value
        })
    }
    handleSelectionTimeChanged(a) {
        this.setState({
            selectionTime: Number(a.target.value)
        })
    }
    renderModeSelect() {
        return p.jsxs("div", {
            className: "connect",
            children: [p.jsx("h2", {
                children: "Select a username:"
            }), p.jsx("input", {
                type: "text",
                className: "form-control username-input",
                onChange: this.handleNameChanged.bind(this),
                value: this.state.name
            }), p.jsx("hr", {}), p.jsx("h2", {
                children: "Select Game Mode"
            }), p.jsx("div", {
                className: "container",
                children: p.jsxs("div", {
                    className: "row justify-content-center",
                    children: [p.jsxs("div", {
                        className: "col-6 col-sm-5 mb-3",
                        children: [p.jsx("button", {
                            onClick: () => this.props.onFindMatch(this.state.name),
                            className: "btn btn-lg btn-secondary btn-block",
                            children: "Find Match"
                        }), p.jsx("p", {
                            children: p.jsx("small", {
                                children: "Play a random opponent"
                            })
                        })]
                    }), p.jsxs("div", {
                        className: "col-6 col-sm-5 mb-3",
                        children: [p.jsx("button", {
                            onClick: () => this.setState({
                                screen: "private"
                            }),
                            className: "btn btn-lg btn-secondary btn-block",
                            children: "Private Lobby"
                        }), p.jsx("p", {
                            children: p.jsx("small", {
                                children: "Create or join a private game"
                            })
                        })]
                    })]
                })
            }), p.jsx("hr", {})]
        })
    }
    renderPrivateLobby() {
        return p.jsxs("div", {
            className: "connect",
            children: [p.jsx("h2", {
                children: "Select a username:"
            }), p.jsx("input", {
                type: "text",
                className: "form-control username-input",
                onChange: this.handleNameChanged.bind(this),
                value: this.state.name
            }), p.jsx("hr", {}), p.jsx("div", {
                className: "container",
                children: p.jsxs("div", {
                    className: "row",
                    children: [p.jsx("div", {
                        className: "col-6",
                        children: p.jsx("div", {
                            className: "card custom-card",
                            children: p.jsxs("div", {
                                className: "card-body",
                                children: [p.jsx("div", {
                                    className: "card-title",
                                    children: p.jsx("h4", {
                                        children: "Create game"
                                    })
                                }), p.jsxs("div", {
                                    className: "card-text",
                                    children: [p.jsxs("label", {
                                        className: "selection-time-label",
                                        htmlFor: "selection-time",
                                        children: ["Time per setting: ", this.state.selectionTime, "s"]
                                    }), p.jsx("input", {
                                        id: "selection-time",
                                        type: "range",
                                        className: "form-range selection-time-slider",
                                        min: "3",
                                        max: "20",
                                        step: "1",
                                        value: this.state.selectionTime,
                                        onChange: this.handleSelectionTimeChanged.bind(this)
                                    }), p.jsx("button", {
                                        onClick: () => this.props.onCreateGame(this.state.name, this.state.selectionTime),
                                        className: "btn btn-lg btn-secondary",
                                        children: "Create"
                                    })]
                                })]
                            })
                        })
                    }), p.jsx("div", {
                        className: "col-6",
                        children: p.jsx("div", {
                            className: "card custom-card",
                            children: p.jsxs("div", {
                                className: "card-body",
                                children: [p.jsx("div", {
                                    className: "card-title",
                                    children: p.jsx("h4", {
                                        children: "Join game"
                                    })
                                }), p.jsxs("div", {
                                    className: "card-text",
                                    children: [p.jsx("input", {
                                        type: "text",
                                        className: "form-control game-code-input",
                                        onChange: this.handleGameCodeChanged.bind(this),
                                        onKeyUp: a => a.key == "Enter" ? this.props.onJoinGame(this.state.name, this.state.game_code) : null,
                                        value: this.state.game_code,
                                        placeholder: "ABCD"
                                    }), p.jsx("button", {
                                        onClick: () => this.props.onJoinGame(this.state.name, this.state.game_code),
                                        className: "btn btn-lg btn-secondary",
                                        children: "Join"
                                    })]
                                })]
                            })
                        })
                    })]
                })
            }), p.jsx("hr", {}), p.jsx("button", {
                onClick: () => this.setState({
                    screen: "mode"
                }),
                className: "btn btn-sm btn-secondary",
                children: "Back"
            })]
        })
    }
    render() {
        return this.state.screen === "private" ? this.renderPrivateLobby() : this.renderModeSelect()
    }
}
class Xa extends On.Component {
    render() {
        const a = this.props.currentUserUuid || this.props.uuid,
            o = [...this.props.users || []].sort((f, g) => {
                const _ = f.uuid === a,
                    E = g.uuid === a;
                return _ === E ? 0 : _ ? -1 : 1
            });
        return p.jsxs("div", {
            children: [p.jsxs("h2", {
                children: ["In Game: ", this.props.isMatchmaking ? "Matchmaking" : this.props.game_code]
            }), p.jsx("div", {
                className: "container",
                children: p.jsx("div", {
                    className: "row justify-content-center players-row",
                    children: o.map(f => p.jsx(qa, {
                        user: f,
                        currentUserUuid: a
                    }, f.uuid || f.name))
                })
            })]
        })
    }
}
class xf extends On.Component {
    getMusicName(a) {
        return {
            30: "Fever",
            31: "Chill",
            32: "Off",
            48: "Fever",
            49: "Chill",
            50: "Off"
        } [a] || "Unknown"
    }
    getSpeedName(a) {
        return {
            34: "HI",
            35: "MED",
            36: "LOW",
            34: "HI",
            35: "MED",
            36: "LOW"
        } [a] || "MED"
    }
    handleMusicSelect(a) {
        this.props.onMusicSelect && this.props.onMusicSelect(a)
    }
    handleStartGame() {
        this.props.onStartGame && this.props.onStartGame()
    }
    render() {
        const {
            phase: a,
            countdown: o,
            mySelection: f,
            opponentSelection: g,
            admin: _,
            isMatchmaking: E,
            startCountdown: M
        } = this.props, L = !E && M > 0, W = {
            virus_level: 0,
            speed: 35,
            music: 48
        }, z = {
            ...W,
            ...f || {}
        }, Y = {
            ...W,
            ...g || {}
        }, V = Number(z.virus_level), ce = Number(Y.virus_level), H = ((isNaN(V) ? 0 : V) + 1) * 4, X = ((isNaN(ce) ? 0 : ce) + 1) * 4;
        return p.jsxs("div", {
            children: [p.jsx("h2", {
                children: "Game Settings"
            }), p.jsxs("div", {
                className: `settings-section${a==="virus_level"?" settings-section-active":""}`,
                children: [p.jsxs("h3", {
                    children: ["Virus Level", a === "virus_level" && o > 0 && ` (${o}s remaining)`]
                }), p.jsxs("p", {
                    children: [p.jsx("strong", {
                        children: "Your selection:"
                    }), " Level ", isNaN(V) ? 0 : V, " (", H, " viruses)"]
                }), p.jsxs("p", {
                    children: [p.jsx("strong", {
                        children: "Opponent:"
                    }), " Level ", isNaN(ce) ? 0 : ce, " (", X, " viruses)"]
                }), a === "virus_level" && p.jsx("p", {
                    children: "Adjust virus level on your Game Boy"
                })]
            }), p.jsxs("div", {
                className: `settings-section${a==="speed"?" settings-section-active":""}`,
                children: [p.jsxs("h3", {
                    children: ["Speed", a === "speed" && o > 0 && ` (${o}s remaining)`]
                }), p.jsxs("p", {
                    children: [p.jsx("strong", {
                        children: "Your selection:"
                    }), " ", this.getSpeedName(z.speed ?? 35)]
                }), p.jsxs("p", {
                    children: [p.jsx("strong", {
                        children: "Opponent:"
                    }), " ", this.getSpeedName(Y.speed ?? 35)]
                }), a === "speed" && p.jsx("p", {
                    children: "Adjust speed on your Game Boy"
                })]
            }), p.jsxs("div", {
                className: `settings-section${a==="music"?" settings-section-active":""}`,
                children: [p.jsxs("h3", {
                    children: ["Music", a === "music" && o > 0 && ` (${o}s remaining)`]
                }), E ? p.jsxs("div", {
                    children: [p.jsxs("p", {
                        children: [p.jsx("strong", {
                            children: "Selected Music:"
                        }), " ", this.getMusicName(z.music)]
                    }), p.jsx("p", {
                        children: "Music is chosen at random for matchmaking."
                    })]
                }) : _ ? p.jsxs("div", {
                    children: [p.jsx("p", {
                        children: "Only the game creator can select music (applies to both players)."
                    }), p.jsxs("div", {
                        className: "mb-2 music-button-row",
                        children: [p.jsx("button", {
                            className: `btn musicButton ${this.getMusicName(z.music)==="Fever"?"btn-secondary":"btn-outline-secondary"}`,
                            onClick: () => this.handleMusicSelect(48),
                            disabled: a !== "music",
                            children: "Fever"
                        }), p.jsx("button", {
                            className: `btn musicButton ${this.getMusicName(z.music)==="Chill"?"btn-secondary":"btn-outline-secondary"}`,
                            onClick: () => this.handleMusicSelect(49),
                            disabled: a !== "music",
                            children: "Chill"
                        }), p.jsx("button", {
                            className: `btn musicButton ${this.getMusicName(z.music)==="Off"?"btn-secondary":"btn-outline-secondary"}`,
                            onClick: () => this.handleMusicSelect(50),
                            disabled: a !== "music",
                            children: "Off"
                        })]
                    })]
                }) : p.jsxs("div", {
                    children: [p.jsxs("p", {
                        children: [p.jsx("strong", {
                            children: "Selected Music:"
                        }), " ", this.getMusicName(z.music)]
                    }), p.jsx("p", {
                        children: "Only the game creator can select music. They will choose from Fever, Chill, or Off."
                    })]
                })]
            }), a === "music" && E && p.jsx("p", {
                className: "start-game-waiting",
                children: o > 0 ? `Match starting in ${o}s...` : "Match starting..."
            }), L && p.jsxs("p", {
                className: "start-game-waiting",
                children: ["Game starting in ", M, "s..."]
            }), a === "music" && !E && _ && !L && p.jsx("button", {
                className: "btn btn-lg btn-secondary start-game-button",
                onClick: () => this.handleStartGame(),
                children: "Start Game"
            }), a === "music" && !E && !_ && !L && p.jsx("p", {
                className: "start-game-waiting",
                children: "Waiting for admin to start game..."
            })]
        })
    }
}
const Cf = "./".replace(/\/$/, "") + "/images";
class Ef extends On.Component {
    constructor(o) {
        super(o);
        Pe(this, "StateStart", "Start");
        Pe(this, "StateConnect", "Connect");
        Pe(this, "StateConnecting", "Connecting");
        Pe(this, "StateJoiningGame", "JoiningGame");
        Pe(this, "StateMatchmaking", "Matchmaking");
        Pe(this, "StateLobby", "Lobby");
        Pe(this, "StateSettings", "Settings");
        Pe(this, "StateStartingGame", "StartingGame");
        Pe(this, "StateInGame", "InGame");
        Pe(this, "StateFinished", "Finished");
        Pe(this, "StateOpponentDisconnect", "OpponentDisconnect");
        Pe(this, "StateError", "StateError");
        Pe(this, "EmulatorFreeStates", ["Start", "Connect", "Connecting", "StateError"]);
        this.state = {
            state: this.StateStart,
            music: 48,
            name: "Foo",
            game_code: "",
            users: [],
            virus_count: 0,
            virus_level: 0,
            speed: 35,
            uuid: "",
            admin: !1,
            errorMessage: "",
            currentMenu: 0,
            navigating: !1,
            navigationQueue: [],
            settingsPhase: null,
            settingsCountdown: 0,
            playerSelections: {},
            isMatchmaking: !1,
            readyCountdown: 0,
            iAmReady: !1,
            matchOver: !1,
            readyUuids: [],
            countdownActive: !1
        }, this.isMatchmaking = !1, this.countdownInterval = null, this.handshakeStarted = !1, this.emulator = null, this._handshakeActive = !1, this._serialCycleActive = !1, this._gameEndReported = !1, this._pendingBytes = [], this._gameEndSignal = null, this._awaitingGarbagePayloadFromGb = !1, this._startFromMenu = !1, this._settingsLoopRunning = !1, this.opponentSelectionRef = {
            current: {
                virus_level: 0,
                speed: 35,
                music: 48
            }
        }, this.mySelectionRef = {
            current: {
                virus_level: 0,
                speed: 35,
                music: 48
            }
        }, this.selectedMusicRef = {
            current: 48
        }, this.musicBlastRef = {
            current: 0
        }, this.syncIntervalId = null, this.virusCountRef = {
            current: 4
        }, this.opponentVirusCountRef = {
            current: 4
        }
    }
    handleStartClick(o = "usb") {
        this.serial = o === "serial" ? new Dl : new zl, this.setState({
            state: this.StateConnecting
        }), this.serial.getDevice().then(() => {
            this.setState({
                state: this.StateConnect
            })
        }).catch(() => {
            this.setState({
                state: this.StateStart,
                errorMessage: `Failed to connect ${o==="serial"?"serial port":"USB device"}`
            })
        })
    }
    componentDidUpdate(o, f) {
        this.emulator && f.state !== this.state.state && (this.emulator.setLocked(!this.EmulatorFreeStates.includes(this.state.state)), this.state.state === this.StateStart && this.emulator.hasGame && this.setState({
            state: this.StateConnect
        }))
    }
    handleEmulatorClick() {
        if (this.emulator) {
            this.emulator.open();
            return
        }
        this.setState({
            emulatorLoading: !0
        }), Zd(async () => {
            const {
                EmulatorPanel: o
            } = await import("./EmulatorPanel-CsUtOPRQ.js");
            return {
                EmulatorPanel: o
            }
        }, [], location.href).then(({
            EmulatorPanel: o
        }) => (this.emulator = new o(document.getElementById("emu-host"), {
            game: {
                name: "Dr. Mario",
                identify: Nf
            },
            emulatorUrl: "./emulator/",
            workletUrl: "./emulator/audio-worklet.js",
            storeName: "gblink-drmario-emulator",
            buttonClass: "btn btn-secondary",
            onStart: f => this.handleEmulatorStart(f),
            onClose: () => this.handleEmulatorClose()
        }), this.emulator.setLocked(!this.EmulatorFreeStates.includes(this.state.state)), this.emulator.open())).catch(o => {
            console.error("Emulator unavailable:", o), this.setState({
                emulatorError: "The emulator could not be loaded in this browser."
            })
        }).finally(() => {
            this.setState({
                emulatorLoading: !1
            })
        })
    }
    handleEmulatorStart(o) {
        this.serial = o, this.handshakeStarted = !1, this.setState({
            state: this.StateConnect
        })
    }
    handleEmulatorClose() {
        this.serial = null, this.setState({
            state: this.StateStart
        })
    }
    updateVirusCount(o) {
        const f = Math.min(Math.max(0, o), 84);
        this.virusCountRef.current = f, this.state.virus_count !== f && this.setState({
            virus_count: f
        }), this.gb && this.gb.sendVirusCount(f)
    }
    startGameTimer() {
        if (this._handshakeActive) {
            this._serialCycleActive = !1, this._pendingBytes = [];
            return
        }
        const o = this.state.state;
        if (o !== this.StateInGame && o !== this.StateFinished) {
            this._serialCycleActive = !1;
            return
        }
        this._serialCycleActive = !0;
        const f = this.opponentVirusCountRef.current.toString(16).padStart(2, "0"),
            g = o === this.StateFinished && this._gameEndSignal ? this._gameEndSignal : f,
            _ = this._pendingBytes.length > 0 ? this._pendingBytes.shift() : g;
        this.serial.sendHex(_).then(() => this.serial.read(64, 2e3)).then(E => {
            if (this._serialCycleActive = !1, this._handshakeActive) return;
            const M = E.data,
                L = M.buffer,
                W = M.byteLength != null ? M.byteLength : L && L.byteLength || 0,
                z = W > 0 ? new Uint8Array(L, M.byteOffset || 0, W)[0] : null;
            this._awaitingGarbagePayloadFromGb && z !== null && z !== void 0 ? (this._awaitingGarbagePayloadFromGb = !1, this.gb && this.gb.sendLinkByte(z & 255)) : z === 254 ? (this._awaitingGarbagePayloadFromGb = !0, this.gb && this.gb.sendLinkByte(254)) : this._gameEndReported || (z === 253 ? (this._gameEndReported = !0, this.setState({
                state: this.StateFinished
            }), this.gb && this.gb.sendDead()) : z === 248 ? (this._gameEndReported = !0, this.setState({
                state: this.StateFinished
            }), this.gb && this.gb.sendWin()) : z != null && z >= 0 && z <= 84 && z !== this.virusCountRef.current && this.updateVirusCount(z)), setTimeout(() => this.startGameTimer(), 30)
        }).catch(() => {
            this._serialCycleActive = !1, !this._handshakeActive && (o === this.StateInGame || o === this.StateFinished) && setTimeout(() => this.startGameTimer(), 50)
        })
    }
    attemptHandshakeForSettings() {
        if (!this.serial || !this.gb) {
            console.warn("No serial or gb, cannot perform handshake");
            return
        }
        this.state.state !== this.StateSettings && (this.serial.sendHex("30"), this.serial.readHex(1, 5e3).then(o => {
            if (!((o && o.toUpperCase()) === "60")) {
                setTimeout(() => this.attemptHandshakeForSettings(), 100);
                return
            }
            setTimeout(() => {
                this.serial.sendHex("00"), this.serial.readHex(1, 5e3).then(g => {
                    if (!((g && g.toUpperCase()) === "60")) {
                        setTimeout(() => this.attemptHandshakeForSettings(), 100);
                        return
                    }
                    this.serial.sendHex("00"), this.serial.readHex(1, 5e3).then(() => {
                        this.gb.sendGbConnected()
                    }).catch(() => {
                        this.gb.sendGbConnected()
                    })
                }).catch(() => {
                    setTimeout(() => this.attemptHandshakeForSettings(), 100)
                })
            }, 30)
        }).catch(() => {
            setTimeout(() => this.attemptHandshakeForSettings(), 100)
        }))
    }
    gbRequestHandshake(o) {
        this.handshakeStarted || (this.handshakeStarted = !0, this.attemptHandshakeForSettings())
    }
    navigateToMenu(o) {
        if (this.state.navigating) return;
        const f = "80";
        let g;
        o === 0 ? g = "00" : o === 1 ? g = this.state.speed.toString(16).padStart(2, "0") : o === 2 ? g = (this.state.music ?? 48).toString(16).padStart(2, "0") : g = "00", this.setState({
            navigating: !0,
            navigationQueue: [g, f, "19"],
            navigationTargetMenu: o
        })
    }
    parseGameBoyResponse(o, f) {
        const _ = (typeof o == "string" ? o : String(o || "")).trim().slice(0, 2);
        if (!_) return;
        const E = parseInt(_, 16);
        if (isNaN(E)) return;
        const M = f ?? this.state.currentMenu;
        E >= 0 && E <= 20 && M === 0 ? (this.mySelectionRef.current.virus_level = E, this.setState(L => L.virus_level === E ? null : {
            virus_level: E
        }, () => {
            this.gb && this.gb.sendSettingsUpdate(this.state.virus_level, this.state.speed, this.state.music)
        })) : E >= 34 && E <= 36 && M === 1 && (this.mySelectionRef.current.speed = E, this.setState(L => L.speed === E ? null : {
            speed: E
        }, () => {
            this.gb && this.gb.sendSettingsUpdate(this.state.virus_level, this.state.speed, this.state.music)
        }))
    }
    startSettingsPollingLoop() {
        this._settingsLoopRunning || (this._settingsLoopRunning = !0, this.settingsPollingTick())
    }
    settingsPollingTick() {
        setTimeout(() => {
            if (this.state.state !== this.StateSettings) {
                this._settingsLoopRunning = !1;
                return
            }
            if (this.state.navigationQueue && this.state.navigationQueue.length > 0) {
                const L = [...this.state.navigationQueue],
                    W = L.length === 2,
                    z = L.shift();
                this.setState({
                    navigationQueue: L
                }), L.length === 0 && this.state.navigationTargetMenu !== null && this.setState({
                    currentMenu: this.state.navigationTargetMenu,
                    navigating: !1,
                    navigationTargetMenu: null
                }), W || (this.serial.sendHex(z), this.serial.readHex(1).then(() => {}).catch(() => {})), this.settingsPollingTick();
                return
            }
            const f = this.state.currentMenu,
                g = this.opponentSelectionRef.current,
                _ = f === 0 ? (g.virus_level ?? 0).toString(16).padStart(2, "0") : f === 1 ? (g.speed ?? 35).toString(16).padStart(2, "0") : f === 2 ? (this.selectedMusicRef.current ?? 48).toString(16).padStart(2, "0") : "00",
                E = L => {
                    this.serial.sendHex(_), this.serial.readHex(1, 500).then(W => {
                        this.state.navigating || this.parseGameBoyResponse(W, f)
                    }).catch(() => {}).finally(() => {
                        L > 1 ? E(L - 1) : (f === 2 && this.musicBlastRef.current > 0 && this.musicBlastRef.current--, this.settingsPollingTick())
                    })
                },
                M = f === 2 && this.musicBlastRef.current > 0 ? 3 : 1;
            E(M)
        }, 30)
    }
    handleCreateGame(o, f = 5) {
        this.isMatchmaking = !1, this.setState({
            state: this.StateJoiningGame,
            admin: !0,
            name: o,
            isMatchmaking: !1
        }), this.gb = un.initiateGame(o, f), this.setGbCallbacks()
    }
    handleJoinGame(o, f) {
        if (!f || f.length != 4) {
            console.error("not a valid input. must have length 4");
            return
        }
        this.isMatchmaking = !1, this.setState({
            state: this.StateJoiningGame,
            admin: !1,
            name: o,
            game_code: f,
            isMatchmaking: !1
        }), this.gb = un.joinGame(o, f), this.setGbCallbacks()
    }
    handleFindMatch(o) {
        this.isMatchmaking = !0, this.setState({
            state: this.StateMatchmaking,
            name: o,
            admin: !1,
            isMatchmaking: !0,
            readyCountdown: 0,
            iAmReady: !1
        }), this.gb = un.findMatch(o), this.setGbCallbacks()
    }
    handleCancelMatchmaking() {
        this.gb && (this.gb.cancelMatchmaking(), this.gb = null), this.isMatchmaking = !1, this.setState({
            state: this.StateConnect,
            isMatchmaking: !1
        })
    }
    handleHostNext() {
        !this.gb || !this.state.admin || (this.state.matchOver ? this.gb.sendStartSettings() : this.gb.sendStart())
    }
    handleReadyNext() {
        this.gb && (this.gb.sendReadyNext(), this.setState({
            iAmReady: !0
        }))
    }
    setGbCallbacks() {
        this.gb.onconnected = this.gbConnected.bind(this), this.gb.oninfoupdate = this.gbInfoUpdate.bind(this), this.gb.onrequesthandshake = this.gbRequestHandshake.bind(this), this.gb.ongamestart = this.gbGameStart.bind(this), this.gb.onuserinfo = this.gbUserInfo.bind(this), this.gb.onstartsettings = this.gbStartSettings.bind(this), this.gb.onsettingssync = this.gbSettingsSync.bind(this), this.gb.onnavigate = this.gbNavigate.bind(this), this.gb.onmusicsync = this.gbMusicSync.bind(this), this.gb.onsettingstimer = this.gbSettingsTimer.bind(this), this.gb.onwin = this.gbWin.bind(this), this.gb.onlose = this.gbLose.bind(this), this.gb.onlinkbyte = this.gbLinkByte.bind(this), this.gb.onerror = this.gbError.bind(this), this.gb.onmatchfound = this.gbMatchFound.bind(this), this.gb.onopponentdisconnect = this.gbOpponentDisconnect.bind(this), this.gb.oncountdownstarted = this.gbCountdownStarted.bind(this)
    }
    gbConnected(o) {
        this.handshakeStarted = !1, !this.isMatchmaking && this.setState({
            game_code: o.game_name,
            users: o.users,
            state: this.StateLobby
        })
    }
    gbMatchFound(o, f) {
        const g = f && f.admin_uuid ? f.admin_uuid === o.uuid : o.admin;
        this.handshakeStarted = !1, this.setState({
            game_code: o.game_name,
            users: o.users || f && f.users || [],
            admin: g,
            state: this.StateLobby,
            isMatchmaking: !0,
            readyCountdown: 0,
            iAmReady: !1
        })
    }
    gbOpponentDisconnect(o) {
        const f = this.state.state === this.StateInGame || this.state.state === this.StateStartingGame || this.state.state === this.StateFinished || this.state.state === this.StateSettings;
        if (!this.isMatchmaking) return;
        this.gb && (this.gb.ws.close(), this.gb = null);
        const g = () => {
            this.handleFindMatch(this.state.name)
        };
        f ? (this.setState({
            state: this.StateOpponentDisconnect
        }), setTimeout(g, 5e3)) : g()
    }
    gbCountdownStarted(o, f) {
        this.countdownInterval && (clearInterval(this.countdownInterval), this.countdownInterval = null);
        let g = f;
        this.setState({
            readyCountdown: g
        }), this.countdownInterval = setInterval(() => {
            g -= 1, g <= 0 ? (clearInterval(this.countdownInterval), this.countdownInterval = null, this.setState({
                readyCountdown: 0
            })) : this.setState({
                readyCountdown: g
            })
        }, 1e3)
    }
    gbGameStart(o) {
        this.countdownInterval && (clearInterval(this.countdownInterval), this.countdownInterval = null), this.setState({
            readyCountdown: 0,
            iAmReady: !1
        });
        const f = this._startFromMenu;
        this._startFromMenu = !1, this._handshakeActive = !0, this._gameEndReported = !1, this._pendingBytes = [], this._gameEndSignal = null, this._awaitingGarbagePayloadFromGb = !1, this.serial && this.serial.bufClear();
        const g = o.rng_sequence && o.rng_sequence.length > 0 ? o.rng_sequence : null,
            _ = o.bottle && o.bottle.length > 0 ? o.bottle : null;
        if (!g || !_) {
            console.error("Game start: missing server RNG data (rng_sequence or bottle). Server must send these."), this.setState({
                state: this.StateError,
                errorMessage: "Missing server RNG data"
            });
            return
        }
        const M = (Math.max(0, Number(this.state.virus_level) || 0) + 1) * 4,
            W = (Math.max(0, Number(this.opponentSelectionRef.current.virus_level) || 0) + 1) * 4,
            z = 4,
            Y = 2e3,
            V = {
                last: null
            };
        this.syncIntervalId != null && (clearInterval(this.syncIntervalId), this.syncIntervalId = null), this.setState({
            state: this.StateStartingGame
        });
        const ce = D => {
                console.error("Game init read error", D), this._handshakeActive = !1, this.setState({
                    state: this.StateError,
                    errorMessage: `Game Boy init failed: ${D&&D.message?D.message:String(D)}`
                })
            },
            H = (D, Q, P = 0) => {
                const U = (T = 0) => {
                    this.serial.readHex(1, Y).then(h => {
                        V.last = h && String(h).toUpperCase().trim() || "", setTimeout(Q, z)
                    }).catch(h => {
                        T < 6 ? setTimeout(() => U(T + 1), 300) : ce(h)
                    })
                };
                this.serial.sendHex(D).then(() => {
                    P > 0 ? setTimeout(U, P) : U()
                }).catch(ce)
            },
            X = () => {
                H("18", () => H("18", We), f ? 0 : 100)
            },
            q = 50,
            lt = 80;
        let ze = 0;
        const We = () => {
                ze = 0;
                const D = () => {
                    if (V.last === "66") {
                        const P = (g[0] != null ? g[0] : 0).toString(16).padStart(2, "0");
                        H(P, () => ge(1));
                        return
                    }
                    if (ze++, ze >= q) {
                        ce(new Error(`step 2: no 0x66 after ${q} tries, last was 0x${V.last||"??"}`));
                        return
                    }
                    H("99", D)
                };
                setTimeout(() => H("99", D), lt)
            },
            ge = D => {
                if (D < g.length) {
                    const Q = (g[D] != null ? g[D] : 0).toString(16).padStart(2, "0");
                    H(Q, () => ge(D + 1));
                    return
                }
                H("33", () => {
                    V.last === "77" ? H("18", Ie) : V.last === "D0" ? Ie() : ge(D)
                })
            },
            De = () => {
                if (V.last === "D0") {
                    H("E0", we);
                    return
                }
                if (V.last && V.last !== "77") {
                    const D = parseInt(V.last, 16);
                    if (!isNaN(D) && D >= 4 && D <= 84 && D % 4 === 0) {
                        const Q = W.toString(16).padStart(2, "0");
                        H(Q, Me);
                        return
                    }
                }
                H("18", De)
            },
            we = () => {
                if (V.last === "D0") {
                    H("C0", Ce);
                    return
                }
                H("E0", we)
            },
            Ce = () => {
                if (V.last === "C0") {
                    const D = (_[0] != null ? _[0] : 255).toString(16).padStart(2, "0");
                    H(D, () => ot(1));
                    return
                }
                H("C0", Ce)
            },
            Ie = De,
            ot = D => {
                if (D < _.length) {
                    const Q = (_[D] != null ? _[D] : 255).toString(16).padStart(2, "0");
                    H(Q, () => ot(D + 1));
                    return
                }
                H("FF", be)
            },
            Ze = () => {
                if (V.last === "D1") {
                    H("C1", mt);
                    return
                }
                H("FF", Ze)
            },
            mt = () => {
                const D = parseInt(V.last, 16);
                if (!isNaN(D) && D >= 4 && D <= 84 && D % 4 === 0) {
                    const Q = W.toString(16).padStart(2, "0");
                    H(Q, Me);
                    return
                }
                H("00", mt)
            },
            be = Ze,
            Me = () => {
                if (this.virusCountRef.current = M, this.opponentVirusCountRef.current = W, this.state.users && this.state.users.length >= 2 && this.gb && this.gb.uuid) {
                    const D = this.state.users.find(Q => Q.uuid !== this.gb.uuid);
                    D != null && typeof D.virus_count == "number" && D.virus_count > 0 && (this.opponentVirusCountRef.current = Math.min(Math.max(0, D.virus_count), 84))
                }
                this._handshakeActive = !1, this._gameEndReported = !1, this.setState({
                    state: this.StateInGame,
                    virus_count: M
                }, () => {
                    this.gb && this.gb.sendVirusCount(M), this.startGameTimer()
                })
            },
            $e = 17,
            Qe = D => {
                if (D >= $e) {
                    setTimeout(X, z);
                    return
                }
                const Q = () => setTimeout(() => Qe(D + 1), 30);
                this.serial.sendHex("E8").then(() => {
                    this.serial.readHex(1, Y).then(P => {
                        V.last = P && String(P).toUpperCase().trim() || "", Q()
                    }).catch(() => Q())
                }).catch(ce)
            };
        this.waitForSerialIdle().then(() => {
            f ? setTimeout(X, z) : Qe(0)
        })
    }
    waitForSerialIdle() {
        return new Promise(o => {
            const f = () => {
                !this._serialCycleActive && !this.serial.send_active && this.serial.buffer.length === 0 ? o() : setTimeout(f, 5)
            };
            f()
        })
    }
    leaveMatchResults() {
        const o = (f, g) => f.reduce((_, E) => _.then(() => this.serial.sendHex(E).then(() => this.serial.readHex(1, 500)).catch(() => {}).then(() => new Promise(M => setTimeout(M, g)))), Promise.resolve());
        return this.waitForSerialIdle().then(() => o(["E8", "E8", "E8"], 30)).then(() => o(new Array(12).fill("00"), 30))
    }
    gbUserInfo(o) {
        this.setState({
            uuid: o.uuid
        })
    }
    gbInfoUpdate(o) {
        if (this.isMatchmaking && this.state.state === this.StateMatchmaking) return;
        const f = Array.isArray(o.users) ? [...o.users] : [],
            g = this.gb && this.gb.uuid && f.find(E => E.uuid === this.gb.uuid),
            _ = {
                game_code: o.game_name,
                users: f,
                matchOver: !!o.match_over,
                readyUuids: Array.isArray(o.ready_uuids) ? o.ready_uuids : [],
                countdownActive: !!o.countdown_active
            };
        if (typeof o.admin == "boolean" && (_.admin = o.admin), g != null && typeof g.virus_count == "number") {
            const E = Math.min(Math.max(0, g.virus_count), 84);
            _.virus_count = E, this.virusCountRef.current = E
        }
        if (this.setState(_), f.length >= 2 && this.gb && this.gb.uuid) {
            const E = f.find(M => M.uuid !== this.gb.uuid);
            if (E != null && typeof E.virus_count == "number" && E.virus_count > 0) {
                const M = Math.min(Math.max(0, E.virus_count), 84);
                this.opponentVirusCountRef.current = M
            }
        }
        o.users && o.users.length === 2 && this.serial && this.gb && !this.handshakeStarted && (this.handshakeStarted = !0, this.attemptHandshakeForSettings())
    }
    gbStartSettings(o, f) {
        if (this._startFromMenu = !0, this.countdownInterval && (clearInterval(this.countdownInterval), this.countdownInterval = null), this.setState({
                readyCountdown: 0,
                iAmReady: !1
            }), this.state.state === this.StateFinished && this.serial) {
            this._handshakeActive = !0, this._gameEndSignal = null, this._pendingBytes = [], this._awaitingGarbagePayloadFromGb = !1, this.setState({
                state: this.StateStartingGame,
                matchOver: !1
            }), this.leaveMatchResults().then(() => {
                this._handshakeActive = !1, this.enterSettings(f)
            });
            return
        }
        this.enterSettings(f)
    }
    enterSettings(o) {
        const f = this.state.music != null ? typeof this.state.music == "number" ? this.state.music : parseInt(this.state.music, 16) : 48,
            g = f >= 48 && f <= 50 ? f : 48;
        this.mySelectionRef.current = {
            virus_level: this.state.virus_level,
            speed: this.state.speed,
            music: g
        }, this.selectedMusicRef.current = g, this.setState({
            state: this.StateSettings,
            settingsPhase: o.phase,
            settingsCountdown: o.countdown,
            currentMenu: 0,
            navigating: !1,
            navigationQueue: [],
            navigationTargetMenu: null,
            music: g,
            matchOver: !1
        }), this.startSettingsPollingLoop(), this.syncIntervalId != null && clearInterval(this.syncIntervalId), this.syncIntervalId = setInterval(() => {
            if (this.state.state !== this.StateSettings) {
                this.syncIntervalId != null && clearInterval(this.syncIntervalId), this.syncIntervalId = null;
                return
            }
            if (this.gb) {
                const _ = this.mySelectionRef.current;
                this.gb.sendSettingsUpdate(_.virus_level, _.speed, _.music)
            }
        }, 500)
    }
    gbSettingsSync(o, f) {
        f.opponent_selection != null && (this.opponentSelectionRef.current = {
            virus_level: Number(f.opponent_selection.virus_level) || 0,
            speed: f.opponent_selection.speed ?? 35,
            music: f.opponent_selection.music ?? 48
        }, this.setState({
            playerSelections: f
        }))
    }
    gbNavigate(o, f) {
        this.setState({
            settingsPhase: f.phase,
            settingsCountdown: f.countdown
        }), this.navigateToMenu(f.target_menu)
    }
    gbMusicSync(o, f) {
        const g = typeof f == "number" ? f : parseInt(f, 16);
        this.selectedMusicRef.current = g, this.musicBlastRef.current = 8, this.setState({
            music: g.toString(16).padStart(2, "0")
        })
    }
    gbSettingsTimer(o, f) {
        this.setState({
            settingsCountdown: f.countdown
        })
    }
    gbWin(o) {
        this._gameEndSignal = "FD", this._handshakeActive || this._pendingBytes.push("FD", "FD")
    }
    gbLose(o) {
        this._gameEndSignal = "F8", this._handshakeActive || this._pendingBytes.push("F8", "F8")
    }
    gbLinkByte(o, f) {
        this._handshakeActive || typeof f != "number" || f < 0 || f > 255 || this._pendingBytes.push(f.toString(16).padStart(2, "0").toUpperCase())
    }
    gbError(o, f) {
        console.error("WebSocket error:", f), this.setState({
            state: this.StateError,
            errorMessage: "Failed to connect to game server. Please check your connection and try again."
        })
    }
    handleMusicSelect(o) {
        this.gb && this.state.admin && (this.selectedMusicRef.current = o, this.musicBlastRef.current = 8, this.gb.sendMusicSelect(o), this.setState({
            music: o.toString(16).padStart(2, "0")
        }))
    }
    handleStartGame() {
        if (!this.gb || !this.serial) {
            this.setState({
                state: this.StateError,
                errorMessage: "No Game Boy or server connection."
            });
            return
        }
        this.state.admin && this.gb.sendStart()
    }
    renderLobbyNext() {
        const o = this.state.uuid || this.gb && this.gb.uuid,
            f = this.state.readyUuids || [],
            g = (this.state.users || []).filter(W => W.uuid !== o),
            _ = this.state.countdownActive || this.state.readyCountdown > 0,
            E = this.state.matchOver ? "New match settings" : "Next game",
            M = W => p.jsx("p", {
                style: {
                    color: "white",
                    marginTop: "0.75rem"
                },
                children: W
            });
        if (this.state.admin) {
            const W = f.includes(o),
                z = g.length > 0 ? g[0].name : "the other player";
            return p.jsxs("div", {
                children: [p.jsx("button", {
                    onClick: () => this.handleHostNext(),
                    className: "btn btn-lg btn-secondary",
                    disabled: W || _,
                    children: "Start Next Game"
                }), this.state.readyCountdown > 0 ? M(`${E} starting in ${this.state.readyCountdown}s...`) : W && !_ && M(`Waiting for ${z}...`)]
            })
        }
        const L = f.includes(o);
        return p.jsxs("div", {
            children: [p.jsx("button", {
                onClick: () => this.handleReadyNext(),
                className: "btn btn-lg btn-secondary",
                disabled: L,
                children: "I'm Ready"
            }), this.state.readyCountdown > 0 ? M(`${E} starting in ${this.state.readyCountdown}s...`) : L && M("Waiting for the host to start...")]
        })
    }
    render() {
        var f;
        const o = "usb" in navigator ? "usb" : "serial" in navigator ? "serial" : null;
        return o || typeof WebAssembly == "object" ? this.state.state === this.StateStart ? p.jsxs("div", {
            className: "connect",
            children: [p.jsx("img", {
                src: `${Cf}/animation.gif`,
                className: "gameboy hero-icon",
                alt: ""
            }), p.jsx("h2", {
                className: "cover-heading",
                children: "Dr. Mario Online"
            }), p.jsx("p", {
                className: "lead",
                children: "Connect your Game Boy, boot Dr. Mario, and start playing with your friends!"
            }), p.jsx("hr", {}), p.jsxs("div", {
                className: "connect-hardware",
                children: [p.jsx("h4", {
                    children: "Connect your Game Boy"
                }), o ? p.jsxs(p.Fragment, {
                    children: [p.jsx("p", {
                        children: 'Connect your Game Boy with the USB to Game Link adapter and click "Connect".'
                    }), p.jsx("button", {
                        onClick: g => this.handleStartClick(o),
                        className: "btn btn-lg btn-secondary",
                        children: o === "serial" ? "Connect Serial" : "Connect USB"
                    })]
                }) : p.jsx("p", {
                    children: "This browser can't use the USB adapter (Chrome, Edge or Firefox 151 and later can)."
                })]
            }), p.jsxs("div", {
                className: "emu-offer",
                children: [p.jsx("p", {
                    children: this.state.emulatorError || (o ? "No Game Boy at hand? Play Dr. Mario in your browser with your own ROM." : "You can still play Dr. Mario in your browser with your own ROM.")
                }), p.jsx("button", {
                    onClick: g => this.handleEmulatorClick(),
                    disabled: !!this.state.emulatorLoading,
                    className: "btn btn-lg btn-secondary",
                    children: "Use emulator"
                })]
            }), p.jsxs("div", {
                className: "emu-waiting",
                children: [p.jsx("h4", {
                    children: "Load your Dr. Mario ROM"
                }), p.jsx("p", {
                    children: "Once it's running in the emulator, it links up here just like a Game Boy on the adapter."
                })]
            }), p.jsx("br", {}), p.jsx("small", {
                children: "Version: 0.3.0"
            })]
        }) : this.state.state === this.StateConnect ? p.jsxs("div", {
            className: "connect",
            children: [p.jsx("div", {
                style: {
                    fontSize: "80px"
                },
                children: "💊"
            }), p.jsx("h2", {
                className: "cover-heading",
                children: "Dr. Mario"
            }), p.jsx("p", {
                className: "lead",
                children: "Play Dr. Mario with your friends online!"
            }), p.jsx("hr", {}), p.jsx(_f, {
                onFindMatch: g => this.handleFindMatch(g),
                onCreateGame: (g, _) => this.handleCreateGame(g, _),
                onJoinGame: (g, _) => this.handleJoinGame(g, _)
            }), p.jsx("br", {}), p.jsx("small", {
                children: "Version: 0.3.0"
            })]
        }) : this.state.state === this.StateConnecting ? p.jsx("div", {
            className: "connect",
            children: p.jsx("h2", {
                children: "Connecting..."
            })
        }) : this.state.state === this.StateJoiningGame ? p.jsx("div", {
            className: "connect",
            children: p.jsx("h2", {
                children: "Connecting to game server..."
            })
        }) : this.state.state === this.StateMatchmaking ? p.jsxs("div", {
            className: "connect",
            children: [p.jsx("h2", {
                children: "Finding Opponent..."
            }), p.jsx("p", {
                children: "Please wait while we find you a match!"
            }), p.jsx("div", {
                className: "spinner-border text-light",
                role: "status",
                "aria-label": "Finding opponent"
            }), p.jsx("hr", {}), p.jsx("button", {
                onClick: () => this.handleCancelMatchmaking(),
                className: "btn btn-lg btn-secondary",
                children: "Cancel"
            })]
        }) : this.state.state === this.StateLobby ? p.jsx("div", {
            className: "connect",
            children: p.jsx(kf, {
                game_code: this.state.game_code,
                users: this.state.users,
                admin: this.state.admin,
                uuid: this.state.uuid,
                isMatchmaking: this.state.isMatchmaking
            })
        }) : this.state.state === this.StateSettings ? p.jsx("div", {
            className: "connect",
            children: p.jsx(xf, {
                phase: this.state.settingsPhase,
                countdown: this.state.settingsCountdown,
                mySelection: {
                    virus_level: this.state.virus_level,
                    speed: this.state.speed,
                    music: this.state.music
                },
                opponentSelection: ((f = this.state.playerSelections) == null ? void 0 : f.opponent_selection) ?? this.opponentSelectionRef.current,
                admin: this.state.admin,
                isMatchmaking: this.state.isMatchmaking,
                onMusicSelect: g => this.handleMusicSelect(g),
                startCountdown: this.state.readyCountdown,
                onStartGame: () => this.handleStartGame()
            })
        }) : this.state.state === this.StateStartingGame ? p.jsx("div", {
            className: "connect",
            children: p.jsx("h2", {
                children: "Starting game..."
            })
        }) : this.state.state === this.StateInGame ? p.jsx("div", {
            className: "connect",
            children: p.jsx(Xa, {
                game_code: this.state.game_code,
                users: this.state.users,
                admin: this.state.admin,
                currentUserUuid: this.state.uuid || this.gb && this.gb.uuid,
                isMatchmaking: this.state.isMatchmaking
            })
        }) : this.state.state === this.StateFinished ? p.jsxs("div", {
            className: "connect",
            children: [p.jsx(Xa, {
                game_code: this.state.game_code,
                users: this.state.users,
                admin: this.state.admin,
                uuid: this.state.uuid,
                isMatchmaking: this.state.isMatchmaking
            }), p.jsx("h2", {
                children: this.state.matchOver ? "Match over!" : "Game finished!"
            }), this.state.matchOver && (() => {
                const g = (this.state.users || []).find(_ => (_.match_wins ?? 0) >= 3);
                return p.jsxs("p", {
                    style: {
                        color: "white"
                    },
                    children: [g ? `${g.name} wins the match! ` : "", "Pick new settings for the next match."]
                })
            })(), this.state.isMatchmaking ? p.jsxs("div", {
                children: [this.state.readyCountdown > 0 && p.jsxs("p", {
                    children: ["Next round starting in ", this.state.readyCountdown, "s..."]
                }), p.jsx("button", {
                    onClick: () => this.handleReadyNext(),
                    className: "btn btn-lg btn-secondary",
                    disabled: this.state.iAmReady,
                    children: this.state.iAmReady ? "Waiting for opponent..." : this.state.matchOver ? "Next Match (new settings)" : "Start Next Round"
                })]
            }) : this.renderLobbyNext()]
        }) : this.state.state === this.StateOpponentDisconnect ? p.jsxs("div", {
            className: "connect",
            children: [p.jsx("h2", {
                children: "Opponent Disconnected"
            }), p.jsx("p", {
                children: "Your opponent has left the game. Finding a new match..."
            })]
        }) : this.state.state === this.StateError ? p.jsxs("div", {
            className: "connect",
            children: [p.jsx("h2", {
                children: "Error"
            }), p.jsx("h3", {
                children: this.state.errorMessage
            }), p.jsx("p", {
                children: " "
            }), p.jsx("button", {
                onClick: g => this.setState({
                    state: this.StateStart,
                    errorMessage: ""
                }),
                className: "btn btn-lg btn-secondary",
                children: "Back to Start"
            })]
        }) : p.jsxs("div", {
            children: ["Invalid state ", this.state.state]
        }) : p.jsxs("div", {
            children: [p.jsx("h2", {
                children: "Sorry, your browser supports neither WebUSB nor WebSerial!"
            }), p.jsx("p", {
                children: "Use Chrome/Edge (WebUSB or WebSerial) or Firefox 151+ (WebSerial)."
            })]
        })
    }
}

function Nf(N) {
    return String.fromCharCode(...N.subarray(308, 324)).replace(/\0+$/, "") === "DR.MARIO" ? {
        title: "Dr. Mario"
    } : null
}
