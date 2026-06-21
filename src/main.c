/*
 * main.c  -  vanAMIS BBS: FujiNet TCP listener skeleton
 *
 * Listens on TCP port 6502 via FujiNet N: device.
 * On each incoming connection:
 *   1. Sends a welcome banner.
 *   2. Fetches current date/time from FujiNet's internal clock.
 *   3. Sends date/time to the caller.
 *   4. Closes and waits for the next caller.
 *
 * Build:  cl65 -t atari -O -o bbslisten.xex main.c ciosio.s
 *
 * Tested on: Atari 800 (48K), Altirra emulator, FujiNet R1
 * Compiler : CC65  https://github.com/cc65/cc65
 * FujiNet  : https://github.com/FujiNetWIFI
 */

#include <stdio.h>
#include <string.h>
#include <atari.h>
#include <peekpoke.h>
#include "ciosio.h"

/* ============================================================
 * CIO (Central I/O) definitions
 * ============================================================ */

#define NET_CH      1               /* IOCB channel 1 for network   */
#define NET_OFF     (NET_CH << 4)   /* byte offset = channel * 16   */
#define NET_BASE    (0x0340u + NET_OFF) /* absolute IOCB address    */

/* IOCB field offsets (from IOCB base address) */
#define IC_CMD      2   /* command byte                     */
#define IC_BALO     4   /* buffer/name address, low byte    */
#define IC_BAHI     5   /* buffer/name address, high byte   */
#define IC_BLLO     8   /* buffer length, low byte          */
#define IC_BLHI     9   /* buffer length, high byte         */
#define IC_AX1     10   /* AUX1 (open mode, etc.)           */
#define IC_AX2     11   /* AUX2                             */

/* CIO command codes */
#define CIO_OPEN    3
#define CIO_CLOSE  12
#define CIO_PUT    11   /* write buffer                     */
#define CIO_GET     7   /* read buffer                      */

/* CIO AUX1 open modes */
#define MODE_READ   4
#define MODE_WRITE  8
#define MODE_RW    12   /* read + write (used for TCP)      */

/* CIO status: bit 7 set means error */
#define CIO_ERR(s)  ((s) & 0x80u)

/* ============================================================
 * SIO (Serial I/O) DCB  — lives at Atari OS page $03xx
 * ============================================================ */

#define DDEVIC  0x0300u  /* device ID                         */
#define DUNIT   0x0301u  /* unit number                       */
#define DCOMND  0x0302u  /* command byte                      */
#define DSTATS  0x0303u  /* direction: $40=read, $80=write    */
#define DBUFLO  0x0304u  /* data buffer address, low          */
#define DBUFHI  0x0305u  /* data buffer address, high         */
#define DTIMLO  0x0306u  /* timeout in 64-vblank units        */
#define DBYTLO  0x0308u  /* byte count, low                   */
#define DBYTHI  0x0309u  /* byte count, high                  */
#define DAUX1   0x030Au  /* auxiliary byte 1                  */
#define DAUX2   0x030Bu  /* auxiliary byte 2                  */

/* ============================================================
 * FujiNet SIO constants
 *
 * FujiNet appears on the SIO bus as device $70.
 * The GET_DATETIME command ($E7) retrieves the RTC value
 * from the FujiNet hardware.
 *
 * NOTE: Command byte and response layout vary between firmware
 * versions.  If this does not work, try command $93 (APETIME
 * compatible) and/or swap the field order in FNTime below.
 * Current layout matches FujiNet firmware >= 0.5.x.
 * ============================================================ */

#define FN_DEV      0x70u   /* FujiNet SIO device ID            */
#define FN_UNIT     1u      /* unit 1                           */
#define FN_GETTIME  0xE7u   /* get date/time from RTC           */
#define FN_TIMELEN  8u      /* response size in bytes           */
#define FN_TIMEOUT  0x1Fu   /* SIO timeout (~2 s at 50 Hz)     */
#define SIO_READ    0x40u   /* peripheral -> computer           */

/* FujiNet 8-byte date/time response
 * NOTE: If your firmware returns these in a different order,
 * adjust the struct member sequence to match. */
typedef struct {
    unsigned char day;   /* day of month, 1–31   */
    unsigned char mon;   /* month,        1–12   */
    unsigned char yr;    /* year (2-digit, 0–99) */
    unsigned char hour;  /* hour,         0–23   */
    unsigned char min;   /* minute,       0–59   */
    unsigned char sec;   /* second,       0–59   */
    unsigned char wday;  /* weekday,   0=Sun     */
    unsigned char pad;   /* reserved / padding   */
} FNTime;

/* ============================================================
 * Constant strings
 * ============================================================ */

/* FujiNet N: TCP server URL — listen on all interfaces, port 6502 */
static const char LISTEN_URL[] = "N:TCP://0.0.0.0:6502/";

/* Banner sent to every caller (CR+LF for ASCII terminal compat) */
static const char BANNER[] =
    "\r\n"
    "================================\r\n"
    "      vanAMIS BBS  v1.2 C       \r\n"
    "   (C)83/84 VanCo  CC65 port    \r\n"
    "================================\r\n"
    "\r\n";

/* ============================================================
 * Low-level I/O helpers
 * ============================================================ */

/* Write len bytes from buf to the open network IOCB */
static unsigned char net_write(const void *buf, unsigned int len)
{
    unsigned int addr = (unsigned int)buf;
    POKE (NET_BASE + IC_CMD,  CIO_PUT);
    POKEW(NET_BASE + IC_BALO, addr);
    POKEW(NET_BASE + IC_BLLO, len);
    return ciocall(NET_OFF);
}

/* Write a null-terminated string to the network IOCB */
#define net_puts(s)  net_write((s), strlen(s))

/* Open FujiNet N: device — BLOCKS until a TCP client connects */
static unsigned char net_open(void)
{
    unsigned int addr = (unsigned int)LISTEN_URL;
    POKE (NET_BASE + IC_CMD,  CIO_OPEN);
    POKEW(NET_BASE + IC_BALO, addr);
    POKEW(NET_BASE + IC_BLLO, (unsigned int)(sizeof(LISTEN_URL) - 1u));
    POKE (NET_BASE + IC_AX1,  MODE_RW);
    POKE (NET_BASE + IC_AX2,  0);
    return ciocall(NET_OFF);
}

/* Close the network IOCB */
static void net_close(void)
{
    POKE (NET_BASE + IC_CMD,  CIO_CLOSE);
    POKEW(NET_BASE + IC_BLLO, 0u);
    ciocall(NET_OFF);
}

/* ============================================================
 * FujiNet RTC fetch via direct SIO
 * Returns SIO status byte: $01 = success.
 * ============================================================ */
static unsigned char fn_gettime(FNTime *t)
{
    unsigned int addr = (unsigned int)t;
    POKE (DDEVIC, FN_DEV);
    POKE (DUNIT,  FN_UNIT);
    POKE (DCOMND, FN_GETTIME);
    POKE (DSTATS, SIO_READ);
    POKEW(DBUFLO, addr);
    POKE (DTIMLO, FN_TIMEOUT);
    POKEW(DBYTLO, FN_TIMELEN);
    POKE (DAUX1,  0);
    POKE (DAUX2,  0);
    return siocall();
}

/* ============================================================
 * Send a 2-digit decimal number (always 2 chars, e.g. "05")
 * ============================================================ */
static void send2(unsigned char v)
{
    char b[3];
    b[0] = (char)('0' + v / 10u);
    b[1] = (char)('0' + v % 10u);
    b[2] = '\0';
    net_write(b, 2u);
}

/* ============================================================
 * main — listen loop
 *
 * The program loops forever: open → greet → send time → close.
 * Interrupt with System Reset or BREAK key.
 * ============================================================ */
void main(void)
{
    unsigned char sta;
    FNTime        dt;
    unsigned int  i;

    /* Local status on the Atari screen */
    printf("vanAMIS BBS\nListening on TCP port 6502\n");

    for (;;) {

        printf("Waiting for call...\n");

        /* ── Open N: device.
         * FujiNet starts listening; this call blocks until a
         * TCP client connects to port 6502.  CIO status $01
         * means a caller is connected and ready.              */
        sta = net_open();
        if (CIO_ERR(sta)) {
            printf("N: open error $%02X\n", (unsigned)sta);
            /* Pause briefly before retrying */
            for (i = 0u; i < 30000u; i++);
            continue;
        }

        printf("Connected!\n");

        /* ── Send banner ─────────────────────────────────── */
        net_puts(BANNER);

        /* ── Fetch date/time from FujiNet RTC via SIO ────── */
        sta = fn_gettime(&dt);

        if (sta == 0x01u) {
            /* Format: "Date: MM/DD/YY   Time: HH:MM:SS"      */
            net_puts("Date: ");
            send2(dt.mon);   net_puts("/");
            send2(dt.day);   net_puts("/");
            send2(dt.yr);
            net_puts("   Time: ");
            send2(dt.hour);  net_puts(":");
            send2(dt.min);   net_puts(":");
            send2(dt.sec);
            net_puts("\r\n\r\n");
        } else {
            /* RTC unavailable — still answer the call        */
            printf("RTC error $%02X\n", (unsigned)sta);
            net_puts("(Clock not available)\r\n\r\n");
        }

        net_puts("vanAMIS BBS is on-line.\r\n");
        net_puts("Hit [RETURN] to continue...\r\n");

        /* ── Give caller time to read, then close ─────────  */
        for (i = 0u; i < 60000u; i++);
        net_close();

        printf("Call ended.\n");
    }
}