#include <Arduino.h>
#include <Adafruit_TinyUSB.h>
#include <FreeRTOS.h>
#include <queue.h>

namespace {

#if defined(CP2112_USB_VID) != defined(CP2112_USB_PID)
#error "Define both CP2112_USB_VID and CP2112_USB_PID, or leave both unset."
#endif

#ifdef CP2112_USB_VID
static_assert(CP2112_USB_VID > 0 && CP2112_USB_VID <= 0xffff, "Invalid USB VID");
static_assert(CP2112_USB_PID >= 0 && CP2112_USB_PID <= 0xffff, "Invalid USB PID");
constexpr uint16_t usbVid = CP2112_USB_VID;
constexpr uint16_t usbPid = CP2112_USB_PID;
#else
// pid.codes reserves these non-unique IDs for private testing only.
// Use an authorized VID/PID before distributing, manufacturing, or selling a device.
constexpr uint16_t usbVid = 0x1209;
#ifdef BRIDGE_SIMULATOR
constexpr uint16_t usbPid = 0x0001;
#else
constexpr uint16_t usbPid = 0x0002;
#endif
#endif
constexpr uint8_t idle = 0, complete = 2, failed = 3;
constexpr uint8_t payloadSize = 63, chunkSize = 61;
constexpr uint16_t maxRead = 512;

// The bridge keeps a CDC port for bootloader access. HID has its own collection.
#ifdef BRIDGE_SIMULATOR
constexpr char product[] = "nice!nano CP2112 Simulator";
constexpr char serial[] = "NN-CP2112-SIM";
#else
constexpr char product[] = "nice!nano CP2112 Bridge";
constexpr char serial[] = "NN-CP2112-BUS";
#endif
constexpr char manufacturer[] = "Custom nRF52840";

#define FIELD(id, count, usage, item) 0x85, id, 0x95, count, 0x09, usage, item, 0x02
const uint8_t descriptor[] = {
    0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01,
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08,
    FIELD(0x01, 1, 1, 0xB1), FIELD(0x02, 4, 1, 0xB1),
    FIELD(0x03, 2, 1, 0xB1), FIELD(0x04, 2, 1, 0xB1),
    FIELD(0x05, 2, 1, 0xB1), FIELD(0x06, 13, 1, 0xB1),
    FIELD(0x20, 1, 1, 0xB1), FIELD(0x21, 9, 1, 0xB1),
    FIELD(0x22, 62, 1, 0xB1), FIELD(0x23, 62, 1, 0xB1), FIELD(0x24, 62, 1, 0xB1),
    FIELD(0x10, 3, 1, 0x91), FIELD(0x11, 20, 1, 0x91),
    FIELD(0x12, 2, 1, 0x91), FIELD(0x13, 63, 1, 0x81),
    FIELD(0x14, 63, 1, 0x91), FIELD(0x15, 1, 1, 0x91),
    FIELD(0x16, 6, 1, 0x81), FIELD(0x17, 1, 1, 0x91), 0xC0,
};
#undef FIELD

struct Report {
  uint8_t id, length;
  uint8_t bytes[payloadSize];
};

struct BusConfig {
  uint32_t clock = 100000;
  uint16_t writeMs = 25, readMs = 25;
  bool automatic = false;
};

Adafruit_USBD_HID hid;
QueueHandle_t requests;
BusConfig config;
Report pending{};
alignas(4) uint8_t rx[maxRead];
uint8_t result = idle, detail = 0;
uint16_t received = 0, consumed = 0, toSend = 0;

BusConfig currentConfig() {
  taskENTER_CRITICAL();
  const BusConfig snapshot = config;
  taskEXIT_CRITICAL();
  return snapshot;
}

uint16_t be16(const uint8_t* p) {
  return (static_cast<uint16_t>(p[0]) << 8) | p[1];
}

void put16(uint8_t* p, uint16_t n) {
  p[0] = n >> 8;
  p[1] = n & 0xff;
}

void clearTransfer() {
  result = idle;
  detail = 0;
  received = consumed = toSend = 0;
}

// Returns a CP2112 error detail or 0x05 after a successful transfer.
uint8_t transact(uint8_t address, const uint8_t* tx, uint8_t txLen,
                 uint16_t rxLen, const BusConfig& settings) {
#ifdef BRIDGE_SIMULATOR
  (void)settings;
  static uint8_t registers[256]{};
  static uint8_t cursor = 0;
  if (address != 0x50) return 0x00;
  if (txLen) cursor = tx[0];
  for (uint8_t i = 1; i < txLen; ++i) registers[cursor++] = tx[i];
  for (uint16_t i = 0; i < rxLen; ++i) rx[i] = registers[cursor++];
  return 0x05;
#else
  constexpr uint32_t sda = 17, scl = 20;
  constexpr uint32_t pinConfig =
      (GPIO_PIN_CNF_INPUT_Connect << GPIO_PIN_CNF_INPUT_Pos) |
      (GPIO_PIN_CNF_DRIVE_S0D1 << GPIO_PIN_CNF_DRIVE_Pos);
  constexpr uint32_t disconnect = 1UL << 31;
  alignas(4) static uint8_t txBuffer[chunkSize];
  auto& bus = *NRF_TWIM0;
  const uint32_t lineMask = (1UL << sda) | (1UL << scl);
  // External pull-ups must provide the idle level. Don't drive a stuck bus.
  NRF_P0->PIN_CNF[sda] = pinConfig;
  NRF_P0->PIN_CNF[scl] = pinConfig;
  if ((NRF_P0->IN & lineMask) != lineMask) return 0x01;
  if (txLen) memcpy(txBuffer, tx, txLen);

  bus.PSEL.SDA = sda;
  bus.PSEL.SCL = scl;
  bus.FREQUENCY = settings.clock == 400000 ? TWIM_FREQUENCY_FREQUENCY_K400
                                          : TWIM_FREQUENCY_FREQUENCY_K100;
  bus.ADDRESS = address;
  bus.TXD.PTR = reinterpret_cast<uintptr_t>(txBuffer);
  bus.TXD.MAXCNT = txLen;
  bus.RXD.PTR = reinterpret_cast<uintptr_t>(rx);
  bus.RXD.MAXCNT = rxLen;
  bus.EVENTS_ERROR = bus.EVENTS_STOPPED = 0;
  bus.ERRORSRC = bus.ERRORSRC;
  bus.SHORTS = rxLen ? TWIM_SHORTS_LASTRX_STOP_Msk : TWIM_SHORTS_LASTTX_STOP_Msk;
  if (txLen && rxLen) bus.SHORTS |= TWIM_SHORTS_LASTTX_STARTRX_Msk;
  bus.ENABLE = TWIM_ENABLE_ENABLE_Enabled;

  const uint32_t start = micros();
  const uint32_t timeout = 1000UL *
      (txLen && rxLen ? max(settings.writeMs, settings.readMs) :
                        (rxLen ? settings.readMs : settings.writeMs));
  if (txLen) bus.TASKS_STARTTX = 1;
  else bus.TASKS_STARTRX = 1;
  while (!bus.EVENTS_STOPPED && !bus.EVENTS_ERROR && micros() - start < timeout) {}
  const uint32_t error = bus.ERRORSRC;
  const bool timedOut = !bus.EVENTS_STOPPED && !bus.EVENTS_ERROR;
  if (!bus.EVENTS_STOPPED) {
    bus.SHORTS = 0;
    bus.TASKS_STOP = 1;
    const uint32_t stopStart = micros();
    while (!bus.EVENTS_STOPPED && micros() - stopStart < 2000) {}
  }
  const bool full = (!txLen || bus.TXD.AMOUNT == txLen) &&
                    (!rxLen || bus.RXD.AMOUNT == rxLen);
  bus.SHORTS = 0;
  bus.ENABLE = TWIM_ENABLE_ENABLE_Disabled;
  bus.PSEL.SDA = bus.PSEL.SCL = disconnect;
  if (error & TWIM_ERRORSRC_ANACK_Msk) return 0x00;
  if (timedOut) return 0x01;
  if (error || !full) return txLen && (error & TWIM_ERRORSRC_DNACK_Msk) ? 0x04 : 0x03;
  return 0x05;
#endif
}

uint16_t stringFeature(uint8_t* buffer, uint16_t length, const char* value) {
  const size_t size = strlen(value);
  if (length < 2 + size * 2) return 0;
  buffer[0] = static_cast<uint8_t>(2 + size * 2);
  buffer[1] = 0x03;
  for (size_t i = 0; i < size; ++i) buffer[2 + i * 2] = value[i];
  return buffer[0];
}

uint16_t getReport(uint8_t id, hid_report_type_t type, uint8_t* out, uint16_t length) {
  if (type != HID_REPORT_TYPE_FEATURE || !length) return 0;
  memset(out, 0, length);
  switch (id) {
    case 0x02: return length >= 4 ? 4 : 0;
    case 0x03: return length >= 2 ? 2 : 0;
    case 0x05:
      if (length < 2) return 0;
      out[0] = 0x0C;
      out[1] = 1;
      return 2;
    case 0x06: {
      if (length < 13) return 0;
      const BusConfig snapshot = currentConfig();
      put16(out, snapshot.clock >> 16);
      put16(out + 2, snapshot.clock & 0xffff);
      out[4] = 0x02;
      out[5] = snapshot.automatic;
      put16(out + 6, snapshot.writeMs);
      put16(out + 8, snapshot.readMs);
      out[10] = 1;
      return 13;
    }
    case 0x20: return 1;
    case 0x21:
      if (length < 9) return 0;
      out[0] = usbVid & 0xff; out[1] = usbVid >> 8;
      out[2] = usbPid & 0xff; out[3] = usbPid >> 8;
      out[4] = 50; out[6] = 1;
      return 9;
    case 0x22: return stringFeature(out, length, manufacturer);
    case 0x23: return stringFeature(out, length, product);
    case 0x24: return stringFeature(out, length, serial);
    default: return 0;
  }
}

void setReport(uint8_t id, hid_report_type_t type, const uint8_t* data, uint16_t size) {
  if (type == HID_REPORT_TYPE_FEATURE) {
    if (id == 0x06 && size >= 13) {
      const uint32_t clock = (static_cast<uint32_t>(be16(data)) << 16) | be16(data + 2);
      // Snapshot settings per transaction. Never interpret zero as unlimited retries.
      taskENTER_CRITICAL();
      if (clock == 100000 || clock == 400000) config.clock = clock;
      config.automatic = data[5] == 1;
      config.writeMs = constrain(be16(data + 6), 1, 1000);
      config.readMs = constrain(be16(data + 8), 1, 1000);
      if (!be16(data + 6)) config.writeMs = 25;
      if (!be16(data + 8)) config.readMs = 25;
      taskEXIT_CRITICAL();
    }
    return;
  }
  if (id == 0 && size) {
    id = *data++;
    --size;
  }
  if (!requests || !id || size > payloadSize) return;
  Report request{};
  request.id = id;
  request.length = size;
  memcpy(request.bytes, data, size);
  xQueueSend(requests, &request, 0);
}

void runTransfer(const Report& request) {
  clearTransfer();
  result = failed;
  detail = 0x04;
  const uint8_t* p = request.bytes;
  if (request.length < 2 || (p[0] & 1)) return;
  const uint8_t address = p[0] >> 1;
  if (address < 0x08 || address > 0x77) return;

  uint8_t txLen = 0;
  uint16_t rxLen = 0;
  const uint8_t* tx = nullptr;
  if (request.id == 0x14) {
    txLen = p[1];
    if (!txLen || txLen > chunkSize || request.length < 2 + txLen) return;
    tx = p + 2;
  } else {
    if (request.length < 3) return;
    rxLen = be16(p + 1);
    if (!rxLen || rxLen > maxRead) return;
    if (request.id == 0x11) {
      if (request.length < 4) return;
      txLen = p[3];
      if (!txLen || txLen > 16 || request.length < 4 + txLen) return;
      tx = p + 4;
    }
  }
  const BusConfig settings = currentConfig();
  detail = transact(address, tx, txLen, rxLen, settings);
  if (detail == 0x05) {
    result = complete;
    received = rxLen;
  }
  if (rxLen && settings.automatic) {
    toSend = received;
    if (result == failed) {
      pending = {};
      pending.id = 0x13;
      pending.length = payloadSize;
      pending.bytes[0] = failed;
    }
  }
}

void handle(const Report& request) {
  switch (request.id) {
    case 0x10:
    case 0x11:
    case 0x14:
      runTransfer(request);
      break;
    case 0x12:
      if (!currentConfig().automatic && request.length >= 2)
        toSend = min<uint16_t>(be16(request.bytes), received - consumed);
      break;
    case 0x15:
      if (request.length == 0 || request.bytes[0] != 1) break;
      pending = {};
      pending.id = 0x16;
      pending.length = 6;
      pending.bytes[0] = result;
      pending.bytes[1] = detail;
      put16(pending.bytes + 4, received);
      result = idle;
      detail = 0;
      break;
    case 0x17:
      if (request.length && request.bytes[0] == 1) clearTransfer();
      break;
  }
}
}  // namespace

void setup() {
  requests = xQueueCreate(8, sizeof(Report));
  if (!requests) return;
  if (!TinyUSBDevice.isInitialized()) TinyUSBDevice.begin(0);
  TinyUSBDevice.setID(usbVid, usbPid);
  TinyUSBDevice.setSerialDescriptor(serial);
  TinyUSBDevice.setManufacturerDescriptor(manufacturer);
  TinyUSBDevice.setProductDescriptor(product);
  hid.enableOutEndpoint(true);
  hid.setPollInterval(2);
  hid.setReportDescriptor(descriptor, sizeof(descriptor));
  hid.setStringDescriptor(product);
  hid.setReportCallback(getReport, setReport);
  hid.begin();
  if (TinyUSBDevice.mounted()) {
    TinyUSBDevice.detach();
    delay(20);
    TinyUSBDevice.attach();
  }
}

void loop() {
#ifdef TINYUSB_NEED_POLLING_TASK
  TinyUSBDevice.task();
#endif
  if (!requests) return;
  if (pending.id) {
    if (hid.ready() && hid.sendReport(pending.id, pending.bytes, pending.length)) pending.id = 0;
    return;
  }
  if (toSend) {
    if (!hid.ready()) return;
    uint8_t out[payloadSize]{};
    const uint8_t size = min<uint16_t>(toSend, chunkSize);
    out[0] = toSend == size ? complete : 1;
    out[1] = size;
    memcpy(out + 2, rx + consumed, size);
    if (hid.sendReport(0x13, out, sizeof(out))) {
      consumed += size;
      toSend -= size;
    }
    return;
  }
  Report request;
  if (xQueueReceive(requests, &request, 0) == pdTRUE) handle(request);
}
