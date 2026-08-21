#include <ArduinoJson.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>

const char* WIFI_SSIDS[]     = {"Name", "Name", "Name"};
const char* WIFI_PASSWORDS[] = {"senha", "senha", "senha"};
const int QTD_REDES = 3;
int redeAtual = 0;

const char* MQTT_BROKER    = "IP Broker";
const int   MQTT_PORT      = 0000;
const char* MQTT_USER      = "User";
const char* MQTT_PASSWORD  = "Senha";
const char* MQTT_CLIENT_ID = "MQTT_CLIENT_ID";
const char* MQTT_TOPIC     = "MQTT_TOPIC";

const short DHT_VCC_PIN = 27;
#define DHTPIN 4 
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);

const short SOIL_VCC_PIN = 26;
const short SOIL_PIN     = 34;
const int VALOR_SECO     = 4095; 
const int VALOR_MOLHADO  = 1500; 

const int LIMITE_SECO    = 30; // Liga a bomba abaixo de 30%
const int LIMITE_UMIDO   = 70; // Desliga a bomba acima de 70%
const unsigned long TIMEOUT_BOMBA = 10000; //10  segundos

const short PINO_RELE = 23;
volatile short rele_state = 0; 
unsigned long tempoBombaLigada = 0;

const float TENSAO_ESP   = 3.3;
const float CORRENTE_ESP = 0.240;
const float POTENCIA_ESP = TENSAO_ESP * CORRENTE_ESP;

float tempDHT = 0.0;
float umidDHT = 0.0;
int umidSolo  = 0;
unsigned long delayLeitura = 0;

struct DadosJson {
  float temperatura;
  float umidadeAr;
  int umidadeSolo;
  short estadoRele;
  unsigned long tempoAtivo;
};
QueueHandle_t filaMQTT;

WiFiClient   wifiClient;
PubSubClient mqttClient(wifiClient);

bool executarACada(unsigned long intervalo, unsigned long *ultimoTempo) {
  unsigned long tempoAtual = millis();
  if (tempoAtual - *ultimoTempo >= intervalo) {
    *ultimoTempo = tempoAtual;
    return true;
  }
  return false;
}

void taskRede(void *pvParameters) {
  unsigned long tempoTentativaWiFi = 0;
  unsigned long cooldownTimer = 0;
  
  bool emCooldown = false;
  bool conectando = false;
  int tentativas = 0;
  
  for (;;) {
    wl_status_t statusAtual = WiFi.status();

    if (statusAtual != WL_CONNECTED) {
      if (emCooldown) {
        if (executarACada(30000, &cooldownTimer)) {
          emCooldown = false;
          conectando = false;
          Serial.println("[WiFi] Cooldown encerrado. Reiniciando busca por redes...");
        }
      } 
      else if (!conectando) {
        Serial.print("[WiFi] Iniciando tentativa na rede: ");
        Serial.println(WIFI_SSIDS[redeAtual]);
        
        WiFi.disconnect(true);
        WiFi.begin(WIFI_SSIDS[redeAtual], WIFI_PASSWORDS[redeAtual]);
        
        tempoTentativaWiFi = millis();
        conectando = true;
      } 
      else {
        if (millis() - tempoTentativaWiFi >= 12000) {
          Serial.println("[WiFi] Timeout de conexao nesta rede.");
          tentativas++;
          conectando = false;
          
          if (tentativas >= QTD_REDES) {
            tentativas = 0;
            emCooldown = true;
            cooldownTimer = millis();
            Serial.println("[WiFi] Falha em todas as redes. Cooldown de 30s...");
          }
          
          redeAtual = (redeAtual + 1) % QTD_REDES;
        }
      }
    } 
    else {
      if (conectando || emCooldown) {
        Serial.print("[WiFi] Conectado à rede: ");
        Serial.println(WiFi.SSID());
        conectando = false;
        emCooldown = false;
        tentativas = 0;
      }

      if (!mqttClient.connected()) {
        if (mqttClient.connect(MQTT_CLIENT_ID, MQTT_USER, MQTT_PASSWORD)) {
          Serial.println("[MQTT] Conectado!");
        }
      }
      mqttClient.loop();
    }

    // Processamento da fila e publicação via MQTT
    DadosJson dadosRecebidos;
    if (xQueueReceive(filaMQTT, &dadosRecebidos, 0) == pdTRUE) {
      if (WiFi.status() == WL_CONNECTED && mqttClient.connected()) {
        
        if (rele_state == 0) {
          digitalWrite(PINO_RELE, HIGH);
          vTaskDelay(50 / portTICK_PERIOD_MS);
          digitalWrite(PINO_RELE, LOW);
        }

        float tempoHoras = dadosRecebidos.tempoAtivo / 3600.0;
        float energiaWh  = POTENCIA_ESP * tempoHoras;

        StaticJsonDocument<256> doc;
        doc["timestamp"]       = dadosRecebidos.tempoAtivo;
        doc["temperatura_dht"] = dadosRecebidos.temperatura;
        doc["umidade_dht"]     = dadosRecebidos.umidadeAr;
        doc["umidade_solo"]    = dadosRecebidos.umidadeSolo;
        doc["bomba_state"]     = dadosRecebidos.estadoRele; 
        doc["potencia_esp_w"]  = POTENCIA_ESP;
        doc["energia_esp_wh"]  = energiaWh;

        String output;
        output.reserve(256);
        serializeJson(doc, output);

        Serial.println(output);

        bool ok = mqttClient.publish(MQTT_TOPIC, output.c_str(), false);
        Serial.println(ok ? "[MQTT] Publicado!" : "[MQTT] Publicacao falhou");
      }
    }
    vTaskDelay(15 / portTICK_PERIOD_MS);
  }
}

void ler_terra() {
  digitalWrite(SOIL_VCC_PIN, HIGH); 
  delay(20); 

  int leituraAnalogica = analogRead(SOIL_PIN); 
  digitalWrite(SOIL_VCC_PIN, LOW);  
  
  umidSolo = map(leituraAnalogica, VALOR_SECO, VALOR_MOLHADO, 0, 100);
  umidSolo = constrain(umidSolo, 0, 100);

  if (umidSolo < LIMITE_SECO && rele_state == 0) {
    Serial.println("[AUTOMAÇÃO] Terra seca detectada! Ligando a bomba...");
    digitalWrite(PINO_RELE, HIGH);
    rele_state = 1;
    tempoBombaLigada = millis(); 
  } 
  else if (umidSolo >= LIMITE_UMIDO && rele_state == 1) {
    Serial.println("[AUTOMAÇÃO] Solo umidificado. Desligando a bomba.");
    digitalWrite(PINO_RELE, LOW);
    rele_state = 0;
  }

  // Trava de segurança: Desliga se estourar o tempo limite (ex: falta d'água ou sensor solto)
  if (rele_state == 1 && (millis() - tempoBombaLigada >= TIMEOUT_BOMBA)) {
    Serial.println("[ALERTA] Tempo máximo de rega atingido! Desligando por segurança.");
    digitalWrite(PINO_RELE, LOW);
    rele_state = 0;
  }
}

void ler_DHT22() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();

  if (!isnan(t) && !isnan(h)) {
    tempDHT = t;
    umidDHT = h;
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== Brewery IoT — ESP32 iniciando ===");

  pinMode(PINO_RELE, OUTPUT);
  digitalWrite(PINO_RELE, LOW); 

  pinMode(SOIL_VCC_PIN, OUTPUT);
  digitalWrite(SOIL_VCC_PIN, LOW);

  pinMode(DHT_VCC_PIN, OUTPUT);
  digitalWrite(DHT_VCC_PIN, HIGH); 
  dht.begin();

  WiFi.mode(WIFI_STA);

  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setBufferSize(512);

  filaMQTT = xQueueCreate(10, sizeof(DadosJson));
  xTaskCreatePinnedToCore(taskRede, "TaskRede", 8192, NULL, 1, NULL, 0);

  Serial.println("=== Setup concluido ===");
}

void loop() {
  if (executarACada(5000, &delayLeitura)) {
    ler_terra();
    ler_DHT22();

    DadosJson dados;
    dados.temperatura = tempDHT;
    dados.umidadeAr   = umidDHT;
    dados.umidadeSolo = umidSolo;
    dados.estadoRele  = rele_state; 
    dados.tempoAtivo  = millis() / 1000;

    xQueueSend(filaMQTT, &dados, 0);
  }
}
