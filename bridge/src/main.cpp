// Trefoil Bridge: carries the Rad Pro line protocol over Bluetooth LE (Nordic UART service).
//
// Requests go to the counter over SPI (Rad Pro built with BLE_BRIDGE), with the
// C3 as master. Built with -DSIMULATE they are answered by a SIMULATED counter
// instead; its device id says so, to keep fake readings recognisable.
// Only GET requests are accepted: anyone in radio range can connect.
//
// The bridge can be updated over Bluetooth (a second service), but only in the
// first few minutes after it powers up, which takes someone holding the counter.

#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <SPI.h>
#include <Update.h>
#include <driver/gpio.h>
#include <functional>

#define NUS_SERVICE "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define NUS_RX "6e400002-b5a3-f393-e0a9-e50e24dcca9e" // client writes
#define NUS_TX "6e400003-b5a3-f393-e0a9-e50e24dcca9e" // client is notified

#define BRIDGE_VERSION "1.1"

// Update service. Control: write "BEGIN <bytes>" or "END", read or be notified
// of the answer. Data: the firmware image, in order.
#define OTA_SERVICE "7d0a0001-6c1f-4b7e-9a3e-5f2b8c4d1e90"
#define OTA_CONTROL "7d0a0002-6c1f-4b7e-9a3e-5f2b8c4d1e90"
#define OTA_DATA "7d0a0003-6c1f-4b7e-9a3e-5f2b8c4d1e90"

static const uint32_t OTA_WINDOW = 5 * 60 * 1000; // ms after power-up

static const int LED_PIN = 8; // on-board LED, lit when low

// SPI to the counter's flash pads (its CS pad stays unconnected)
static const int SCK_PIN = 4, MISO_PIN = 5, MOSI_PIN = 6;
static const uint32_t SPI_CLOCK = 100000;

// receives a reply in pieces
typedef std::function<void(const char *, size_t)> Sink;

static BLECharacteristic *tx;
static QueueHandle_t rxQueue; // characters written over BLE
static volatile bool connected = false;
static volatile uint16_t connId = 0;
static BLEServer *server;
static BLECharacteristic *otaControl;
static volatile uint32_t restartAt = 0;

static void answer(const String &text)
{
    otaControl->setValue(text.c_str());
    otaControl->notify();
}

class OtaControlEvents : public BLECharacteristicCallbacks
{
    void onRead(BLECharacteristic *c) override
    {
        // version, and seconds left in which an update may start
        uint32_t left = millis() < OTA_WINDOW ? (OTA_WINDOW - millis()) / 1000 : 0;
        c->setValue(("OK " BRIDGE_VERSION " " + String(left)).c_str());
    }
    void onWrite(BLECharacteristic *c) override
    {
        String command = c->getValue().c_str();
        if (command.startsWith("BEGIN "))
        {
            Update.abort();
            if (millis() >= OTA_WINDOW)
                answer("ERROR closed: switch the counter off and on, then try again");
            else if (Update.begin(command.substring(6).toInt()))
                answer("OK");
            else
                answer(String("ERROR ") + Update.errorString());
        }
        else if (command == "END")
        {
            // fails unless every byte arrived and the image checks out
            if (Update.end())
            {
                answer("OK");
                restartAt = millis() + 500;
            }
            else
            {
                answer(String("ERROR ") + Update.errorString());
                Update.abort();
            }
        }
    }
};

class OtaDataEvents : public BLECharacteristicCallbacks
{
    void onWrite(BLECharacteristic *c) override
    {
        std::string data = c->getValue();
        if (Update.isRunning())
            Update.write((uint8_t *)data.data(), data.size());
    }
};

class ServerEvents : public BLEServerCallbacks
{
    void onConnect(BLEServer *, esp_ble_gatts_cb_param_t *param) override
    {
        connId = param->connect.conn_id;
        connected = true;
    }
    void onDisconnect(BLEServer *s) override
    {
        connected = false;
        if (!restartAt)
            Update.abort();
        xQueueReset(rxQueue);
        s->startAdvertising();
    }
};

class RxEvents : public BLECharacteristicCallbacks
{
    void onWrite(BLECharacteristic *c) override
    {
        for (char ch : c->getValue())
            xQueueSend(rxQueue, &ch, 0);
    }
};

#if defined(SIMULATE)

// ---- simulated counter ----

static const float SENSITIVITY = 108.345F;

static uint32_t pulseCount = 0;
static uint32_t rateWindow[20]; // pulses of the last 20 seconds
static uint32_t seconds = 0;

static void tickCounter()
{
    static uint32_t last = 0;
    if (millis() - last < 1000)
        return;
    last += 1000;

    // about 25 cpm, Poisson distributed
    const float limit = expf(-25.0F / 60.0F);
    uint32_t pulses = 0;
    for (float p = 1.0F; (p *= (esp_random() / 4294967296.0F)) > limit;)
        pulses++;

    pulseCount += pulses;
    rateWindow[seconds++ % 20] = pulses;
}

static String simulate(const String &request)
{
    if (request == "GET deviceId")
        return "OK Trefoil Bridge;SIMULATED data;0";
    if (request == "GET tubeType")
        return "OK M4011";
    if (request == "GET tubeSensitivity")
        return "OK " + String(SENSITIVITY, 3);
    if (request == "GET tubeDeadTimeCompensation")
        return "OK 0.0000000";
    if (request == "GET deviceBatteryVoltage")
        return "OK 4.000";
    if (request == "GET tubePulseCount")
        return "OK " + String(pulseCount);
    if (request == "GET tubeRate")
    {
        uint32_t n = 0, w = min(seconds, (uint32_t)20);
        for (uint32_t i = 0; i < w; i++)
            n += rateWindow[i];
        return "OK " + String(w ? 60.0F * n / w : 0.0F, 3);
    }
    if (request == "GET datalog")
    {
        // two made-up sessions of 90 one-minute records
        String s = "OK time,tubePulseCount";
        uint32_t t = 1798000000, count = 0;
        for (int session = 0; session < 2; session++, t += 7200)
        {
            s += ';';
            for (int i = 0; i < 90; i++, t += 60, count += 20 + i % 11)
                s += ";" + String(t) + "," + String(count);
        }
        return s;
    }
    return "ERROR";
}

static void startCounter() {}

static void askCounter(const String &request, const Sink &sink)
{
    String reply = simulate(request) + "\r\n";
    sink(reply.c_str(), reply.length());
}

#else

// ---- counter on SPI ----

static void tickCounter() {}

static void startCounter()
{
    SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, -1);
    gpio_pulldown_en((gpio_num_t)MISO_PIN); // reads as silence with no counter
}

static void sendError(const Sink &sink)
{
    sink("ERROR\r\n", 7);
    delay(200); // quiet bus, so the counter realigns
}

// Sends the request, then clocks zeros until the reply's line ending. The reply
// is passed on as it arrives, so a long data log needs no buffer.
static void askCounter(const String &request, const Sink &sink)
{
    static uint32_t lastExchange;
    while (millis() - lastExchange < 20)
        delay(1);

    SPI.beginTransaction(SPISettings(SPI_CLOCK, MSBFIRST, SPI_MODE0));

    for (size_t i = 0; i < request.length(); i++)
        SPI.transfer(request[i]);
    SPI.transfer('\r');

    char chunk[64];
    size_t length = 0;
    uint32_t heard = millis();
    bool complete = false, any = false;

    while (!complete && (millis() - heard < 1000))
    {
        for (int i = 0; i < 16 && !complete; i++)
        {
            char c = SPI.transfer(0);
            if (c == '\0' || c == (char)0xff)
                continue;

            heard = millis();
            chunk[length++] = c;
            complete = (c == '\n');
            any = true;

            if (complete || length == sizeof(chunk))
            {
                sink(chunk, length);
                length = 0;
            }
        }

        delay(1); // leave the counter time for the next data log records
    }

    SPI.endTransaction();
    lastExchange = millis();

    if (!complete)
    {
        if (any)
            sink(chunk, length); // cut off: the ERROR line below ends it
        sendError(sink);
    }
}

#endif

// ---- transport ----

static uint8_t packet[180];
static size_t packetLength = 0;

static void flushBle()
{
    if (connected && packetLength)
    {
        tx->setValue(packet, packetLength);
        tx->notify();
        delay(12); // do not outrun the radio
    }
    packetLength = 0;
}

static void sendBle(const char *data, size_t length)
{
    size_t size = server->getPeerMTU(connId);
    size = size > 23 ? min(size - 3, sizeof(packet)) : 20;

    for (size_t i = 0; i < length; i++)
    {
        packet[packetLength++] = data[i];
        if (packetLength >= size)
            flushBle();
    }
}

static void handle(const String &request, const Sink &sink)
{
    if (request.startsWith("GET "))
        askCounter(request, sink);
    else
        sink("ERROR\r\n", 7);
}

// Collects characters into a line; returns true when a request is complete
static bool collect(String &line, char c)
{
    if (c == '\r' || c == '\n')
        return line.length() > 0;
    if (line.length() < 64)
        line += c;
    return false;
}

void setup()
{
    Serial.begin(115200);
    pinMode(LED_PIN, OUTPUT);
    rxQueue = xQueueCreate(256, 1);

    startCounter();

    setCpuFrequencyMhz(80); // it runs from the counter's 3 V rail: keep the current low
    BLEDevice::init("Trefoil Bridge");
    BLEDevice::setPower(ESP_PWR_LVL_N0); // 0 dBm is plenty for a few metres
    BLEDevice::setMTU(517); // large writes keep an update short
    server = BLEDevice::createServer();
    server->setCallbacks(new ServerEvents());

    BLEService *service = server->createService(NUS_SERVICE);
    tx = service->createCharacteristic(NUS_TX, BLECharacteristic::PROPERTY_NOTIFY);
    tx->addDescriptor(new BLE2902());
    service->createCharacteristic(NUS_RX, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR)
        ->setCallbacks(new RxEvents());
    service->start();

    BLEService *ota = server->createService(OTA_SERVICE);
    otaControl = ota->createCharacteristic(OTA_CONTROL, BLECharacteristic::PROPERTY_READ |
                                                            BLECharacteristic::PROPERTY_WRITE |
                                                            BLECharacteristic::PROPERTY_NOTIFY);
    otaControl->addDescriptor(new BLE2902());
    otaControl->setCallbacks(new OtaControlEvents());
    ota->createCharacteristic(OTA_DATA, BLECharacteristic::PROPERTY_WRITE)->setCallbacks(new OtaDataEvents());
    ota->start();

    BLEAdvertising *advertising = BLEDevice::getAdvertising();
    advertising->addServiceUUID(NUS_SERVICE);
    advertising->setScanResponse(true);
    advertising->start();
}

void loop()
{
    static String bleLine, usbLine;
    char c;

    if (restartAt && (int32_t)(millis() - restartAt) >= 0)
        ESP.restart();

    tickCounter();
    if (!connected)
        bleLine = ""; // drop a half-received request

    while (xQueueReceive(rxQueue, &c, 0))
        if (collect(bleLine, c))
        {
            handle(bleLine, sendBle);
            flushBle();
            bleLine = "";
        }

    // the same requests work over USB, for testing without a radio
    while (Serial.available())
        if (collect(usbLine, Serial.read()))
        {
            handle(usbLine, [](const char *d, size_t n) { Serial.write((const uint8_t *)d, n); });
            usbLine = "";
        }

    // LED: steady while connected, short blink while advertising
    digitalWrite(LED_PIN, connected || millis() % 2000 < 50 ? LOW : HIGH);
    delay(5);
}
