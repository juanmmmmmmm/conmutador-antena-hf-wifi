#include <WiFi.h>
#include <WebServer.h>
#include <EEPROM.h>
#include <esp_wifi.h>

// -------- WIFI ----------
const char* ssid     = "TP-Link_6D32";
const char* password = "99205386";

IPAddress local_IP(192,168,0,50);
IPAddress gateway(192,168,0,1);
IPAddress subnet(255,255,255,0);

// -------- THETIS -------
const char* thetisIP = "192.168.0.109";  // TU IP
const int thetisPort = 3020;

// -------- SERVERS -------
WebServer webServer(80);
WiFiClient catClient;

// -------- PINES ---------
// Relés
#define RELAY1 14
#define RELAY2 27
#define RELAY3 16   // Nuevo relé 3
#define RELAY4 17   // Nuevo relé 4 (Carga ficticia)

// LEDs
#define LED1 14
#define LED2 27
#define LED3 16   // Nuevo LED 3
#define LED4 17   // Nuevo LED 4

#define BUTTON 19

// -------- VARIABLES -----
int activeAntenna = 1;
bool autoMode = true;  // true = automático, false = manual
unsigned long lastButtonPress = 0;
unsigned long lastSwitchTime = 0;
unsigned long lastAskTime = 0;
bool catConnected = false;
String catBuffer = "";
long lastFrequency = 0;

// -------- CONSTANTES ----
const unsigned long DEBOUNCE_TIME = 50;
const unsigned long RELAY_SAFETY_TIME = 100;
const int EEPROM_SIZE = 2;  // Ahora guardamos antena y modo
const unsigned long ASK_INTERVAL = 1000;

// ------------------------

void updateRelays()
{
  // Apagar todos los relés
  digitalWrite(RELAY1, HIGH);
  digitalWrite(RELAY2, HIGH);
  digitalWrite(RELAY3, HIGH);
  digitalWrite(RELAY4, HIGH);
  
  // Apagar todos los LEDs
  digitalWrite(LED1, LOW);
  digitalWrite(LED2, LOW);
  digitalWrite(LED3, LOW);
  digitalWrite(LED4, LOW);

  // Activar solo el relé y LED correspondiente
  if(activeAntenna == 1) {
    digitalWrite(RELAY1, LOW);
    digitalWrite(LED1, HIGH);
    Serial.println("🔴 ANT1 activada (40/20m)");
  } else if(activeAntenna == 2) {
    digitalWrite(RELAY2, LOW);
    digitalWrite(LED2, HIGH);
    Serial.println("🔵 ANT2 activada (10m/11m)");
  } else if(activeAntenna == 3) {
    digitalWrite(RELAY3, LOW);
    digitalWrite(LED3, HIGH);
    Serial.println("🟢 ANT3 activada (Antena extra)");
  } else if(activeAntenna == 4) {
    digitalWrite(RELAY4, LOW);
    digitalWrite(LED4, HIGH);
    Serial.println("⚫ CARGA FICTICIA activada");
  }
  
  lastSwitchTime = millis();
}

void setAntenna(int ant)
{
  if(ant != activeAntenna && ant >= 1 && ant <= 4) {
    activeAntenna = ant;
    EEPROM.write(0, activeAntenna);
    EEPROM.commit();
    updateRelays();
  }
}

void setMode(bool mode)
{
  if(mode != autoMode) {
    autoMode = mode;
    EEPROM.write(1, autoMode ? 1 : 0);
    EEPROM.commit();
    Serial.println(autoMode ? "🤖 Modo AUTOMÁTICO" : "👤 Modo MANUAL");
  }
}

void checkFrequency(long freq)
{
  if(!autoMode) return;  // Si está en manual, no cambia automáticamente
  
  if(freq == lastFrequency) return;
  
  lastFrequency = freq;
  Serial.print("📻 Nueva frecuencia: ");
  Serial.print(freq);
  Serial.println(" Hz");

  if(freq >= 7000000 && freq <= 7300000) {
    Serial.println("→ 40m detectado");
    setAntenna(1);
  }
  else if(freq >= 14000000 && freq <= 14350000) {
    Serial.println("→ 20m detectado");
    setAntenna(1);
  }
   else if(freq >= 25615000 && freq <= 27999000) { 
    Serial.println("→ Banda Ciudadana detectada");
    setAntenna(2);
  }
  else if(freq >= 28000000 && freq <= 29700000) {
    Serial.println("→ 10m detectado");
    setAntenna(2);
  }
  // ANT3 y ANT4 no tienen asignación automática
}

// -------- CONEXIÓN THETIS OPTIMIZADA -------
void connectToThetis()
{
  static int failedAttempts = 0;
  static unsigned long lastAttempt = 0;
  
  if(catConnected) return;
  
  unsigned long reconnectTime = 5000;
  if(failedAttempts > 3) reconnectTime = 30000;
  if(failedAttempts > 10) reconnectTime = 60000;
  
  if(millis() - lastAttempt < reconnectTime) return;
  lastAttempt = millis();
  
  Serial.print("Conectando a Thetis... ");
  if (catClient.connect(thetisIP, thetisPort, 500)) {
    Serial.println("✅ CONECTADO");
    catConnected = true;
    failedAttempts = 0;
    lastAskTime = millis();
    
    delay(50);
    while (catClient.available()) {
      catClient.read();
    }
    
    catClient.println("FA;");
    Serial.println("📤 Preguntando frecuencia...");
  } else {
    Serial.println("❌ FALLO");
    catConnected = false;
    failedAttempts++;
  }
}

void handleCAT()
{
  if (!catConnected) return;
  
  if (!catClient.connected()) {
    catClient.stop();
    catConnected = false;
    return;
  }
  
  int availableBytes = catClient.available();
  if(availableBytes > 0) {
    for(int i = 0; i < availableBytes; i++) {
      char c = catClient.read();
      if(c == ';') {
        if(catBuffer.startsWith("FA")) {
          String freqStr = catBuffer.substring(2);
          long freq = freqStr.toInt();
          checkFrequency(freq);
        }
        catBuffer = "";
      } else {
        catBuffer += c;
      }
    }
  }
  
  if (millis() - lastAskTime > ASK_INTERVAL) {
    catClient.println("FA;");
    lastAskTime = millis();
  }
}

// -------- WEB CON 4 ANTENAS Y MODO -------
void handleWeb()
{
  String page = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>EA7KWF - Conmutador de Antenas</title>
    <style>
        * {
            margin: 0;
            padding: 0;
            box-sizing: border-box;
        }
        
        body {
            font-family: 'Segoe UI', Roboto, 'Helvetica Neue', sans-serif;
            background: #0a0a1a;
            min-height: 100vh;
            display: flex;
            justify-content: center;
            align-items: center;
            padding: 20px;
        }
        
        .container {
            background: #111122;
            border-radius: 30px;
            padding: 35px 30px;
            box-shadow: 0 0 30px rgba(0, 255, 255, 0.2);
            max-width: 500px;
            width: 100%;
            border: 2px solid #00ffff;
        }
        
        .header {
            text-align: center;
            margin-bottom: 30px;
        }
        
        .callsign {
            font-size: 36px;
            font-weight: 800;
            color: #00ff00;
            text-shadow: 0 0 15px #00ff00, 0 0 30px #00ff00;
            margin-bottom: 5px;
            letter-spacing: 3px;
        }
        
        .title {
            color: #00ffff;
            font-size: 14px;
            text-transform: uppercase;
            letter-spacing: 3px;
            text-shadow: 0 0 10px #00ffff;
        }
        
        .mode-selector {
            display: flex;
            justify-content: center;
            gap: 20px;
            margin: 20px 0;
            padding: 10px;
            background: #1a1a2e;
            border-radius: 50px;
            border: 1px solid #00ffff;
        }
        
        .mode-btn {
            padding: 10px 30px;
            border-radius: 30px;
            font-size: 16px;
            font-weight: bold;
            cursor: pointer;
            border: 2px solid;
            transition: all 0.3s ease;
            background: transparent;
            color: white;
        }
        
        .mode-btn.auto {
            border-color: #00ff00;
        }
        
        .mode-btn.auto.active {
            background: #00ff00;
            color: black;
            box-shadow: 0 0 20px #00ff00;
        }
        
        .mode-btn.manual {
            border-color: #ffaa00;
        }
        
        .mode-btn.manual.active {
            background: #ffaa00;
            color: black;
            box-shadow: 0 0 20px #ffaa00;
        }
        
        .status-card {
            background: #1a1a2e;
            border-radius: 20px;
            padding: 25px;
            margin-bottom: 25px;
            border: 1px solid #00ffff;
            box-shadow: inset 0 0 20px rgba(0, 255, 255, 0.1);
        }
        
        .antenna-label {
            font-size: 16px;
            color: #ff00ff;
            text-align: center;
            margin-bottom: 5px;
            text-transform: uppercase;
            letter-spacing: 2px;
            text-shadow: 0 0 8px #ff00ff;
        }
        
        .antenna-display {
            text-align: center;
            font-size: 90px;
            font-weight: 800;
            color: #00ff00;
            line-height: 1;
            margin: 10px 0;
            text-shadow: 0 0 20px #00ff00, 0 0 40px #00ff00;
        }
        
        .frequency-display {
            background: #000000;
            color: #ffff00;
            font-family: 'Courier New', monospace;
            font-size: 26px;
            font-weight: bold;
            padding: 15px;
            border-radius: 15px;
            text-align: center;
            margin: 15px 0;
            letter-spacing: 3px;
            border: 2px solid #ffff00;
            box-shadow: 0 0 20px #ffff00;
        }
        
        .antenna-name {
            text-align: center;
            font-size: 18px;
            color: #00ffff;
            margin-top: 10px;
            text-shadow: 0 0 5px #00ffff;
        }
        
        .button-grid {
            display: grid;
            grid-template-columns: 1fr 1fr;
            gap: 15px;
            margin: 25px 0;
        }
        
        .antenna-btn {
            border: none;
            padding: 20px 10px;
            border-radius: 15px;
            font-size: 24px;
            font-weight: 700;
            cursor: pointer;
            transition: all 0.3s ease;
            color: white;
            width: 100%;
            border: 2px solid;
        }
        
        .btn-ant1 {
            background: #0066ff;
            border-color: #00ffff;
            box-shadow: 0 0 30px #0066ff;
        }
        
        .btn-ant2 {
            background: #ff6600;
            border-color: #ffff00;
            box-shadow: 0 0 30px #ff6600;
        }
        
        .btn-ant3 {
            background: #aa00ff;
            border-color: #ff00ff;
            box-shadow: 0 0 30px #aa00ff;
        }
        
        .btn-ant4 {
            background: #666666;
            border-color: #ffffff;
            box-shadow: 0 0 30px #666666;
        }
        
        .antenna-btn:hover {
            transform: translateY(-3px);
            filter: brightness(1.2);
        }
        
        .antenna-btn.active {
            box-shadow: 0 0 50px;
            border-color: #ffffff;
        }
        
        .info-panel {
            background: #1a1a2e;
            border-radius: 15px;
            padding: 20px;
            margin-top: 20px;
            font-size: 14px;
            border: 1px solid #00ffff;
        }
        
        .info-row {
            display: flex;
            justify-content: space-between;
            padding: 10px 0;
            border-bottom: 1px solid #333366;
            color: #ccccff;
        }
        
        .info-row:last-child {
            border-bottom: none;
        }
        
        .info-row span:first-child {
            color: #ff88ff;
            font-weight: 600;
            text-shadow: 0 0 5px #ff00ff;
        }
        
        .info-row span:last-child {
            color: #88ff88;
            font-weight: 600;
            text-shadow: 0 0 5px #00ff00;
        }
        
        .footer {
            text-align: center;
            margin-top: 25px;
            color: #8888aa;
            font-size: 12px;
            text-shadow: 0 0 5px #00ffff;
        }
        
        @media (max-width: 480px) {
            .container { padding: 20px; }
            .antenna-display { font-size: 70px; }
            .frequency-display { font-size: 22px; }
            .antenna-btn { font-size: 20px; padding: 15px; }
            .button-grid { gap: 10px; }
        }
    </style>
</head>
<body>
    <div class="container">
        <div class="header">
            <div class="callsign">EA7KWF</div>
            <div class="title">CONMUTADOR AUTOMÁTICO DE ANTENAS</div>
        </div>
        
        <div class="mode-selector">
            <button class="mode-btn auto" id="modeAuto" onclick="setMode(true)">AUTO</button>
            <button class="mode-btn manual" id="modeManual" onclick="setMode(false)">MANUAL</button>
        </div>
        
        <div class="status-card">
            <div class="antenna-label">ANTENA ACTIVA</div>
            <div class="antenna-display" id="activeAntenna">)rawliteral" + String(activeAntenna) + R"rawliteral(</div>
            <div class="frequency-display" id="frequencyDisplay">)rawliteral" + String(lastFrequency) + R"rawliteral( Hz</div>
            <div class="antenna-name" id="antennaName">)rawliteral" + 
            String(activeAntenna == 1 ? "40/20m Endfee" : 
                   (activeAntenna == 2 ? "10m/11m YAGI" : 
                    (activeAntenna == 3 ? "ANTENA EXTRA" : "CARGA FICTICIA"))) + 
            R"rawliteral(</div>
        </div>
        
        <div class="button-grid">
            <a href="/ant1" style="text-decoration: none;">
                <button class="antenna-btn btn-ant1" id="btn1">ANT1<br><span style="font-size: 12px;">40/20m</span></button>
            </a>
            <a href="/ant2" style="text-decoration: none;">
                <button class="antenna-btn btn-ant2" id="btn2">ANT2<br><span style="font-size: 12px;">10m/11m</span></button>
            </a>
            <a href="/ant3" style="text-decoration: none;">
                <button class="antenna-btn btn-ant3" id="btn3">ANT3<br><span style="font-size: 12px;">EXTRA</span></button>
            </a>
            <a href="/ant4" style="text-decoration: none;">
                <button class="antenna-btn btn-ant4" id="btn4">CARGA<br><span style="font-size: 12px;">FICTICIA</span></button>
            </a>
        </div>
        
        <div class="info-panel">
            <div class="info-row">
                <span>Estado CAT</span>
                <span id="catStatus">)rawliteral" + String(catConnected ? "Conectado" : "Desconectado") + R"rawliteral(</span>
            </div>
            <div class="info-row">
                <span>IP ESP32</span>
                <span>192.168.0.50</span>
            </div>
            <div class="info-row">
                <span>Thetis IP</span>
                <span>)rawliteral" + String(thetisIP) + R"rawliteral(:)rawliteral" + String(thetisPort) + R"rawliteral(</span>
            </div>
            <div class="info-row">
                <span>Modo</span>
                <span id="modeDisplay">)rawliteral" + String(autoMode ? "AUTOMÁTICO" : "MANUAL") + R"rawliteral(</span>
            </div>
        </div>
        
        <div class="footer">
            EA7KWF - Radio Club<br>
            Versión 3.0
        </div>
    </div>
    
    <script>
        function updateStatus() {
            fetch('/status')
                .then(response => response.json())
                .then(data => {
                    document.getElementById('activeAntenna').textContent = data.antenna;
                    document.getElementById('frequencyDisplay').textContent = data.frequency + ' Hz';
                    document.getElementById('catStatus').textContent = data.catConnected ? 'Conectado' : 'Desconectado';
                    document.getElementById('modeDisplay').textContent = data.autoMode ? 'AUTOMÁTICO' : 'MANUAL';
                    
                    // Actualizar nombre de antena
                    const antennaName = document.getElementById('antennaName');
                    const names = ['40/20m ENDFEDD', '10m/11M DIRECTIVA', 'ANTENA EXTRA', 'CARGA FICTICIA'];
                    antennaName.textContent = names[data.antenna - 1];
                    
                    // Actualizar botones de modo
                    const modeAuto = document.getElementById('modeAuto');
                    const modeManual = document.getElementById('modeManual');
                    if (data.autoMode) {
                        modeAuto.classList.add('active');
                        modeManual.classList.remove('active');
                    } else {
                        modeManual.classList.add('active');
                        modeAuto.classList.remove('active');
                    }
                    
                    // Actualizar botones de antena
                    for (let i = 1; i <= 4; i++) {
                        const btn = document.getElementById('btn' + i);
                        if (data.antenna == i) {
                            btn.classList.add('active');
                        } else {
                            btn.classList.remove('active');
                        }
                    }
                })
                .catch(error => console.log('Error:', error));
        }
        
        function setMode(auto) {
            fetch('/mode?auto=' + auto)
                .then(response => response.json())
                .then(data => {
                    if (data.success) {
                        updateStatus();
                    }
                })
                .catch(error => console.log('Error:', error));
        }
        
        setInterval(updateStatus, 2000);
        updateStatus();
    </script>
</body>
</html>
)rawliteral";

  webServer.send(200, "text/html", page);
}

void handleStatus()
{
  String json = "{";
  json += "\"antenna\":" + String(activeAntenna) + ",";
  json += "\"frequency\":" + String(lastFrequency) + ",";
  json += "\"catConnected\":" + String(catConnected ? "true" : "false");
  json += ",\"autoMode\":" + String(autoMode ? "true" : "false");
  json += "}";
  webServer.send(200, "application/json", json);
}

void handleMode()
{
  if(webServer.hasArg("auto")) {
    String mode = webServer.arg("auto");
    setMode(mode == "true");
  }
  
  String json = "{\"success\":true,\"autoMode\":" + String(autoMode ? "true" : "false") + "}";
  webServer.send(200, "application/json", json);
}

void handleAnt1() { if(!autoMode) setAntenna(1); handleWeb(); }
void handleAnt2() { if(!autoMode) setAntenna(2); handleWeb(); }
void handleAnt3() { if(!autoMode) setAntenna(3); handleWeb(); }
void handleAnt4() { if(!autoMode) setAntenna(4); handleWeb(); }

void connectWiFi()
{
  WiFi.mode(WIFI_STA);

  // Evitar que el WiFi se duerma
  WiFi.setSleep(false);
  esp_wifi_set_ps(WIFI_PS_NONE);

  WiFi.setAutoReconnect(true);
  WiFi.persistent(true);

  WiFi.config(local_IP, gateway, subnet);
  WiFi.begin(ssid, password);
  
  Serial.print("Conectando WiFi");
  
  while(WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("");
  Serial.println("✅ IP: " + WiFi.localIP().toString());
}

void handleButton()
{
  if(!autoMode) {  // Botón solo funciona en modo manual
    static int lastState = HIGH;
    static unsigned long lastDebounce = 0;
    
    int state = digitalRead(BUTTON);
    if(state != lastState) lastDebounce = millis();
    
    if((millis() - lastDebounce) > DEBOUNCE_TIME) {
      if(state == LOW && lastState == HIGH && millis() - lastButtonPress > 500) {
        int nextAnt = activeAntenna + 1;
        if(nextAnt > 4) nextAnt = 1;
        setAntenna(nextAnt);
        lastButtonPress = millis();
      }
    }
    lastState = state;
  }
}

void setup()
{
  Serial.begin(115200);
  delay(1000);
  
  Serial.println("\n🔧 INICIANDO CONMUTADOR EA7KWF V3.0");

  // Configurar pines de relés
  pinMode(RELAY1, OUTPUT);
  pinMode(RELAY2, OUTPUT);
  pinMode(RELAY3, OUTPUT);
  pinMode(RELAY4, OUTPUT);
  
  // Configurar pines de LEDs
  pinMode(LED1, OUTPUT);
  pinMode(LED2, OUTPUT);
  pinMode(LED3, OUTPUT);
  pinMode(LED4, OUTPUT);
  
  pinMode(BUTTON, INPUT_PULLUP);

  EEPROM.begin(EEPROM_SIZE);
  
  // Leer antena guardada
  int savedAntenna = EEPROM.read(0);
  if(savedAntenna >= 1 && savedAntenna <= 4) activeAntenna = savedAntenna;
  else {
    activeAntenna = 1;
    EEPROM.write(0, 1);
  }
  
  // Leer modo guardado (siempre automático al iniciar)
  autoMode = true;
  EEPROM.write(1, 1);  // Guardar modo automático
  EEPROM.commit();
  
  updateRelays();
  connectWiFi();
  
  webServer.on("/", handleWeb);
  webServer.on("/ant1", handleAnt1);
  webServer.on("/ant2", handleAnt2);
  webServer.on("/ant3", handleAnt3);
  webServer.on("/ant4", handleAnt4);
  webServer.on("/status", handleStatus);
  webServer.on("/mode", handleMode);
  
  webServer.begin();

  Serial.println("✅ Sistema listo");
  Serial.println("🌐 Web: http://" + WiFi.localIP().toString());
  Serial.println("📻 Conectando a Thetis...");
  Serial.println("🤖 Modo AUTOMÁTICO (por defecto)");
}

void loop()
{
  webServer.handleClient();
  
  if(WiFi.status() != WL_CONNECTED) {
    Serial.println("⚠ WiFi perdido, reconectando...");
    WiFi.disconnect();
    WiFi.begin(ssid, password);
    delay(2000);
    return;
  }

  if(!catConnected) {
    connectToThetis();
  } else {
    handleCAT();
  }
  
  handleButton();
  delay(10);
}