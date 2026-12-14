
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>

// ==========================================
// 1. WIFI CONFIGURATION
// ==========================================

// Enter your Wi-Fi credentials
const char* WIFI_SSID = "WIFI";
const char* WIFI_PASSWORD = "password";


// Your computer's IPv4 address + Flask port
const char* SERVER_URL = "http://___________:5000/spotify";
const char* COMMAND_URL = "http://__________:5000/command";

// ==========================================
// 2. OLED CONFIGURATION
// ==========================================

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

#define OLED_SDA 21
#define OLED_SCL 22
#define OLED_ADDRESS 0x3C

Adafruit_SSD1306 display(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  -1
);
#define PLAY_BUTTON_PIN 27
#define NEXT_BUTTON_PIN 26
#define PREVIOUS_BUTTON_PIN 25

// Play/Pause button
bool lastButtonReading = HIGH;
bool buttonState = HIGH;
unsigned long lastDebounceTime = 0;

// Next-track button
bool lastNextReading = HIGH;
bool nextButtonState = HIGH;
unsigned long lastNextDebounceTime = 0;

// Previous-track button
bool lastPreviousReading = HIGH;
bool previousButtonState = HIGH;
unsigned long lastPreviousDebounceTime = 0;

const unsigned long DEBOUNCE_DELAY = 50;

// ==========================================
// 3. TIMING CONFIGURATION
// ==========================================

const unsigned long UPDATE_INTERVAL = 5000;
const unsigned long FRAME_INTERVAL = 100;
const unsigned long SCROLL_INTERVAL = 300;

unsigned long lastDataUpdate = 0;
unsigned long lastFrameUpdate = 0;
unsigned long lastScrollTime = 0;

void sendPlaybackCommand();
void sendNextTrackCommand();

void checkPlayButton();
void checkNextButton();

void updateSpotify();
void renderDisplay();

void sendPreviousTrackCommand();
void checkPreviousButton();

// Scrolling positions
int trackScrollPosition = 0;
int artistScrollPosition = 0;

// OLED text width: 10 characters at font size 1
const int TEXT_WIDTH = 10;


// ==========================================
// 4. ARTWORK CONFIGURATION
// ==========================================

// Python sends 24 x 24 monochrome artwork.
// 24 pixels wide = 3 bytes per row.
// 3 x 24 = 72 bytes = 144 hexadecimal characters.

#define ART_WIDTH 24
#define ART_HEIGHT 24
#define ART_BYTES 72

uint8_t artworkBitmap[ART_BYTES] = {0};

bool artworkAvailable = false;


// ==========================================
// 5. PLAYBACK VARIABLES
// ==========================================

bool isPlaying = false;

String currentTrack = "Waiting for Spotify";
String currentArtist = "Connect Spotify";
String currentAlbum = "";

int rotationAngle = 0;


// ==========================================
// 6. WIFI CONNECTION
// ==========================================

void connectWiFi() {

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting to WiFi");

  while (WiFi.status() != WL_CONNECTED) {

    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi connected!");

  Serial.print("ESP32 IP: ");
  Serial.println(WiFi.localIP());
}


// ==========================================
// 7. OLED INITIALIZATION
// ==========================================

void initializeOLED() {

  Wire.begin(OLED_SDA, OLED_SCL);

  if (!display.begin(
    SSD1306_SWITCHCAPVCC,
    OLED_ADDRESS
  )) {

    Serial.println("OLED initialization failed!");

    while (true) {
      delay(1000);
    }
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);

  display.println("SPOTIFY VINYL");
  display.println();
  display.println("Initializing...");

  display.display();
}


// ==========================================
// 8. HEX CHARACTER CONVERSION
// ==========================================

int hexToNibble(char c) {

  if (c >= '0' && c <= '9') {
    return c - '0';
  }

  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }

  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }

  return -1;
}



void checkPlayButton() {

  bool reading = digitalRead(PLAY_BUTTON_PIN);

  // Detect changes in button input
  if (reading != lastButtonReading) {

    lastDebounceTime = millis();
  }

  // Wait for the signal to stabilize
  if (millis() - lastDebounceTime >= DEBOUNCE_DELAY) {

    // Confirm a new stable button state
    if (reading != buttonState) {

      buttonState = reading;

      // Button pressed (active LOW)
      if (buttonState == LOW) {

        Serial.println("Play/Pause button pressed");

        sendPlaybackCommand();
      }
    }
  }

  lastButtonReading = reading;
}



void sendPreviousTrackCommand() {

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("WiFi disconnected. Cannot go back.");

    WiFi.reconnect();

    return;
  }

  HTTPClient http;

  http.setTimeout(5000);

  http.begin(COMMAND_URL);

  http.addHeader("Content-Type", "application/json");

  String requestBody = "{\"command\":\"previous\"}";

  Serial.println("Sending previous-track command...");

  int httpCode = http.POST(requestBody);

  if (httpCode == HTTP_CODE_OK) {

    String response = http.getString();

    Serial.println("Previous-track command successful!");
    Serial.println(response);

  } else {

    Serial.print("Previous-track command failed. HTTP: ");
    Serial.println(httpCode);

    if (httpCode > 0) {
      Serial.println(http.getString());
    }
  }

  http.end();
}


// ==========================================
// 9. DECODE ALBUM ARTWORK
// ==========================================

bool decodeArtwork(String hexData) {

  if (hexData.length() != ART_BYTES * 2) {

    Serial.println("Invalid artwork size");
    return false;
  }

  for (int i = 0; i < ART_BYTES; i++) {

    int high = hexToNibble(hexData[i * 2]);
    int low = hexToNibble(hexData[i * 2 + 1]);

    if (high < 0 || low < 0) {

      Serial.println("Invalid artwork hex");
      return false;
    }

    artworkBitmap[i] = (high << 4) | low;
  }

  return true;
}


// ==========================================
// 10. FETCH SPOTIFY DATA
// ==========================================

void updateSpotify() {

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("WiFi disconnected. Reconnecting...");

    WiFi.reconnect();
    return;
  }

  HTTPClient http;

  http.setTimeout(4000);
  http.begin(SERVER_URL);

  int httpCode = http.GET();

  if (httpCode == HTTP_CODE_OK) {

    String payload = http.getString();

    StaticJsonDocument<4096> doc;

    DeserializationError error =
      deserializeJson(doc, payload);

    if (!error) {

      bool newIsPlaying = doc["is_playing"] | false;

      String newTrack = doc["track"] | "Unknown";
      String newArtist = doc["artist"] | "Unknown";
      String newAlbum = doc["album"] | "Unknown";

      String newArtwork = doc["artwork"] | "";

      // Detect changes in Spotify information
      bool trackChanged = (newTrack != currentTrack);
      bool artistChanged = (newArtist != currentArtist);
      bool albumChanged = (newAlbum != currentAlbum);

      // Update playback information
      isPlaying = newIsPlaying;

      currentTrack = newTrack;
      currentArtist = newArtist;
      currentAlbum = newAlbum;

      // Reset scrolling when the track or artist changes
      if (trackChanged || artistChanged) {

        trackScrollPosition = 0;
        artistScrollPosition = 0;
      }

      // Refresh artwork when track or album changes
      if (trackChanged || albumChanged || !artworkAvailable) {

        if (newArtwork.length() > 0) {

          artworkAvailable = decodeArtwork(newArtwork);

        } else {

          artworkAvailable = false;
        }
      }

      // Serial monitor debugging
      Serial.println("-------------------------");

      Serial.print("Playing: ");
      Serial.println(isPlaying ? "YES" : "NO");

      Serial.print("Track: ");
      Serial.println(currentTrack);

      Serial.print("Artist: ");
      Serial.println(currentArtist);

      Serial.print("Album: ");
      Serial.println(currentAlbum);

      Serial.print("Artwork: ");
      Serial.println(artworkAvailable ? "Loaded" : "Unavailable");

    } else {

      Serial.print("JSON error: ");
      Serial.println(error.c_str());
    }

  } else {

    Serial.print("HTTP error: ");
    Serial.println(httpCode);
  }

  http.end();
}


// ==========================================
// SEND PLAY/PAUSE COMMAND TO PYTHON SERVER
// ==========================================

void sendPlaybackCommand() {

  // Check WiFi connection
  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("WiFi disconnected. Cannot send command.");

    WiFi.reconnect();

    return;
  }

  HTTPClient http;

  http.setTimeout(5000);

  http.begin(COMMAND_URL);

  // Tell Flask that we are sending JSON
  http.addHeader("Content-Type", "application/json");

  // JSON command expected by Python
  String requestBody = "{\"command\":\"toggle\"}";

  Serial.println("Sending Spotify playback command...");

  // Send POST request
  int httpCode = http.POST(requestBody);

  if (httpCode == HTTP_CODE_OK) {

    String response = http.getString();

    Serial.println("Playback command successful!");
    Serial.print("Server response: ");
    Serial.println(response);

    // Parse response
    StaticJsonDocument<256> doc;

    DeserializationError error = deserializeJson(doc, response);

    if (!error) {

      const char* action = doc["action"] | "unknown";

      Serial.print("Spotify action: ");
      Serial.println(action);

    }

  } else {

    Serial.print("Playback command failed. HTTP code: ");
    Serial.println(httpCode);

    if (httpCode > 0) {

      Serial.println(http.getString());

    } else {

      Serial.println("Could not reach Flask server.");
    }
  }

  http.end();
}


void sendNextTrackCommand() {

  if (WiFi.status() != WL_CONNECTED) {

    Serial.println("WiFi disconnected. Cannot skip track.");

    WiFi.reconnect();

    return;
  }

  HTTPClient http;

  http.setTimeout(5000);

  http.begin(COMMAND_URL);

  http.addHeader("Content-Type", "application/json");

  String requestBody = "{\"command\":\"next\"}";

  Serial.println("Sending next-track command...");

  int httpCode = http.POST(requestBody);

  if (httpCode == HTTP_CODE_OK) {

    String response = http.getString();

    Serial.println("Next-track command successful!");
    Serial.println(response);

  } else {

    Serial.print("Next-track command failed. HTTP: ");
    Serial.println(httpCode);

    if (httpCode > 0) {
      Serial.println(http.getString());
    }
  }

  http.end();
}


void checkPreviousButton() {

  bool reading = digitalRead(PREVIOUS_BUTTON_PIN);

  if (reading != lastPreviousReading) {

    lastPreviousDebounceTime = millis();
  }

  if (millis() - lastPreviousDebounceTime >= DEBOUNCE_DELAY) {

    if (reading != previousButtonState) {

      previousButtonState = reading;

      if (previousButtonState == LOW) {

        Serial.println("Previous Track button pressed");

        sendPreviousTrackCommand();
      }
    }
  }

  lastPreviousReading = reading;
}

void checkNextButton() {

  bool reading = digitalRead(NEXT_BUTTON_PIN);

  if (reading != lastNextReading) {

    lastNextDebounceTime = millis();
  }

  if (millis() - lastNextDebounceTime >= DEBOUNCE_DELAY) {

    if (reading != nextButtonState) {

      nextButtonState = reading;

      // Button pressed
      if (nextButtonState == LOW) {

        Serial.println("Next Track button pressed");

        sendNextTrackCommand();
      }
    }
  }

  lastNextReading = reading;
}


// ==========================================
// 11. DRAW CIRCULAR ALBUM ARTWORK
// ==========================================

void drawCircularArtwork(int centerX, int centerY) {

  if (!artworkAvailable) {

    display.drawCircle(
      centerX,
      centerY,
      11,
      SSD1306_WHITE
    );

    display.fillCircle(
      centerX,
      centerY,
      2,
      SSD1306_WHITE
    );

    return;
  }

  int startX = centerX - ART_WIDTH / 2;
  int startY = centerY - ART_HEIGHT / 2;

  int radius = 11;

  for (int y = 0; y < ART_HEIGHT; y++) {

    for (int x = 0; x < ART_WIDTH; x++) {

      int dx = x - 11;
      int dy = y - 11;

      // Only draw pixels inside the circular label
      if ((dx * dx + dy * dy) <= radius * radius) {

        int byteIndex = y * 3 + (x / 8);
        int bitIndex = 7 - (x % 8);

        bool pixelOn =
          artworkBitmap[byteIndex] & (1 << bitIndex);

        if (pixelOn) {

          display.drawPixel(
            startX + x,
            startY + y,
            SSD1306_WHITE
          );
        }
      }
    }
  }

  // Centre spindle
  display.drawPixel(centerX, centerY, SSD1306_BLACK);
}


// ==========================================
// 12. DRAW VINYL RECORD
// ==========================================

void drawVinyl() {

  int cx = 31;
  int cy = 32;

  // Vinyl outer body
  display.fillCircle(cx, cy, 30, SSD1306_WHITE);
  display.fillCircle(cx, cy, 28, SSD1306_BLACK);

  // Vinyl grooves
  display.drawCircle(cx, cy, 25, SSD1306_WHITE);
  display.drawCircle(cx, cy, 22, SSD1306_WHITE);
  display.drawCircle(cx, cy, 18, SSD1306_WHITE);

  // Rotating highlights
  float angle = rotationAngle * PI / 180.0;

  for (int i = 0; i < 3; i++) {

    float a = angle + i * 2.094;

    int x1 = cx + cos(a) * 12;
    int y1 = cy + sin(a) * 12;

    int x2 = cx + cos(a) * 26;
    int y2 = cy + sin(a) * 26;

    display.drawLine(
      x1,
      y1,
      x2,
      y2,
      SSD1306_WHITE
    );
  }

  // Album artwork in centre
  drawCircularArtwork(cx, cy);
}


// ==========================================
// 13. SCROLLING TEXT FUNCTION
// ==========================================

String getScrollingText(String text, int position) {

  // Short text does not need scrolling
  if (text.length() <= TEXT_WIDTH) {
    return text;
  }

  // Add spacing between repetitions
  String padded = text + "     " + text;

  return padded.substring(
    position,
    position + TEXT_WIDTH
  );
}


// ==========================================
// 14. DRAW TRACK INFORMATION
// ==========================================

void drawTrackInfo() {

  const int textX = 67;

  // Vertical divider between vinyl and text
  display.drawLine(
    64,
    0,
    64,
    63,
    SSD1306_WHITE
  );

  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  // Playback status
  display.setCursor(textX, 5);

  if (isPlaying) {
    display.print("PLAYING");
  } else {
    display.print("PAUSED");
  }

  // Top divider
  display.drawLine(
    textX,
    15,
    126,
    15,
    SSD1306_WHITE
  );

  // Track title
  display.setCursor(textX, 22);

  display.print(
    getScrollingText(
      currentTrack,
      trackScrollPosition
    )
  );

  // Artist
  display.setCursor(textX, 39);

  display.print(
    getScrollingText(
      currentArtist,
      artistScrollPosition
    )
  );

  // Bottom divider
  display.drawLine(
    textX,
    51,
    126,
    51,
    SSD1306_WHITE
  );

  // Branding
  display.setCursor(textX, 55);
  display.print("SPOTIFY");
}


// ==========================================
// 15. RENDER DISPLAY
// ==========================================

void renderDisplay() {

  display.clearDisplay();

  drawVinyl();

  drawTrackInfo();

  display.display();
}


// ==========================================
// 16. SETUP
// ==========================================

void setup() {

  Serial.begin(115200);
  pinMode(PLAY_BUTTON_PIN, INPUT_PULLUP);
  pinMode(NEXT_BUTTON_PIN, INPUT_PULLUP);
  pinMode(PREVIOUS_BUTTON_PIN, INPUT_PULLUP);

  initializeOLED();

  connectWiFi();

  updateSpotify();

  renderDisplay();

  // Initialize timers
  lastDataUpdate = millis();
  lastFrameUpdate = millis();
  lastScrollTime = millis();
}


// ==========================================
// 17. MAIN LOOP
// ==========================================

void loop() {

  unsigned long currentMillis = millis();
  checkPlayButton();
  checkNextButton();
  checkPreviousButton();

  // ----------------------------------------
  // Update Spotify data every 5 seconds
  // ----------------------------------------

  if (currentMillis - lastDataUpdate >= UPDATE_INTERVAL) {

    lastDataUpdate = currentMillis;

    updateSpotify();
  }


  // ----------------------------------------
  // Animate vinyl every 100 milliseconds
  // ----------------------------------------

  if (currentMillis - lastFrameUpdate >= FRAME_INTERVAL) {

    lastFrameUpdate = currentMillis;

    if (isPlaying) {

      rotationAngle += 12;

      if (rotationAngle >= 360) {
        rotationAngle -= 360;
      }
    }
  }


  // ----------------------------------------
  // Scroll track and artist independently
  // ----------------------------------------

  if (currentMillis - lastScrollTime >= SCROLL_INTERVAL) {

    lastScrollTime = currentMillis;

    if (currentTrack.length() > TEXT_WIDTH) {

      trackScrollPosition++;

      if (trackScrollPosition >= currentTrack.length() + 5) {
        trackScrollPosition = 0;
      }
    }

    if (currentArtist.length() > TEXT_WIDTH) {

      artistScrollPosition++;

      if (artistScrollPosition >= currentArtist.length() + 5) {
        artistScrollPosition = 0;
      }
    }
  }


  // ----------------------------------------
  // Refresh OLED
  // ----------------------------------------

  renderDisplay();
}
