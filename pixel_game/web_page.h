// The page every browser gets from the device: the 9x9 screen, the keyboard
// controls, and the sound. hotspot.cpp describes the messages it trades.
#pragma once

const char WEB_PAGE[] = R"PAGE(<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">
<title>Gambeson</title>
<link rel="icon" id="tab-icon" href="data:,">
<style>
    body { background: #111; color: #999; font-family: sans-serif; text-align: center; margin: 0; padding: 24px; }
    canvas { width: min(90vw, 450px); height: min(90vw, 450px); background: #000; border-radius: 12px; }
    #status { margin: 12px; min-height: 1em; }
    /* The six keys, where they sit on a keyboard (positions are in key widths) */
    #keys { position: relative; width: 362px; height: 92px; margin: 8px auto; }
    .key { position: absolute; width: 40px; height: 40px; line-height: 40px; border-radius: 6px;
           background: #2a2a2a; color: #bbb; font-weight: bold; box-shadow: 0 3px #000; }
    .key.down { background: #555; color: #fff; transform: translateY(2px); box-shadow: 0 1px #000; }
    /* On a phone: sideways, the screen top to bottom, A over arrows on the left, B over arrows on the right */
    .side { display: none; }
    body.phone { padding: 0; overflow: hidden; touch-action: none; user-select: none; -webkit-user-select: none;
                 -webkit-touch-callout: none; }
    body.phone #keys { display: none; }
    body.phone #game { position: fixed; top: 0; left: 0; display: flex; align-items: center; justify-content: space-between;
                       transform-origin: top left; }
    body.phone canvas { border-radius: 0; }
    body.phone .side { display: flex; flex-direction: column; align-items: center; justify-content: space-evenly; height: 100%; }
    body.phone #status { position: fixed; top: 4px; left: 0; right: 0; margin: 0; z-index: 1; }
    .big { border-radius: 50%; background: #2a2a2a; color: #bbb; font-weight: bold; display: flex;
           align-items: center; justify-content: center; }
    .pad { position: relative; }
    .arm { position: absolute; inset: 0; background: #2a2a2a; }
    .big.down, .arm.down { background: #555; color: #fff; }
</style>
</head>
<body>
<div id="game">
    <div class="side" id="left-side">
        <div class="big touch" id="button-a" data-button="4" data-from="a">A</div>
        <div class="pad">
        <div class="arm touch" data-button="0" data-from="left-up" style="clip-path: polygon(33.3% 0.0%, 66.7% 0.0%, 66.7% 28.8%, 50.0% 45.5%, 33.3% 28.8%)"></div>
        <div class="arm touch" data-button="1" data-from="left-down" style="clip-path: polygon(66.7% 100.0%, 33.3% 100.0%, 33.3% 71.2%, 50.0% 54.5%, 66.7% 71.2%)"></div>
        <div class="arm touch" data-button="2" data-from="left-left" style="clip-path: polygon(0.0% 66.7%, 0.0% 33.3%, 28.8% 33.3%, 45.5% 50.0%, 28.8% 66.7%)"></div>
        <div class="arm touch" data-button="3" data-from="left-right" style="clip-path: polygon(100.0% 33.3%, 100.0% 66.7%, 71.2% 66.7%, 54.5% 50.0%, 71.2% 33.3%)"></div>
        </div>
    </div>
    <canvas id="screen" width="450" height="450"></canvas>
    <div class="side" id="right-side">
        <div class="big touch" id="button-b" data-button="5" data-from="b">B</div>
        <div class="pad">
        <div class="arm touch" data-button="0" data-from="right-up" style="clip-path: polygon(33.3% 0.0%, 66.7% 0.0%, 66.7% 28.8%, 50.0% 45.5%, 33.3% 28.8%)"></div>
        <div class="arm touch" data-button="1" data-from="right-down" style="clip-path: polygon(66.7% 100.0%, 33.3% 100.0%, 33.3% 71.2%, 50.0% 54.5%, 66.7% 71.2%)"></div>
        <div class="arm touch" data-button="2" data-from="right-left" style="clip-path: polygon(0.0% 66.7%, 0.0% 33.3%, 28.8% 33.3%, 45.5% 50.0%, 28.8% 66.7%)"></div>
        <div class="arm touch" data-button="3" data-from="right-right" style="clip-path: polygon(100.0% 33.3%, 100.0% 66.7%, 71.2% 66.7%, 54.5% 50.0%, 71.2% 33.3%)"></div>
        </div>
    </div>
</div>
<div id="status">Connecting...</div>
<div id="keys">
    <div class="key" id="key-w" style="left: 46px;  top: 0">W</div>
    <div class="key" id="key-a" style="left: 11px;  top: 48px">A</div>
    <div class="key" id="key-s" style="left: 57px;  top: 48px">S</div>
    <div class="key" id="key-d" style="left: 103px; top: 48px">D</div>
    <div class="key" id="key-j" style="left: 287px; top: 48px">J</div>
    <div class="key" id="key-k" style="left: 333px; top: 48px">K</div>
</div>
<script>
// Keys, in the device's button order: UP, DOWN, LEFT, RIGHT, A, B
const BUTTONS = { w: 0, s: 1, a: 2, d: 3, j: 4, k: 5 };
const GLOW = 0.2;       // LEDs look brighter than their numbers. Lower = brighter screen.
                        // (Most colors are brightened as a whole, so they keep their hue: see vivid.
                        // Fire and walls are brightened channel by channel: see channelGlow.)
const VOLUME = 0.08;

const canvas = document.getElementById('screen');
const screen2d = canvas.getContext('2d');
const statusLine = document.getElementById('status');
const SQUARE = canvas.width / 9;
let socket = null;

// ---------- Connection ----------
function connect() {
    socket = new WebSocket('ws://' + location.host + '/ws');
    socket.binaryType = 'arraybuffer';
    socket.onopen = () => { statusLine.textContent = ''; };
    socket.onclose = () => {
        statusLine.textContent = 'Disconnected. Reconnecting...';
        setSound(0);
        setTimeout(connect, 2000);
    };
    socket.onmessage = (event) => {
        const msg = new DataView(event.data);
        const type = String.fromCharCode(msg.getUint8(0));
        if (type === 'F') drawScreen(msg);
        else if (type === 'S') setSound(msg.getInt16(1));
        else if (type === 'C') setup(msg);
        else if (type === 'X') {
            statusLine.textContent = 'The game is full.';
            socket.onclose = null;
        }
    };
}

// The device's settings from pixel_config.h, sent when the page connects (hotspot.cpp
// lists them): after the fire's color, each level's wall colors (base, dark, glint), as many
// as there are. A shorter message, from an older device: the page keeps its own values.
function setup(msg) {
    const rgb = at => [msg.getUint8(at), msg.getUint8(at + 1), msg.getUint8(at + 2)];
    noiseRateUs = msg.getUint16(1);
    if (msg.byteLength < 19) return;
    glintEveryMs = msg.getUint16(3);
    glintStepMs = msg.getUint16(5);
    const walls = [];
    for (let at = 10; at + 3 <= msg.byteLength; at += 3) walls.push(rgb(at));
    emerald = walls[0];
    glintColor = walls[2];
    learnGlowing(rgb(7), walls);
}

function sendButton(button, down) {
    if (socket && socket.readyState === WebSocket.OPEN) socket.send(new Uint8Array([button, down ? 1 : 0]));
}

// ---------- Screen ----------
// Fire and walls are brightened channel by channel. That lifts their dim channels the
// most, which gives fire its yellow-orange flames and green walls their blue-green, with
// each level's two wall shades and its glint easy to tell apart. Fire is FIRE_RGB at one of
// 40 flicker levels (dim() in draw.cpp), and a wall is one of the WALL_COLORS (pixel_config.h),
// so the page knows them when it sees them. Everything else is vivid.
const glowColors = new Set();
function learnGlowing(fire, walls) {
    glowColors.clear();
    for (let level = 1; level <= 40; level++) {
        const [r, g, b] = fire.map(c => Math.floor(c * level / 40));
        glowColors.add((r << 16) | (g << 8) | b);
    }
    for (const [r, g, b] of walls) glowColors.add((r << 16) | (g << 8) | b);
}
learnGlowing([255, 80, 0], [[0, 45, 10], [0, 34, 8], [35, 100, 50]]);   // (pixel_config.h's, until the device sends its own)

function channelGlow(r, g, b) {
    const glow = c => Math.round(255 * Math.pow(c / 255, GLOW));
    return `rgb(${glow(r)}, ${glow(g)}, ${glow(b)})`;
}

// An LED color as a screen color: its brightest channel is brightened by GLOW,
// and the other two scale by the same amount, so the color keeps its hue and
// richness (brightening each channel on its own would wash colors out)
function vivid(r, g, b) {
    const top = Math.max(r, g, b);
    if (top === 0) return 'rgb(0, 0, 0)';
    const k = Math.round(255 * Math.pow(top / 255, GLOW)) / top;
    return `rgb(${Math.min(255, Math.round(r * k))}, ${Math.min(255, Math.round(g * k))}, ${Math.min(255, Math.round(b * k))})`;
}

function drawScreen(msg) {
    screen2d.fillStyle = '#000';
    screen2d.fillRect(0, 0, canvas.width, canvas.height);
    for (let i = 0; i < 81; i++) {
        const r = msg.getUint8(1 + i * 3), g = msg.getUint8(2 + i * 3), b = msg.getUint8(3 + i * 3);
        const key = (r << 16) | (g << 8) | b;
        screen2d.fillStyle = !key ? '#161616' : glowColors.has(key) ? channelGlow(r, g, b) : vivid(r, g, b);
        screen2d.beginPath();
        screen2d.arc((i % 9 + 0.5) * SQUARE, (Math.floor(i / 9) + 0.5) * SQUARE, SQUARE * 0.4, 0, Math.PI * 2);
        screen2d.fill();
    }
}

// ---------- Tab icon: an emerald G, with the walls' glint sweeping through it ----------
// Like the game, it's split into a 9x9 grid, and the glint lights one diagonal
// of it at a time, from the bottom-right corner to the top-left.
// (These match pixel_config.h until the device sends its own values.)
let emerald = [0, 45, 10], glintColor = [35, 100, 50], glintEveryMs = 3000, glintStepMs = 50;
const ICON = 64;
const iconCanvas = document.createElement('canvas');
iconCanvas.width = iconCanvas.height = ICON;
let glintDiagonal = -1;                       // -1 = no glint right now

function shown(rgb) {                         // drawn like the walls
    return channelGlow(rgb[0], rgb[1], rgb[2]);
}

function drawTabIcon() {
    const g = iconCanvas.getContext('2d');
    g.globalCompositeOperation = 'source-over';
    g.clearRect(0, 0, ICON, ICON);              // transparent background
    g.fillStyle = '#fff';
    g.font = `bold ${ICON}px Consolas, "Liberation Mono", "DejaVu Sans Mono", monospace`;
    g.textAlign = 'center';
    g.textBaseline = 'middle';
    g.fillText('G', ICON / 2, ICON / 2 + ICON * 0.05);
    g.globalCompositeOperation = 'source-in';   // color only the G
    g.fillStyle = shown(emerald);
    g.fillRect(0, 0, ICON, ICON);
    if (glintDiagonal >= 0) {
        g.globalCompositeOperation = 'source-atop';   // the glint, also only on the G
        g.fillStyle = shown(glintColor);
        const square = ICON / 9;
        for (let x = 0; x < 9; x++) {
            const y = glintDiagonal - x;
            if (y >= 0 && y < 9) g.fillRect(x * square, y * square, square, square);
        }
    }
    document.getElementById('tab-icon').href = iconCanvas.toDataURL('image/png');
}

// Waits GLINT_EVERY_MS, then sweeps one diagonal every GLINT_STEP_MS, like emerald walls
function glintStep() {
    drawTabIcon();
    if (glintDiagonal >= 0) {
        glintDiagonal--;
        setTimeout(glintStep, glintStepMs);
    } else {
        glintDiagonal = 16;                       // the bottom-right corner: 8 + 8
        setTimeout(glintStep, glintEveryMs);
    }
}

// ---------- Keyboard ----------
function showKey(button, down) {
    for (const key in BUTTONS) {
        if (BUTTONS[key] === button) document.getElementById('key-' + key).classList.toggle('down', down);
    }
}

// Several things can hold a button at once (a key, either arrow pad on a phone).
// It's pressed when the first one presses it and let go when the last one does,
// so pressing left on one pad while holding left on the other does nothing.
const holders = {};                       // button -> the set of things holding it
function press(from, button) {
    const hold = holders[button] || (holders[button] = new Set());
    if (hold.has(from)) return;
    hold.add(from);
    if (hold.size === 1) {
        showKey(button, true);
        sendButton(button, true);
    }
}
function release(from, button) {
    const hold = holders[button];
    if (!hold || !hold.delete(from) || hold.size > 0) return;
    showKey(button, false);
    sendButton(button, false);
}

// Holding a key makes the browser repeat it. Only real presses and releases are sent.
document.addEventListener('keydown', (event) => {
    const button = BUTTONS[event.key.toLowerCase()];
    if (button === undefined) return;
    event.preventDefault();
    startSound();
    if (!event.repeat) press('key', button);
});

document.addEventListener('keyup', (event) => {
    const button = BUTTONS[event.key.toLowerCase()];
    if (button === undefined) return;
    event.preventDefault();
    release('key', button);
});

// Switching away from the tab would swallow the releases, so let go of everything
window.addEventListener('blur', () => {
    for (const button in holders) {
        for (const from of [...holders[button]]) release(from, Number(button));
    }
});

// ---------- Phone: touch buttons, sideways ----------
const PHONE = window.matchMedia('(pointer: coarse)').matches;
for (const el of document.querySelectorAll('.touch')) {
    const button = Number(el.dataset.button), from = el.dataset.from;
    el.addEventListener('pointerdown', (event) => {
        event.preventDefault();
        if (el.setPointerCapture) el.setPointerCapture(event.pointerId);   // its release comes here, even off the button
        startSound();
        goSideways();
        el.classList.add('down');
        press(from, button);
    });
    const up = () => {
        el.classList.remove('down');
        release(from, button);
    };
    el.addEventListener('pointerup', up);
    el.addEventListener('pointercancel', up);
}

// The game sideways: the screen top to bottom, the controls in the space either
// side. Held upright, the whole page turns a quarter turn, so you hold it sideways.
function layout() {
    if (!PHONE) return;
    document.body.classList.add('phone');
    const wide = Math.max(window.innerWidth, window.innerHeight), tall = Math.min(window.innerWidth, window.innerHeight);
    const game = document.getElementById('game'), upright = window.innerHeight > window.innerWidth;
    game.style.width = wide + 'px';
    game.style.height = tall + 'px';
    game.style.transform = upright ? `translateX(${window.innerWidth}px) rotate(90deg)` : 'none';
    canvas.style.width = canvas.style.height = tall + 'px';
    // Each side: a round button (A on the left, B on the right), then the arrows' + below it,
    // both the same size, as big as fit
    const side = (wide - tall) / 2, size = Math.min(side * 0.85, tall * 0.42);
    for (const id of ['left-side', 'right-side']) document.getElementById(id).style.width = side + 'px';
    for (const el of document.querySelectorAll('.big, .pad')) el.style.width = el.style.height = size + 'px';
    for (const el of document.querySelectorAll('.big')) el.style.fontSize = size * 0.4 + 'px';
}
window.addEventListener('resize', layout);
window.addEventListener('orientationchange', layout);
layout();

// On the first touch, phones that allow it go fullscreen and lock sideways
let triedSideways = false;
function goSideways() {
    if (triedSideways || !PHONE) return;
    triedSideways = true;
    const page = document.documentElement;
    if (!page.requestFullscreen) return;
    page.requestFullscreen().then(() => screen.orientation && screen.orientation.lock && screen.orientation.lock('landscape'))
        .catch(() => {})
        .finally(() => setTimeout(layout, 300));
}
document.addEventListener('contextmenu', (event) => { if (PHONE) event.preventDefault(); });

// ---------- Sound: a square wave for tones, held random noise for static ----------
let audio = null, tone, toneVolume, noiseVolume;
let noiseRateUs = 2000, wantedSound = 0;

// Browsers only allow sound after you've clicked or pressed something
function startSound() {
    if (audio) return;
    audio = new AudioContext();
    tone = audio.createOscillator();
    tone.type = 'square';
    toneVolume = audio.createGain();
    toneVolume.gain.value = 0;
    tone.connect(toneVolume).connect(audio.destination);
    tone.start();

    const noise = audio.createBufferSource();
    noise.buffer = makeNoise();
    noise.loop = true;
    noiseVolume = audio.createGain();
    noiseVolume.gain.value = 0;
    noise.connect(noiseVolume).connect(audio.destination);
    noise.start();
    setSound(wantedSound);
}
document.addEventListener('pointerdown', startSound);

// One second of static that changes every noiseRateUs, like the device's buzzer
function makeNoise() {
    const rate = audio.sampleRate;
    const buffer = audio.createBuffer(1, rate, rate);
    const data = buffer.getChannelData(0);
    const hold = Math.max(1, Math.round(noiseRateUs * rate / 1e6));
    let level = 1;
    for (let i = 0; i < data.length; i++) {
        if (i % hold === 0) level = Math.random() < 0.5 ? -1 : 1;
        data[i] = level;
    }
    return buffer;
}

// 0 = silent, -1 = static, otherwise a tone in Hz
function setSound(sound) {
    wantedSound = sound;
    if (!audio) return;
    const now = audio.currentTime;
    if (sound > 0) tone.frequency.setValueAtTime(sound, now);
    toneVolume.gain.setValueAtTime(sound > 0 ? VOLUME : 0, now);
    noiseVolume.gain.setValueAtTime(sound === -1 ? VOLUME : 0, now);
}

connect();
glintStep();
</script>
</body>
</html>
)PAGE";
