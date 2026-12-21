#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>

const int PIN_MA_1 = 25;
const int PIN_MA_2 = 26;
const int PIN_MB_1 = 27;
const int PIN_MB_2 = 14;
const int PIN_BTN_STOP = 32;

const uint32_t PWM_FREQ = 20000; 
const uint8_t  PWM_RES  = 8;    

const char* AP_SSID = "El Pequeño Stuart";
const char* AP_PASS = "Phantom6767"; 
const int AP_CHANNEL = 6;

WebServer server(80);
WebSocketsServer webSocket(81);

int targetLeft = 0;
int targetRight = 0;
int currentLeft = 0;
int currentRight = 0;

bool isTurningMove = false;
const int RAMP_STEP_DRIVE = 32;
const int RAMP_STEP_TURN  = 28;
const unsigned long RAMP_INTERVAL_MS = 10;
unsigned long lastRampMs = 0;

unsigned long lastCmdMs = 0;
const unsigned long FAILSAFE_TIMEOUT_MS = 400;

bool isStopButtonPressed() {
  return digitalRead(PIN_BTN_STOP) == LOW;
}

void writeSingleMotor(int pinFwd, int pinRev, int val) {
  val = constrain(val, -255, 255);
  if (val > 0) {
    ledcWrite(pinFwd, val);
    ledcWrite(pinRev, 0);
  } else if (val < 0) {
    ledcWrite(pinFwd, 0);
    ledcWrite(pinRev, -val);
  } else {
    ledcWrite(pinFwd, 0);
    ledcWrite(pinRev, 0);
  }
}

void applyCurrentMotors() {
  writeSingleMotor(PIN_MA_1, PIN_MA_2, currentLeft);
  writeSingleMotor(PIN_MB_1, PIN_MB_2, currentRight);
}

void hardCutMotors() {
  targetLeft = 0;
  targetRight = 0;
  currentLeft = 0;
  currentRight = 0;
  isTurningMove = false;
  ledcWrite(PIN_MA_1, 0);
  ledcWrite(PIN_MA_2, 0);
  ledcWrite(PIN_MB_1, 0);
  ledcWrite(PIN_MB_2, 0);
}

int stepToward(int currentVal, int targetVal, int maxStep) {
  if (currentVal < targetVal) {
    int nextVal = currentVal + maxStep;
    return (nextVal > targetVal) ? targetVal : nextVal;
  } else if (currentVal > targetVal) {
    int nextVal = currentVal - maxStep;
    return (nextVal < targetVal) ? targetVal : nextVal;
  }
  return currentVal;
}

void setTargetSpeeds(int leftSpd, int rightSpd, bool turning = false) {
  if (isStopButtonPressed()) {
    hardCutMotors();
    return;
  }
  isTurningMove = turning;
  targetLeft = constrain(leftSpd, -255, 255);
  targetRight = constrain(rightSpd, -255, 255);
  lastCmdMs = millis();
}

const char CONTROL_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="UTF-8" />
<meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no" />
<title>Mando Robot de Pelea</title>
<style>
  * { box-sizing: border-box; -webkit-touch-callout: none; -webkit-user-select: none; user-select: none; }
  body {
    margin: 0; padding: 14px; font-family: system-ui, sans-serif;
    background: #0f1115; color: #f3f4f6; text-align: center; touch-action: none;
  }
  .controls-row {
    display: flex; justify-content: space-between; align-items: center;
    max-width: 420px; margin: 18px auto; gap: 16px;
  }
  .pad-vert, .pad-horiz {
    display: flex; gap: 10px; align-items: center; justify-content: center;
  }
  .pad-vert { flex-direction: column; }
  .ctrl-btn {
    width: 96px; height: 82px; font-size: 15px; font-weight: 800; border: none;
    border-radius: 16px; background: #2563eb; color: #fff; cursor: pointer;
    touch-action: none;
  }
  .ctrl-btn.stop-btn { width: 88px; height: 52px; background: #dc2626; margin: 8px auto; font-size: 13px; }
  .ctrl-btn.active { background: #60a5fa; color: #0b1220; transform: scale(0.96); }
  .box { max-width: 340px; margin: 10px auto; font-size: 14px; }
  input[type=range] { width: 100%; margin-top: 4px; }
  .status { margin-top: 10px; font-size: 13px; color: #9ca3af; }
</style>
</head>
<body>
  <h2>Control Robot ESP32</h2>

  <div class="box">
    <label>Velocidad: <strong id="spdLabel">220</strong> / 255</label>
    <input id="spdSlider" type="range" min="90" max="255" value="220"
      oninput="spdLabel.textContent=this.value; sendMixed(true);" />
  </div>

  <div class="box">
    <label>Trim (línea recta): <strong id="trimLabel">0</strong></label>
    <input id="trimSlider" type="range" min="-40" max="40" value="0"
      oninput="trimLabel.textContent=this.value; sendMixed(true);" />
  </div>

  <!-- Separado en 2 manos: izquierda avanza/retrocede, derecha gira -->
  <div class="controls-row">
    <div class="pad-vert">
      <button class="ctrl-btn" data-dir="back">ADELANTE</button>
      <button class="ctrl-btn" data-dir="fwd">ATRAS</button>
    </div>

    <div class="pad-horiz">
      <button class="ctrl-btn" data-dir="right">IZQ</button>
      <button class="ctrl-btn" data-dir="left">DER</button>
    </div>
  </div>

  <button class="ctrl-btn stop-btn" data-dir="stop">FRENO</button>
  <div class="status" id="wsStatus">Conectando WebSocket...</div>

  <script>
    const ws = new WebSocket(`ws://${location.hostname}:81/`);
    const statusEl = document.getElementById('wsStatus');
    const spdSlider = document.getElementById('spdSlider');
    const trimSlider = document.getElementById('trimSlider');

    const activePointers = new Map();
    let lastSentPayload = '';
    let hbTimer = null;

    ws.onopen = () => { statusEl.textContent = 'Conectado (multitáctil listo)'; };
    ws.onclose = () => { statusEl.textContent = 'Desconectado - reconectando...'; };
    ws.onerror = () => { statusEl.textContent = 'Error de conexión WebSocket'; };
    ws.onmessage = (ev) => { statusEl.textContent = ev.data; };

    function computePayload() {
      const dirs = new Set(activePointers.values());
      if (dirs.size === 0 || dirs.has('stop')) return 'M,0,0,0';

      const spd = parseInt(spdSlider.value, 10) || 200;
      const trim = parseInt(trimSlider.value, 10) || 0;

      let throttle = 0;
      if (dirs.has('back')) throttle -= spd; 
      if (dirs.has('fwd'))  throttle += spd;

      let turn = 0;
      if (dirs.has('right')) turn += 1; 
      if (dirs.has('left'))  turn -= 1; 

      let left = 0;
      let right = 0;
      let turning = 0;

      if (throttle !== 0 && turn !== 0) {
        const innerFactor = 0.35;
        if (turn > 0) {
          left = throttle;
          right = Math.round(throttle * innerFactor);
        } else {
          left = Math.round(throttle * innerFactor);
          right = throttle;
        }
        turning = 1;
      } else if (throttle !== 0) {
        left = throttle;
        right = throttle;
        turning = 0;
      } else if (turn !== 0) {
        const turnSpd = Math.round(spd * 0.55);
        left = (turn > 0) ? turnSpd : -turnSpd;
        right = -left;
        turning = 1;
      }

      if (left !== 0 || right !== 0) {
        left  = Math.max(-255, Math.min(255, left + trim));
        right = Math.max(-255, Math.min(255, right - trim));
      }

      return `M,${left},${right},${turning}`;
    }

    function sendMixed(force = false) {
      const payload = computePayload();
      if (!force && payload === lastSentPayload) return;
      if (ws.readyState === WebSocket.OPEN) {
        ws.send(payload);
        lastSentPayload = payload;
      }
    }

    function startOrStopHeartbeat() {
      if (activePointers.size > 0 && !activePointers.values().next().done) {
        if (!hbTimer) {
          hbTimer = setInterval(() => sendMixed(true), 70);
        }
      } else {
        if (hbTimer) {
          clearInterval(hbTimer);
          hbTimer = null;
        }
      }
    }

    document.querySelectorAll('.ctrl-btn').forEach(btn => {
      const dir = btn.dataset.dir;

      btn.addEventListener('pointerdown', (e) => {
        e.preventDefault();
        btn.setPointerCapture(e.pointerId);
        btn.classList.add('active');

        if (dir === 'stop') {
          activePointers.clear();
          sendMixed(true);
          startOrStopHeartbeat();
          return;
        }

        activePointers.set(e.pointerId, dir);
        sendMixed(true);
        startOrStopHeartbeat();
      });

      const releaseBtn = (e) => {
        btn.classList.remove('active');
        if (activePointers.has(e.pointerId)) {
          activePointers.delete(e.pointerId);
          sendMixed(true);
          startOrStopHeartbeat();
        }
      };

      btn.addEventListener('pointerup', releaseBtn);
      btn.addEventListener('pointercancel', releaseBtn);
      btn.addEventListener('lostpointercapture', releaseBtn);
    });
  </script>
</body>
</html>
)rawliteral";

void onWsEvent(uint8_t clientNum, WStype_t type, uint8_t* payload, size_t length) {
  if (type == WStype_CONNECTED) {
    webSocket.sendTXT(clientNum, "ESTADO: LISTO");
    return;
  }

  if (type == WStype_DISCONNECTED) {
    setTargetSpeeds(0, 0, false);
    return;
  }

  if (type == WStype_TEXT) {
    String msg = String((char*)payload).substring(0, length);
    msg.trim();

    if (msg.startsWith("M,")) {
      int firstComma = msg.indexOf(',');
      int secondComma = msg.indexOf(',', firstComma + 1);
      int thirdComma = msg.indexOf(',', secondComma + 1);
      if (firstComma != -1 && secondComma != -1) {
        int lSpd = msg.substring(firstComma + 1, secondComma).toInt();
        int rSpd = (thirdComma != -1)
          ? msg.substring(secondComma + 1, thirdComma).toInt()
          : msg.substring(secondComma + 1).toInt();
        bool turning = (thirdComma != -1)
          ? (msg.substring(thirdComma + 1).toInt() != 0)
          : false;
        setTargetSpeeds(lSpd, rSpd, turning);
      }
    }
  }
}

void handleRoot() {
  server.send(200, "text/html", CONTROL_HTML);
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_BTN_STOP, INPUT_PULLUP);

  ledcAttach(PIN_MA_1, PWM_FREQ, PWM_RES);
  ledcAttach(PIN_MA_2, PWM_FREQ, PWM_RES);
  ledcAttach(PIN_MB_1, PWM_FREQ, PWM_RES);
  ledcAttach(PIN_MB_2, PWM_FREQ, PWM_RES);

  hardCutMotors();

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL);

  server.on("/", handleRoot);
  server.begin();

  webSocket.begin();
  webSocket.onEvent(onWsEvent);

  Serial.print("AP listo en canal ");
  Serial.print(AP_CHANNEL);
  Serial.print(" | IP: ");
  Serial.println(WiFi.softAPIP());
}

void loop() {
  server.handleClient();
  webSocket.loop();

  if (isStopButtonPressed()) {
    hardCutMotors();
    return;
  }

  if ((targetLeft != 0 || targetRight != 0 || currentLeft != 0 || currentRight != 0) &&
      (millis() - lastCmdMs > FAILSAFE_TIMEOUT_MS)) {
    targetLeft = 0;
    targetRight = 0;
    isTurningMove = false;
  }

  unsigned long now = millis();
  if (now - lastRampMs >= RAMP_INTERVAL_MS) {
    lastRampMs = now;
    int stepLimit = isTurningMove ? RAMP_STEP_TURN : RAMP_STEP_DRIVE;
    currentLeft = stepToward(currentLeft, targetLeft, stepLimit);
    currentRight = stepToward(currentRight, targetRight, stepLimit);
    applyCurrentMotors();
  }
}
