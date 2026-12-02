
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <time.h>
#include <sys/time.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BMP085_U.h>
#include <Adafruit_HTU21DF.h>
#include <ArduinoJson.h>
#include <math.h>

const char* ssid = "projeto";
const char* password = "projeto123";
const char* apSsid = "ESP32-Painel";
const char* apSenha = "12345678";

WebServer server(80);

Adafruit_BMP085_Unified bmp = Adafruit_BMP085_Unified(10085);
Adafruit_HTU21DF htu = Adafruit_HTU21DF();

bool bmpDisponivel = false;
bool htuDisponivel = false;
bool memoriaDisponivel = false;

float temperatura = NAN;
float pressao = NAN;
float umidade = NAN;

int luminosidade = 0;

const uint8_t pinoLuz = 39;
const uint8_t amostrasLuz = 8;
const uint8_t limiteFalhas = 5;

const float tempMin = -40.0;
const float tempMax = 85.0;

const float umidLeituraMin = -6.0;
const float umidLeituraMax = 119.0;

const float pressaoMin = 300.0;
const float pressaoMax = 1100.0;

uint8_t falhasHtu = 0;
uint8_t falhasBmp = 0;

unsigned long contadorRegistros = 0;
unsigned long ultimaLeitura = 0;
unsigned long ultimoRegistro = 0;

const unsigned long intervaloLeitura = 2000;
const unsigned long intervaloRegistro = 60000;
const unsigned long intervaloWifi = 15000;
const unsigned long intervaloNtp = 60000;

unsigned long ultimaTentativaWifi = 0;
unsigned long ultimaTentativaNtp = 0;

bool modoAP = false;
bool wifiOnline = false;

unsigned int quedasWifi = 0;

const char* fusoHorario = "<-03>3";

const char* arquivoLogs = "/logs.jsonl";
const char* arquivoTemporario = "/temp.jsonl";

const unsigned int maxRegistros = 100;
const unsigned int manterRegistros = 80;

unsigned int registrosNoArquivo = 0;

bool horaValida() {
    return time(nullptr) > 1700000000;
}

bool emFaixa(float valor, float minimo, float maximo) {
    return isfinite(valor) &&
           valor >= minimo &&
           valor <= maximo;
}

bool excedeuFalhas(uint8_t& falhas) {
    if (falhas < limiteFalhas) {
        falhas++;
    }

    return falhas >= limiteFalhas;
}

int lerLuminosidade() {
    uint32_t soma = 0;

    for (uint8_t i = 0; i < amostrasLuz; i++) {
        soma += analogRead(pinoLuz);
        delayMicroseconds(200);
    }

    return soma / amostrasLuz;
}

void lerHtu() {
    if (!htuDisponivel) return;

    float t = htu.readTemperature();
    float u = htu.readHumidity();

    if (emFaixa(t, tempMin, tempMax) &&
        emFaixa(u, umidLeituraMin, umidLeituraMax)) {

        temperatura = t;
        umidade = constrain(u, 0.0, 100.0);

        falhasHtu = 0;

    } else if (excedeuFalhas(falhasHtu)) {

        temperatura = NAN;
        umidade = NAN;
    }
}

void lerBmp() {
    if (!bmpDisponivel) return;

    sensors_event_t event;

    bmp.getEvent(&event);

    if (emFaixa(event.pressure, pressaoMin, pressaoMax)) {

        pressao = event.pressure;

        falhasBmp = 0;

    } else if (excedeuFalhas(falhasBmp)) {

        pressao = NAN;
    }
}

void atualizarSensores() {
    lerHtu();
    lerBmp();

    luminosidade = lerLuminosidade();
}

void preencherCampoOuNulo(
    JsonDocument& doc,
    const char* chave,
    float valor
) {
    if (isfinite(valor)) {
        doc[chave] = valor;
    } else {
        doc[chave] = nullptr;
    }
}

void criarJson(JsonDocument& doc) {
    if (isfinite(temperatura)) {

        doc["temperaturaC"] = temperatura;

        doc["temperaturaF"] =
            (temperatura * 9.0 / 5.0) + 32.0;

    } else {

        doc["temperaturaC"] = nullptr;
        doc["temperaturaF"] = nullptr;
    }

    preencherCampoOuNulo(
        doc,
        "umidade",
        umidade
    );

    preencherCampoOuNulo(
        doc,
        "pressao",
        pressao
    );

    doc["luminosidade"] = luminosidade;

    doc["tempoMs"] = millis();

    doc["epoch"] = horaValida()
        ? (uint32_t)time(nullptr)
        : 0;
}

void enviarJsonSemCache(
    int codigoHttp,
    JsonDocument& doc
) {
    String resposta;

    serializeJson(doc, resposta);

    server.sendHeader(
        "Cache-Control",
        "no-store"
    );

    server.send(
        codigoHttp,
        "application/json",
        resposta
    );
}

bool garantirMemoriaJson() {
    if (memoriaDisponivel) {
        return true;
    }

    server.send(
        500,
        "application/json",
        "{\"erro\":\"Memoria indisponivel\"}"
    );

    return false;
}

unsigned int contarRegistros() {
    if (!LittleFS.exists(arquivoLogs)) {
        return 0;
    }

    File arquivo = LittleFS.open(
        arquivoLogs,
        "r"
    );

    if (!arquivo) {
        return 0;
    }

    unsigned int total = 0;

    while (arquivo.available()) {
        String linha = arquivo.readStringUntil('\n');

        linha.trim();

        if (linha.length() > 0) {
            total++;
        }
    }

    arquivo.close();

    return total;
}

void organizarLogs() {
    if (registrosNoArquivo < maxRegistros) {
        return;
    }

    File original = LittleFS.open(
        arquivoLogs,
        "r"
    );

    if (!original) {
        return;
    }

    unsigned int pular =
        registrosNoArquivo - manterRegistros;

    unsigned int lidos = 0;
    unsigned int mantidos = 0;

    LittleFS.remove(arquivoTemporario);

    File temporario = LittleFS.open(
        arquivoTemporario,
        "w"
    );

    if (!temporario) {
        original.close();
        return;
    }

    while (original.available()) {
        String linha = original.readStringUntil('\n');

        linha.trim();

        if (linha.length() == 0) {
            continue;
        }

        lidos++;

        if (lidos > pular) {
            temporario.println(linha);
            mantidos++;
        }
    }

    original.close();
    temporario.close();

    LittleFS.remove(arquivoLogs);

    LittleFS.rename(
        arquivoTemporario,
        arquivoLogs
    );

    registrosNoArquivo = mantidos;

    Serial.println("Registros antigos apagados.");
}

bool haLeituraMeteorologicaValida() {
    return isfinite(temperatura) ||
           isfinite(umidade) ||
           isfinite(pressao);
}

void salvarRegistro() {
    if (!memoriaDisponivel) {
        return;
    }

    if (!haLeituraMeteorologicaValida()) {
        Serial.println(
            "Registro ignorado: sem leituras validas."
        );

        return;
    }

    organizarLogs();

    JsonDocument doc;

    criarJson(doc);

    String json;

    serializeJson(doc, json);

    File arquivo = LittleFS.open(
        arquivoLogs,
        FILE_APPEND
    );

    if (!arquivo) {
        Serial.println(
            "Erro ao abrir arquivo de logs."
        );

        return;
    }

    arquivo.println(json);

    arquivo.close();

    contadorRegistros++;

    registrosNoArquivo++;

    Serial.println(
        "Registro salvo na memoria Flash."
    );
}

void paginaPrincipal() {
    if (!memoriaDisponivel) {
        server.send(
            500,
            "text/plain",
            "LittleFS indisponivel"
        );

        return;
    }

    File arquivo = LittleFS.open(
        "/index.html",
        "r"
    );

    if (!arquivo) {
        server.send(
            404,
            "text/plain",
            "Arquivo index.html nao encontrado"
        );

        return;
    }

    server.streamFile(
        arquivo,
        "text/html; charset=utf-8"
    );

    arquivo.close();
}

void enviarCSS() {
    File arquivo = LittleFS.open(
        "/style.css",
        "r"
    );

    if (!arquivo) {
        server.send(
            404,
            "text/plain",
            "Arquivo CSS nao encontrado"
        );

        return;
    }

    server.streamFile(
        arquivo,
        "text/css"
    );

    arquivo.close();
}

void enviarJavaScript() {
    File arquivo = LittleFS.open(
        "/script.js",
        "r"
    );

    if (!arquivo) {
        server.send(
            404,
            "text/plain",
            "Arquivo JavaScript nao encontrado"
        );

        return;
    }

    server.streamFile(
        arquivo,
        "application/javascript"
    );

    arquivo.close();
}

void enviarDadosJson() {
    JsonDocument doc;

    criarJson(doc);

    doc["registros"] = contadorRegistros;

    enviarJsonSemCache(
        200,
        doc
    );
}

void enviarLogs() {
    if (!garantirMemoriaJson()) {
        return;
    }

    if (!LittleFS.exists(arquivoLogs)) {
        server.send(
            200,
            "application/json",
            "[]"
        );

        return;
    }

    File arquivo = LittleFS.open(
        arquivoLogs,
        "r"
    );

    if (!arquivo) {
        server.send(
            500,
            "application/json",
            "{\"erro\":\"Erro ao abrir logs\"}"
        );

        return;
    }

    server.setContentLength(
        CONTENT_LENGTH_UNKNOWN
    );

    server.sendHeader(
        "Cache-Control",
        "no-store"
    );

    server.send(
        200,
        "application/json",
        ""
    );

    server.sendContent("[");

    String lote = "";

    bool primeiro = true;

    while (arquivo.available()) {
        String linha = arquivo.readStringUntil('\n');

        linha.trim();

        if (linha.length() == 0) {
            continue;
        }

        if (!primeiro) {
            lote += ",";
        }

        lote += linha;

        primeiro = false;

        if (lote.length() > 1000) {
            server.sendContent(lote);
            lote = "";
        }
    }

    arquivo.close();

    lote += "]";

    server.sendContent(lote);

    server.sendContent("");
}

void limparLogs() {
    if (!garantirMemoriaJson()) {
        return;
    }

    if (LittleFS.exists(arquivoLogs)) {
        LittleFS.remove(arquivoLogs);
    }

    registrosNoArquivo = 0;

    contadorRegistros++;

    server.send(
        200,
        "application/json",
        "{\"ok\":true}"
    );
}

void definirHora() {
    if (!horaValida() && server.hasArg("t")) {
        struct timeval tv;

        tv.tv_sec = atol(
            server.arg("t").c_str()
        );

        tv.tv_usec = 0;

        settimeofday(
            &tv,
            NULL
        );
    }

    server.send(
        200,
        "application/json",
        "{\"ok\":true}"
    );
}

const char* estadoSensor(
    bool disponivel,
    uint8_t falhas
) {
    if (!disponivel) {
        return "ausente";
    }

    if (falhas >= limiteFalhas) {
        return "falha";
    }

    return falhas > 0
        ? "instavel"
        : "ok";
}

void enviarStatus() {
    JsonDocument doc;

    doc["uptimeMs"] = millis();

    doc["heapLivre"] = ESP.getFreeHeap();

    doc["heapMinimo"] = ESP.getMinFreeHeap();

    doc["registros"] = registrosNoArquivo;

    doc["flash"]["montada"] = memoriaDisponivel;

    doc["flash"]["total"] =
        memoriaDisponivel
        ? LittleFS.totalBytes()
        : 0;

    doc["flash"]["usado"] =
        memoriaDisponivel
        ? LittleFS.usedBytes()
        : 0;

    doc["sensores"]["htu"] =
        estadoSensor(
            htuDisponivel,
            falhasHtu
        );

    doc["sensores"]["bmp"] =
        estadoSensor(
            bmpDisponivel,
            falhasBmp
        );

    doc["rede"]["modo"] =
        modoAP ? "AP" : "STA";

    doc["rede"]["ip"] =
        (
            modoAP
            ? WiFi.softAPIP()
            : WiFi.localIP()
        ).toString();

    doc["rede"]["quedas"] = quedasWifi;

    if (modoAP) {
        doc["rede"]["clientes"] =
            WiFi.softAPgetStationNum();

    } else if (wifiOnline) {
        doc["rede"]["rssi"] = WiFi.RSSI();
    }

    doc["hora"]["valida"] = horaValida();

    doc["hora"]["epoch"] =
        horaValida()
        ? (uint32_t)time(nullptr)
        : 0;

    enviarJsonSemCache(
        200,
        doc
    );
}

String dataHora(uint32_t epoch) {
    if (epoch == 0) {
        return "";
    }

    time_t t = epoch;

    struct tm info;

    localtime_r(
        &t,
        &info
    );

    char texto[20];

    strftime(
        texto,
        sizeof(texto),
        "%d/%m/%Y %H:%M:%S",
        &info
    );

    return String(texto);
}

String campoCsv(
    JsonDocument& doc,
    const char* chave,
    int casas
) {
    JsonVariant v = doc[chave];

    if (v.isNull()) {
        return "";
    }

    String texto = String(
        v.as<float>(),
        casas
    );

    texto.replace(
        '.',
        ','
    );

    return texto;
}

void baixarCsv() {
    if (!memoriaDisponivel) {
        server.send(
            500,
            "text/plain",
            "Memoria indisponivel"
        );

        return;
    }

    server.setContentLength(
        CONTENT_LENGTH_UNKNOWN
    );

    server.sendHeader(
        "Content-Disposition",
        "attachment; filename=\"logs.csv\""
    );

    server.sendHeader(
        "Cache-Control",
        "no-store"
    );

    server.send(
        200,
        "text/csv; charset=utf-8",
        ""
    );

    server.sendContent(
        "data_hora;epoch;tempo_ms;temperatura_C;umidade_pct;pressao_hPa;luminosidade\r\n"
    );

    File arquivo = LittleFS.open(
        arquivoLogs,
        "r"
    );

    if (arquivo) {
        JsonDocument doc;

        String lote = "";

        while (arquivo.available()) {
            String linha = arquivo.readStringUntil('\n');

            linha.trim();

            if (
                linha.length() == 0 ||
                deserializeJson(doc, linha)
            ) {
                continue;
            }

            uint32_t epoch =
                doc["epoch"].as<uint32_t>();

            lote +=
                dataHora(epoch) + ';' +
                String(epoch) + ';' +
                String(doc["tempoMs"].as<uint32_t>()) + ';' +
                campoCsv(doc, "temperaturaC", 2) + ';' +
                campoCsv(doc, "umidade", 2) + ';' +
                campoCsv(doc, "pressao", 2) + ';' +
                String(doc["luminosidade"].as<int>()) +
                "\r\n";

            if (lote.length() > 1000) {
                server.sendContent(lote);
                lote = "";
            }
        }

        arquivo.close();

        if (lote.length() > 0) {
            server.sendContent(lote);
        }
    }

    server.sendContent("");
}

void sincronizarNtp() {
    ultimaTentativaNtp = millis();

    configTzTime(
        fusoHorario,
        "pool.ntp.org",
        "time.google.com"
    );
}

void supervisionarWiFi() {
    if (modoAP) {
        return;
    }

    unsigned long agora = millis();

    if (WiFi.status() == WL_CONNECTED) {
        if (!wifiOnline) {
            wifiOnline = true;

            Serial.println(
                "Wi-Fi reconectado."
            );
        }

        if (
            !horaValida() &&
            agora - ultimaTentativaNtp >= intervaloNtp
        ) {
            sincronizarNtp();
        }

        return;
    }

    if (wifiOnline) {
        wifiOnline = false;

        quedasWifi++;

        Serial.println(
            "Wi-Fi caiu."
        );
    }

    if (agora - ultimaTentativaWifi >= intervaloWifi) {
        ultimaTentativaWifi = agora;

        WiFi.reconnect();
    }
}

void iniciarModoAp() {
    Serial.println(
        "Falha ao conectar. Criando rede propria."
    );

    modoAP = true;

    WiFi.mode(WIFI_AP);

    WiFi.softAP(
        apSsid,
        apSenha
    );

    Serial.print(
        "Conecte na rede '"
    );

    Serial.print(apSsid);

    Serial.print(
        "' e acesse: http://"
    );

    Serial.println(
        WiFi.softAPIP()
    );
}

void conectarWiFi() {
    WiFi.mode(WIFI_STA);

    WiFi.setAutoReconnect(true);

    WiFi.begin(
        ssid,
        password
    );

    Serial.print(
        "Conectando ao Wi-Fi"
    );

    unsigned long inicio = millis();

    while (
        WiFi.status() != WL_CONNECTED &&
        millis() - inicio < 20000
    ) {
        delay(500);

        Serial.print(".");
    }

    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        WiFi.setSleep(false);

        wifiOnline = true;

        sincronizarNtp();

        Serial.println(
            "Wi-Fi conectado!"
        );

        Serial.print(
            "Acesse o painel: http://"
        );

        Serial.println(
            WiFi.localIP()
        );

    } else {
        iniciarModoAp();
    }
}

void registrarRotasHttp() {
    server.on(
        "/",
        HTTP_GET,
        paginaPrincipal
    );

    server.on(
        "/style.css",
        HTTP_GET,
        enviarCSS
    );

    server.on(
        "/script.js",
        HTTP_GET,
        enviarJavaScript
    );

    server.on(
        "/dados",
        HTTP_GET,
        enviarDadosJson
    );

    server.on(
        "/logs",
        HTTP_GET,
        enviarLogs
    );

    server.on(
        "/logs.csv",
        HTTP_GET,
        baixarCsv
    );

    server.on(
        "/status",
        HTTP_GET,
        enviarStatus
    );

    server.on(
        "/limpar-logs",
        HTTP_POST,
        limparLogs
    );

    server.on(
        "/hora",
        HTTP_POST,
        definirHora
    );
}

void setup() {
    Serial.begin(115200);

    Wire.begin(4, 15);

    analogReadResolution(12);

    setenv(
        "TZ",
        fusoHorario,
        1
    );

    tzset();

    delay(1000);

    memoriaDisponivel = LittleFS.begin(true);

    Serial.println(
        memoriaDisponivel
        ? "LittleFS iniciado!"
        : "Erro ao iniciar LittleFS!"
    );

    if (memoriaDisponivel) {
        registrosNoArquivo = contarRegistros();
    }

    bmpDisponivel = bmp.begin();

    Serial.println(
        bmpDisponivel
        ? "BMP180 encontrado!"
        : "BMP180 nao encontrado!"
    );

    htuDisponivel = htu.begin();

    Serial.println(
        htuDisponivel
        ? "HTU21D encontrado!"
        : "HTU21D nao encontrado!"
    );

    atualizarSensores();

    conectarWiFi();

    registrarRotasHttp();

    server.begin();

    Serial.println(
        "Servidor HTTP iniciado!"
    );

    salvarRegistro();

    ultimaLeitura = millis();

    ultimoRegistro = millis();
}

void loop() {
    server.handleClient();

    unsigned long agora = millis();

    if (agora - ultimaLeitura >= intervaloLeitura) {
        ultimaLeitura = agora;

        atualizarSensores();
    }

    if (agora - ultimoRegistro >= intervaloRegistro) {
        ultimoRegistro = agora;

        salvarRegistro();
    }

    supervisionarWiFi();
}
