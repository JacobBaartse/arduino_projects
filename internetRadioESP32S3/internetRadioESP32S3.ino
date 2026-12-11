#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <Wire.h>
#include <SPI.h>

#include <VS1053.h>
#include <ESP32_VS1053_Stream.h>
#include <ESPAsyncWebServer.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>

#include "arduino_secrets.h"


// installed libraries:
// Async TCP             3.5.0     https://github.com/ESP32Async/AsyncTCP
// ESP async WebServer   3.12.1    https://github.com/ESP32Async/ESPAsyncWebServer
// ESP32_VS1053_Stream   3.0.14    https://github.com/CelliesProjects/ESP32_VS1053_Stream
// Adafruit GFX Library  1.13.0    https://github.com/adafruit/Adafruit-GFX-Library
// Adafruit SH110X       2.1.15    https://github.com/adafruit/Adafruit_SH110X


// =====================================
// VS1053 aansluitingen
// =====================================
#define SPI_CLK_PIN  12
#define SPI_MISO_PIN 13
#define SPI_MOSI_PIN 11

#define VS1053_CS    10
#define VS1053_DCS   7
#define VS1053_DREQ  14

// =====================================
// SH1106 OLED en drukknop
// =====================================
#define OLED_SDA_PIN 8
#define OLED_SCL_PIN 9
#define BUTTON_PIN   4

#define OLED_ADDRESS 0x3C

Adafruit_SH1106G display(128, 64, &Wire, -1);

// =====================================
// Wifi
// =====================================
const char* SSID = SECRET_SSID;
const char* PSK  = SECRET_PASS;

// =====================================
// Audio en webserver
// =====================================
ESP32_VS1053_Stream audio;
AsyncWebServer server(80);

// =====================================
// Radiozenders
// =====================================
struct RadioStation {
    const char* name;
    const char* url;
};

RadioStation stations[] = {
    { "GOD Radio", "http://stream.wildfm.nl/GOD_Radio" },
    { "NPO Radio 2", "http://icecast.omroep.nl/radio2-bb-mp3" },
    { "Groot Nieuws Radio", "http://playerservices.streamtheworld.com/api/livestream-redirect/GNR.mp3" },
    { "Golden Praise", "http://radio.wanderingsheep.net/listen/golden_praise/goldenpraise" },
    { "One Christian Radio", "http://radio.wanderingsheep.net:33001/onechristianradio" },
    { "Moody Radio", "http://14123.live.streamtheworld.com/MB2.mp3?dist=moodyRadio" },
    { "loving grace radio", "http://us2.internet-radio.com/proxy/lovinggraceradio?mp=/stream" },
    { "one crhistian radio", "http://radio.wanderingsheep.net:33001/onechristianradio" },
    { "Hope Alive", "http://radio.wanderingsheep.net:8012/hopealive" },
    { "538 Radio", "http://playerservices.streamtheworld.com/api/livestream-redirect/RADIO538.mp3" },
    { "538 Classic", "http://playerservices.streamtheworld.com/api/livestream-redirect/TLPSTR08.mp3" },
    { "Q music", "http://audio-streaming.qmusic.nl/Qmusic_nl_live.mp3" },
    { "npo radio 1", "http://icecast.omroep.nl/radio1-bb-mp3" },
    { "bright fm", "http://str1.hollanddata.eu:8000/;" }
};

const int stationCount =
    sizeof(stations) / sizeof(stations[0]);

// Start met Groot Nieuws Radio
int selectedStation = 2;

String currentUrl =
    "http://playerservices.streamtheworld.com/api/livestream-redirect/GNR.mp3";

bool shouldChangeUrl = false;
bool displayAvailable = false;

const unsigned long SCREEN_TIMEOUT = 10000; // 10 seconden
unsigned long lastButtonActivity = 0;
bool screenIsOn = true;

int currentVolume = 80;

// =====================================
// Knop: debounce
// =====================================
bool lastButtonReading = HIGH;
bool stableButtonState = HIGH;

unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 40;

// =====================================
// Callbackfuncties VS1053
// =====================================
void codecCallBack(const char* codec) {
    Serial.printf("Codec: %s\n", codec);
}

void bitrateCallback(uint32_t bitrate) {
    Serial.printf("Bitrate: %lu kbps\n",
                  (unsigned long)bitrate);
}

void stationCallback(const char* name) {
    Serial.printf("Station: %s\n", name);
}

void infoCallback(const char* info) {
    Serial.printf("Info: %s\n", info);
}

void errorCallback(const char* error) {
    Serial.printf("Audiofout: %s\n", error);
}

void eofCallback(const char* url) {
    Serial.printf("Stream einde: %s\n", url);
}

// =====================================
// Zoek de preset bij een URL
// =====================================
int findStationByUrl(const String& url) {
    for (int i = 0; i < stationCount; i++) {
        if (url == stations[i].url) {
            return i;
        }
    }

    return -1;
}

// =====================================
// OLED display bijwerken
// =====================================
void updateDisplay() {
    screenIsOn = true;
    lastButtonActivity = millis();
    if (!displayAvailable) {
        return;
    }

    display.clearDisplay();
    display.setTextColor(SH110X_WHITE);

    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("ESP32-S3 RADIO");

    display.drawLine(0, 11, 127, 11, SH110X_WHITE);

    display.setCursor(0, 15);
    display.print("Zender ");

    if (selectedStation >= 0) {
        display.print(selectedStation + 1);
        display.print("/");
        display.println(stationCount);
    } else {
        display.println("Custom");
    }

    display.setCursor(0, 27);

    if (selectedStation >= 0) {
        display.println(stations[selectedStation].name);
    } else {
        display.println("Eigen stream");
    }

    display.drawLine(0, 40, 127, 40, SH110X_WHITE);

    // display.setCursor(0, 44);
    // display.print("Volume: ");
    // display.print(currentVolume);
    // display.println("%");

    display.setCursor(0, 55);
    display.println("Knop: volgende zender");

    display.display();
}

void handleDisplayTimeout() {
    if (screenIsOn &&
        millis() - lastButtonActivity >= SCREEN_TIMEOUT) {

        display.clearDisplay();
        display.display();
        // display.clearDisplay();

        screenIsOn = false;
    }
}

// =====================================
// Volgende zender selecteren
// =====================================
void nextStation() {
    selectedStation++;

    if (selectedStation >= stationCount) {
        selectedStation = 0;
    }

    currentUrl = stations[selectedStation].url;
    shouldChangeUrl = true;

    Serial.print("Geselecteerde zender: ");
    Serial.println(stations[selectedStation].name);

    updateDisplay();
}

void prevStation() {
  selectedStation--;
  if (selectedStation < 0) {
    selectedStation = stationCount - 1;
  }
  currentUrl = stations[selectedStation].url;
  shouldChangeUrl = true;
  Serial.print("Geselecteerde zender: ");
  Serial.println(stations[selectedStation].name);
  updateDisplay();
}

// =====================================
// Drukknop uitlezen met debounce
// =====================================
void handleButton() {
    bool reading = digitalRead(BUTTON_PIN);

    if (reading != lastButtonReading) {
        lastDebounceTime = millis();
    }

    if (millis() - lastDebounceTime > debounceDelay) {
        if (reading != stableButtonState) {
            stableButtonState = reading;

            // INPUT_PULLUP: LOW = ingedrukt
            if (stableButtonState == LOW) {
                lastButtonActivity = millis();

                if (!screenIsOn) {
                    screenIsOn = true;
                    updateDisplay();
                } else {
                    nextStation();
                }
            }
        }
    }

    lastButtonReading = reading;
}

// =====================================
// HTML webinterface
// =====================================
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="nl">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <title>ESP32-S3 Web Radio</title>
    <style>
        body { font-family: Arial, sans-serif; text-align: center; background: #f4f4f9; color: #333; padding: 20px; margin: 0; }
        .container { max-width: 500px; margin: auto; background: white; padding: 24px; border-radius: 12px; box-shadow: 0 4px 12px rgba(0,0,0,.08); }
        h1 { color: #007bff; font-size: 24px; margin-bottom: 25px; }
        .section { margin: 20px 0; padding: 18px; background: #f8f9fa; border: 1px solid #e2e8f0; border-radius: 8px; text-align: left; }
        label { display: block; margin-bottom: 8px; color: #4a5568; }
        input[type=text], select { width: 100%; padding: 12px; margin: 8px 0 16px 0; border: 1px solid #cbd5e1; border-radius: 6px; box-sizing: border-box; font-size: 16px; background: white; }
        input[type=submit] { width: 100%; background: #007bff; color: white; padding: 12px; border: none; border-radius: 6px; cursor: pointer; font-size: 16px; font-weight: bold; transition: background 0.2s; }
        input[type=submit]:hover { background: #0056b3; }
        
        /* Plus en Min volume controller styling */
        .volume-control { display: flex; align-items: center; justify-content: space-between; background: white; border: 1px solid #cbd5e1; border-radius: 8px; overflow: hidden; margin-top: 5px; }
        .vol-btn { display: block; width: 60px; height: 50px; background: #f1f5f9; color: #334155; text-decoration: none; text-align: center; line-height: 50px; font-size: 24px; font-weight: bold; transition: background 0.15s; user-select: none; }
        .vol-btn:hover { background: #e2e8f0; color: #000; }
        .vol-btn:active { background: #cbd5e1; }
        .vol-display { flex-grow: 1; text-align: center; font-size: 18px; font-weight: bold; color: #1e293b; }

        .status { background: #e2e8f0; padding: 15px; border-radius: 8px; margin-top: 25px; font-size: 14px; text-align: left; line-height: 1.5; }
        .status-val { font-family: monospace; background: rgba(255,255,255,0.5); padding: 2px 6px; border-radius: 4px; overflow-wrap: anywhere; display: inline-block; margin-top: 4px; }
    </style>
</head>
<body>
    <div class="container">
        <h1>ESP32-S3 Web Radio</h1>
        
        <!-- Zender selecteren -->
        <div class="section">
            <form action="/set-url" method="GET">
                <label for="url"><strong>Stream-URL invoeren:</strong></label>
                <input type="text" id="url" name="url" placeholder="http://...">
                
                <label for="preset"><strong>Of kies een preset:</strong></label>
                <select id="preset" name="preset" onchange="if(this.value) document.getElementById('url').value=this.value;">
                    <option value="">-- Kies een zender --</option>
                    <option value="http://stream.wildfm.nl/GOD_Radio">GOD Radio</option>
                    <option value="http://icecast.omroep.nl/radio2-bb-mp3">NPO Radio 2</option>
                    <option value="http://playerservices.streamtheworld.com/api/livestream-redirect/GNR.mp3">Groot Nieuws Radio</option>
                    <option value="http://radio.wanderingsheep.net/listen/golden_praise/goldenpraise">Golden Praise</option>
                    <option value="http://radio.wanderingsheep.net:33001/onechristianradio">One Christian Radio</option>
                    <option value="http://14123.live.streamtheworld.com/MB2.mp3?dist=moodyRadio">Moody Radio</option>
                    <option value="http://us2.internet-radio.com/proxy/lovinggraceradio?mp=/stream">loving grace radio</option>
                    <option value="http://radio.wanderingsheep.net:33001/onechristianradio">one crhistian radio</option>
                    <option value="http://radio.wanderingsheep.net:8012/hopealive">Hope Alive</option>
                    <option value="http://playerservices.streamtheworld.com/api/livestream-redirect/RADIO538.mp3">538 Radio</option>
                    <option value="http://playerservices.streamtheworld.com/api/livestream-redirect/TLPSTR08.mp3">538 Classic</option>
                    <option value="http://audio-streaming.qmusic.nl/Qmusic_nl_live.mp3">Q music</option>
                    <option value="http://icecast.omroep.nl/radio1-bb-mp3">npo radio 1</option>
                    <option value="http://str1.hollanddata.eu:8000/;">bright fm</option>
                </select>
                <input type="submit" value="Zender wijzigen">
            </form>
        </div>

        <!-- Volume regeling met + en - knoppen -->
        <div class="section">
            <label><strong>Volume aanpassen:</strong></label>
            <div class="volume-control">
                <!-- Genereert een link naar /set-volume?val=<huidig_volume - 1> -->
                <a href="/set-volume?val=%VOL_MINUS_1%" class="vol-btn">&minus;</a>
                <div class="vol-display">%VOL%%</div>
                <!-- Genereert een link naar /set-volume?val=<huidig_volume + 1> -->
                <a href="/set-volume?val=%VOL_PLUS_1%" class="vol-btn">&plus;</a>
            </div>
        </div>

        <!-- Status informatie -->
        <div class="status">
            <strong>Huidig volume:</strong> %VOL%%<br><br>
            <strong>Actieve stream:</strong><br>
            <span class="status-val">%URL%</span>
        </div>
    </div>
</body>
</html>
)rawliteral";

const char simple_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<body>
  <div>
    <a href="/ch-down">Kanaal -</a>
    <a href="/ch-up">Kanaal +</a>
  </div>
  <div>
    <a href="/vol-down">Volume -</a>
    <a href="/vol-up">Volume +</a>
  </div>
</body>
</html>
)rawliteral";


// =====================================
// Snelle opstartmelodie via directe SPI
// =====================================
void playStartupChime() {
    // Stel de pinnen direct in zonder trage library-initialisatie
    pinMode(VS1053_CS, OUTPUT);
    pinMode(VS1053_DCS, OUTPUT);
    pinMode(VS1053_DREQ, INPUT);
    digitalWrite(VS1053_CS, HIGH);
    digitalWrite(VS1053_DCS, HIGH);

    // Wacht heel even tot de VS1053-chip klaar is
    while (!digitalRead(VS1053_DREQ));

    // 1. Zet de chip aan in testmodus (SM_SDINEW + SM_TESTS = 0x0820)
    SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
    digitalWrite(VS1053_CS, LOW);
    SPI.transfer(0x02); // WRITE
    SPI.transfer(0x00); // SCI_MODE
    SPI.transfer(0x08);
    SPI.transfer(0x20);
    digitalWrite(VS1053_CS, HIGH);
    while (!digitalRead(VS1053_DREQ));

    // 2. Zet het volume (SCI_VOL = register 0x0B)
    uint8_t volByte = map(currentVolume, 0, 100, 0xFE, 0x00);
    digitalWrite(VS1053_CS, LOW);
    SPI.transfer(0x02); // WRITE
    SPI.transfer(0x0B); // SCI_VOL
    SPI.transfer(volByte);
    SPI.transfer(volByte);
    digitalWrite(VS1053_CS, HIGH);
    while (!digitalRead(VS1053_DREQ));

    // 3. Speel de drie oplopende noten direct via de data-lijn (DCS)
    uint8_t notes[] = { 0x22, 0x26, 0x22 };
    for (int i = 0; i < 3; i++) {
        digitalWrite(VS1053_DCS, LOW);
        uint8_t startCmd[] = { 0x53, 0xEF, 0x6E, notes[i], 0x00, 0x00, 0x00, 0x00 };
        for (int b = 0; b < 8; b++) SPI.transfer(startCmd[b]);
        digitalWrite(VS1053_DCS, HIGH);

        delay(250);

        digitalWrite(VS1053_DCS, LOW);
        uint8_t stopCmd[] = { 0x45, 0x78, 0x69, 0x74, 0x00, 0x00, 0x00, 0x00 };

        for (int b = 0; b < 8; b++) SPI.transfer(stopCmd[b]);
        digitalWrite(VS1053_DCS, HIGH);

        delay(30);
    }

    // 4. Reset de chip (SM_RESET = 0x0004) zodat de internetradio schoon start
    digitalWrite(VS1053_CS, LOW);
    SPI.transfer(0x02);
    SPI.transfer(0x00);
    SPI.transfer(0x08);
    SPI.transfer(0x04);
    digitalWrite(VS1053_CS, HIGH);
    SPI.endTransaction();

    while (!digitalRead(VS1053_DREQ));
}


// =====================================
// Setup
// =====================================
void setup() {
    Serial.begin(9600);
    delay(50);

    // 1. SPI en VS1053 direct starten voor het snelle opstartgeluid
    SPI.begin(
        SPI_CLK_PIN,
        SPI_MISO_PIN,
        SPI_MOSI_PIN,
        VS1053_CS
    );
    playStartupChime();

    Serial.println();
    Serial.println("ESP32-S3 Web Radio starten");

    // 2. Knop
    pinMode(BUTTON_PIN, INPUT_PULLUP);

    // 3. OLED
    Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);

    displayAvailable = display.begin(OLED_ADDRESS, true);

    if (displayAvailable) {
        display.clearDisplay();
        display.setTextSize(1);
        display.setTextColor(SH110X_WHITE);
        display.setCursor(0, 0);
        display.println("Radio starten...");
        display.display();
    } else {
        Serial.println("SH1106 niet gevonden");
    }

    // 4. Wifi
    WiFi.setSleep(false);
    WiFi.begin(SSID, PSK);

    Serial.print("Verbinden met wifi");

    while (WiFi.status() != WL_CONNECTED) {
        delay(250);
        Serial.print(".");
    }
    WiFi.setAutoReconnect(true);

    Serial.println();
    Serial.println("Wifi verbonden");

    Serial.print("Webinterface: http://");
    Serial.println(WiFi.localIP());

    // 5. VS1053 stream-decoder starten
    if (!audio.startDecoder(
            VS1053_CS,
            VS1053_DCS,
            VS1053_DREQ)) {
        Serial.println("startDecoder mislukt");
    }

    if (!audio.isChipConnected()) {
        Serial.println("VS1053 niet gevonden");
    }

    audio.setCodecCB(codecCallBack);
    audio.setBitrateCB(bitrateCallback);
    audio.setStationCB(stationCallback);
    audio.setInfoCB(infoCallback);
    audio.setErrorCB(errorCallback);
    audio.setEofCB(eofCallback);

    audio.setVolume(currentVolume);
    audio.connectToHost(currentUrl.c_str());

    updateDisplay();
    lastButtonActivity = millis();

    // =================================
    // Webserver: hoofdpagina
    // =================================
    server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
        String html = FPSTR(index_html);

        // Bereken de nieuwe volumestappen voor de knoppen
        int volMinus = currentVolume - 1;
        int volPlus = currentVolume + 1;

        // Begrens de waarden netjes tussen 0 en 100
        if (volMinus < 0) volMinus = 0;
        if (volPlus > 100) volPlus = 100;

        // Vervang de placeholders in de HTML met de juiste waarden
        html.replace("%VOL%", String(currentVolume));
        html.replace("%VOL_MINUS_1%", String(volMinus));
        html.replace("%VOL_PLUS_1%", String(volPlus));
        html.replace("%URL%", currentUrl);

        request->send(200, "text/html", html);
    });


    // =================================
    // Webserver: URL wijzigen
    // =================================
    server.on("/set-url", HTTP_GET,
        [](AsyncWebServerRequest* request) {

            String newUrl = "";

            if (request->hasParam("url")) {
                newUrl = request->getParam("url")->value();
            }

            // Ondersteun ook rechtstreekse presetkeuze
            if (newUrl.length() == 0 &&
                request->hasParam("preset")) {
                newUrl =
                    request->getParam("preset")->value();
            }

            if (newUrl.length() > 0 &&
                (newUrl.startsWith("http://") ||
                 newUrl.startsWith("https://"))) {

                currentUrl = newUrl;
                selectedStation = findStationByUrl(currentUrl);
                shouldChangeUrl = true;

                updateDisplay();
            }

            request->redirect("/");
        }
    );

    // =================================
    // Webserver: volume wijzigen
    // =================================
    server.on("/set-volume", HTTP_GET,
        [](AsyncWebServerRequest* request) {

            if (request->hasParam("val")) {
                String volVal =
                    request->getParam("val")->value();

                currentVolume = volVal.toInt();

                if (currentVolume > 100) {
                    currentVolume = 100;
                }

                if (currentVolume < 0) {
                    currentVolume = 0;
                }

                audio.setVolume(currentVolume);

                Serial.printf(
                    "Volume aangepast: %d%%\n",
                    currentVolume
                );

                updateDisplay();
            }

            request->redirect("/");
        }
    );

    // =================================
    // Webserver: simpele afstandsbediening
    // =================================
    server.on("/simple", HTTP_GET, [](AsyncWebServerRequest* request) {
        String html = FPSTR(simple_html);
        request->send(200, "text/html", html);
    });

    server.on("/ch-up", HTTP_GET, [](AsyncWebServerRequest* request) {
        nextStation();
        request->redirect("/simple");
    });

    server.on("/ch-down", HTTP_GET, [](AsyncWebServerRequest* request) {
        prevStation();
        request->redirect("/simple");
    });

    server.on("/vol-up", HTTP_GET, [](AsyncWebServerRequest* request) {
        currentVolume = min(100, currentVolume + 1);
        audio.setVolume(currentVolume);
        updateDisplay();
        request->redirect("/simple");
    });

    server.on("/vol-down", HTTP_GET, [](AsyncWebServerRequest* request) {
        currentVolume = max(0, currentVolume - 1);
        audio.setVolume(currentVolume);
        updateDisplay();
        request->redirect("/simple");
    });

    server.begin();

    Serial.println("Webserver gestart");
}

// =====================================
// Loop
// =====================================
unsigned long lastBufferCheck = 0;


void loop() {
    handleButton();
    handleDisplayTimeout();

    if (shouldChangeUrl) {
        shouldChangeUrl = false;

        Serial.print("Omschakelen naar: ");
        Serial.println(currentUrl);

        audio.stopSong();
        audio.connectToHost(currentUrl.c_str());

        updateDisplay();
    }

    audio.loop();

    // Print de bufferstatus elke 5000 milliseconden  to check if the psram is actvely used.
    // adjust psram buffer in Documents\Arduino\libraries\ESP32_VS1053_Stream\src\ESP32_VS1053_Stream.h
    // into #define VS1053_PSRAM_BUFFER_SIZE (512 * 1024)
    // if you have psram, activate psram in arduino ide  Tools/PSRAM
    // if (millis() - lastBufferCheck > 5000) {
    //     size_t used = 0;
    //     size_t capacity = 0;
        
    //     audio.bufferStatus(used, capacity); // Vraagt de status op bij de library
        
    //     Serial.printf("Buffer gevuld: %d van %d bytes\n", used, capacity);
    //     lastBufferCheck = millis();
    // }
}
