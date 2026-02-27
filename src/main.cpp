#include <Arduino.h>
#include <WiFi.h>
#include <ModbusIP_ESP8266.h> // Funciona no ESP32
#include <Adafruit_NeoPixel.h>

// --- Configurações de Rede ---
const char* ssid = "SOLANO-2.4";
const char* password = "jorenti123";

// --- Configurações do Hardware ---
#define NEOPIXEL_PIN 48
#define NUMPIXELS 1
Adafruit_NeoPixel pixels(NUMPIXELS, NEOPIXEL_PIN);

// Pino do Sensor de Vazão (YF-S201)
const int FLOW_SENSOR_PIN = 40;

// Pino para simular visualmente o Inversor (PWM) ou Válvula (Ex: LED builtin ou externo)
const int SIM_PWM_PIN = 2; 

// --- Variáveis para o Sensor de Vazão ---
volatile long pulseCount = 0;
unsigned long previousMillis = 0;
float flowRate = 0.0;
unsigned int flowMilliLitres = 0;
unsigned long totalMilliLitres = 0;
// Fator de calibração do YF-S201 (aprox 7.5)
const float calibrationFactor = 7.5;

// --- Endereços Modbus (Offsets) ---
// Usaremos endereços distintos para facilitar a visualização no ModScan
const int ADDR_TANK_LEVEL = 10;   // Input Status (DI) - Sensor de Nível
const int ADDR_PNEUM_VALV = 20;   // Coil (DO) - Válvula Pneumática
const int ADDR_FLOW_SENSOR = 30;  // Input Register (AI) - Sensor de Vazão
const int ADDR_INV_FREQ   = 40;   // Holding Register (AO) - Inversor Freq.

// Objeto ModbusIP
ModbusIP mb;

// --- Rotina de Interrupção (Conta pulsos do sensor) ---
void IRAM_ATTR pulseCounter() {
  pulseCount++;
}

// --- Função Auxiliar: Controle do NeoPixel ---
void setLedColor(int r, int g, int b) {
  pixels.setPixelColor(0, pixels.Color(r, g, b));
  pixels.setBrightness(50);
  pixels.show();
}

void setup() {
  Serial.begin(115200);

  // Configuração dos Pinos
  pinMode(FLOW_SENSOR_PIN, INPUT_PULLUP);
  pinMode(SIM_PWM_PIN, OUTPUT);
  
  // Configura a interrupção para o sensor de vazão
  attachInterrupt(digitalPinToInterrupt(FLOW_SENSOR_PIN), pulseCounter, FALLING);

  // Inicializa NeoPixel
  pixels.begin();
  setLedColor(150, 150, 0); // Amarelo enquanto conecta

  // Conexão Wi-Fi
  Serial.print("Conectando ao Wi-Fi");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  
  Serial.println("\nWiFi Conectado!");
  Serial.print("IP do ESP32: ");
  Serial.println(WiFi.localIP());
  
  setLedColor(0, 0, 150); // Azul quando conectado

  // --- Configuração Modbus Server ---
  mb.server();

  // Mapeamento conforme solicitado:
  mb.addIsts(ADDR_TANK_LEVEL);        // Sensor de Nível (Simulado)
  mb.addCoil(ADDR_PNEUM_VALV);        // Válvula Pneumática (Simulada)
  mb.addIreg(ADDR_FLOW_SENSOR);       // Sensor de Vazão (Real)
  mb.addHreg(ADDR_INV_FREQ, 0);       // Inversor de Frequência (Simulado)
}

void loop() {
  mb.task(); // Processa Modbus

  unsigned long currentMillis = millis();

  // --- 1. Lógica do Sensor de Vazão (Real) ---
  // Calcula vazão a cada 1 segundo (1000ms)
  if (currentMillis - previousMillis > 1000) {
    // Desabilita interrupção para ler a variável volátil com segurança
    detachInterrupt(digitalPinToInterrupt(FLOW_SENSOR_PIN));

    // Cálculo: (Pulsos / 7.5) = L/min
    flowRate = ((1000.0 / (currentMillis - previousMillis)) * pulseCount) / calibrationFactor;
    
    // Reseta contadores para o próximo segundo
    pulseCount = 0;
    previousMillis = currentMillis;

    // Reabilita interrupção
    attachInterrupt(digitalPinToInterrupt(FLOW_SENSOR_PIN), pulseCounter, FALLING);

    // -- ATUALIZA MODBUS (Input Register) --
    // Modbus trabalha com Inteiros. Multiplicamos por 10 para manter 1 casa decimal.
    // Ex: 12.5 L/min será enviado como 125. No SCADA você divide por 10.
    mb.Ireg(ADDR_FLOW_SENSOR, (int)(flowRate));

    // Debug Serial
    Serial.print("Vazão: ");
    Serial.print(flowRate);
    Serial.println(" L/min");
  }

  // --- 2. Sensor de Nível (Simulado - Input Status) ---
  // Simula que o tanque encheu (Nível Alto) se passar 10s
  // Trocamos o estado a cada 5 segundos para você ver mudando no ModScan
  bool nivelTanque = (millis() / 5000) % 2; 
  mb.Ists(ADDR_TANK_LEVEL, nivelTanque);

  // --- 3. Válvula Pneumática (Simulada - Coil) ---
  // Lê o comando que veio do Mestre (ModScan)
  bool valvulaAberta = mb.Coil(ADDR_PNEUM_VALV);
  
  // Apenas imprime o estado ou aciona um LED secundário se tiver
  if(valvulaAberta) {
      // Lógica se a válvula estiver aberta
  }

  // --- 4. Inversor de Frequência (Simulado - Holding Register) ---
  // Lê o valor de frequência (0 a 60Hz) enviado pelo ModScan
  int frequencia = mb.Hreg(ADDR_INV_FREQ);
  
  // Simula a saída PWM no LED_PIN proporcional à frequência (0-60Hz -> 0-255 PWM)
  int pwmValue = map(frequencia, 0, 60, 0, 255);
  // Proteção para não passar de 255
  pwmValue = constrain(pwmValue, 0, 255); 
  analogWrite(SIM_PWM_PIN, pwmValue); 

  // --- 5. Lógica de Controle do LED RGB (NeoPixel) ---
  // "Mantenha o led acionando quando o sensor de vazão passar acima de um certo valor"
  float limiarVazao = 2.0; // Exemplo: 2.0 L/min

  if (flowRate > limiarVazao) {
    // Vazão Alta -> VERDE
    setLedColor(0, 255, 0);
  } else {
    // Vazão Baixa/Zero -> VERMELHO (ou cor indicando Válvula fechada)
    if (valvulaAberta) {
       setLedColor(0, 0, 50); // Azul fraco se valvula aberta mas sem fluxo
    } else {
       setLedColor(50, 0, 0); // Vermelho se valvula fechada
    }
  }
}