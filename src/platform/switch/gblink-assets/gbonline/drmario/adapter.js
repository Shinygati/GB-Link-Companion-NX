/* SPDX-License-Identifier: GPL-3.0-only
 * GB-Link Companion: Dr. Mario online (drmario.gblink.io) on the Switch. The page's own app (app.js,
 * from its bundle) runs headless with the adapter on WebSerial; this presses its buttons and reads its
 * state. gblOptions: {mode: 'match'|'create'|'join', code, name, selectionTime}
 */
include('app.js');
const app = new Ef({});
const opts = gblOptions || {};
let modeDone = false;
const name = opts.name || (_f.prototype.generateName ? _f.prototype.generateName() : 'Dr. Switch');
app.handleStartClick('serial');

const SPEED = { 34: 'HI', 35: 'MED', 36: 'LOW' };
const MUSIC = { 48: 'Fever', 49: 'Chill', 50: 'Off', 30: 'Fever', 31: 'Chill', 32: 'Off' };

function chooseMode() {
    if (modeDone) return false;
    modeDone = true;
    if (opts.mode === 'match') app.handleFindMatch(name);
    else if (opts.mode === 'create') app.handleCreateGame(name, opts.selectionTime || 5);
    else if (opts.mode === 'join' && opts.code) app.handleJoinGame(name, String(opts.code).toUpperCase());
    else modeDone = false;
    return modeDone;
}

function view() {
    const st = app.state;
    const s = st.state;
    const v = { title: 'Dr. Mario', screen: s, status: '', detail: '', code: '', players: [], actions: [] };
    const act = (id, label, extra = {}) => v.actions.push({ id, label, ...extra });
    const lobby = st.isMatchmaking ? 'Matchmaking' : /NEVER SEE/.test(st.game_code || '') ? '' : st.game_code;
    const users = st.users || [];
    const me = st.uuid || (app.gb && app.gb.uuid);
    v.players = users.map((u) => ({
        name: u.name, you: u.uuid === me,
        info: (u.state === 1 ? 'Game over' : u.state === 2 ? 'Winner!' : `Viruses ${u.virus_count ?? '-'}`) + ` · Wins ${u.num_wins || 0}`,
    }));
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
        v.status = 'Choose how to play';
        v.detail = 'Switch the Game Boy on with Dr. Mario and leave it on the main menu.';
        act('find-match', 'Find a match', { hint: 'A random opponent' });
        act('create', 'Create a lobby', { hint: 'You get a code for a friend' });
        act('join', 'Join a lobby', { hint: 'Enter the 4-letter code a friend has', input: 'code', maxLength: 4 });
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
    case app.StateLobby: {
        v.code = lobby;
        const other = users.find((u) => u.uuid !== st.uuid);
        if (users.length < 2) {
            v.status = 'Waiting for the other player to join';
            v.detail = st.isMatchmaking ? '' : `Lobby code ${lobby}: the other player chooses Join a lobby and enters it.`;
        } else if (other && other.gb_connected) {
            v.status = 'Both players ready! The settings start by themselves...';
        } else {
            v.status = 'Waiting for the other player to connect their Game Boy...';
        }
        v.detail = v.detail || 'Have the Game Boy on with Dr. Mario, on the main menu.';
        act('quit', 'Leave the lobby');
        break;
    }
    case app.StateSettings: {
        v.code = lobby;
        const phase = st.settingsPhase;
        const left = st.settingsCountdown > 0 ? ` (${st.settingsCountdown}s left)` : '';
        const mine = { virus_level: 0, speed: 35, music: 48, ...{ virus_level: st.virus_level, speed: st.speed, music: typeof st.music === 'string' ? parseInt(st.music, 16) : st.music } };
        const theirs = { virus_level: 0, speed: 35, music: 48, ...(st.playerSelections && st.playerSelections.opponent_selection || app.opponentSelectionRef.current) };
        v.status = phase === 'virus_level' ? `Choose the virus level on the Game Boy${left}` :
            phase === 'speed' ? `Choose the speed on the Game Boy${left}` :
            phase === 'music' ? (st.isMatchmaking ? `The match starts soon${left}` : st.admin ? 'Choose the music, then start the game' : 'Waiting for the creator to start the game') : 'Game settings';
        v.detail = `You: level ${Number(mine.virus_level) || 0}, ${SPEED[mine.speed] || 'MED'}, ${MUSIC[mine.music] || 'Fever'}.  ` +
            `Opponent: level ${Number(theirs.virus_level) || 0}, ${SPEED[theirs.speed] || 'MED'}.`;
        if (st.readyCountdown > 0) v.detail += `  Starting in ${st.readyCountdown}s...`;
        if (phase === 'music' && !st.isMatchmaking && st.admin) {
            for (const [code, label] of [[48, 'Fever'], [49, 'Chill'], [50, 'Off']]) act('music:' + code, 'Music: ' + label + (mine.music === code ? '  ✓' : ''));
            if (!(st.readyCountdown > 0)) act('start', 'Start the game', { primary: true });
        }
        act('quit', 'Leave the lobby');
        break;
    }
    case app.StateStartingGame:
        v.code = lobby;
        v.status = 'Starting the game...';
        v.busy = true;
        break;
    case app.StateInGame:
        v.code = lobby;
        v.status = 'Playing';
        act('quit', 'Leave the lobby');
        break;
    case app.StateFinished: {
        v.code = lobby;
        v.status = st.matchOver ? 'Match over!' : 'Game finished!';
        const winner = st.matchOver && users.find((u) => (u.match_wins ?? 0) >= 3);
        if (winner) v.detail = `${winner.name} wins the match! Pick new settings for the next match.`;
        const ready = (st.readyUuids || []).includes(st.uuid || (app.gb && app.gb.uuid));
        const counting = st.countdownActive || st.readyCountdown > 0;
        if (st.readyCountdown > 0) v.detail = (v.detail ? v.detail + '  ' : '') + `Next ${st.matchOver ? 'match' : 'game'} in ${st.readyCountdown}s...`;
        if (st.isMatchmaking) {
            if (!st.iAmReady) act('ready', st.matchOver ? 'Next match (new settings)' : 'Start the next round', { primary: true });
            else v.detail = v.detail || 'Waiting for the opponent...';
        } else if (st.admin) {
            if (!ready && !counting) act('host-next', st.matchOver ? 'New match settings' : 'Next game', { primary: true });
            else if (!counting) v.detail = v.detail || 'Waiting for the other player...';
        } else if (!ready) {
            act('ready', 'Ready', { primary: true });
        } else {
            v.detail = v.detail || 'Waiting for the host to start...';
        }
        act('quit', 'Leave the lobby');
        break;
    }
    case app.StateOpponentDisconnect:
        v.status = 'Your opponent left';
        v.detail = 'Finding a new match...';
        v.busy = true;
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
    else if (id === 'find-match') app.handleFindMatch(name);
    else if (id === 'create') app.handleCreateGame(name, opts.selectionTime || 5);
    else if (id === 'join') { const code = String(a.value || '').toUpperCase(); if (code.length === 4) app.handleJoinGame(name, code); }
    else if (id === 'cancel-match') app.handleCancelMatchmaking();
    else if (id.startsWith('music:')) app.handleMusicSelect(+id.slice(6));
    else if (id === 'start') app.handleStartGame();
    else if (id === 'ready') app.handleReadyNext();
    else if (id === 'host-next') app.handleHostNext();
    else if (id === 'restart') { app.setState({ state: app.StateStart, errorMessage: '' }); app.handleStartClick('serial'); }
    else if (id === 'quit') {
        if (app.gb) { try { app.gb.ws.close(); } catch (_) {} app.gb = null; }
        app._serialCycleActive = false;
        app.setState({ state: app.StateConnect, isMatchmaking: false });
        modeDone = true;
    }
    gbo.show(view());
};
gbo.linkLost = () => app.setState({ state: app.StateError, errorMessage: 'The GB-Link stopped answering.' });
setInterval(() => gbo.show(view()), 100);
gbo.show(view());
