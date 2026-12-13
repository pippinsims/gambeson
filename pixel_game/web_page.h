// The page every browser gets from the device: the 9x9 screen, the keyboard
// controls, and the sound. hotspot.cpp describes the messages it trades.
#pragma once

const char WEB_PAGE[] = R"PAGE(<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Pixel Game</title>
<style>
  body { background: #111; color: #999; font-family: sans-serif; text-align: center; margin: 0; padding: 24px; }
  canvas { width: min(90vw, 450px); height: min(90vw, 450px); background: #000; border-radius: 12px; }
  #status { margin: 12px; min-height: 1em; }
  /* The six keys, where they sit on a keyboard (positions are in key widths) */
  #keys { position: relative; width: 362px; height: 92px; margin: 8px auto; }
  .key { position: absolute; width: 40px; height: 40px; line-height: 40px; border-radius: 6px;
         background: #2a2a2a; color: #bbb; font-weight: bold; box-shadow: 0 3px #000; }
  .key.down { background: #555; color: #fff; transform: translateY(2px); box-shadow: 0 1px #000; }
</style>
</head>
<body>
<canvas id="screen" width="450" height="450"></canvas>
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
const VOLUME = 0.08;

const canvas = document.getElementById('screen');
const screen2d = canvas.getContext('2d');
const statusLine = document.getElementById('status');
const SQUARE = canvas.width / 9;
const held = {};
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
    else if (type === 'C') noiseRateUs = msg.getUint16(1);
    else if (type === 'X') {
      statusLine.textContent = 'The game is full.';
      socket.onclose = null;
    }
  };
}

function sendButton(button, down) {
  if (socket && socket.readyState === WebSocket.OPEN) socket.send(new Uint8Array([button, down ? 1 : 0]));
}

// ---------- Screen ----------
function glow(value) {
  return Math.round(255 * Math.pow(value / 255, GLOW));
}

function drawScreen(msg) {
  screen2d.fillStyle = '#000';
  screen2d.fillRect(0, 0, canvas.width, canvas.height);
  for (let i = 0; i < 81; i++) {
    const r = msg.getUint8(1 + i * 3), g = msg.getUint8(2 + i * 3), b = msg.getUint8(3 + i * 3);
    screen2d.fillStyle = (r || g || b) ? `rgb(${glow(r)}, ${glow(g)}, ${glow(b)})` : '#161616';
    screen2d.beginPath();
    screen2d.arc((i % 9 + 0.5) * SQUARE, (Math.floor(i / 9) + 0.5) * SQUARE, SQUARE * 0.4, 0, Math.PI * 2);
    screen2d.fill();
  }
}

// ---------- Keyboard ----------
function showKey(button, down) {
  for (const key in BUTTONS) {
    if (BUTTONS[key] === button) document.getElementById('key-' + key).classList.toggle('down', down);
  }
}

// Holding a key makes the browser repeat it. Only real presses and releases are sent.
document.addEventListener('keydown', (event) => {
  const button = BUTTONS[event.key.toLowerCase()];
  if (button === undefined) return;
  event.preventDefault();
  startSound();
  if (event.repeat || held[button]) return;
  held[button] = true;
  showKey(button, true);
  sendButton(button, true);
});

document.addEventListener('keyup', (event) => {
  const button = BUTTONS[event.key.toLowerCase()];
  if (button === undefined || !held[button]) return;
  event.preventDefault();
  held[button] = false;
  showKey(button, false);
  sendButton(button, false);
});

// Switching away from the tab would swallow the key releases, so let go of everything
window.addEventListener('blur', () => {
  for (const button in held) {
    if (held[button]) sendButton(Number(button), false);
    held[button] = false;
    showKey(Number(button), false);
  }
});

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
</script>
</body>
</html>
)PAGE";
