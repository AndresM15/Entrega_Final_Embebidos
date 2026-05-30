#include <SPI.h>
#include <MFRC522.h>
#include <ESP32Servo.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

// --- CONFIGURACIÓN ---
const char* ssid = "iPhone";
const char* password = "hola1234";
const char* mqtt_server = "172.20.10.2"; 

const char* mqtt_user = "iot_device";
const char* mqtt_pass = "SecurePass123!";

struct LogEvento {
  char evento[30];
  char detalles[50];
};
QueueHandle_t logQueue;

// Hardware
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
#define RST_PIN 4
#define SS_PIN  5
MFRC522 mfrc522(SS_PIN, RST_PIN);
Servo miServo;
const int pinServo = 27;
#define DHTPIN 14 
#define DHTTYPE DHT11 
DHT dht(DHTPIN, DHTTYPE);
#define PIN_MOTOR 13 

byte uidUsuario1[] = {0x69, 0x79, 0x5F, 0x7D}; 
String nombreUsuario1 = "Andres";

WiFiClient espClient;
PubSubClient client(espClient);

// --- FUNCIONES DE RED COMPATIBLES CON RTOS ---
void setup_wifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.println("Conectando WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    vTaskDelay(500 / portTICK_PERIOD_MS); 
    Serial.print(".");
  }
  Serial.println("\nWiFi Conectado");
}

void reconnect() {
  while (!client.connected()) {
    Serial.println("Intentando conexión MQTT...");
    if (client.connect("ESP32_CASA_01", mqtt_user, mqtt_pass)) {
      Serial.println("¡Conectado a RabbitMQ!");
    } else {
      Serial.printf("Error MQTT rc=%d. Reintento en 5s\n", client.state());
      vTaskDelay(5000 / portTICK_PERIOD_MS);
    }
  }
}


void callback(char* topic, byte* payload, unsigned int length) {
  String mensaje = "";
  for (int i = 0; i < length; i++) {
    mensaje += (char)payload[i];
  }

  Serial.print("Respuesta de la Nube [");
  Serial.print(topic);
  Serial.print("]: ");
  Serial.println(mensaje);

  if (String(topic) == "domotica/casa/respuesta") {
    if (mensaje.startsWith("OK:")) {
      String nombre = mensaje.substring(3); 
      accesoConcedido(nombre);
    } 
    else if (mensaje == "ERROR") {
      accesoDenegado();
    }
  }
}

// --- TAREA MQTT (CORE 0) ---
void taskMQTT(void *pvParameters) {
  setup_wifi();
  client.setServer(mqtt_server, 1883);
  
  client.setCallback(callback); 

  for (;;) {
    if (WiFi.status() != WL_CONNECTED) setup_wifi();
    
    if (!client.connected()) {
      reconnect();
      client.subscribe("domotica/casa/respuesta");
      Serial.println("Suscrito al canal de respuestas");
    }
    
    client.loop(); // Esta función es la que revisa si llego todo bien

    LogEvento eventoRecibido;
    if (xQueueReceive(logQueue, &eventoRecibido, 0) == pdPASS) {
      StaticJsonDocument<200> doc;
      doc["id"] = "ESP32_CASA_01";
      doc["evento"] = eventoRecibido.evento;
      doc["detalles"] = eventoRecibido.detalles;

      char buffer[200];
      serializeJson(doc, buffer);
      client.publish("domotica/casa/logs", buffer);
    }
    vTaskDelay(50 / portTICK_PERIOD_MS);
  }
}

// --- TAREA CONTROL (CORE 1) ---
void taskControl(void *pvParameters) {
  for (;;) {
    float temp = dht.readTemperature();
    float hum = dht.readHumidity();
    
    if (!isnan(temp)) {
      digitalWrite(PIN_MOTOR, (temp >= 27.0) ? HIGH : LOW);
    }

    // 2. Seguridad (RFID)
    if (mfrc522.PICC_IsNewCardPresent() && mfrc522.PICC_ReadCardSerial()) {
      
      // Convertimos el UID a una cadena de texto (Hexadecimal)
      String uidHex = "";
      for (byte i = 0; i < mfrc522.uid.size; i++) {
        uidHex += String(mfrc522.uid.uidByte[i] < 0x10 ? "0" : "");
        uidHex += String(mfrc522.uid.uidByte[i], HEX);
      }
      uidHex.toUpperCase();

      mostrarMensaje("SEGURIDAD", "VALIDANDO...");
      Serial.println("UID detectado: " + uidHex);

      // Mandamos el UID a la cola para que la Tarea MQTT lo envíe
      LogEvento log;
      strcpy(log.evento, "VALIDAR_RFID");
      strcpy(log.detalles, uidHex.c_str());
      xQueueSend(logQueue, &log, 0);

      mfrc522.PICC_HaltA();
    } else {
      mostrarEstadoNormal(temp, hum);
    }
    vTaskDelay(3000 / portTICK_PERIOD_MS);
  }
}

void setup() {
  Serial.begin(115200);
  logQueue = xQueueCreate(10, sizeof(LogEvento));

  dht.begin();
  pinMode(PIN_MOTOR, OUTPUT);
  Wire.begin(21, 22);
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) Serial.println("OLED fail");
  
  SPI.begin();
  mfrc522.PCD_Init();
  miServo.attach(pinServo);
  miServo.write(0);

  // Aumentamos el Stack a 10000 para evitar desbordamientos
  xTaskCreatePinnedToCore(taskMQTT, "MQTT", 10000, NULL, 1, NULL, 0); 
  xTaskCreatePinnedToCore(taskControl, "Control", 10000, NULL, 1, NULL, 1);
}

void loop() {}

void mostrarMensaje(String titulo, String msg) {
  display.clearDisplay();
  display.setTextSize(1); display.setTextColor(WHITE);
  display.setCursor(0, 0); display.println(titulo);
  display.setTextSize(2); display.setCursor(0, 20); display.println(msg);
  display.display();
}

void mostrarEstadoNormal(float t, float h) {
  display.clearDisplay();
  display.setTextSize(1); display.setTextColor(WHITE);
  display.setCursor(0,0); display.println("SISTEMA DOMOTICO");
  display.setCursor(0, 20); display.printf("Temp: %.1f C", t);
  display.setCursor(0, 35); display.printf("Hum:  %.0f %%", h);
  display.setCursor(0, 50); display.printf("VENT: %s", (t >= 27.0) ? "ON" : "OFF");
  display.display();
}

void accesoConcedido(String nombre) {
  mostrarMensaje("BIENVENIDO", nombre);
  miServo.write(90); 
  vTaskDelay(5000 / portTICK_PERIOD_MS); 
  miServo.write(0);  
}

void accesoDenegado() {
  mostrarMensaje("ERROR", "DENEGADO");
  vTaskDelay(5000 / portTICK_PERIOD_MS);
}

bool compararUID(byte *lectura, byte *usuario, byte tamano) {
  for (byte i = 0; i < tamano; i++) {
    if (lectura[i] != usuario[i]) return false;
  }
  return true;
}