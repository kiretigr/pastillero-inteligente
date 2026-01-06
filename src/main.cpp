#include <Arduino.h>
#include <WiFi.h>
#include <Firebase_ESP_Client.h> 
#include <ESP32Servo.h> 
#include <Wire.h> 
#include <SPI.h> 
#include <RTClib.h> 
#include <NTPClient.h> 
#include <WiFiUdp.h> 
#include <LiquidCrystal_I2C.h> 
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

// ==========================================
// --- CONFIGURACIÓN DE USUARIO ---
// ==========================================
const char* WIFI_SSID = "YODA 5718";
const char* WIFI_PASSWORD = "45=7Dh27";

#define FIREBASE_DATABASE_URL "itinerariomedicamentos-5ce3a.firebaseio.com" 
#define FIREBASE_API_KEY "AIzaSyDZtI4CLK-FCvfp96bg1Sx4o18EwZ0V-ec"
#define FIREBASE_PROJECT_ID "itinerariomedicamentos-5ce3a"
#define FIREBASE_USER_EMAIL "mlcc13@hotmail.com"
#define FIREBASE_USER_PASSWORD "123456" 
String USER_ID_ESCUCHANDO = "SlVuD01fLjYSFs8isNKiUFEihpR2";

const long INTERVALO_SYNC = 30000L; 

// ==========================================
// --- OBJETOS GLOBALES ---
// ==========================================
RTC_DS3231 rtc; 
LiquidCrystal_I2C lcd(0x27, 16, 2); 
FirebaseData fbdo; FirebaseData fbdoWrite; 
FirebaseAuth auth; FirebaseConfig config;
Servo servoComp1, servoComp2, servoComp3;
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", -18000, 86400000); 

// --- PINOUT ---
const int PIN_LED_COMP_1 = 25;
const int PIN_LED_COMP_2 = 26;
const int PIN_LED_COMP_3 = 27;
const int PIN_LED_STOCK_WHITE = 17;
const int PIN_RGB_RED = 18;   
const int PIN_RGB_GREEN = 32; 
const int PIN_RGB_BLUE = 33;  
const int PIN_SERVO_COMP_1 = 15;
const int PIN_SERVO_COMP_2 = 14; 
const int PIN_SERVO_COMP_3 = 4; 
const int PIN_BUZZER = 5;
const int CANAL_BUZZER = 12; 
const int PIN_BOTON_MANUAL_1 = 12; 
const int PIN_BOTON_MANUAL_2 = 21; 
const int PIN_BOTON_MANUAL_3 = 13; 
const int PIN_BOTON_CONFIRMAR = 19; 
const int PIN_BOTON_OMITIR = 16; 
const int PIN_BATERIA = 35; 

// --- ESTRUCTURA DE DATOS (Con bandera Offline) ---
struct Horario {
    String docId; 
    String hora; 
    int compartimento; 
    int frecuencia; 
    int stock; 
    int dosis;
    bool pendienteSync; // Bandera para sincronizar después
};

#define MAX_ALARMAS 10
Horario listaHorarios[MAX_ALARMAS];
int totalAlarmasActuales = 0;

// Variables de Estado
int compartimentoPendiente = 0; 
String docIdPendiente = ""; String scheduleDocIdPendiente = "";  
bool estadoParpadeo = false; bool stockBajoActivo = false; 
unsigned long ultimoParpadeoAlarma = 0; 
bool estadoManualServo[3] = {false, false, false};
unsigned long ultimoSync = 0;
int ultimoMinutoChequeado = -1; 
const int SERVO_POS_CERRADO = 0;
const int SERVO_POS_ABIERTO = 90;

// Variables Sistema
unsigned long ultimoCheckBateria = 0;
int porcentajeBateria = 100;
bool bateriaBaja = false;
bool estabaOffline = false; 
bool forzarSync = false; 

// ==========================================
// --- PROTOTIPOS DE FUNCIONES ---
// ==========================================
void setupWiFi(); void setupFirebase(); void setupClock(); 
void tokenStatusCallback(TokenInfo info);
void confirmarToma(); void omitirToma(); 
void parpadearLedPendiente(); void apagarLedsCompartimento();
void printLCD(String l1, String l2); 
bool sincronizarHorarioDesdeFirebase(); 
void actualizarDisplayProximaAlarma(); 
void chequearAlarmasAhora(); 
void activarAlarma(int compartimento, String logDocId, String scheduleDocId, bool stockBajo);
void medirBateria(); void debugHorarios();
void setColor(int r, int g, int b); 
void pruebaServosInicio();
void sonarBuzzer(); void pararBuzzer(); 
void subirCambiosPendientes(); // <--- NUEVA FUNCIÓN IMPORTANTE

// ==========================================
// --- SETUP ---
// ==========================================
void setup() {
    WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); // Evita reinicios por bajón de voltaje
    
    // Espera para carga de capacitor
    delay(2000); 

    Serial.begin(115200);
    Wire.begin(23, 22); 
    lcd.init(); lcd.backlight();
    
    printLCD("Iniciando...", "Pastillero v8.0");

    if (!rtc.begin()) { printLCD("Error RTC", "Revise cables"); }
    rtc.disableAlarm(1); rtc.disableAlarm(2);

    // Configuración Pines
    pinMode(PIN_LED_COMP_1, OUTPUT); pinMode(PIN_LED_COMP_2, OUTPUT); pinMode(PIN_LED_COMP_3, OUTPUT);
    pinMode(PIN_LED_STOCK_WHITE, OUTPUT); 
    pinMode(PIN_RGB_RED, OUTPUT); pinMode(PIN_RGB_GREEN, OUTPUT); pinMode(PIN_RGB_BLUE, OUTPUT); 
    
    pinMode(PIN_BOTON_MANUAL_1, INPUT_PULLUP); pinMode(PIN_BOTON_MANUAL_2, INPUT_PULLUP); 
    pinMode(PIN_BOTON_MANUAL_3, INPUT_PULLUP); pinMode(PIN_BOTON_CONFIRMAR, INPUT_PULLUP); pinMode(PIN_BOTON_OMITIR, INPUT_PULLUP); 
    pinMode(PIN_BATERIA, INPUT); 

    ledcSetup(CANAL_BUZZER, 2000, 8); 
    ledcAttachPin(PIN_BUZZER, CANAL_BUZZER);

    servoComp1.attach(PIN_SERVO_COMP_1); 
    servoComp2.attach(PIN_SERVO_COMP_2); 
    servoComp3.attach(PIN_SERVO_COMP_3);
    
    pruebaServosInicio(); 
    apagarLedsCompartimento(); 
    setColor(1, 1, 0); 
    
    setupWiFi();
    if (WiFi.status() == WL_CONNECTED) {
        setupClock(); setupFirebase();
        estabaOffline = false;
    } else {
        printLCD("Modo Offline", "Sin WiFi");
        setColor(1, 0, 0);
        estabaOffline = true;
    }
    
    medirBateria();
}

// ==========================================
// --- LOOP PRINCIPAL ---
// ==========================================
void loop() {
    unsigned long ahora = millis();

    // 1. GESTIÓN DE CONEXIÓN
    if (WiFi.status() == WL_CONNECTED) {
        // DETECCIÓN DE RECONEXIÓN
        if (estabaOffline) {
            estabaOffline = false; 
            setColor(0, 1, 0); 
            printLCD("Conexion", "Recuperada!"); 
            
            // >>> PASO CRÍTICO: SUBIR DATOS OFFLINE ANTES DE BAJAR NADA <<<
            subirCambiosPendientes(); 
            // -------------------------------------------------------------
            
            delay(1500); 
            forzarSync = true; 
        }

        // SINCRONIZACIÓN PERIÓDICA O FORZADA
        if (Firebase.ready() && ( (ahora - ultimoSync > INTERVALO_SYNC) || forzarSync )) {
            if(!bateriaBaja) setColor(1, 1, 0); 

            // Intentamos sincronizar con reintentos
            if (sincronizarHorarioDesdeFirebase()) {
                actualizarDisplayProximaAlarma();
                forzarSync = false; 
                ultimoSync = ahora;
                if(!bateriaBaja) setColor(0, 1, 0);
            } else {
                // Si falla, reintentamos pronto (5 seg) en lugar de esperar 30
                ultimoSync = ahora - (INTERVALO_SYNC - 5000); 
                printLCD("Error Sync", "Reintentando...");
                delay(1000); 
                actualizarDisplayProximaAlarma();
                if(!bateriaBaja) setColor(1, 0, 0); 
            }
        }

    } else {
        // MODO OFFLINE DETECTADO
        if (!estabaOffline) {
            estabaOffline = true;
            forzarSync = false; 
            if(!bateriaBaja) {
                setColor(1, 0, 0); 
                printLCD("Sin WiFi", "Modo Offline");
            }
        }
    }

    // 2. TAREAS DE FONDO
    if (ahora - ultimoCheckBateria > 60000) { medirBateria(); ultimoCheckBateria = ahora; }
    
    if (bateriaBaja && compartimentoPendiente == 0) {
        if ((ahora / 250) % 2 == 0) setColor(1, 0, 0); else setColor(0, 0, 0); 
    } 

    // 3. CONTROL DE ALARMAS Y BOTONES
    if (compartimentoPendiente > 0) {
        parpadearLedPendiente(); 
        if (digitalRead(PIN_BOTON_CONFIRMAR) == LOW) { confirmarToma(); while(digitalRead(PIN_BOTON_CONFIRMAR) == LOW) delay(10); }
        if (digitalRead(PIN_BOTON_OMITIR) == LOW) { omitirToma(); while(digitalRead(PIN_BOTON_OMITIR) == LOW) delay(10); }
    } else {
        // MODO MANUAL
        if (digitalRead(PIN_BOTON_MANUAL_1) == LOW) { delay(50); if (digitalRead(PIN_BOTON_MANUAL_1) == LOW) { estadoManualServo[0] = !estadoManualServo[0]; servoComp1.write(estadoManualServo[0] ? SERVO_POS_ABIERTO : SERVO_POS_CERRADO); printLCD(estadoManualServo[0] ? "Comp. 1 Abierto" : "Sistema Listo.", estadoManualServo[0] ? "(Manual)" : "Esperando alarma"); while(digitalRead(PIN_BOTON_MANUAL_1) == LOW); } }
        if (digitalRead(PIN_BOTON_MANUAL_2) == LOW) { delay(50); if (digitalRead(PIN_BOTON_MANUAL_2) == LOW) { estadoManualServo[1] = !estadoManualServo[1]; servoComp2.write(estadoManualServo[1] ? SERVO_POS_ABIERTO : SERVO_POS_CERRADO); printLCD(estadoManualServo[1] ? "Comp. 2 Abierto" : "Sistema Listo.", estadoManualServo[1] ? "(Manual)" : "Esperando alarma"); while(digitalRead(PIN_BOTON_MANUAL_2) == LOW); } }
        if (digitalRead(PIN_BOTON_MANUAL_3) == LOW) { delay(50); if (digitalRead(PIN_BOTON_MANUAL_3) == LOW) { estadoManualServo[2] = !estadoManualServo[2]; servoComp3.write(estadoManualServo[2] ? SERVO_POS_ABIERTO : SERVO_POS_CERRADO); printLCD(estadoManualServo[2] ? "Comp. 3 Abierto" : "Sistema Listo.", estadoManualServo[2] ? "(Manual)" : "Esperando alarma"); while(digitalRead(PIN_BOTON_MANUAL_3) == LOW); } }
        
        chequearAlarmasAhora();
    } 
}

// ==========================================
// --- FUNCIONES LÓGICAS ---
// ==========================================

// --- FUNCIÓN NUEVA: Sube datos guardados Offline ---
void subirCambiosPendientes() {
    if (WiFi.status() != WL_CONNECTED || !Firebase.ready()) return;

    bool hayPendientes = false;
    // Escanear si hay algo pendiente
    for (int i = 0; i < totalAlarmasActuales; i++) {
        if (listaHorarios[i].pendienteSync) hayPendientes = true;
    }

    if(hayPendientes) {
        Serial.println(">>> SUBIENDO DATOS PENDIENTES...");
        printLCD("Sincronizando", "Offline -> Nube");
        
        for (int i = 0; i < totalAlarmasActuales; i++) {
            if (listaHorarios[i].pendienteSync) {
                String pathMed = "usuarios/" + USER_ID_ESCUCHANDO + "/medicamentos/" + listaHorarios[i].docId;
                String pathHor = "usuarios/" + USER_ID_ESCUCHANDO + "/horarios/" + listaHorarios[i].docId;
                
                FirebaseJson stockJson; 
                stockJson.set("fields/stock/integerValue", String(listaHorarios[i].stock));
                
                // Intentar subir a ambas rutas
                bool exito = true;
                if (!Firebase.Firestore.patchDocument(&fbdoWrite, FIREBASE_PROJECT_ID, "(default)", pathMed.c_str(), stockJson.raw(), "stock")) exito = false;
                if (!Firebase.Firestore.patchDocument(&fbdoWrite, FIREBASE_PROJECT_ID, "(default)", pathHor.c_str(), stockJson.raw(), "stock")) exito = false;
                
                if (exito) {
                    listaHorarios[i].pendienteSync = false; // Ya se subió, apagar bandera
                    Serial.println("OK: " + listaHorarios[i].docId);
                } else {
                    Serial.println("Error subiendo: " + listaHorarios[i].docId);
                }
                delay(300); // Pequeña pausa
            }
        }
    }
}

// --- CONFIRMAR TOMA (MODIFICADO PARA OFFLINE) ---
void confirmarToma() {
    apagarLedsCompartimento(); 
    int dosis = 1, currentStock = 0, idx = -1;
    
    // Buscar alarma actual
    for(int i=0; i<totalAlarmasActuales; i++) {
        if(listaHorarios[i].docId == scheduleDocIdPendiente) { 
            dosis = listaHorarios[i].dosis; 
            currentStock = listaHorarios[i].stock; 
            idx = i; 
            break; 
        }
    }

    // ACTUALIZAR SIEMPRE EN RAM PRIMERO
    if(idx != -1 && currentStock > 0) {
        int newStock = (currentStock - dosis < 0) ? 0 : (currentStock - dosis);
        listaHorarios[idx].stock = newStock; 
        printLCD("Tomado. Stock:", String(newStock)); 
    } else {
        printLCD("Tomado", "Registrado");
    }

    // INTENTAR SUBIR O GUARDAR PARA LUEGO
    if (WiFi.status() == WL_CONNECTED && Firebase.ready()) {
        String pathLog = "usuarios/" + USER_ID_ESCUCHANDO + "/medicamentos";
        FirebaseJson logJson; logJson.set("fields/estado/stringValue", "TOMADO");
        logJson.set("fields/compartimento/integerValue", String(compartimentoPendiente));
        logJson.set("fields/dosisTomada/integerValue", String(dosis));
        String ts = rtc.now().timestamp(DateTime::TIMESTAMP_FULL) + "Z";
        logJson.set("fields/horaTomada/timestampValue", ts.c_str());

        if(Firebase.Firestore.createDocument(&fbdoWrite, FIREBASE_PROJECT_ID, "(default)", pathLog.c_str(), docIdPendiente.c_str(), logJson.raw(), "")) {
            Serial.println("Log enviado.");
            if(idx != -1) {
                String pathMed = "usuarios/" + USER_ID_ESCUCHANDO + "/medicamentos/" + scheduleDocIdPendiente;
                String pathHor = "usuarios/" + USER_ID_ESCUCHANDO + "/horarios/" + scheduleDocIdPendiente;
                FirebaseJson stockJson; stockJson.set("fields/stock/integerValue", String(listaHorarios[idx].stock));
                Firebase.Firestore.patchDocument(&fbdo, FIREBASE_PROJECT_ID, "(default)", pathMed.c_str(), stockJson.raw(), "stock");
                Firebase.Firestore.patchDocument(&fbdo, FIREBASE_PROJECT_ID, "(default)", pathHor.c_str(), stockJson.raw(), "stock");
                listaHorarios[idx].pendienteSync = false; // Asegurar bandera apagada
            }
        }
    } else {
        Serial.println(">>> OFFLINE: GUARDANDO CAMBIOS PARA DESPUES");
        if(idx != -1) {
            listaHorarios[idx].pendienteSync = true; // ENCENDER BANDERA
        }
    }

    compartimentoPendiente = 0; docIdPendiente = ""; scheduleDocIdPendiente = ""; stockBajoActivo = false;
    delay(2000); actualizarDisplayProximaAlarma();
}

// --- SINCRONIZACIÓN ROBUSTA (Con 3 reintentos) ---
bool sincronizarHorarioDesdeFirebase() {
    int intentosMaximos = 3;
    for (int intento = 1; intento <= intentosMaximos; intento++) {
        Serial.print("Sincronizando (Intento " + String(intento) + ")... ");
        
        if (intento == 1) totalAlarmasActuales = 0; 
        
        String path = "usuarios/" + USER_ID_ESCUCHANDO + "/horarios";
        fbdo.setResponseSize(2048); 

        if (Firebase.Firestore.listDocuments(&fbdo, FIREBASE_PROJECT_ID, "(default)", path.c_str(), MAX_ALARMAS, "", "", "", false )) {
            Serial.println("OK!");
            FirebaseJson json(fbdo.payload().c_str());
            FirebaseJsonData jsonData; FirebaseJsonArray arr; 

            if (json.get(jsonData, "documents")) {
                jsonData.get<FirebaseJsonArray>(arr); 
                for (size_t k = 0; k < arr.size(); k++) {
                    FirebaseJsonData docData; FirebaseJson docJson; FirebaseJsonData fieldData;
                    arr.get(docData, k); docData.get<FirebaseJson>(docJson); 
                    
                    FirebaseJsonData nameData; docJson.get(nameData, "name");
                    String fullPath = nameData.stringValue;
                    String docId = fullPath.substring(fullPath.lastIndexOf('/') + 1);
                    
                    int comp = 0, freq = 0, stock = 0, dosis = 1;
                    String hora = "";
                    if(docJson.get(fieldData, "fields/compartimento/integerValue")) comp = fieldData.stringValue.toInt();
                    if(docJson.get(fieldData, "fields/hora/stringValue")) hora = fieldData.stringValue;
                    if(docJson.get(fieldData, "fields/frecuencia/integerValue")) freq = fieldData.stringValue.toInt();
                    if(docJson.get(fieldData, "fields/stock/integerValue")) stock = fieldData.stringValue.toInt();
                    if(docJson.get(fieldData, "fields/dosis/integerValue")) { dosis = fieldData.stringValue.toInt(); if (dosis <= 0) dosis = 1; }
                    
                    if (comp > 0 && hora.length() == 5) {
                        // Inicializamos la nueva alarma. La bandera pendienteSync nace en false
                        listaHorarios[totalAlarmasActuales] = {docId, hora, comp, freq, stock, dosis, false};
                        totalAlarmasActuales++;
                    }
                }
            }
            debugHorarios();
            fbdo.clear(); 
            return true; 
        } else {
            Serial.println("Error: " + fbdo.errorReason());
            fbdo.clear(); 
            delay(1000); 
        }
    }
    return false;
}

// --- RESTO DE FUNCIONES DE SOPORTE ---
void pruebaServosInicio() {
    printLCD("Probando", "Servos...");
    servoComp1.write(45); delay(300); servoComp1.write(0); delay(200);
    servoComp2.write(45); delay(300); servoComp2.write(0); delay(200);
    servoComp3.write(45); delay(300); servoComp3.write(0); delay(200);
    printLCD("Sistema Listo", "Esperando...");
}

void setupWiFi() {
    printLCD("Conectando WiFi", "...");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    int intentos = 0;
    while (WiFi.status() != WL_CONNECTED && intentos < 20) { delay(500); Serial.print("."); intentos++; }
    if (WiFi.status() != WL_CONNECTED) setColor(1, 0, 0); 
}

void setupClock() {
    timeClient.begin();
    if (timeClient.forceUpdate()) rtc.adjust(DateTime(timeClient.getEpochTime()));
    timeClient.end();
}

void setupFirebase() {
    printLCD("Conectando FB", "...");
    config.api_key = FIREBASE_API_KEY; config.database_url = FIREBASE_DATABASE_URL;
    config.token_status_callback = tokenStatusCallback; 
    auth.user.email = FIREBASE_USER_EMAIL; auth.user.password = FIREBASE_USER_PASSWORD;
    Firebase.begin(&config, &auth); Firebase.reconnectWiFi(true);
}

void tokenStatusCallback(TokenInfo info) {
    if (info.status == token_status_ready) {
        setColor(0, 1, 0); 
        if(sincronizarHorarioDesdeFirebase()) actualizarDisplayProximaAlarma(); 
        ultimoSync = millis(); 
    }
}

void omitirToma() {
    apagarLedsCompartimento();
    printLCD("Toma Omitida", "Registrado");
    if (WiFi.status() == WL_CONNECTED && Firebase.ready()) {
        String pathLog = "usuarios/" + USER_ID_ESCUCHANDO + "/medicamentos";
        FirebaseJson logJson; logJson.set("fields/estado/stringValue", "OMITIDO");
        logJson.set("fields/compartimento/integerValue", String(compartimentoPendiente));
        String ts = rtc.now().timestamp(DateTime::TIMESTAMP_FULL) + "Z";
        logJson.set("fields/horaTomada/timestampValue", ts.c_str());
        Firebase.Firestore.createDocument(&fbdoWrite, FIREBASE_PROJECT_ID, "(default)", pathLog.c_str(), docIdPendiente.c_str(), logJson.raw(), "");
    }
    compartimentoPendiente = 0; docIdPendiente = ""; scheduleDocIdPendiente = ""; stockBajoActivo = false;
    delay(2000); actualizarDisplayProximaAlarma();
}

void medirBateria() {
    int adcValue = analogRead(PIN_BATERIA);
    float voltajePin = (adcValue / 4095.0) * 3.3;
    float voltajeBateria = voltajePin * 3.2; 
    if (voltajeBateria > 8.3) porcentajeBateria = 100;
    else if (voltajeBateria < 6.0) porcentajeBateria = 0;
    else { porcentajeBateria = (int)((voltajeBateria - 6.0) * 43.4); }
    if (porcentajeBateria < 20) {
        bateriaBaja = true;
        if(porcentajeBateria < 10) printLCD("Bateria Critica!", String(porcentajeBateria) + "%");
    } else {
        bateriaBaja = false;
        if (WiFi.status() == WL_CONNECTED) setColor(0, 1, 0);
    }
}

void sonarBuzzer() { ledcWrite(CANAL_BUZZER, 128); }
void pararBuzzer() { ledcWrite(CANAL_BUZZER, 0); }

void apagarLedsCompartimento() {
    digitalWrite(PIN_LED_COMP_1, LOW); digitalWrite(PIN_LED_COMP_2, LOW); digitalWrite(PIN_LED_COMP_3, LOW); digitalWrite(PIN_LED_STOCK_WHITE, LOW); 
    pararBuzzer(); 
    servoComp1.write(SERVO_POS_CERRADO); servoComp2.write(SERVO_POS_CERRADO); servoComp3.write(SERVO_POS_CERRADO);
    estadoManualServo[0] = false; estadoManualServo[1] = false; estadoManualServo[2] = false;
}

void parpadearLedPendiente() {
    unsigned long ahora = millis();
    if (ahora - ultimoParpadeoAlarma > 500) { 
        ultimoParpadeoAlarma = ahora; estadoParpadeo = !estadoParpadeo;
        if(compartimentoPendiente==1) digitalWrite(PIN_LED_COMP_1, estadoParpadeo);
        else if(compartimentoPendiente==2) digitalWrite(PIN_LED_COMP_2, estadoParpadeo);
        else if(compartimentoPendiente==3) digitalWrite(PIN_LED_COMP_3, estadoParpadeo);
        if (stockBajoActivo) digitalWrite(PIN_LED_STOCK_WHITE, estadoParpadeo);
        if(estadoParpadeo) sonarBuzzer(); else pararBuzzer(); 
    }
}

void chequearAlarmasAhora() {
    if (totalAlarmasActuales == 0) return;
    DateTime ahora = rtc.now();
    if (ahora.minute() == ultimoMinutoChequeado) return; 
    ultimoMinutoChequeado = ahora.minute();
    for (int i = 0; i < totalAlarmasActuales; i++) {
        int h = listaHorarios[i].hora.substring(0, 2).toInt();
        int m = listaHorarios[i].hora.substring(3, 5).toInt();
        if (h == ahora.hour() && m == ahora.minute()) {
            char docBuf[30]; sprintf(docBuf, "log_%d%02d%02d_%02d%02d", ahora.year(), ahora.month(), ahora.day(), ahora.hour(), ahora.minute());
            activarAlarma(listaHorarios[i].compartimento, String(docBuf), listaHorarios[i].docId, (listaHorarios[i].stock <= 5));
            break; 
        }
    }
}

void actualizarDisplayProximaAlarma() {
    if (totalAlarmasActuales == 0) { printLCD("Sin Horarios", "Agrega en App"); return; }
    DateTime ahora = rtc.now(); DateTime prox = ahora + TimeSpan(365, 0, 0, 0); 
    int compProx = 0;
    for (int i = 0; i < totalAlarmasActuales; i++) {
        int h = listaHorarios[i].hora.substring(0, 2).toInt();
        int m = listaHorarios[i].hora.substring(3, 5).toInt();
        DateTime local = DateTime(ahora.year(), ahora.month(), ahora.day(), h, m, 0);
        while (local <= ahora) local = local + TimeSpan((long)listaHorarios[i].frecuencia * 3600L);
        if (local < prox) { prox = local; compProx = listaHorarios[i].compartimento; }
    }
    char buf[30]; sprintf(buf, "%02d/%02d %02d:%02d", prox.month(), prox.day(), prox.hour(), prox.minute());
    String lineaComp = "Prox: Comp " + String(compProx);
    printLCD(lineaComp, buf);
}

void activarAlarma(int comp, String logId, String schedId, bool low) {
    if (compartimentoPendiente > 0) return;
    compartimentoPendiente = comp; docIdPendiente = logId; scheduleDocIdPendiente = schedId; stockBajoActivo = low;
    printLCD("HORA DE TOMAR!", String("Comp. " + String(comp)));
    if(comp==1) servoComp1.write(90); else if(comp==2) servoComp2.write(90); else if(comp==3) servoComp3.write(90);
}

void printLCD(String l1, String l2) {
    lcd.clear(); lcd.setCursor(0, 0); lcd.print(l1); lcd.setCursor(0, 1); lcd.print(l2);
}

void debugHorarios() {
    Serial.println("=== DEBUG HORARIOS ===");
    for (int i = 0; i < totalAlarmasActuales; i++) {
        Serial.printf("[%d]: ID=%s Comp=%d Hora=%s Stock=%d\n", i, listaHorarios[i].docId.c_str(), listaHorarios[i].compartimento, listaHorarios[i].hora.c_str(), listaHorarios[i].stock);
    }
}

void setColor(int r, int g, int b) {
    digitalWrite(PIN_RGB_RED, r); digitalWrite(PIN_RGB_GREEN, g); digitalWrite(PIN_RGB_BLUE, b);
}