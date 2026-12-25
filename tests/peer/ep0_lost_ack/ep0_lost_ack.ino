/* Copyright (c) 2026 CH32 RISC-V User Group. MIT License (as ArduinoCore-CH32RV):
 * https://github.com/ch32-riscv-ug/ArduinoCore-CH32RV/blob/main/LICENSE
 * Taken from the CH32RV tests for EspUsbDevice's EP0 lost-ACK test; the console is SerialDMSeq here, as the
 * bench's X035 has only its debug lines wired. */
/* A full-speed USB host that leaves chosen ACKs out (CH32X035 with a host half: C8T6, R8T6, G8U6, G8R6).
 *
 * Every packet is put on the wire here, one at a time and polled; USBHost of the core is not used. An IN whose ACK is
 * to be "lost" is sent with the controller's "no response" bit (UH_R_RES), so the device sees a host that took the data
 * and stayed silent. The device under test: VID:PID 1209:0001 with
 *   0xC0 / 0x60  IN   wValue bytes, byte i = i * 37 + 13          0x40 / 0x61  OUT  wLength bytes of the same
 *   0x40 / 0x62  no data                                          0xC0 / 0x63  IN   4 bytes, requests done (LE)
 *   bulk OUT -> bulk IN (what came goes back), 64-byte packets
 *
 * Commands on Serial (115200, one a line); n = how often (1), stops at the first round that fails:
 *   enum                      bus reset and enumeration: ENUM OK <vid:pid> serial <text> in <ep> out <ep> | ENUM FAIL <step>
 *   a <len> <wlen> [n]        the last data packet gets no ACK, then the status OUT
 *   b [n]                     0x62: its status IN gets no ACK, at once the SETUP of 0x63
 *   c <len> <wlen> <k> [n]    packet k (0..) gets no ACK; the same packet is asked for again, acknowledged, thrown away
 *   d <len> <wlen> [n]        the last packet counts as not received: no ACK, asked for again, taken, then the status OUT
 *   o <len> [n]               0x61 with len bytes, nothing lost
 *   check                     0x63 and both bulk round trips alone
 *   bit <mask>                which bit(s) of HOST_RX_CTRL keep the ACK back (4)
 *
 * A line for each round, e.g.
 *   A 1/100 FAIL noack=1 repeat=0 setup=ACK pids=D1,D0 bytes=128 data=ok status=NAK naks=0/8123 us=1000012 | count=? b64=TIMEOUT b200=TIMEOUT
 * noack   INs that brought data and got no ACK (what was really left out)
 * repeat  how often the device then sent the same DATA PID with the same bytes again: it did not see an ACK. In A and B
 *         nothing is asked for again, so it is always 0 there; run d once to see that the ACK is really missing
 * pids    the DATA PIDs in the order they came, ! = no ACK sent
 * status  ACK, NAK (still after 1 s), STALL, NONE (no answer three times), D0 / D1
 * naks    data stage / status stage
 * us      from the first token of the status stage to its end
 * count   by how much 0x63 went up over the round, itself included; the expected number behind it when it differs */
#include <Arduino.h>
#include <SerialDMSeq.h>
#include "internal/ch32rv_clock.h"
#include "internal/ch32rv_registers.h"

struct Round;                                      /* before the prototypes the IDE writes */

#if !defined(CH32RV_SERIES_CH32X035)
#error CH32X035 only: the registers are this part's
#endif

#define R8(off)  (*(volatile uint8_t *)(0x40023400u + (off)))
#define R16(off) (*(volatile uint16_t *)(0x40023400u + (off)))
#define BASE_CTRL    R8(0x00)
#define HOST_CTRL    R8(0x01)
#define INT_EN       R8(0x02)
#define DEV_ADDR     R8(0x03)
#define MIS_ST       R8(0x05)
#define INT_FG       R8(0x06)
#define INT_ST       R8(0x07)
#define RX_LEN       R16(0x08)
#define HOST_EP_MOD  R8(0x0D)
#define RX_DMA       R16(0x18)
#define TX_DMA       R16(0x1C)
#define HOST_SETUP   R8(0x26)
#define HOST_EP_PID  R8(0x28)
#define HOST_RX_CTRL R8(0x2A)
#define HOST_TX_LEN  R8(0x2C)
#define HOST_TX_CTRL R8(0x2E)

enum : uint8_t { PID_OUT = 0x1, PID_IN = 0x9, PID_SETUP = 0xD, ACK = 0x2, NAK = 0xA, STALL = 0xE, D0 = 0x3, D1 = 0xB, NONE = 0 };

static uint8_t rx[64] __attribute__((aligned(4)));
static uint8_t tx[64] __attribute__((aligned(4)));
static uint8_t address, epIn, epOut;
static bool configured, togIn, togOut;
static uint8_t noResponse = 0x04;                  /* UH_R_RES: the bit of HOST_RX_CTRL that keeps the ACK back */

static const char *name(uint8_t r)
{
    switch (r) {
    case ACK: return "ACK";
    case NAK: return "NAK";
    case STALL: return "STALL";
    case D0: return "D0";
    case D1: return "D1";
    case NONE: return "NONE";
    }
    return "?";
}

/* One transaction. IN: the DATA PID that came (rx, RX_LEN), NAK, STALL or NONE; OUT / SETUP: the handshake. */
static uint8_t packet(uint8_t pid, uint8_t ep, bool toggle, uint8_t length = 0, bool noAck = false)
{
    while (MIS_ST & 0x80) {}                       /* a SOF is about to go out */
    DEV_ADDR = address;
    if (pid == PID_IN) {
        HOST_RX_CTRL = (uint8_t)((toggle ? 0x80 : 0) | (noAck ? noResponse : 0));
    } else {
        HOST_TX_LEN = length;
        HOST_TX_CTRL = toggle ? 0x40 : 0;
    }
    HOST_EP_PID = (uint8_t)(pid << 4 | (ep & 0x0F));
    INT_FG = 0x02;                                 /* clearing the flag starts it */
    const uint32_t t0 = micros();
    while (!(INT_FG & 0x02) && micros() - t0 < 1000u) {}
    HOST_EP_PID = 0;
    return (INT_FG & 0x02) ? (uint8_t)(INT_ST & 0x0F) : (uint8_t)NONE;
}

/* The same until something else than a NAK comes, for up to ms; no answer: three tries, as a host's controller does. */
static uint8_t settle(uint8_t pid, uint8_t ep, bool toggle, uint8_t length, bool noAck, uint32_t ms, uint32_t &naks)
{
    const uint32_t t0 = millis();
    uint8_t silent = 0;
    for (;;) {
        const uint8_t r = packet(pid, ep, toggle, length, noAck);
        if (r == NONE) {
            if (++silent == 3) return NONE;
            continue;
        }
        if (r != NAK) return r;
        naks++;
        silent = 0;
        if (millis() - t0 >= ms) return NAK;
    }
}

struct Round {
    uint8_t setup = NONE, status = NONE;
    uint32_t noack = 0, repeat = 0, dataNaks = 0, statusNaks = 0, us = 0, bytes = 0;
    bool data = true;
    char pids[80] = "";
    void add(uint8_t pid, bool acked)
    {
        const size_t n = strlen(pids);
        if (n < sizeof pids - 5) snprintf(pids + n, sizeof pids - n, "%s%s%s", n ? "," : "", name(pid), acked ? "" : "!");
    }
};

static uint8_t sendSetup(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint16_t length)
{
    const uint8_t s[8] = {type, request, (uint8_t)value, (uint8_t)(value >> 8), (uint8_t)index, (uint8_t)(index >> 8),
                          (uint8_t)length, (uint8_t)(length >> 8)};
    uint8_t r = NONE;
    for (int i = 0; i < 3 && r != ACK; i++) {
        memcpy(tx, s, 8);
        r = packet(PID_SETUP, 0, false, 8);
    }
    return r;
}

static uint8_t pattern(uint32_t i) { return (uint8_t)(i * 37u + 13u); }

/* A control read. How = 'n' as usual, 'a' / 'c' / 'd' as the commands; k: the packet concerned. */
static bool readControl(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint16_t length, uint8_t *to,
                        Round &o, char how = 'n', uint32_t k = 0)
{
    o.setup = sendSetup(type, request, value, index, length);
    if (o.setup != ACK) return false;
    bool toggle = true;
    static uint8_t first[64];
    for (uint32_t p = 0;; p++) {
        const bool lose = how != 'n' && p == k;
        uint8_t r = settle(PID_IN, 0, toggle, 0, lose, 1000, o.dataNaks);
        if (r != D0 && r != D1) { o.add(r, true); o.data = false; return false; }
        uint32_t n = RX_LEN;
        o.add(r, !lose);
        if (r != (toggle ? D1 : D0)) o.data = false;
        if (lose) {
            o.noack++;
            if (how != 'a') {                      /* the same packet once more, this time with its ACK */
                memcpy(first, rx, sizeof first);
                const uint8_t again = settle(PID_IN, 0, how == 'c' ? !toggle : toggle, 0, false, 1000, o.dataNaks);
                const uint32_t m = RX_LEN;
                o.add(again, true);
                if (again != r || m != n || memcmp(first, rx, n < 64 ? n : 64)) {
                    o.data = false;
                    return false;
                }
                o.repeat++;
            }
        }
        for (uint32_t i = 0; i < n && o.bytes + i < length; i++) {
            if (to) to[o.bytes + i] = rx[i];
            else if (rx[i] != pattern(o.bytes + i)) o.data = false;
        }
        o.bytes += n;
        toggle = !toggle;
        if (n < 64 || o.bytes >= length) break;
    }
    const uint32_t t0 = micros();
    o.status = settle(PID_OUT, 0, true, 0, false, 1000, o.statusNaks);
    o.us = micros() - t0;
    return o.status == ACK && o.data;
}

static bool writeControl(uint8_t type, uint8_t request, uint16_t value, uint16_t index, uint16_t length, Round &o, bool loseStatus = false)
{
    o.setup = sendSetup(type, request, value, index, length);
    if (o.setup != ACK) return false;
    bool toggle = true;
    for (uint32_t at = 0; at < length;) {
        const uint32_t n = length - at < 64 ? length - at : 64;
        for (uint32_t i = 0; i < n; i++) tx[i] = pattern(at + i);
        const uint8_t r = settle(PID_OUT, 0, toggle, (uint8_t)n, false, 1000, o.dataNaks);
        if (r != ACK) { o.add(r, true); o.data = false; return false; }
        at += n;
        o.bytes = at;
        toggle = !toggle;
    }
    const uint32_t t0 = micros();
    const uint8_t r = settle(PID_IN, 0, true, 0, loseStatus, 1000, o.statusNaks);
    o.us = micros() - t0;
    const uint32_t n = RX_LEN;
    o.status = r;
    if (r == D0 || r == D1) o.add(r, !loseStatus);
    if (loseStatus && (r == D0 || r == D1)) o.noack++;
    return r == D1 && n == 0;
}

static bool count(uint32_t &v)
{
    Round o;
    uint8_t b[4] = {};
    const bool ok = readControl(0xC0, 0x63, 0, 0, 4, b, o) && o.bytes == 4;
    v = b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    return ok;
}

/* n bytes out on the bulk pipe and back: "ok", or where it stopped. */
static const char *bulk(uint32_t n)
{
    static uint32_t seed;
    seed += 91;
    uint32_t naks = 0, got = 0, sent = 0;
    bool same = true;
    static char why[24];
    /* the device may send back packet by packet, so take what comes while sending */
    const uint32_t t0 = millis();
    while (got < n) {
        if (sent < n) {
            const uint32_t m = n - sent < 64 ? n - sent : 64;
            for (uint32_t i = 0; i < m; i++) tx[i] = (uint8_t)(seed + sent + i);
            const uint8_t r = settle(PID_OUT, epOut, togOut, (uint8_t)m, false, 0, naks);
            if (r == ACK) { sent += m; togOut = !togOut; }
            else if (r != NAK) { snprintf(why, sizeof why, "OUT-%s", name(r)); return why; }
        }
        const uint8_t r = settle(PID_IN, epIn, togIn, 0, false, 0, naks);
        if (r == D0 || r == D1) {
            const uint32_t m = RX_LEN;
            if (r == (togIn ? D1 : D0)) {          /* else a repeat: acknowledged, not counted */
                togIn = !togIn;
                for (uint32_t i = 0; i < m; i++) same = same && rx[i] == (uint8_t)(seed + got + i);
                got += m;
            }
        } else if (r != NAK) { snprintf(why, sizeof why, "IN-%s", name(r)); return why; }
        if (millis() - t0 > 1000) { snprintf(why, sizeof why, "TIMEOUT(%lu/%lu)", (unsigned long)sent, (unsigned long)got); return why; }
    }
    return got == n && same ? "ok" : "WRONG";
}

/* The end of a round: what the device counted, both round trips, and the line. */
static bool finishRound(char what, uint32_t i, uint32_t n, bool ok, const Round &o, uint32_t before, uint32_t expected)
{
    uint32_t now = 0;
    const bool c = count(now);
    char b1[24], b2[24];
    snprintf(b1, sizeof b1, "%s", bulk(64));
    snprintf(b2, sizeof b2, "%s", bulk(200));
    const bool all = ok && c && now - before == expected && !strcmp(b1, "ok") && !strcmp(b2, "ok");
    SerialDMSeq.printf("%c %lu/%lu %s noack=%lu repeat=%lu setup=%s pids=%s bytes=%lu data=%s status=%s naks=%lu/%lu us=%lu | ", what,
                  (unsigned long)i, (unsigned long)n, all ? "PASS" : "FAIL", (unsigned long)o.noack, (unsigned long)o.repeat,
                  name(o.setup), o.pids[0] ? o.pids : "-", (unsigned long)o.bytes, o.data ? "ok" : "WRONG", name(o.status),
                  (unsigned long)o.dataNaks, (unsigned long)o.statusNaks, (unsigned long)o.us);
    if (!c) SerialDMSeq.print("count=?");
    else if (now - before == expected) SerialDMSeq.printf("count=+%lu", (unsigned long)expected);
    else SerialDMSeq.printf("count=+%lu(expected +%lu)", (unsigned long)(now - before), (unsigned long)expected);
    SerialDMSeq.printf(" b64=%s b200=%s\r\n", b1, b2);
    return all;
}

static bool failed(const char *step, const Round &o)
{
    SerialDMSeq.printf("ENUM FAIL %s setup=%s pids=%s status=%s\r\n", step, name(o.setup), o.pids[0] ? o.pids : "-", name(o.status));
    return false;
}

static bool enumerate()
{
    configured = false;
    address = 0;
    HOST_SETUP = 0;
    HOST_CTRL = 0;
    const uint32_t t0 = millis();
    while (!(MIS_ST & 0x01)) {
        if (millis() - t0 > 3000) { SerialDMSeq.println("ENUM FAIL no device attached"); return false; }
    }
    delay(100);
    HOST_CTRL = 0x02;                              /* bus reset */
    delay(15);
    HOST_CTRL = 0;
    delayMicroseconds(50);
    if (MIS_ST & 0x02) { SerialDMSeq.println("ENUM FAIL a low-speed device"); return false; }
    HOST_CTRL = 0x01;                              /* port on, full speed */
    HOST_SETUP = 0x40;                             /* SOFs */
    INT_FG = 0xFF;
    delay(30);
    static uint8_t b[256];
    { Round o; if (!readControl(0x80, 6, 0x0100, 0, 8, b, o)) return failed("device descriptor (8)", o); }
    { Round o; if (!writeControl(0x00, 5, 5, 0, 0, o)) return failed("SET_ADDRESS", o); }
    delay(5);
    address = 5;
    { Round o; if (!readControl(0x80, 6, 0x0100, 0, 18, b, o)) return failed("device descriptor", o); }
    const uint16_t vid = (uint16_t)(b[8] | b[9] << 8), pid = (uint16_t)(b[10] | b[11] << 8);
    char serial[40] = "-";
    const uint8_t iSerial = b[16];
    if (iSerial) {
        Round o;
        if (!readControl(0x80, 6, (uint16_t)(0x0300 | iSerial), 0x0409, 255, b, o)) return failed("serial number", o);
        size_t n = 0;
        for (uint32_t i = 2; i + 1 < o.bytes && n < sizeof serial - 1; i += 2) serial[n++] = (char)b[i];
        serial[n] = 0;
    }
    { Round o; if (!readControl(0x80, 6, 0x0200, 0, 9, b, o)) return failed("configuration (9)", o); }
    uint16_t total = (uint16_t)(b[2] | b[3] << 8);
    if (total > sizeof b) total = sizeof b;
    const uint8_t value = b[5];
    uint32_t got;
    { Round o; if (!readControl(0x80, 6, 0x0200, 0, total, b, o)) return failed("configuration", o); got = o.bytes; }
    epIn = epOut = 0;
    bool vendor = false;
    for (uint32_t i = 0; i + 1 < got && b[i]; i += b[i]) {
        if (b[i + 1] == 4) vendor = b[i + 5] == 0xFF;
        else if (b[i + 1] == 5 && vendor && (b[i + 3] & 3) == 2) {
            if (b[i + 2] & 0x80) epIn = b[i + 2]; else epOut = b[i + 2];
        }
    }
    { Round o; if (!writeControl(0x00, 9, value, 0, 0, o)) return failed("SET_CONFIGURATION", o); }
    togIn = togOut = false;
    if (!epIn || !epOut) { SerialDMSeq.println("ENUM FAIL no vendor bulk pair"); return false; }
    configured = true;
    SerialDMSeq.printf("ENUM OK %04x:%04x serial %s in %02x out %02x\r\n", vid, pid, serial, epIn, epOut);
    return true;
}

static void command(char *s)
{
    uint32_t v[4] = {};
    int given = 0;
    for (char *p = strchr(s, ' '); p && given < 4;) {
        char *e;
        v[given] = strtoul(p, &e, 0);
        if (e == p) break;
        given++;
        p = e;
    }
    const char c = s[0];
    if (!strcmp(s, "enum")) { enumerate(); return; }
    if (!strncmp(s, "bit ", 4)) { noResponse = (uint8_t)v[0]; SerialDMSeq.printf("BIT %02x\r\n", noResponse); return; }
    if (!configured) { SerialDMSeq.println("ERROR enum first"); return; }
    if (!strcmp(s, "check")) { uint32_t b = 0; const bool ok = count(b); Round o; o.setup = o.status = ACK; finishRound('K', 1, 1, ok, o, b, 1); return; }
    if (s[1] != 0 && s[1] != ' ') { SerialDMSeq.println("ERROR command"); return; }
    const int at = c == 'c' ? 3 : c == 'b' ? 0 : c == 'o' ? 1 : 2;   /* where n is */
    const uint32_t n = given > at && v[at] ? v[at] : 1;
    if (!strchr("abcdo", c) || given < at) { SerialDMSeq.println("ERROR command"); return; }
    const uint32_t len = v[0], wlen = v[1];
    /* the packets of the data stage: a last one shorter than 64 (or empty) when the device has less than was asked for */
    const uint32_t real = len < wlen ? len : wlen;
    const uint32_t packets = real < wlen ? real / 64 + 1 : (real + 63) / 64;
    if (strchr("acd", c) && (!wlen || !packets || (c == 'c' && v[2] >= packets))) { SerialDMSeq.println("ERROR arguments"); return; }
    uint32_t passed = 0, i = 0;
    while (i < n) {
        i++;
        uint32_t before = 0;
        Round o;
        if (!count(before)) { SerialDMSeq.printf("%c %lu/%lu FAIL before the round: 0x63 not answered\r\n", c - 32, (unsigned long)i, (unsigned long)n); break; }
        bool ok;
        if (c == 'b') ok = writeControl(0x40, 0x62, 0, 0, 0, o, true);   /* finishRound() asks for 0x63 at once */
        else if (c == 'o') ok = writeControl(0x40, 0x61, 0, 0, (uint16_t)len, o);
        else ok = readControl(0xC0, 0x60, (uint16_t)len, 0, (uint16_t)wlen, nullptr, o, c, c == 'c' ? v[2] : packets - 1) && o.bytes == real;
        /* 0x63 counts the requests done before it: its predecessor and this round's */
        if (!finishRound((char)(c - 32), i, n, ok && (c == 'o' || o.noack == 1), o, before, 2)) break;
        passed++;
    }
    SerialDMSeq.printf("%c END passed=%lu of %lu\r\n", c - 32, (unsigned long)passed, (unsigned long)n);
}

void setup()
{
    SerialDMSeq.begin(115200);
    ch32rv_clock_enable(AFIO);
    ch32rv_clock_enable(USBFS);
    pinMode(PC16, INPUT_PULLDOWN);
    pinMode(PC17, INPUT_PULLDOWN);
    CH32RV_AFIO_CTLR = (CH32RV_AFIO_CTLR & ~0x0Fu) | 0x40u | 0x80u;   /* no pull-up, PHY on 3.3 V, pads to the PHY */
    BASE_CTRL = 0x06;                              /* reset the SIE */
    delay(1);
    BASE_CTRL = 0x80;                              /* host */
    HOST_CTRL = 0;
    DEV_ADDR = 0;
    HOST_EP_MOD = 0x48;                            /* RX and TX on */
    RX_DMA = (uint16_t)(uintptr_t)rx;
    TX_DMA = (uint16_t)(uintptr_t)tx;
    INT_EN = 0;                                    /* polled */
    BASE_CTRL = 0x80 | 0x08 | 0x01;                /* host, hold the bus while the flag is up, DMA */
    INT_FG = 0xFF;
    SerialDMSeq.printf("ACKLOST host %s ready\r\n", (BASE_CTRL & 0x80) ? "mode" : "MODE MISSING ON THIS PART");
}

void loop()
{
    static char line[64];
    static uint8_t used;
    while (SerialDMSeq.available()) {
        const int c = SerialDMSeq.read();
        if (c == '\n' || c == '\r') {
            line[used] = 0;
            if (used) command(line);
            used = 0;
        } else if (used < sizeof line - 1) {
            line[used++] = (char)c;
        }
    }
}
