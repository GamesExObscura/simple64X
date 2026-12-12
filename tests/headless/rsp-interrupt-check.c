#include "device/device.h"
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    struct r4300_core *cpu=calloc(1,sizeof(*cpu));
    if(!cpu)return 2;
    struct mi_controller mi={0};struct rsp_core sp={0};
    mi.r4300=cpu;mi.regs[MI_INTR_MASK_REG]=MI_INTR_SP;sp.mi=&mi;

    /* A CPU acknowledgement occurs after the RSP raises its plain interrupt
     * but before the core delivers that interrupt's scheduled event. */
    sp.regs[SP_STATUS_REG]=0;
    sp.rsp_status=SP_STATUS_SIG1;
    sp.rsp_wait=WAIT_PENDING_SP_INT|WAIT_HALTED;
    rsp_interrupt_event(&sp);
    int plain_ok=sp.regs[SP_STATUS_REG]==0 && sp.rsp_wait==WAIT_HALTED && (mi.regs[MI_INTR_REG]&MI_INTR_SP);
    printf("%s: delayed plain interrupt preserves the CPU's SIG1 clear (status=%x)\n",plain_ok?"PASS":"FAIL",sp.regs[SP_STATUS_REG]);

    /* BREAK intentionally rolls back status until event delivery. */
    sp.regs[SP_STATUS_REG]=0;
    sp.rsp_status=SP_STATUS_HALT|SP_STATUS_BROKE|SP_STATUS_INTR_BREAK;
    sp.rsp_wait=WAIT_PENDING_SP_INT_BROKE|WAIT_HALTED;
    rsp_interrupt_event(&sp);
    int break_ok=sp.regs[SP_STATUS_REG]==(SP_STATUS_HALT|SP_STATUS_BROKE|SP_STATUS_INTR_BREAK) && sp.rsp_wait==WAIT_HALTED;
    printf("%s: BREAK still publishes deferred status (status=%x)\n",break_ok?"PASS":"FAIL",sp.regs[SP_STATUS_REG]);
    free(cpu);return !(plain_ok&&break_ok);
}
