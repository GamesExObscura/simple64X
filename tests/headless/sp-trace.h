/* Optional test-only history of CPU/RSP status and interrupt handoffs. */
static struct {
    char kind;unsigned pc,sr,cause,mi,sp,shadow,wait,unsafe,value,count,sp_event;
} sp_history[4096];
static unsigned sp_history_count;
static ptr_DoRspCycles original_rsp_cycles;
static struct mem_handler original_sp_handler;
static int sp_trace_installed;
static void sp_record(char kind,unsigned value) {
    unsigned i=sp_history_count++%4096;
    sp_history[i].kind=kind;sp_history[i].value=value;
    sp_history[i].pc=*r4300_pc(&g_dev.r4300);
    sp_history[i].sr=g_dev.r4300.cp0.regs[CP0_STATUS_REG];
    sp_history[i].cause=g_dev.r4300.cp0.regs[CP0_CAUSE_REG];
    sp_history[i].count=g_dev.r4300.cp0.regs[CP0_COUNT_REG];
    sp_history[i].mi=g_dev.mi.regs[MI_INTR_REG];sp_history[i].sp=g_dev.sp.regs[SP_STATUS_REG];
    sp_history[i].shadow=g_dev.sp.rsp_status;sp_history[i].wait=g_dev.sp.rsp_wait;
    sp_history[i].unsafe=g_dev.r4300.cp0.interrupt_unsafe_state;
    unsigned *event=get_event(&g_dev.r4300.cp0.q,SP_INT);
    sp_history[i].sp_event=event?*event:0;
}
static unsigned traced_rsp_cycles(unsigned first) {
    unsigned before=g_dev.sp.regs[SP_STATUS_REG],irq=g_dev.mi.regs[MI_INTR_REG];
    unsigned cycles=original_rsp_cycles(first);
    if(((before^g_dev.sp.regs[SP_STATUS_REG])&~12u) || ((irq^g_dev.mi.regs[MI_INTR_REG])&1))sp_record('R',cycles);
    return cycles;
}
static void traced_sp_write(void *opaque,unsigned address,unsigned value,unsigned mask) {
    int status=((address&0xffff)==0x10);
    if(status)sp_record('B',value&mask);
    original_sp_handler.write32(original_sp_handler.opaque,address,value,mask);
    if(status)sp_record('W',value&mask);
}
static void sp_trace_install(void) {
    original_sp_handler=g_dev.mem.handlers[MM_RSP_REGS>>16];
    g_dev.mem.handlers[MM_RSP_REGS>>16].write32=traced_sp_write;
    sp_trace_installed=1;
}
static void sp_trace_dump(const char *path) {
    FILE *out=fopen(path,"w");if(!out)return;
    unsigned start=sp_history_count>4096?sp_history_count-4096:0;
    for(unsigned n=start;n<sp_history_count;n++) {
        unsigned i=n%4096;
        fprintf(out,"%u %c pc=%08x sr=%08x cause=%08x mi=%x sp=%x shadow=%x wait=%x unsafe=%x value=%x count=%08x event=%08x\n",
            n,sp_history[i].kind,sp_history[i].pc,sp_history[i].sr,sp_history[i].cause,
            sp_history[i].mi,sp_history[i].sp,sp_history[i].shadow,sp_history[i].wait,
            sp_history[i].unsafe,sp_history[i].value,sp_history[i].count,sp_history[i].sp_event);
    }
    fclose(out);
}
