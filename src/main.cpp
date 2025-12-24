#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <WiFiUdp.h>
#include <WakeOnLan.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <DNSServer.h>
#include <WiFiManager.h>          

char bot_token[50];
char chat_id[15];
char pc_mac[18];
char pc_hostname[30];

bool shouldSaveConfig = false;

// Objetos globales
WiFiClientSecure client;
UniversalTelegramBot *bot;
WiFiUDP udp;
WakeOnLan wol(udp);
WebServer server(80);

unsigned long lastTimeBotRan;
bool pc_status_confirmado = false;

// Callback que se activa cuando hay que guardar configuración
void saveConfigCallback () {
  Serial.println("Se han modificado los parámetros. Guardando...");
  shouldSaveConfig = true;
}

// --- MANEJO DE ARCHIVOS (LittleFS) ---
void saveConfigFile() {
  DynamicJsonDocument json(512);
  json["bot_token"] = bot_token;
  json["chat_id"] = chat_id;
  json["pc_mac"] = pc_mac;
  json["pc_hostname"] = pc_hostname;

  File configFile = LittleFS.open("/config.json", "w");
  if (configFile) {
    serializeJson(json, configFile);
    configFile.close();
  }
}

void loadConfigFile() {
  if (LittleFS.exists("/config.json")) {
    File configFile = LittleFS.open("/config.json", "r");
    if (configFile) {
      DynamicJsonDocument json(512);
      DeserializationError error = deserializeJson(json, configFile);
      if (!error) {
        strcpy(bot_token, json["bot_token"]);
        strcpy(chat_id, json["chat_id"]);
        strcpy(pc_mac, json["pc_mac"]);
        strcpy(pc_hostname, json["pc_hostname"]);
      }
    }
  }
}

// --- LOGICA DEL SERVIDOR Y TELEGRAM ---
void handlePCReady() {
  server.send(200, "text/plain", "OK");
  pc_status_confirmado = true;
  bot->sendMessage(chat_id, "✅ **PC encendido y reportado via HTTP**", "Markdown");
}

void handleNewMessages(int numNewMessages) {
  for (int i = 0; i < numNewMessages; i++) {
    String text = bot->messages[i].text;
    String id = String(bot->messages[i].chat_id);
    if (id != chat_id){
      
      continue;
    };

    if (text == "/start") {
      String welcome = "Bot Configurable:\n/encender\n/reset_wifi (Cuidado)";
      bot->sendMessage(id, welcome, "");
    }
    
    if (text == "/encender") {
      wol.sendMagicPacket(pc_mac);
      bot->sendMessage(id, "🚀 WoL enviado a: " + String(pc_hostname), "");
    }

    if (text == "/reset_wifi") {
      bot->sendMessage(id, "⚠️ Reiniciando en modo configuración...", "");
      delay(2000);
      WiFiManager wm;
      wm.resetSettings();
      ESP.restart();
    }
  }
}

void setup() {
  Serial.begin(115200);
  
  // 1. Iniciar Sistema de Archivos
  if (!LittleFS.begin(true)) { Serial.println("Error LittleFS"); return; }
  loadConfigFile();

  // 2. Configurar WiFiManager
  WiFiManager wm;
  wm.setSaveConfigCallback(saveConfigCallback);

  // Campos personalizados en la web
  WiFiManagerParameter custom_bot_token("token", "Telegram Bot Token", bot_token, 50);
  WiFiManagerParameter custom_chat_id("id", "Chat ID", chat_id, 15);
  WiFiManagerParameter custom_pc_mac("mac", "PC MAC (XX:XX:XX...)", pc_mac, 18);
  WiFiManagerParameter custom_pc_hostname("host", "PC Hostname", pc_hostname, 30);

  wm.addParameter(&custom_bot_token);
  wm.addParameter(&custom_chat_id);
  wm.addParameter(&custom_pc_mac);
  wm.addParameter(&custom_pc_hostname);

  // Intenta conectar o abre AP llamado "ESP32_PC_CONTROL"
  if (!wm.autoConnect("ESP32_PC_CONTROL", "password123")) {
    Serial.println("Fallo al conectar. Reiniciando...");
    delay(3000);
    ESP.restart();
  }

  // Si llegamos aquí, hay WiFi. Leemos los parámetros del formulario web:
  strcpy(bot_token, custom_bot_token.getValue());
  strcpy(chat_id, custom_chat_id.getValue());
  strcpy(pc_mac, custom_pc_mac.getValue());
  strcpy(pc_hostname, custom_pc_hostname.getValue());

  if (shouldSaveConfig) {
    saveConfigFile();
  }

  // 3. Iniciar servicios con los datos cargados
  client.setInsecure();
  bot = new UniversalTelegramBot(bot_token, client);
  
  if (MDNS.begin("esp32-bot")) Serial.println("mDNS: esp32-bot.local");
  
  server.on("/pc_encendido", handlePCReady);
  server.begin();
  wol.calculateBroadcastAddress(WiFi.localIP(), WiFi.subnetMask());

  if(bot_token[0]=='\0' || chat_id[0]=='\0' || pc_mac[0]=='\0'){
    Serial.println("Datos incompletos...");
    Serial.println("Entrando en modo configuracion...");
    wm.resetSettings();
    delay(1000);
    ESP.restart();
  }

  Serial.println("--- Parámetros Cargados ---");
  Serial.print("Token: "); Serial.println(bot_token[0] == '\0' ? "VACÍO" : "Cargado");
  Serial.print("Chat ID: "); Serial.println(chat_id);
  Serial.print("MAC PC: "); Serial.println(pc_mac);
  Serial.println("---------------------------");
}

void loop() {
  server.handleClient();
  if (millis() > lastTimeBotRan + 1000) {
    int numNewMessages = bot->getUpdates(bot->last_message_received + 1);
    handleNewMessages(numNewMessages);
    lastTimeBotRan = millis();
  }
}