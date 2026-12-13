#include <PalmOS.h>
#include "NioLibClient.h"
#include "net.h"

/* Stay within one shared-library packet, including metadata. */
#define IO_CHUNK 512
#define WRITE_WAIT_MS 10000

static unsigned char chunk[IO_CHUNK];
static unsigned init_result, init_error, library_impl;

int net_init(void)
{
    UInt16 ref;
    NioLibVersion version;
    library_impl = 0;
    init_result = fn_init();
    init_error = NioLibClientLastError();
    if (init_result == FN_OK && !fn_is_ready())
        init_result = FN_ERR_NOT_READY;
    if (init_result != FN_OK) {
        fn_shutdown();
        return 1;
    }
    version.size = sizeof version;
    if (SysLibFind(nioLibName, &ref) == errNone &&
        NioLibGetVersion(ref, &version) == errNone)
        library_impl = version.implementation;
    return 0;
}

void net_done(void)
{
    fn_shutdown();
}

void net_init_error_text(char *out)
{
    if (init_result == FN_ERR_NOT_FOUND)
        StrCopy(out, "Install NioLib.prc in internal RAM.");
    else if (init_result == FN_ERR_UNSUPPORTED)
        StrCopy(out, "Install the latest NioLib.prc.");
    else
        StrPrintF(out, "Check NIO Config/host. NIO %u, Palm %x.",
                  init_result, init_error);
}

/* Optional, read-only developer record from NioLib implementation 15.
 * NiL1/0x4e37 version 1 is documented in its NioLibCS1Diagnostic.h.
 * It is not a trap ABI: ignore absent, differently sized/versioned or stale
 * records. Never read CS1 registers or change NioLib's private state here. */
struct cs1_diagnostic {
    UInt16 size, version, device, command, phase, reason, guard, result;
    UInt16 status_first, ack, sequence, status_last, sequence_last, expected_sequence;
    UInt16 wire_length, expected_check, computed_check, reply_attempt, result_attempt;
    UInt16 packet_reason, outcome, guard_detail;
    UInt32 started, finished, fault_address;
};

static void capture_cs1(struct net_stream *s)
{
    struct cs1_diagnostic d;
    UInt16 size = sizeof d;
    UInt16 command = s->operation == 'R' ? 2 : s->operation == 'W' ? 3 :
                     s->operation == 'O' ? 1 : 4;
    Int16 version = PrefGetAppPreferences(0x4e694c31UL, 0x4e37, &d, &size, false);

    if (version != 1 || size != sizeof d || d.size != sizeof d || d.version != 1 ||
        d.device != 0xfd || d.command != command ||
        (Int32)(d.started - s->request_started) < 0 ||
        (Int32)(d.finished - d.started) < 0 ||
        (Int32)(TimGetTicks() - d.finished) < 0)
        return;
    s->cs1_phase = d.phase;
    s->cs1_reason = d.reason;
    s->cs1_guard = d.guard;
    s->cs1_result = d.result;
    s->cs1_packet = d.packet_reason;
}

static void request(struct net_stream *s, unsigned char op, unsigned long offset,
                    unsigned size)
{
    s->operation = op;
    s->request_offset = offset;
    s->request_size = size;
    s->request_started = TimGetTicks();
}

static int fail(struct net_stream *s, unsigned result)
{
    s->last_error = result;
    s->palm_error = NioLibClientLastError();
    s->library_impl = library_impl;
    capture_cs1(s); /* Before any Close can replace the library failure record. */
    s->failed = 1;
    ++s->failures;
    return 1;
}

int net_open(struct net_stream *s, const char *host, unsigned port)
{
    unsigned result;

    MemSet(s, sizeof(*s), 0);
    request(s, 'O', 0, 0);
    result = fn_tcp_open(&s->handle, host, port);
    if (result != FN_OK)
        return fail(s, result);
    s->open = 1;
    /* TCP connect is asynchronous. The first write waits for NOT_READY. */
    return 0;
}

void net_close(struct net_stream *s)
{
    if (s->open) {
        unsigned result;
        if (!s->failed)
            request(s, 'C', 0, 0);
        result = fn_close(s->handle);
        if (result != FN_OK && !s->failed)
            fail(s, result);
    }
    s->open = 0;
}

int net_write(struct net_stream *s, const unsigned char *buf, unsigned len)
{
    UInt32 deadline = TimGetTicks() +
        (UInt32)SysTicksPerSecond() * (WRITE_WAIT_MS / 1000);

    if (!s->open || s->failed || s->eof)
        return 1;
    while (len > 0) {
        UInt16 written = 0, part = len > IO_CHUNK ? IO_CHUNK : len;
        unsigned result;
        request(s, 'W', s->tx_offset, part);
        result = fn_write(s->handle, s->tx_offset, buf, part, &written);

        if (written > part)
            return fail(s, FN_ERR_IO);
        /* The library reports confirmed progress even on a later failure. */
        s->tx_offset += written;
        s->tx_total += written;
        buf += written;
        len -= written;
        if (result != FN_OK && result != FN_ERR_NOT_READY && result != FN_ERR_BUSY)
            return fail(s, result); /* Never replay an ambiguous exchange. */
        if (result != FN_OK || written == 0) {
            if ((Int32)(TimGetTicks() - deadline) >= 0)
                return fail(s, FN_ERR_TIMEOUT);
            EvtResetAutoOffTimer();
            SysTaskDelay(1);
        }
    }
    return 0;
}

int net_poll(struct net_stream *s)
{
    UInt16 room = (UInt16)(NET_RX_CAP - s->rx_count), got = 0, i;
    UInt8 flags = 0;
    unsigned result;

    if (!s->open || s->failed)
        return -1;
    if (room == 0)
        return 0;
    if (s->eof)
        return s->rx_count ? 0 : -1;
    if (room > IO_CHUNK)
        room = IO_CHUNK;
    ++s->polls;
    request(s, 'R', s->rx_offset, room);
    result = fn_read(s->handle, s->rx_offset, chunk, room, &got, &flags);
    if (result == FN_ERR_NOT_READY || result == FN_ERR_BUSY)
        return 0;
    if (result != FN_OK) {
        fail(s, result);
        return -1;
    }
    if (got > room) {
        fail(s, FN_ERR_IO);
        return -1;
    }
    for (i = 0; i < got; ++i) {
        s->rx[s->rx_write] = chunk[i];
        if (++s->rx_write == NET_RX_CAP)
            s->rx_write = 0;
    }
    s->rx_count += got;
    s->rx_offset += got;
    s->rx_total += got;
    s->eof = (flags & FN_READ_EOF) != 0;
    /* Let the parser consume final bytes before reporting disconnection. */
    return s->eof && !s->rx_count ? -1 : got;
}

int net_get(struct net_stream *s, unsigned char *byte)
{
    if (s->rx_count == 0)
        return 0;
    *byte = s->rx[s->rx_read];
    if (++s->rx_read == NET_RX_CAP)
        s->rx_read = 0;
    --s->rx_count;
    return 1;
}

void net_error_text(const struct net_stream *s, char *out)
{
    if (s->last_error)
        StrPrintF(out, "%c NIO%u Palm%x Lib%u\nOff%lu n%u RX%lu TX%lu",
                  s->operation, s->last_error, s->palm_error, s->library_impl,
                  s->request_offset, s->request_size, s->rx_offset, s->tx_offset);
    else
        StrCopy(out, "The server closed the connection.");
    if (s->cs1_phase) {
        char detail[48];
        StrPrintF(detail, "\nCS1 p%u r%u g%u s%x k%u", s->cs1_phase,
                  s->cs1_reason, s->cs1_guard, s->cs1_result, s->cs1_packet);
        StrCat(out, detail);
    }
}
