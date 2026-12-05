/* SPDX-License-Identifier: GPL-3.0-only
 * GB-Link Companion: PokemonGB Online (pokemon.gblink.io: trades and battles for Red/Blue/Yellow,
 * Gold/Silver/Crystal, and Ruby/Sapphire/Emerald/FireRed/LeafGreen through the GB-Link) on the Switch.
 * The page's own app (src/ui/AppUI.js) runs headless with the adapter on WebSerial; this sets its
 * choices, presses Start and reads its status.
 * gblOptions: {gen: '1'|'2'|'3', trade: 'link'|'pool'|'battle', room: '12345', timeCapsule, language}
 */
import { AppUI } from './src/ui/AppUI.js';
import { GSCTrading } from './src/services/GSCTrading.js';

const opts = gblOptions || {};
const app = new AppUI();
const el = app.elements;
const lines = [];
let prompt = null; // a question from the other player (another connection mode)
let progress = null;
let wait = 0;

app.log = (msg) => {
    lines.push(String(msg));
    if (lines.length > 6) lines.shift();
    if (app.settings.get('verbose')) console.log(msg);
    if (String(msg).startsWith('[ERROR]') && el.statusIndicator.dataset.type !== 'error') app.setStatus(String(msg).replace('[ERROR]', '').trim(), 'error');
};
app.setProgress = (label, done, total) => { progress = { label, done, total }; };
app.hideProgress = () => { progress = null; };
app.showBattleWait = (seconds) => { wait = Math.ceil(seconds); clearInterval(app._waitTimer); app._waitTimer = setInterval(() => { if (--wait <= 0) clearInterval(app._waitTimer); }, 1000); };
app.hideBattleWait = () => { wait = 0; clearInterval(app._waitTimer); };
app.showNegotiationPrompt = (peerMode) => new Promise((resolve) => { prompt = { peerMode, resolve }; });

// the player's choices, as the page's buttons set them
app.selectedGen = String(opts.gen || '2');
app.selectedTradeType = opts.trade || 'link';
app.isTimeCapsule = !!opts.timeCapsule && app.selectedGen === '2';
if (opts.language) app.settings.set('language', +opts.language);
el.roomCode.value = String(opts.room || '');

let phase = 'connecting'; // connecting, ready, trading, stopped
let started = false;
(async () => {
    await app.connect('serial');
    if (!app.usb.isConnected) { phase = 'stopped'; return; }
    phase = 'ready';
    if (opts.autoStart !== false) start();
})();

async function start() {
    if (started) return;
    started = true;
    if (app.selectedGen === '3' && opts.multiboot !== false) {
        app.setStatus('Sending the trade program to the GBA...', 'active', 'Switch the GBA on with the game in it while holding START and SELECT, so it waits for the link.');
        await app.sendMultiboot();
    }
    phase = 'trading';
    await app.startTrade();
    phase = 'stopped';
    started = false;
}

const KIND = { link: 'Trade with a friend', pool: 'Trade pool', battle: 'Battle' };

function view() {
    const gen = app.selectedGen;
    const v = {
        title: `Pokémon Gen ${gen}${app.isTimeCapsule ? ' (Time Capsule)' : ''}`,
        screen: phase,
        status: String(el.statusText.textContent || ''),
        detail: String(el.statusDetail.textContent || ''),
        code: app.selectedTradeType === 'pool' ? '' : String(el.roomCode.value || '').padStart(5, '0'),
        codeLabel: 'Room',
        players: [],
        actions: [],
        log: lines.slice(-4),
    };
    v.error = el.statusIndicator.dataset.type === 'error';
    v.subtitle = `${KIND[app.selectedTradeType] || ''} · ${GSCTrading.LANGUAGE_NAMES[app.gameLanguage(gen)] || 'English'} game`;
    if (progress) v.progress = { label: progress.label, done: progress.done, total: progress.total };
    if (wait > 0) v.detail = (v.detail ? v.detail + '  ' : '') + `Next turn check in ${wait}s.`;
    const act = (id, label, extra = {}) => v.actions.push({ id, label, ...extra });
    if (prompt) {
        v.status = `The other player wants to use a ${prompt.peerMode} connection`;
        v.detail = 'Switch to it?';
        act('negotiate-yes', 'Yes', { primary: true });
        act('negotiate-no', 'No');
        return v;
    }
    if (phase === 'connecting') { v.busy = true; v.status = v.status || 'Connecting to the GB-Link...'; }
    if (phase === 'trading') {
        if (app.selectedTradeType === 'battle' && wait > 0) act('skip-wait', 'Start the turn now');
        act('stop', 'Stop', { hint: 'Leaves the room' });
    } else if (phase === 'ready' || phase === 'stopped') {
        if (app.usb && app.usb.isConnected) act('start', started ? 'Starting...' : 'Start', { primary: true });
        else act('reconnect', 'Connect the GB-Link again');
        if (app.selectedTradeType !== 'pool') act('room', 'Change the room code', { input: 'digits', maxLength: 5 });
    }
    return v;
}

gbo.onAction = (a) => {
    const id = String(a.id || '');
    if (id === 'negotiate-yes' || id === 'negotiate-no') { const p = prompt; prompt = null; p && p.resolve(id === 'negotiate-yes'); }
    else if (id === 'start') start();
    else if (id === 'stop') app.stopTrade();
    else if (id === 'skip-wait') app.protocol?.skipTurnWait?.();
    else if (id === 'room') { const r = String(a.value || '').replace(/\D/g, ''); if (r) el.roomCode.value = r; }
    else if (id === 'reconnect') { phase = 'connecting'; app.connect('serial').then(() => { phase = app.usb.isConnected ? 'ready' : 'stopped'; }); }
    gbo.show(view());
};
gbo.linkLost = () => { app.setStatus('The GB-Link stopped answering', 'error'); if (app.protocol) app.protocol.stopTrade = true; };
setInterval(() => gbo.show(view()), 100);
gbo.show(view());
