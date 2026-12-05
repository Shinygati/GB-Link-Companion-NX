/* SPDX-License-Identifier: GPL-3.0-only
 * GB-Link Companion: Pokemon TCG online (tcg.gblink.io: Pokemon Trading Card Game and Pokemon Card GB2)
 * on the Switch. The page's own app (app.js, from its bundle) runs headless with the adapter on
 * WebSerial; this presses its buttons and reads its state.
 * gblOptions: {mode: 'match'|'create'|'join', code, cart: 'tcg'|'gb2', prizes}
 */
include('app.js');
const app = new Qf({});
const opts = gblOptions || {};
let modeDone = false;
if (opts.cart && Cr[opts.cart]) app.handleChooseCart(opts.cart);
app.componentDidMount && app.componentDidMount();
app.handleStartClick('serial');

const ON_GB = 'On the Game Boy, talk to the Battle Center clerk and pick a deck, then wait on "Press START when ready" (don\'t press START).';

function chooseMode() {
    if (modeDone) return false;
    modeDone = true;
    if (opts.mode === 'match') app.handleFindMatch();
    else if (opts.mode === 'create') app.handleCreateGame(opts.prizes || 4);
    else if (opts.mode === 'join' && opts.code) app.handleJoinGame(String(opts.code).toUpperCase());
    else modeDone = false;
    return modeDone;
}

function view() {
    const st = app.state;
    const s = st.state;
    const cart = app._cart();
    const v = { title: cart.title, screen: s, status: '', detail: '', code: '', players: [], actions: [] };
    const act = (id, label, extra = {}) => v.actions.push({ id, label, ...extra });
    const users = st.users || [];
    v.players = users.map((u) => ({
        name: u.name === 'Trainer' ? '...' : u.name,
        you: u.uuid === st.uuid,
        info: [u.is_prize_master ? `Host · ${st.prizeCount || 4} prizes` : 'Challenger', u.gb_connected ? 'Linked' : '', u.active ? `Active: ${u.active}` : '', `Wins ${u.num_wins ?? 0}`].filter(Boolean).join(' · '),
    }));
    const prizeActions = () => {
        const host = users.find((u) => u.is_prize_master);
        const mine = host ? host.uuid === st.uuid : st.admin;
        if (mine && !(st.prizesSent && s !== app.StateBetween)) {
            for (let n = 2; n <= 6; n++) act('prizes:' + n, `${n} prize cards` + ((st.prizeCount || 4) === n ? '  ✓' : ''));
        }
    };
    switch (s) {
    case app.StateStart:
        v.status = st.errorMessage || 'Connecting to the GB-Link...';
        v.error = !!st.errorMessage;
        if (st.errorMessage) act('connect', 'Try again');
        break;
    case app.StateConnecting:
        v.status = 'Connecting to the GB-Link...';
        v.busy = true;
        break;
    case app.StateConnect:
        if (chooseMode()) return view();
        v.status = st.errorMessage || 'Choose how to play';
        v.error = !!st.errorMessage;
        v.detail = ON_GB;
        act('find-match', 'Find a match', { hint: 'Duel a random opponent' });
        act('create', 'Create a lobby', { hint: 'You get a code for a friend' });
        act('join', 'Join a lobby', { hint: 'Enter the 4-letter code a friend has', input: 'code', maxLength: 4 });
        break;
    case app.StateJoiningGame:
        v.status = 'Connecting to the game server...';
        v.busy = true;
        break;
    case app.StateMatchmaking:
        v.status = st.matchHint || 'Finding an opponent...';
        v.detail = ON_GB;
        v.busy = true;
        act('cancel-match', 'Cancel');
        break;
    case app.StateLobby:
    case app.StateHandshaking:
        v.code = st.isMatchmaking ? 'Matched' : st.game_code;
        v.status = users.length < 2 ? 'Waiting for the other player' : s === app.StateHandshaking ? 'Linking with the Game Boy...' : 'Opponent here';
        v.detail = st.statusHint || (users.length < 2 && !st.isMatchmaking ? `Lobby code ${st.game_code}: your opponent chooses Join a lobby and enters it. ` : '') + ON_GB;
        prizeActions();
        act('quit', 'Leave');
        break;
    case app.StateReady:
    case app.StateDueling:
    case app.StateBetween:
        v.code = st.isMatchmaking ? 'Matched' : st.game_code;
        v.status = s === app.StateDueling ? 'Duel in progress' : s === app.StateReady ? 'Linked: set the prizes and duel' : 'Duel over';
        v.detail = st.statusHint || (s === app.StateBetween ? 'Back in the Battle Center, pick a deck and wait on "Press START when ready" for a rematch.' : '');
        if (s !== app.StateDueling) prizeActions();
        act('quit', 'Leave');
        break;
    case app.StateError:
        v.status = st.errorMessage || 'Something went wrong';
        v.error = true;
        act('restart', 'Back to the start');
        break;
    default:
        v.status = s;
    }
    return v;
}

gbo.onAction = (a) => {
    const id = String(a.id || '');
    if (id === 'connect') app.handleStartClick('serial');
    else if (id === 'find-match') app.handleFindMatch();
    else if (id === 'create') app.handleCreateGame(opts.prizes || 4);
    else if (id === 'join') { const code = String(a.value || '').toUpperCase(); if (code.length === 4) app.handleJoinGame(code); }
    else if (id === 'cancel-match') app.handleCancelMatchmaking();
    else if (id.startsWith('prizes:')) app.handleSetPrizes(+id.slice(7));
    else if (id === 'restart') { app.setState({ state: app.StateStart, errorMessage: '' }); app.handleStartClick('serial'); }
    else if (id === 'quit') {
        app.stopRelay();
        if (app.gb) { app.gb.onclose = () => {}; app.gb.onerror = () => {}; try { app.gb.ws.close(); } catch (_) {} app.gb = null; }
        app.handshakeStarted = false; app._slaveLocked = false; app._linkReady = false;
        app.setState({ state: app.StateConnect, isMatchmaking: false, statusHint: '' });
        modeDone = true;
    }
    gbo.show(view());
};
gbo.linkLost = () => app.setState({ state: app.StateError, errorMessage: 'The GB-Link stopped answering.' });
setInterval(() => gbo.show(view()), 100);
gbo.show(view());
