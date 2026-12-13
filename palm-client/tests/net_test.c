#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "NioLibClient.h"
#include "net.h"

static UInt32 ticks;
static unsigned init_rc, ready, shutdowns, closes, reads, writes;
static uint8_t write_rc[8], read_rc, read_flags;
static uint16_t write_n[8], read_n;
static uint32_t expected_tx, expected_rx;
static unsigned steps;
static UInt16 diagnostic[28];
static int have_diagnostic;
static const uint8_t payload[] = "abcdefgh";

Int16 PrefGetAppPreferences(UInt32 creator, UInt16 id, void *out, UInt16 *size, int saved)
{
    assert(creator == 0x4e694c31UL && id == 0x4e37 && !saved);
    if (!have_diagnostic) return -1;
    assert(*size == sizeof diagnostic);
    memcpy(out, diagnostic, sizeof diagnostic);
    return 1;
}
UInt16 SysLibFind(const char *name, UInt16 *ref)
{
    assert(!strcmp(name, "NioLib")); *ref = 7; return 0;
}
UInt16 NioLibGetVersion(UInt16 ref, NioLibVersion *v)
{
    assert(ref == 7); v->implementation = 15; return 0;
}
UInt32 TimGetTicks(void) { return ticks; }
UInt16 SysTicksPerSecond(void) { return 100; }
void SysTaskDelay(UInt32 n) { ticks += n; }
void EvtResetAutoOffTimer(void) { }
UInt16 NioLibClientLastError(void) { return 0x1234; }
uint8_t fn_init(void) { return init_rc; }
uint8_t fn_is_ready(void) { return ready; }
void fn_shutdown(void) { ++shutdowns; }
uint8_t fn_tcp_open(fn_handle_t *h, const char *host, uint16_t port)
{
    assert(!strcmp(host, "example"));
    assert(port == 9000 || port == 9010);
    *h = 42;
    return FN_OK;
}
uint8_t fn_close(fn_handle_t h) { assert(h == 42); ++closes; return FN_OK; }
uint8_t fn_write(fn_handle_t h, uint32_t offset, const uint8_t *buf,
                 uint16_t length, uint16_t *written)
{
    unsigned index = writes++;
    assert(h == 42 && offset == expected_tx);
    if (index >= steps) { *written = 0; return FN_ERR_BUSY; }
    assert(write_n[index] <= length);
    assert(!memcmp(buf, payload + (offset - 65534), write_n[index]));
    *written = write_n[index];
    expected_tx += *written;
    return write_rc[index];
}
uint8_t fn_read(fn_handle_t h, uint32_t offset, uint8_t *buf, uint16_t max,
                uint16_t *got, uint8_t *flags)
{
    uint16_t i;
    ++reads;
    assert(h == 42 && offset == expected_rx && max <= 512);
    assert(read_n <= max);
    *got = read_n; *flags = read_flags;
    for (i = 0; i < read_n; ++i) buf[i] = (uint8_t)(offset + i);
    expected_rx += read_n;
    return read_rc;
}

static void open_stream(struct net_stream *s)
{
    memset(s, 0, sizeof(*s));
    assert(!net_open(s, "example", 9000));
    assert(s->open && s->handle == 42);
    writes = reads = steps = ticks = 0;
    expected_tx = s->tx_offset = 65534;
    expected_rx = s->rx_offset = 65534;
    read_rc = FN_OK; read_flags = 0; read_n = 0;
    memset(write_rc, 0, sizeof(write_rc));
    memset(write_n, 0, sizeof(write_n));
}

static void test_write_progress(void)
{
    struct net_stream s;
    open_stream(&s);
    steps = 3;
    write_n[0] = 2; write_rc[0] = FN_ERR_BUSY;
    write_n[1] = 0; write_rc[1] = FN_ERR_NOT_READY;
    write_n[2] = 6;
    assert(!net_write(&s, payload, 8));
    assert(writes == 3 && s.tx_offset == 65542 && s.tx_total == 8);
    assert(!s.failed);
    net_close(&s);

    open_stream(&s);
    steps = 1; write_n[0] = 2; write_rc[0] = FN_ERR_TIMEOUT;
    assert(net_write(&s, payload, 8));
    assert(s.failed && s.tx_offset == 65536 && s.tx_total == 2);
    assert(s.last_error == FN_ERR_TIMEOUT && s.palm_error == 0x1234);
    assert(net_write(&s, payload + 2, 6));
    assert(net_poll(&s) == -1 && writes == 1 && reads == 0);
    net_close(&s); /* Cleanup is still attempted after an uncertain failure. */

    open_stream(&s);
    assert(net_write(&s, payload, 8)); /* Persistent backpressure must terminate. */
    assert(s.failed && s.last_error == FN_ERR_TIMEOUT && ticks == 1000);
    net_close(&s);
}

static void test_receive_ring_and_eof(void)
{
    struct net_stream s;
    uint8_t byte;
    unsigned i;
    open_stream(&s);
    read_rc = FN_ERR_NOT_READY;
    assert(net_poll(&s) == 0 && s.rx_offset == 65534 && !s.failed);
    read_rc = FN_OK; read_n = 512;
    assert(net_poll(&s) == 512);
    assert(net_poll(&s) == 512);
    assert(net_poll(&s) == 0 && reads == 3); /* Full ring: no remote read. */
    for (i = 0; i < 512; ++i) {
        assert(net_get(&s, &byte));
        assert(byte == (uint8_t)(65534 + i));
    }
    read_flags = FN_READ_EOF;
    assert(net_poll(&s) == 512); /* Wrap into the freed half, with final data. */
    assert(net_poll(&s) == 0 && reads == 4);
    for (i = 512; i < 1536; ++i) {
        assert(net_get(&s, &byte));
        assert(byte == (uint8_t)(65534 + i));
    }
    assert(!net_get(&s, &byte));
    assert(net_poll(&s) == -1 && reads == 4);
    assert(s.rx_offset == 67070 && s.rx_total == 1536);
    net_close(&s);

    open_stream(&s);
    read_rc = FN_ERR_IO;
    assert(net_poll(&s) == -1 && s.failed && s.last_error == FN_ERR_IO);
    assert(net_poll(&s) == -1 && reads == 1);
    net_close(&s);
}

int main(void)
{
    char error[64];
    ready = 1;
    assert(!net_init());
    net_done();
    assert(shutdowns == 1);
    init_rc = FN_ERR_NOT_FOUND;
    assert(net_init());
    net_init_error_text(error);
    assert(strstr(error, "Install NioLib.prc"));
    init_rc = FN_OK; ready = 0;
    assert(net_init() && shutdowns == 3);
    ready = 1;
    assert(!net_init());
    test_write_progress();
    test_receive_ring_and_eof();
    {
        struct net_stream s;
        char text[NET_ERROR_TEXT_CAP];
        open_stream(&s);
        have_diagnostic = 1;
        diagnostic[0] = sizeof diagnostic; diagnostic[1] = 1;
        diagnostic[2] = 0xfd; diagnostic[3] = 2;
        diagnostic[4] = 5; diagnostic[5] = 3; diagnostic[7] = 0xfffe;
        read_rc = FN_ERR_IO;
        assert(net_poll(&s) == -1);
        net_error_text(&s, text);
        assert(strstr(text, "R NIO5 Palm1234 Lib15"));
        assert(strstr(text, "Off65534 n512"));
        assert(strstr(text, "CS1 p5 r3 g0 sfffe k0"));
        net_close(&s);
        /* Metadata must survive a Close and cannot be overwritten by cleanup. */
        assert(s.operation == 'R' && s.cs1_phase == 5);
        open_stream(&s);
        ticks = 10; /* A failure record from an earlier exchange is irrelevant. */
        read_rc = FN_ERR_IO;
        assert(net_poll(&s) == -1 && !s.cs1_phase);
        net_close(&s);
        have_diagnostic = 0;
    }
    assert(closes == 7);
    puts("Palm NIO transport: progress/retry, fatal errors, ring/EOF, lifecycle passed");
    return 0;
}
