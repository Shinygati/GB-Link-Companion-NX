/* SPDX-License-Identifier: GPL-3.0-only
 * GB-Link Companion: Tetrilink (tetris.gblink.io) on the Switch. The page's own scripts (js/) run as
 * they do in a browser with the adapter on WebSerial; this file presses its buttons and reads its
 * state for the Switch's screen. gblOptions: {mode: 'match'|'create'|'join', code, name}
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

// connect at once, as the page's Connect button does
app.handleConnectClick('serial');

const MUSIC = [['1C', 'Music A'], ['1D', 'Music B'], ['1E', 'Music C'], ['1F', 'Music off']];

function playerList() {
    const linked = app.linked;
    const gb = linked ? linked.gb : app.gb;
    const users = linked ? (gb ? gb.users : []) : app.users || [];
    const me = gb ? gb.uuid : app.uuid;
    return users.map((u) => {
        let info = '';
        if (!linked) {
            if (u.state === app.STATE_DEAD) info = 'Game over';
            else if (u.state === app.STATE_WINNER) info = 'Winner!';
            else if (app.currentState === app.StateInGame) info = `Height ${u.height || 0}`;
            info += `${info ? ' · ' : ''}Wins ${u.num_wins || 0}`;
        }
        return { name: u.name, info, you: u.uuid === me };
    });
}

// the lobby to open once the Game Boy is set up: what the player chose before starting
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
    const v = { title: app.linked ? app.linked.title : app.gameKind === 'dx' ? 'Tetris DX' : 'Tetris', screen: s, status: '', detail: '', code: '', players: [], actions: [] };
    const lobby = app.isMatchmaking ? 'Matchmaking' : /NEVER SEE/.test(app.gameCode || '') ? '' : app.gameCode;
    const act = (id, label, extra = {}) => v.actions.push({ id, label, ...extra });
    switch (s) {
    case app.StateConnect:
    case app.StateConnecting:
        v.status = 'Connecting to the GB-Link...';
        v.busy = true;
        break;
    case app.StateConnectingTetris:
        v.status = 'Waiting for the Game Boy';
        v.detail = shown('connecting-dx') ? 'Tetris DX: when it asks for your player data, pick one with A (GUEST is fine).' :
            'Switch the Game Boy on with Tetris, Tetris DX, Tetris 2, Tetris Blast, Tetris Attack or Tetris Plus, and leave it on the title or main menu.';
        v.busy = true;
        break;
    case app.StateSelectMusic:
        v.status = 'Connected! Choose the music';
        v.detail = 'The Game Boy plays the music you pick here. Then choose Next.';
        for (const [code, label] of MUSIC) act('music:' + code, label + (app.music === code ? '  ✓' : ''));
        act('music-next', 'Next', { primary: true });
        break;
    case app.StateModeSelect:
        if (chooseMode()) return view();
        v.status = 'Choose how to play';
        act('find-match', 'Find a match', { hint: 'A random opponent' });
        act('create', 'Create a lobby', { hint: 'You get a code for a friend' });
        act('join', 'Join a lobby', { hint: 'Enter the code a friend has', input: 'code', maxLength: 4 });
        act('reinit', 'Reconnect the Game Boy', { hint: 'After restarting it' });
        break;
    case app.StateSelectHandicap:
        v.status = text('join-error') && shown('join-error') ? text('join-error') : 'Private lobby';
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
        v.busy = true;
        act('cancel-match', 'Cancel');
        break;
    case app.StateLobby:
        v.code = lobby;
        v.status = app.isAdmin ? (app.users.length < 2 ? 'Waiting for players to join' : 'Start the game when everyone is in') : 'Waiting for the lobby leader to start';
        v.detail = app.isMatchmaking || !lobby ? '' : `Lobby code ${lobby}: other players choose Join a lobby and enter it.`;
        if (app.isAdmin && app.users.length >= 2) act('start', 'Start the game', { primary: true });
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
        if (app.isMatchmaking) {
            v.detail = text('finished-countdown') || text('finished-ready-status');
            if (enabled('btn-ready-next')) act('ready-next', 'Start the next round', { primary: true });
        } else if (app.isAdmin) {
            if (enabled('btn-finished-next')) act('start', 'Start the next game', { primary: true });
            else v.detail = 'The next game can start in a moment...';
        } else {
            v.detail = 'Waiting for the lobby leader to start the next game.';
        }
        act('rematch', 'Restarted Tetris? Reconnect');
        act('leave', 'Leave the lobby');
        break;
    case app.StateOpponentDisconnect:
        v.status = 'Your opponent left: you win!';
        v.detail = 'Restart Tetris on the Game Boy before you go on.';
        act('rematch', 'Find another match');
        act('menu', 'Back to the menu');
        break;
    case app.StateLinkedSetup: {
        const l = app.linked;
        v.status = text('linked-setup-heading') || 'Connected';
        v.detail = text('linked-setup-status');
        if (l && l.kind === 'tetris2') {
            act('row:0', 'Change: Speed' + (l.row === 0 ? '  ✓' : ''));
            act('row:1', 'Change: Round' + (l.row === 1 ? '  ✓' : ''));
        }
        for (const b of $('linked-music').children) act('lmusic:' + b.dataset.music, b.textContent + (+b.dataset.music === (l && l.music) ? '  ✓' : ''));
        if (enabled('btn-linked-next')) act('linked-next', 'Next', { primary: true });
        break;
    }
    case app.StateLinked: {
        const l = app.linked;
        v.code = l && l.gb && !l.matchmaking ? l.gb.game_name : l && l.matchmaking ? 'Matchmaking' : '';
        v.status = text('linked-status');
        v.detail = text('linked-note');
        if (shown('btn-linked-start') && !$('btn-linked-start').disabled) act('linked-start', text('btn-linked-start') || 'Start the match', { primary: true });
        if (shown('linked-controls')) {
            if (l && l.kind === 'tetris2') {
                act('row:0', 'Change: Speed' + (l.row === 0 ? '  ✓' : ''));
                act('row:1', 'Change: Round' + (l.row === 1 ? '  ✓' : ''));
            }
            for (const b of $('linked-music').children) act('lmusic:' + b.dataset.music, b.textContent + (+b.dataset.music === (l && l.music) ? '  ✓' : ''));
        }
        if (shown('linked-again')) act('find-match', 'Find another match');
        act('leave-linked', l && l.gb ? 'Leave the lobby' : 'Back to the menu');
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
    if (id.startsWith('music:')) app.setMusic(id.slice(6));
    else if (id === 'music-next') app.handleMusicSelected();
    else if (id === 'find-match') app.handleFindMatch();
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
    else if (id.startsWith('row:')) app.linked && app.linked.setRow(+id.slice(4));
    else if (id.startsWith('lmusic:')) app.linked && app.linked.setMusic(+id.slice(7));
    else if (id === 'linked-next') app.setState(app.StateModeSelect);
    else if (id === 'linked-start') app.linked && app.linked.startMatch();
    else if (id === 'leave-linked') $('btn-leave-linked').click();
    else if (id === 'quit') {
        if (app.gb) { app.gb._closedByUs = true; app.gb.ws.close(); }
        if (app.linked) app.linked.close();
    }
    gbo.show(view());
};
gbo.linkLost = () => { $('error-message').textContent = 'The GB-Link stopped answering.'; app.setState(app.StateError); };
setInterval(() => gbo.show(view()), 100);
gbo.show(view());
