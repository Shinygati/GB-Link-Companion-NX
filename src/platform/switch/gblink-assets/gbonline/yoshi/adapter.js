/* SPDX-License-Identifier: GPL-3.0-only
 * GB-Link Companion: Yoshilink (yoshi.gblink.io: Yoshi and Yoshi's Cookie) on the Switch. The page's
 * own scripts (js/) run as in a browser with the adapter on WebSerial; this presses its buttons and
 * reads its state. gblOptions: {mode: 'match'|'create'|'join', code, name}
 */
include('js/serial.js', 'js/serial_ws.js', 'js/gbwebsocket.js', 'js/app.js');
pageLoaded();
const app = window.app;
const opts = gblOptions || {};
const $ = (id) => document.getElementById(id);
const text = (id) => String($(id).textContent || '').trim();
const shown = (id) => $(id).style.display !== 'none';
const enabled = (id) => !$(id).disabled && $(id).style.display !== 'none';

if (opts.name) $('username').value = opts.name;
let modeDone = false;
let joinCode = opts.code || '';
app.handleConnectClick('serial');

const COOKIE_MUSIC = ['Music A', 'Music B', 'Music C', 'Music off'];

function playerList() {
    const cookie = app.cookie;
    const gb = cookie ? cookie.gb : app.gb;
    const users = cookie ? (gb ? gb.users : []) : app.users || [];
    const me = gb ? gb.uuid : app.uuid;
    return users.map((u) => {
        let info = '';
        if (!cookie) {
            if (u.state === app.STATE_DEAD) info = 'Game over';
            else if (u.state === app.STATE_WINNER) info = 'Winner!';
            else if (app.currentState === app.StateInGame) info = `Slots ${u.height || 0}`;
            info += `${info ? ' · ' : ''}Wins ${u.num_wins || 0}`;
            const d = u.uuid === app.uuid ? app.localDifficulty : u.difficulty;
            if (d !== null && d !== undefined) info += ` · ${app.formatDifficulty(d)}`;
        }
        return { name: u.name, info, you: u.uuid === me };
    });
}

function chooseMode() {
    if (modeDone) return false;
    modeDone = true;
    const name = $('username').value;
    if (opts.mode === 'match') app.handleFindMatch();
    else if (opts.mode === 'create') { app.handlePrivateLobby(); app.handleCreateGame(name); }
    else if (opts.mode === 'join' && joinCode) { app.handlePrivateLobby(); app.handleJoinGame(name, joinCode); }
    else modeDone = false;
    return modeDone;
}

function view() {
    const s = app.currentState;
    const v = { title: app.cookie ? "Yoshi's Cookie" : 'Yoshi', screen: s, status: '', detail: '', code: '', players: [], actions: [] };
    const lobby = app.isMatchmaking ? 'Matchmaking' : /NEVER SEE/.test(app.gameCode || '') ? '' : app.gameCode;
    const act = (id, label, extra = {}) => v.actions.push({ id, label, ...extra });
    const level = `Game Boy selection: ${app.formatDifficulty(app.localDifficulty)} (change Level / Speed on the Game Boy before the match)`;
    switch (s) {
    case app.StateConnect:
    case app.StateConnecting:
        v.status = 'Connecting to the GB-Link...';
        v.busy = true;
        break;
    case app.StateConnectingYoshi:
        v.status = 'Waiting for the Game Boy';
        v.detail = "Switch the Game Boy on with Yoshi or Yoshi's Cookie, and leave it on the main menu.";
        v.busy = true;
        break;
    case app.StateModeSelect:
        if (chooseMode()) return view();
        v.status = 'Choose how to play';
        v.detail = level;
        act('find-match', 'Find a match', { hint: 'A random opponent' });
        act('create', 'Create a lobby', { hint: 'You get a code for a friend' });
        act('join', 'Join a lobby', { hint: 'Enter the code a friend has', input: 'code', maxLength: 4 });
        act('reinit', 'Reconnect the Game Boy', { hint: 'After restarting it' });
        break;
    case app.StateSelectGame:
        v.status = shown('join-error') && text('join-error') ? text('join-error') : 'Private lobby';
        v.error = shown('join-error');
        act('create', 'Create a lobby');
        act('join', 'Join a lobby', { input: 'code', maxLength: 4 });
        act('mode', 'Back');
        break;
    case app.StateJoiningGame:
        v.status = 'Connecting to the game server...';
        v.busy = true;
        break;
    case app.StateMatchmaking:
        v.status = 'Finding an opponent...';
        v.detail = level;
        v.busy = true;
        act('cancel-match', 'Cancel');
        break;
    case app.StateLobby:
        v.code = lobby;
        v.status = app.isAdmin ? (app.users.length < 2 ? 'Waiting for players to join' : 'Start the game when everyone is in') : 'Waiting for the lobby leader to start';
        v.detail = app.isMatchmaking || !lobby ? level : `Lobby code ${lobby}: other players choose Join a lobby and enter it.`;
        if (app.isAdmin && app.users.length >= 2 && !app.needsRehandshake) act('start', 'Start the game', { primary: true });
        act('leave', 'Leave the lobby');
        break;
    case app.StateStartingGame:
        v.code = lobby;
        v.status = 'Starting the game...';
        v.busy = true;
        break;
    case app.StateInGame:
        v.code = lobby;
        v.status = 'Playing';
        act('leave', 'Leave the lobby');
        break;
    case app.StateFinished:
        v.code = lobby;
        v.status = 'Game finished!';
        if (app.needsRehandshake) v.detail = 'The series is over: the Game Boy goes back to its menu...';
        else if (app.isMatchmaking) {
            v.detail = text('finished-countdown') || text('finished-ready-status');
            if (enabled('btn-ready-next')) act('ready-next', 'Start the next round', { primary: true });
        } else if (app.isAdmin) {
            if (enabled('btn-finished-next')) act('start', 'Start the next game', { primary: true });
            else v.detail = 'The next game can start in a moment...';
        } else {
            v.detail = 'Waiting for the lobby leader to start the next game.';
        }
        act('rematch', 'Restarted Yoshi? Reconnect');
        act('leave', 'Leave the lobby');
        break;
    case app.StateOpponentDisconnect:
        v.status = 'Your opponent left: you win!';
        v.detail = 'Restart Yoshi on the Game Boy before you go on.';
        act('rematch', 'Find another match');
        act('menu', 'Back to the menu');
        break;
    case app.StateCookieSetup: {
        const c = app.cookie;
        v.status = text('cookie-setup-heading') || "Yoshi's Cookie connected";
        v.detail = text('cookie-setup-status');
        COOKIE_MUSIC.forEach((label, i) => act('cmusic:' + i, label + (c && c.music === i ? '  ✓' : '')));
        if (enabled('btn-cookie-next')) act('cookie-next', 'Next', { primary: true });
        act('cookie-reset', 'My Game Boy was reset');
        break;
    }
    case app.StateCookie: {
        const c = app.cookie;
        v.code = c && c.gb && !c.matchmaking ? c.gb.game_name : c && c.matchmaking ? 'Matchmaking' : '';
        v.status = text('cookie-status');
        v.detail = text('cookie-note');
        if (shown('btn-cookie-start') && !$('btn-cookie-start').disabled) act('cookie-start', text('btn-cookie-start') || 'Start the match', { primary: true });
        if (shown('cookie-controls')) COOKIE_MUSIC.forEach((label, i) => act('cmusic:' + i, label + (c && c.music === i ? '  ✓' : '')));
        if (shown('btn-cookie-again')) act('find-match', 'Find another match');
        act('cookie-reset', 'My Game Boy was reset');
        act('leave-cookie', c && c.gb ? 'Leave the lobby' : 'Back to the menu');
        break;
    }
    case app.StateError:
        v.status = text('error-message') || 'Something went wrong';
        v.error = true;
        act('reinit', 'Try again');
        break;
    default:
        v.status = s;
    }
    v.players = playerList();
    return v;
}

gbo.onAction = (a) => {
    const id = String(a.id || '');
    const name = $('username').value;
    if (id === 'find-match') app.handleFindMatch();
    else if (id === 'create') { if (app.currentState === app.StateModeSelect) app.handlePrivateLobby(); app.handleCreateGame(name); }
    else if (id === 'join') {
        joinCode = String(a.value || '').toUpperCase();
        if (!joinCode) return;
        if (app.currentState === app.StateModeSelect) app.handlePrivateLobby();
        app.handleJoinGame(name, joinCode);
    }
    else if (id === 'reinit') app.handleReinitGameboy();
    else if (id === 'mode') app.setState(app.StateModeSelect);
    else if (id === 'cancel-match') app.handleCancelMatchmaking();
    else if (id === 'start') app.handleStartGame();
    else if (id === 'ready-next') app.handleReadyNext();
    else if (id === 'leave') app.handleLeaveLobby();
    else if (id === 'rematch') app.handleRematch();
    else if (id === 'menu') app.handleBackToMenu();
    else if (id.startsWith('cmusic:')) app.cookie && app.cookie.setMusic(+id.slice(7));
    else if (id === 'cookie-next') app.setState(app.StateModeSelect);
    else if (id === 'cookie-start') app.cookie && app.cookie.startMatch();
    else if (id === 'cookie-reset') app.cookie && app.cookie.restarted();
    else if (id === 'leave-cookie') $('btn-leave-cookie').click();
    gbo.show(view());
};
gbo.linkLost = () => { $('error-message').textContent = 'The GB-Link stopped answering.'; app.setState(app.StateError); };
setInterval(() => gbo.show(view()), 100);
gbo.show(view());
