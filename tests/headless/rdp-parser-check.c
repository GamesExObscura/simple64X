#include <assert.h>
#include <stdio.h>
#include "rdp-test-parser.h"

int main(void) {
    /* A triangle's payload may contain bytes equal to the FullSync opcode.
     * These must never produce a spurious completion interrupt. */
    const unsigned triangle_lengths[]={4,6,12,14,12,14,20,22};
    for(unsigned op=8;op<16;op++) {
        assert(!test_rdp_consume((op|0xc0u)<<24,0));
        for(unsigned i=1;i<triangle_lengths[op-8];i++)
            assert(!test_rdp_consume(0xe9000000,0));
        assert(test_rdp_count==0);
        assert(test_rdp_consume(0xe9000000,0));
    }
    /* Texture rectangle is split across two submissions. */
    assert(!test_rdp_consume(0xe4000000,0));
    assert(test_rdp_count==2);
    assert(!test_rdp_consume(0xe9000000,0));
    assert(test_rdp_count==0);
    assert(test_rdp_consume(0xe9000000,0));
    assert(test_rdp_clock(0,0,0,0,0)==320*240*2);
    assert(test_rdp_clock((108u<<16)|748,512,320,(37u<<16)|517,1024)==320*240*2);
    puts("PASS: triangle payloads, partial rectangles, true FullSync, and VI-based delay");
    return 0;
}
