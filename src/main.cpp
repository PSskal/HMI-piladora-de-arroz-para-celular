#include <Arduino.h>
#include <AccelStepper.h>
#include <ModbusMaster.h>

// ==========================================
// 1. CALIBRACIÓN FÍSICA
// ==========================================
const float MAX_SPEED_MS = 17.0; 
const float STEPS_PER_MM = 2560.0; 

// ==========================================
// 2. VARIABLES DE ESTADO
// ==========================================
bool stateRodillos = false;
float valRodillosMS = 0.0;
bool stateDispensador = false;
String valDispensador = "0 %";
float valGapMM = 0.00; 

bool stateExtractor = false;
bool stateBlanqueado = false;
float valBlanqueadoMS = 0.0; 

volatile bool banderaEmergenciaFisica = false;
String uartBuffer = "";

// ==========================================
// 3. HARDWARE
// ==========================================
#define MAX485_DE      4    
#define RX_PIN        16    
#define TX_PIN        17    

#define MAX485_DE2    27    
#define RX_PIN2       25    
#define TX_PIN2       26    

#define PIN_DISP_ENA  32   
#define PIN_DISP_IN1  21   
#define PIN_DISP_IN2  15   

#define PIN_RELAY_EXT 23   

#define PIN_BOTON_EMERGENCIA 33

ModbusMaster node;
ModbusMaster node2; 

const uint16_t VFD_ADDR_CONTROL = 0x2000; 
const uint16_t VFD_ADDR_FREQ    = 0x2001; 
const uint16_t CMD_START        = 0x0012; 
const uint16_t CMD_STOP         = 0x0001; 

const float VFD_MAX_HZ = 60.0; // frecuencia máxima real del variador (ajustar si es necesario)

const int pinStep = 18;
const int pinDir = 19;
AccelStepper stepper(AccelStepper::DRIVER, pinStep, pinDir);

void preTransmission() { digitalWrite(MAX485_DE, HIGH); }
void postTransmission() { digitalWrite(MAX485_DE, LOW); }
void preTransmission2() { digitalWrite(MAX485_DE2, HIGH); }
void postTransmission2() { digitalWrite(MAX485_DE2, LOW); }

void setDispenserSpeed(int percentage) {
  if (percentage <= 0) {
    digitalWrite(PIN_DISP_IN1, LOW);
    digitalWrite(PIN_DISP_IN2, LOW);
    ledcWrite(0, 0); 
    stateDispensador = false;
    valDispensador = "0 %";
  } else {
    digitalWrite(PIN_DISP_IN1, HIGH); 
    digitalWrite(PIN_DISP_IN2, LOW);
    int pwmValue = map(percentage, 0, 100, 0, 255);
    ledcWrite(0, pwmValue);
    stateDispensador = true;
    valDispensador = String(percentage) + " %";
  }
}

void ejecutarParadaEmergencia() {
  node.writeSingleRegister(VFD_ADDR_CONTROL, CMD_STOP);
  node.writeSingleRegister(VFD_ADDR_FREQ, 0); 
  
  node2.writeSingleRegister(VFD_ADDR_CONTROL, CMD_STOP);
  node2.writeSingleRegister(VFD_ADDR_FREQ, 0); 

  digitalWrite(PIN_RELAY_EXT, HIGH);
  setDispenserSpeed(0);
  stepper.stop();
  
  stateRodillos = false; valRodillosMS = 0.0;
  stateExtractor = false; stateBlanqueado = false; valBlanqueadoMS = 0.0; 
  Serial.println("@EVENT EMERGENCY");
  Serial.println("@OK SISTEMA_DETENIDO");
}

void IRAM_ATTR ISR_Emergencia() {
  digitalWrite(PIN_RELAY_EXT, HIGH); 
  digitalWrite(PIN_DISP_IN1, LOW);   
  digitalWrite(PIN_DISP_IN2, LOW);   
  banderaEmergenciaFisica = true;
}

// ==========================================
// 4. LÓGICA DE CONTROL DE PROCESOS
// ==========================================

void ejecutarArranqueSecuencial() {
  Serial.println("@EVENT START_SEQUENCE");

  // 1. Mover los rodillos a 0.8 mm
  float objetivoGap = 0.8;
  float mmAMover = objetivoGap - valGapMM; 
  long stepsToMove = (long)(mmAMover * STEPS_PER_MM);
  if (stepsToMove != 0) {
    stepper.move(stepsToMove);
    while (stepper.distanceToGo() != 0) { stepper.run(); }
    valGapMM = objetivoGap;
    Serial.println("@EVENT GAP_AUTO 0.80");
  }

  // 2. Extractor de cáscaras
  digitalWrite(PIN_RELAY_EXT, LOW); 
  stateExtractor = true;
  Serial.println("@EVENT EXTRACTOR ON");

  // 3. Rodillos descascarado a 15.3 mm/s
  valRodillosMS = 15.3;
  float targetHzRod = (valRodillosMS * VFD_MAX_HZ) / MAX_SPEED_MS;
  uint16_t modbusValueRod = (uint16_t)(targetHzRod * 166.66); 
  node.writeSingleRegister(VFD_ADDR_FREQ, modbusValueRod);
  node.writeSingleRegister(VFD_ADDR_CONTROL, CMD_START);
  stateRodillos = true;
  Serial.println("@EVENT RODILLOS 15.3");

  // 4. Blanqueado a la mitad (velocidad de proceso en m/s)
  valBlanqueadoMS = 8.5; 
  float targetHzBlan = (valBlanqueadoMS * VFD_MAX_HZ) / MAX_SPEED_MS;
  uint16_t modbusValueBlan = (uint16_t)(targetHzBlan * 166.66); 
  node2.writeSingleRegister(VFD_ADDR_FREQ, modbusValueBlan);
  node2.writeSingleRegister(VFD_ADDR_CONTROL, CMD_START);
  stateBlanqueado = true;
  Serial.println("@EVENT PULIDOR 8.5");

  delay(2000); 

  // 5. Dispensador al 70%
  setDispenserSpeed(70);
  Serial.println("@EVENT TOLVA 70");
  Serial.println("@OK START");
}

void ejecutarParadaProceso() {
  node.writeSingleRegister(VFD_ADDR_CONTROL, CMD_STOP);
  node2.writeSingleRegister(VFD_ADDR_CONTROL, CMD_STOP); 
  digitalWrite(PIN_RELAY_EXT, HIGH);
  setDispenserSpeed(0);
  stateRodillos = false;
  stateExtractor = false; stateBlanqueado = false;
  Serial.println("@OK STOP");
}

void mostrarMenuConsola() {
  Serial.println("@READY PILADORA_PRO_X UART 115200");
  Serial.println("@HELP START|STOP|EMERGENCY|HOME|GAP <mm>|RODILLOS <m/s>|PULIDOR <m/s>|TOLVA <0-100>|STATUS");
}

void imprimirReportePlanta() {
  int tolvaPct = valDispensador.toInt();
  Serial.printf(
    "@STATUS {\"gap_mm\":%.2f,\"rodillos\":{\"on\":%s,\"ms\":%.1f},\"pulidor\":{\"on\":%s,\"ms\":%.1f},\"tolva\":{\"on\":%s,\"pct\":%d},\"extractor\":{\"on\":%s}}\n",
    valGapMM,
    stateRodillos ? "true" : "false",
    valRodillosMS,
    stateBlanqueado ? "true" : "false",
    valBlanqueadoMS,
    stateDispensador ? "true" : "false",
    tolvaPct,
    stateExtractor ? "true" : "false"
  );
}

void setRodillosSpeed(float targetMS) {
  if (targetMS < 0) targetMS = 0;
  if (targetMS > MAX_SPEED_MS) targetMS = MAX_SPEED_MS;

  valRodillosMS = targetMS;

  if (targetMS <= 0) {
    node.writeSingleRegister(VFD_ADDR_CONTROL, CMD_STOP);
    node.writeSingleRegister(VFD_ADDR_FREQ, 0);
    stateRodillos = false;
  } else {
    float targetHz = (valRodillosMS * VFD_MAX_HZ) / MAX_SPEED_MS;
    uint16_t modbusValue = (uint16_t)(targetHz * 166.66);
    node.writeSingleRegister(VFD_ADDR_FREQ, modbusValue);
    node.writeSingleRegister(VFD_ADDR_CONTROL, CMD_START);
    stateRodillos = true;
  }

  Serial.printf("@OK RODILLOS %.1f\n", valRodillosMS);
}

void setPulidorSpeed(float targetMS) {
  if (targetMS < 0) targetMS = 0;
  if (targetMS > MAX_SPEED_MS) targetMS = MAX_SPEED_MS; 

  valBlanqueadoMS = targetMS;

  if (targetMS <= 0) {
    node2.writeSingleRegister(VFD_ADDR_CONTROL, CMD_STOP);
    node2.writeSingleRegister(VFD_ADDR_FREQ, 0);
    stateBlanqueado = false;
  } else {
    float targetHz = (valBlanqueadoMS * VFD_MAX_HZ) / MAX_SPEED_MS;
    uint16_t modbusValue = (uint16_t)(targetHz * 166.66); 
    node2.writeSingleRegister(VFD_ADDR_FREQ, modbusValue);
    node2.writeSingleRegister(VFD_ADDR_CONTROL, CMD_START);
    stateBlanqueado = true;
  }

  Serial.printf("@OK PULIDOR %.1f\n", valBlanqueadoMS);
}

float extraerValorFloat(String input, int offset) {
  String value = input.substring(offset);
  value.trim();
  if (value.startsWith("=") || value.startsWith(":")) {
    value = value.substring(1);
    value.trim();
  }
  return value.toFloat();
}

int extraerValorInt(String input, int offset) {
  String value = input.substring(offset);
  value.trim();
  if (value.startsWith("=") || value.startsWith(":")) {
    value = value.substring(1);
    value.trim();
  }
  return value.toInt();
}

void procesarComandoUART(String input) {
  input.trim();
  input.toUpperCase();

  if (input == "START") {
    ejecutarArranqueSecuencial();
  } 
  else if (input == "STOP") {
    ejecutarParadaProceso();
  } 
  else if (input == "EMERGENCY") {
    ejecutarParadaEmergencia();
  } 
  else if (input == "HOME") {
    long stepsToReturn = -(long)(valGapMM * STEPS_PER_MM);
    stepper.move(stepsToReturn);
    valGapMM = 0.00; 
    Serial.println("@OK HOME");
  } 
  else if (input.startsWith("GAP ")) {
    float mm = extraerValorFloat(input, 4);
    long stepsToMove = (long)(mm * STEPS_PER_MM);
    stepper.move(stepsToMove);
    valGapMM += mm;
    Serial.printf("@OK GAP %.2f\n", valGapMM);
  }
  else if (input.startsWith("GAP=") || input.startsWith("GAP:")) {
    float mm = extraerValorFloat(input, 3);
    long stepsToMove = (long)(mm * STEPS_PER_MM);
    stepper.move(stepsToMove);
    valGapMM += mm;
    Serial.printf("@OK GAP %.2f\n", valGapMM);
  }
  else if (input.startsWith("PULIDOR ")) {
    setPulidorSpeed(extraerValorFloat(input, 8));
  }
  else if (input.startsWith("PULIDOR=") || input.startsWith("PULIDOR:")) {
    setPulidorSpeed(extraerValorFloat(input, 7));
  }
  else if (input.startsWith("RODILLOS ")) {
    setRodillosSpeed(extraerValorFloat(input, 9));
  }
  else if (input.startsWith("RODILLOS=") || input.startsWith("RODILLOS:")) {
    setRodillosSpeed(extraerValorFloat(input, 8));
  }
  else if (input.startsWith("TOLVA ")) {
    int porcentaje = extraerValorInt(input, 6);
    if (porcentaje < 0) porcentaje = 0;
    if (porcentaje > 100) porcentaje = 100;
    setDispenserSpeed(porcentaje);
    Serial.printf("@OK TOLVA %d\n", porcentaje);
  }
  else if (input.startsWith("TOLVA=") || input.startsWith("TOLVA:")) {
    int porcentaje = extraerValorInt(input, 5);
    if (porcentaje < 0) porcentaje = 0;
    if (porcentaje > 100) porcentaje = 100;
    setDispenserSpeed(porcentaje);
    Serial.printf("@OK TOLVA %d\n", porcentaje);
  }
  else if (input == "STATUS") {
    imprimirReportePlanta();
  }
  else if (input.length() > 0) {
    Serial.printf("@ERR UNKNOWN_COMMAND %s\n", input.c_str());
  }
}

// Procesador UART no bloqueante. Electron debe enviar cada comando terminado en '\n'.
void procesarConsolaUART() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();

    if (c == '\r') {
      continue;
    }

    if (c == '\n') {
      procesarComandoUART(uartBuffer);
      uartBuffer = "";
    } else if (uartBuffer.length() < 96) {
      uartBuffer += c;
    } else {
      uartBuffer = "";
      Serial.println("@ERR LINE_TOO_LONG");
    }
  }
}

// ==========================================
// 5. SETUP
// ==========================================
void setup() {
  // Iniciar UART (Cable USB a Laptop) a 115200 baudios
  Serial.begin(115200);
  Serial.setTimeout(20);
  
  pinMode(PIN_BOTON_EMERGENCIA, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_BOTON_EMERGENCIA), ISR_Emergencia, FALLING);
  
  pinMode(PIN_DISP_IN1, OUTPUT);
  pinMode(PIN_DISP_IN2, OUTPUT);
  digitalWrite(PIN_DISP_IN1, LOW);
  digitalWrite(PIN_DISP_IN2, LOW);
  
  ledcSetup(0, 5000, 8); 
  ledcAttachPin(PIN_DISP_ENA, 0);
  ledcWrite(0, 0); 

  pinMode(PIN_RELAY_EXT, OUTPUT);
  digitalWrite(PIN_RELAY_EXT, HIGH); 

  // Modbus VFD 1
  pinMode(MAX485_DE, OUTPUT);
  digitalWrite(MAX485_DE, LOW);
  Serial2.begin(9600, SERIAL_8N1, RX_PIN, TX_PIN); 
  node.begin(1, Serial2); 
  node.preTransmission(preTransmission);
  node.postTransmission(postTransmission);

  // Modbus VFD 2
  pinMode(MAX485_DE2, OUTPUT);
  digitalWrite(MAX485_DE2, LOW);
  Serial1.begin(9600, SERIAL_8N1, RX_PIN2, TX_PIN2); 
  node2.begin(1, Serial1); 
  node2.preTransmission(preTransmission2);
  node2.postTransmission(postTransmission2);

  stepper.setMaxSpeed(5000);     
  stepper.setAcceleration(8000); 

  delay(1000);
  mostrarMenuConsola();
}

// ==========================================
// 6. LOOP
// ==========================================
void loop() {
  if (banderaEmergenciaFisica) {
    ejecutarParadaEmergencia();
    banderaEmergenciaFisica = false; 
  }

  procesarConsolaUART(); // Monitorear constantemente las órdenes que envías desde la laptop
  stepper.run();
}
