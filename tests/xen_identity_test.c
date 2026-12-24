/* SPDX-License-Identifier: GPL-3.0-only */
/* FM-1 Xenosynth's identity (tools/build.py: FM-1_47 and the version's digits, FM-1_47186 for 1.8.6) in the handshake
 * of bsp/chip/ota.c, the code the firmware and its update loader answer with:
 *   cc -DFELUCCA_ID='"FM-1_47186"' -DWANT_PLAIN='"FM-1_471"' -o t tests/xen_identity_test.c && ./t
 *   cc -DFELUCCA_LOADER -DFELUCCA_ID='"ota-FM-1_900"' -DWANT_PLAIN='"ota-FM-1_900"' -o t tests/xen_identity_test.c && ./t
 * The plain query (M-UPGRADE's, and every installer's first) gets the name, '_' and three digits, as M-UPGRADE 3.11
 * takes no more; the query with the body 01 (the installers', web/fm1ota.js and tools/fm1_install.py HS_FULL) gets the
 * whole identity, which an installer compares with the package's marker after the install. The loader answers the
 * plain query only, whole. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef WANT_PLAIN
#define WANT_PLAIN FELUCCA_ID
#endif

static uint8_t rx[64], tx[64];
static uint32_t rx_len, rx_full, tx_len;

static int ota_wire_send(const uint8_t *p, uint32_t n)
{
    memcpy(tx, p, n < sizeof tx ? n : sizeof tx);
    tx_len = n;
    return 0;
}
static int ota_frame_get(const uint8_t **p, uint32_t *n)
{
    if (!rx_full)
        return 0;
    *p = rx;
    *n = rx_len;
    return 1;
}
static void ota_frame_done(void) { rx_full = 0; }
static uint32_t ota_now_ms(void) { return 0; }
static void ota_idle(void) {}
static int ota_erase(uint32_t off) { (void)off; return -1; }
static int ota_prog(uint32_t off, const void *p, uint32_t n) { (void)off; (void)p; (void)n; return -1; }
static int ota_fread(uint32_t off, void *p, uint32_t n) { (void)off; (void)p; (void)n; return -1; }
static void ota_show(uint32_t step, int32_t code) { (void)step; (void)code; }
static void ota_commit(const uint8_t *parm) { (void)parm; }

#include "../firmware/bsp/chip/ota.c"

/* send one host message (00 59 11 ...), return the identity text answered ("" when none) */
static const char *ask(const uint8_t *msg, uint32_t n)
{
    static char text[28];
    uint8_t d[64];
    uint32_t k;
    rx_len = ota_pack7(msg, n, rx);
    rx_full = 1;
    tx_len = 0;
    ota_service();
    text[0] = 0;
    if (tx_len < 3u || tx[0] != 0xF0 || tx[tx_len - 1u] != 0xF7)
        return text;
    k = ota_unpack7(tx + 1, tx_len - 2u, d, sizeof d);
    if (k != 34u || d[0] || d[1] != 0x59 || d[2] != 0x11 || d[3] != 27u)
        return text;
    memcpy(text, d + 6, 24);                     /* the text up to its first 0 (the JEDEC ID from byte 24) */
    text[24] = 0;
    return text;
}

static int check(const char *what, int ok)
{
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    return !ok;
}

int main(void)
{
    static const uint8_t plain[] = {0, 0x59, 0x11, 0, 0, 0, 0xFF};
    static const uint8_t full[] = {0, 0x59, 0x11, 1, 0, 0, 1, 0xFE};
    int bad = 0;
    const char *a = ask(plain, sizeof plain);
    bad += check("plain query: " WANT_PLAIN, !strcmp(a, WANT_PLAIN));
    a = ask(full, sizeof full);
#ifndef FELUCCA_LOADER
    bad += check("query with the body 01: " FELUCCA_ID, !strcmp(a, FELUCCA_ID));
#else
    bad += check("the loader does not answer the query with the body 01", !*a);
#endif
    printf("%s\n", bad ? "IDENTITY TEST FAILED" : "identity test passed");
    return bad != 0;
}
