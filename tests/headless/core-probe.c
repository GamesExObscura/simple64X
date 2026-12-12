#define M64P_CORE_PROTOTYPES 1
#include "api/m64p_frontend.h"
#include "api/m64p_config.h"
#include "main/main.h"
#include "device/device.h"
#include "main/savestates.h"
#include "device/r4300/idec.h"
#include "plugin/plugin.h"
#include <zlib.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdp-test-parser.h"
#include "sp-trace.h"

static LONG WINAPI crash_report(EXCEPTION_POINTERS *e) {
    fprintf(stderr,"CRASH code=%08lx rip=%llx address=%llx access=%llu\n",e->ExceptionRecord->ExceptionCode,
        (unsigned long long)e->ContextRecord->Rip,
        (unsigned long long)e->ExceptionRecord->ExceptionInformation[1],
        (unsigned long long)e->ExceptionRecord->ExceptionInformation[0]);
    DWORD64 *sp=(DWORD64*)e->ContextRecord->Rsp;
    for(int i=0;i<12;i++) fprintf(stderr,"STACK %d=%llx\n",i,(unsigned long long)sp[i]);
    fflush(stderr); return EXCEPTION_EXECUTE_HANDLER;
}

static volatile LONG done;
static int duration = 10;
static unsigned errors, warnings, frames;
static unsigned failures;
static int tests, test_stage;
static volatile LONG saved;
static char statepath[MAX_PATH], badpath[MAX_PATH];
static uint32_t upper_crc;
static unsigned rdp_lists;
static int auto_input;
static unsigned menu_frame;
static int soak;
static ULONGLONG run_started;
static volatile LONG64 last_vi_tick,last_game_tick;
static unsigned game_samples,map_loads,input_samples;
static unsigned game_start_frame;
static double game_seconds;
static int requested_stop;
static int env_enabled(const char *name) {
    const char *value=getenv(name);
    return value && *value && strcmp(value,"0")!=0;
}
/* Synthetic emulated controller only: no operating-system input is sent. */
static void test_keys(int control, BUTTONS *keys) {
    keys->Value=0;
    if(control==0 && menu_frame && frames>menu_frame+60) {
        unsigned elapsed=frames-menu_frame-60;
        if(elapsed<720 && elapsed%120<4) keys->A_BUTTON=1;
    }
    /* Let the tram sequence run first, then exercise walking, turning, jump
     * and use. This is a deterministic stress pattern, not route navigation. */
    if(soak && control==0 && game_seconds>=300 && game_start_frame) {
        unsigned phase=(frames-game_start_frame)%1800;
        keys->Y_AXIS=phase<1200 ? 65 : -45;
        if(phase%300<30) keys->R_CBUTTON=1;
        if(phase%180==0) keys->A_BUTTON=1;
        if(phase%240<3) keys->B_BUTTON=1;
        input_samples++;
    }
}
/* Test-only command sink: consumes RDP commands without opening video output. */
static void headless_rdp(void) {
    rdp_lists++;
    uint32_t start=g_dev.dp.dpc_regs[DPC_CURRENT_REG],end=g_dev.dp.dpc_regs[DPC_END_REG];
    int sync=0;
    for(uint32_t a=start;a+8<=end;a+=8) {
        uint32_t w=(g_dev.dp.dpc_regs[DPC_STATUS_REG]&DPC_STATUS_XBUS_DMEM_DMA)
            ? g_dev.sp.mem[(a&0xfff)/4] : g_dev.rdram.dram[(a&0xfffff8)/4];
        uint32_t w2=(g_dev.dp.dpc_regs[DPC_STATUS_REG]&DPC_STATUS_XBUS_DMEM_DMA)
            ? g_dev.sp.mem[((a+4)&0xfff)/4] : g_dev.rdram.dram[((a+4)&0xffffff)/4];
        if(test_rdp_consume(w,w2)) sync=1;
    }
    g_dev.dp.dpc_regs[DPC_CURRENT_REG]=end;
    g_dev.dp.dpc_regs[DPC_STATUS_REG]&=~(DPC_STATUS_PIPE_BUSY|DPC_STATUS_CMD_BUSY|DPC_STATUS_TMEM_BUSY);
    if(sync) {
        g_dev.dp.dpc_regs[DPC_STATUS_REG]&=~DPC_STATUS_START_GCLK;
        g_dev.dp.dpc_regs[DPC_CLOCK_REG]=test_rdp_clock(g_dev.vi.regs[VI_H_START_REG],g_dev.vi.regs[VI_X_SCALE_REG],g_dev.vi.regs[VI_WIDTH_REG],g_dev.vi.regs[VI_V_START_REG],g_dev.vi.regs[VI_Y_SCALE_REG]);
        g_dev.mi.regs[MI_INTR_REG]|=MI_INTR_DP;
    }
}
#define CHECK(x) do { if(!(x)) { printf("FAIL %s\n",#x);failures++; } } while(0)
extern void cached_interp_LLD(void);
extern void cached_interp_SCD(void);
static void memory_tests(void) {
    /* CPU clears SIG1 after RSP raises an interrupt but before its delayed
     * event. The event must not replay the stale SIG1 snapshot. BREAK still
     * needs to publish its intentionally deferred status at that event. */
    struct r4300_core *irq_cpu=calloc(1,sizeof(*irq_cpu));
    CHECK(irq_cpu!=NULL);
    if(irq_cpu) {
        struct mi_controller irq_mi={0};struct rsp_core irq_sp={0};
        irq_mi.r4300=irq_cpu;irq_mi.regs[MI_INTR_MASK_REG]=MI_INTR_SP;
        irq_sp.mi=&irq_mi;
        irq_sp.rsp_status=SP_STATUS_SIG1;
        irq_sp.rsp_wait=WAIT_HALTED|WAIT_PENDING_SP_INT;
        rsp_interrupt_event(&irq_sp);
        CHECK(irq_sp.regs[SP_STATUS_REG]==0);
        CHECK(irq_sp.rsp_wait==WAIT_HALTED);CHECK(irq_mi.regs[MI_INTR_REG]&MI_INTR_SP);
        irq_sp.rsp_status=SP_STATUS_HALT|SP_STATUS_BROKE|SP_STATUS_INTR_BREAK;
        irq_sp.rsp_wait=WAIT_HALTED|WAIT_PENDING_SP_INT_BROKE;
        rsp_interrupt_event(&irq_sp);
        CHECK(irq_sp.regs[SP_STATUS_REG]==(SP_STATUS_HALT|SP_STATUS_BROKE|SP_STATUS_INTR_BREAK));
        CHECK(irq_sp.rsp_wait==WAIT_HALTED);free(irq_cpu);
    }
    uint32_t original_status=g_dev.r4300.cp0.regs[CP0_STATUS_REG];
    uint32_t original_cause=g_dev.r4300.cp0.regs[CP0_CAUSE_REG];
    g_dev.r4300.cp0.regs[CP0_STATUS_REG]=0; /* interrupts disabled in exception handler */
    g_dev.r4300.cp0.regs[CP0_CAUSE_REG]=CP0_CAUSE_EXCCODE_CPU|CP0_CAUSE_CE1|CP0_CAUSE_IP7;
    r4300_check_interrupt(&g_dev.r4300,CP0_CAUSE_IP2,1);
    CHECK(g_dev.r4300.cp0.regs[CP0_CAUSE_REG]==(CP0_CAUSE_EXCCODE_CPU|CP0_CAUSE_CE1|CP0_CAUSE_IP7|CP0_CAUSE_IP2));
    r4300_check_interrupt(&g_dev.r4300,CP0_CAUSE_IP2,0);
    CHECK(g_dev.r4300.cp0.regs[CP0_CAUSE_REG]==(CP0_CAUSE_EXCCODE_CPU|CP0_CAUSE_CE1|CP0_CAUSE_IP7));
    raise_maskable_interrupt(&g_dev.r4300,CP0_CAUSE_IP2);
    CHECK((g_dev.r4300.cp0.regs[CP0_CAUSE_REG]&CP0_CAUSE_EXCCODE_MASK)==CP0_CAUSE_EXCCODE_CPU);
    g_dev.r4300.cp0.regs[CP0_CAUSE_REG]=original_cause;
    g_dev.r4300.cp0.regs[CP0_STATUS_REG]=CP0_STATUS_KX;
    CHECK(r4300_data_address(&g_dev.r4300,UINT64_C(0x9000000010001000),-4)==0xb0000ffc);
    CHECK(r4300_data_address(&g_dev.r4300,UINT64_C(0x9800000000001000),4)==0x80001004);
    CHECK(r4300_data_address(&g_dev.r4300,UINT64_C(0xffffffffa0001000),4)==0xa0001004);
    g_dev.r4300.cp0.regs[CP0_STATUS_REG]=0;
    CHECK(r4300_data_address(&g_dev.r4300,UINT64_C(0x9000000010001000),0)==0x10001000);
    g_dev.r4300.cp0.regs[CP0_STATUS_REG]=CP0_STATUS_KX|CP0_STATUS_MODE_U;
    CHECK(r4300_data_address(&g_dev.r4300,UINT64_C(0x9000000010001000),0)==0x10001000);
    g_dev.r4300.cp0.regs[CP0_STATUS_REG]=original_status;
    /* Execute the cached interpreter's actual 64-bit atomic handlers. */
    uint32_t original_words[2];memcpy(original_words,g_dev.rdram.dram+0x300080/4,8);
    struct precomp_instr ins[4]={0};
    struct precomp_instr **pc=r4300_pc_struct(&g_dev.r4300),*original_pc=*pc;
    int64_t base=INT64_C(0x9000000000300080),rt=0;
    ins[0].f.i.rs=&base;ins[0].f.i.rt=&rt;ins[0].f.i.immediate=0;
    ins[1]=ins[0];ins[2]=ins[0];
    unsigned original_llbit=g_dev.r4300.llbit;
    g_dev.rdram.dram[0x300080/4]=0x12345678;g_dev.rdram.dram[0x300084/4]=0xabcdef01;
    g_dev.r4300.cp0.regs[CP0_STATUS_REG]=CP0_STATUS_KX;
    *pc=&ins[0];cached_interp_LLD();
    CHECK((uint64_t)rt==UINT64_C(0x12345678abcdef01));CHECK(g_dev.r4300.llbit==1);
    rt=(int64_t)UINT64_C(0x8afedcba76543210);cached_interp_SCD();
    CHECK(rt==1);CHECK(g_dev.r4300.llbit==0);
    CHECK(g_dev.rdram.dram[0x300080/4]==0x8afedcba);CHECK(g_dev.rdram.dram[0x300084/4]==0x76543210);
    rt=0;cached_interp_SCD();CHECK(rt==0);CHECK(g_dev.rdram.dram[0x300080/4]==0x8afedcba);
    *pc=original_pc;g_dev.r4300.llbit=original_llbit;
    g_dev.r4300.cp0.regs[CP0_STATUS_REG]=original_status;
    memcpy(g_dev.rdram.dram+0x300080/4,original_words,8);
    uint32_t repeat_original[40];memcpy(repeat_original,g_dev.rdram.dram+0x300100/4,sizeof(repeat_original));
    uint32_t original_mi_mode=g_dev.mi.regs[MI_INIT_MODE_REG];
    for(unsigned i=0;i<40;i++)g_dev.rdram.dram[0x300100/4+i]=0xdddddddd;
    write_mi_regs(&g_dev.mi,MM_MI_REGS,0x100|15,~0u);
    CHECK(r4300_write_aligned_dword(&g_dev.r4300,0xa0300100,UINT64_C(0x1234567889abcdef),~UINT64_C(0))==1);
    CHECK(g_dev.rdram.dram[0x300100/4]==0x12345678);CHECK(g_dev.rdram.dram[0x300104/4]==0x89abcdef);
    CHECK(g_dev.rdram.dram[0x300108/4]==0x12345678);CHECK(g_dev.rdram.dram[0x30010c/4]==0x89abcdef);
    CHECK(!(g_dev.mi.regs[MI_INIT_MODE_REG]&0x80));CHECK(g_dev.rdram.dram[0x300110/4]==0xdddddddd);
    write_mi_regs(&g_dev.mi,MM_MI_REGS,0x100|12,~0u);
    r4300_write_aligned_dword(&g_dev.r4300,0xa0300120,UINT64_C(0x1234567889abcdef),~UINT64_C(0));
    CHECK(g_dev.rdram.dram[0x30012c/4]==0x89dddddd);CHECK(g_dev.rdram.dram[0x300130/4]==0xdddddddd);
    r4300_write_aligned_dword(&g_dev.r4300,0xa0300140,0,~UINT64_C(0));
    CHECK(g_dev.rdram.dram[0x300148/4]==0xdddddddd);
    memcpy(g_dev.rdram.dram+0x300100/4,repeat_original,sizeof(repeat_original));g_dev.mi.regs[MI_INIT_MODE_REG]=original_mi_mode;
    CHECK(r4300_get_idec(0x42800060)->opcode == R4300_OP_NOP);
    CHECK(r4300_get_idec(0x42000018)->opcode == R4300_OP_ERET);
    CHECK(r4300_get_idec(0x42800068)->opcode == R4300_OP_NOP);
    CHECK(r4300_get_idec(0x42808060)->opcode == R4300_OP_NOP);
    CHECK(r4300_get_idec(0x42000019)->opcode == R4300_OP_RESERVED);
    CHECK(r4300_get_idec(0xffffffff)->opcode != R4300_OP_NOP);
    uint32_t regs[sizeof(g_dev.rdram.regs)/4], value = 0x12345678;
    memcpy(regs,g_dev.rdram.regs,sizeof(regs));
    const struct mem_handler *handler=mem_get_handler(&g_dev.mem,0x03f00100);
    mem_write32(handler,0x03f00100,~0u,~0u);
    mem_read32(handler,0x03f00100,&value);
    CHECK(value==0);CHECK(memcmp(regs,g_dev.rdram.regs,sizeof(regs))==0);
    CHECK(mem_get_handler(&g_dev.mem,0x03f00000)->read32==read_rdram_regs);
    g_dev.rdram.dram[0x300000/4]=0xdeadcafe;
    if(g_dev.rdram.dram_size>RDRAM_MAX_SIZE) {
        CHECK(g_dev.rdram.dram_size==RDRAM_EXTENDED_SIZE);
        CHECK(g_dev.rdram.rcp_dram_size==0x1000000);
        memset((char*)g_dev.rdram.dram+RDRAM_MAX_SIZE,0x5a,g_dev.rdram.dram_size-RDRAM_MAX_SIZE);
        for(uint32_t addr=RDRAM_MAX_SIZE;addr<g_dev.rdram.dram_size;addr+=4096) {
            r4300_write_aligned_word(&g_dev.r4300,0xa0000000+addr,addr^0x98123456,~0u);
        }
        r4300_write_aligned_word(&g_dev.r4300,0xa3effffc,0xcafef00d,~0u);
        for(uint32_t addr=RDRAM_MAX_SIZE;addr<g_dev.rdram.dram_size;addr+=4096) {
            r4300_read_aligned_word(&g_dev.r4300,0xa0000000+addr,&value);
            CHECK(value==(addr^0x98123456));
        }
        CHECK(g_dev.rdram.dram[0x3effffc/4]==0xcafef00d);
        CHECK(g_dev.rdram.dram[0x300000/4]==0xdeadcafe);
        upper_crc=crc32(0,(Bytef*)g_dev.rdram.dram+RDRAM_MAX_SIZE,g_dev.rdram.dram_size-RDRAM_MAX_SIZE);
    }
    printf("MEMORY CHECKS failures=%u ram=%zu\n",failures,g_dev.rdram.dram_size);
}
static void debug(void *ctx, int level, const char *msg) {
    if (level == M64MSG_ERROR) errors++;
    if (!tests && (strstr(msg,"ASSERTION FAILED") || strstr(msg,"******* CPU EXCEPTION") || strstr(msg,"RSP CRASH"))) failures++;
    if(auto_input && !menu_frame && strstr(msg,"HL64 boot:")) menu_frame=frames ? frames : 1;
    const char *telemetry=strstr(msg,"IS64: t=");
    if(telemetry && sscanf(telemetry,"IS64: t=%lf",&game_seconds)==1 && !strstr(msg,"(menu)")) {
        game_samples++;
        if(!game_start_frame) game_start_frame=frames;
        InterlockedExchange64(&last_game_tick,GetTickCount64());
    }
    if(strstr(msg,"IS64: loaded "))map_loads++;
    if (level == M64MSG_WARNING && ++warnings > 12) return;
    printf("[%d] %s\n", level, msg); fflush(stdout);
    if(soak && (errors || failures) && !requested_stop) {
        requested_stop=1;
        printf("FAILURE STATE pc=%08x sr=%08x cause=%08x mi=%08x mask=%08x sp=%08x shadow=%08x wait=%x unsafe=%x dpc=%x clock=%u\n",
            *r4300_pc(&g_dev.r4300),g_dev.r4300.cp0.regs[CP0_STATUS_REG],g_dev.r4300.cp0.regs[CP0_CAUSE_REG],
            g_dev.mi.regs[MI_INTR_REG],g_dev.mi.regs[MI_INTR_MASK_REG],g_dev.sp.regs[SP_STATUS_REG],g_dev.sp.rsp_status,
            g_dev.sp.rsp_wait,g_dev.r4300.cp0.interrupt_unsafe_state,g_dev.dp.dpc_regs[DPC_STATUS_REG],g_dev.dp.dpc_regs[DPC_CLOCK_REG]);
        fflush(stdout);
        if(env_enabled("S64_PROBE_CAPTURE_CRASH")) {
            char path[MAX_PATH];FILE *dump;
            snprintf(path,sizeof(path),"%s.ram.bin",getenv("S64_PROBE_CAPTURE_CRASH"));
            dump=fopen(path,"wb");if(dump){fwrite(g_dev.rdram.dram,1,g_dev.rdram.dram_size,dump);fclose(dump);}
            snprintf(path,sizeof(path),"%s.sp.bin",getenv("S64_PROBE_CAPTURE_CRASH"));
            dump=fopen(path,"wb");if(dump){fwrite(g_dev.sp.mem,1,0x2000,dump);fclose(dump);}
        }
        if(env_enabled("S64_PROBE_TRACE_SP"))sp_trace_dump(getenv("S64_PROBE_TRACE_SP"));
        if(!env_enabled("S64_PROBE_KEEP_FAILURE_LOG"))CoreDoCommand(M64CMD_STOP,0,NULL);
    }
}
static void state(void *ctx, m64p_core_param param, int value) {
    printf("STATE %d=%d\n", param, value); fflush(stdout);
    if(param==M64CORE_STATE_SAVECOMPLETE) InterlockedExchange(&saved,value ? 1 : -1);
}
static void frame(unsigned n) {
    frames++;
    if(env_enabled("S64_PROBE_TRACE_SP") && !sp_trace_installed)sp_trace_install();
    if(soak) InterlockedExchange64(&last_vi_tick,GetTickCount64());
    if(!tests) return;
    if(test_stage==0 && frames>=60) {
        memory_tests();test_stage=1;
        savestates_set_job(savestates_job_save,savestates_type_m64p,statepath);
        CHECK(savestates_save()==1);
    } else if(test_stage==1 && saved==1) {
        test_stage=2;
        size_t actual_size=g_dev.rdram.dram_size;
        g_dev.rdram.dram[0x300000/4]=0x11223344;
        g_dev.rdram.dram_size=actual_size>RDRAM_MAX_SIZE ? RDRAM_MAX_SIZE : RDRAM_EXTENDED_SIZE;
        savestates_set_job(savestates_job_load,savestates_type_m64p,statepath);
        CHECK(savestates_load()==0);CHECK(g_dev.rdram.dram[0x300000/4]==0x11223344);
        g_dev.rdram.dram_size=actual_size;
        if(actual_size>RDRAM_MAX_SIZE) memset((char*)g_dev.rdram.dram+RDRAM_MAX_SIZE,0,actual_size-RDRAM_MAX_SIZE);
        savestates_set_job(savestates_job_load,savestates_type_m64p,statepath);
        CHECK(savestates_load()==1);CHECK(g_dev.rdram.dram[0x300000/4]==0xdeadcafe);
        if(actual_size>RDRAM_MAX_SIZE) CHECK(crc32(0,(Bytef*)g_dev.rdram.dram+RDRAM_MAX_SIZE,actual_size-RDRAM_MAX_SIZE)==upper_crc);
        gzFile src=gzopen(statepath,"rb");size_t cap=actual_size+20000000;
        unsigned char *buf=malloc(cap);int count=gzread(src,buf,(unsigned)cap);gzclose(src);
        gzFile bad=gzopen(badpath,"wb");gzwrite(bad,buf,count-1);gzclose(bad);free(buf);
        g_dev.rdram.dram[0x300000/4]=0x55667788;
        savestates_set_job(savestates_job_load,savestates_type_m64p,badpath);
        CHECK(savestates_load()==0);CHECK(g_dev.rdram.dram[0x300000/4]==0x55667788);
        if(actual_size>RDRAM_MAX_SIZE) CHECK(crc32(0,(Bytef*)g_dev.rdram.dram+RDRAM_MAX_SIZE,actual_size-RDRAM_MAX_SIZE)==upper_crc);
        printf("STATE CHECKS failures=%u saved_bytes=%d\n",failures,count);fflush(stdout);
        test_stage=3;CoreDoCommand(M64CMD_STOP,0,NULL);
    }
}
static void attach_plugin(const char *dir,const char *name,m64p_plugin_type type) {
    char path[MAX_PATH];snprintf(path,sizeof(path),"%s\\%s",dir,name);
    SetDllDirectoryA(dir);HMODULE mod=LoadLibraryA(path);
    if(!mod) { printf("PLUGIN LOAD FAILED %s error=%lu\n",path,GetLastError());failures++;return; }
    ptr_PluginStartup startup=(ptr_PluginStartup)GetProcAddress(mod,"PluginStartup");
    CHECK(startup && startup(GetModuleHandleA(NULL),NULL,debug)==M64ERR_SUCCESS);
    CHECK(CoreAttachPlugin(type,mod)==M64ERR_SUCCESS);
}
static DWORD WINAPI watchdog(void *ctx) {
    for(int i=0;i<duration*10 && !done;i++) {
        Sleep(100);
        if(soak && i>0 && i%300==0) {
            ULONGLONG now=GetTickCount64();
            ULONGLONG vi=InterlockedCompareExchange64(&last_vi_tick,0,0);
            ULONGLONG game=InterlockedCompareExchange64(&last_game_tick,0,0);
            printf("HEARTBEAT wall_ms=%llu frames=%u game_t=%.1f samples=%u maps=%u input_polls=%u vi_age_ms=%llu game_age_ms=%llu\n",
                now-run_started,frames,game_seconds,game_samples,map_loads,input_samples,
                vi ? now-vi : now-run_started,game ? now-game : now-run_started);
            fflush(stdout);
            if(now-run_started>120000 && (!vi || now-vi>60000 || !game || now-game>60000)) {
                fprintf(stderr,"FAIL: no VI or gameplay telemetry progress for 60 seconds\n");
                failures++;CoreDoCommand(M64CMD_STOP,0,NULL);break;
            }
        }
    }
    if(!done) {
        printf("SNAPSHOT pc=%08x ram=%zu boot318=%08x boot3f0=%08x VI=%08x/%08x frames=%u cause=%08x epc=%08x badvaddr=%08x\n",
            *r4300_pc(&g_dev.r4300), g_dev.rdram.dram_size,
            g_dev.rdram.dram[0x318/4], g_dev.rdram.dram[0x3f0/4],
            g_dev.vi.regs[0], g_dev.vi.regs[2], frames,
            g_dev.r4300.cp0.regs[CP0_CAUSE_REG],g_dev.r4300.cp0.regs[CP0_EPC_REG],g_dev.r4300.cp0.regs[CP0_BADVADDR_REG]);
        if(env_enabled("S64_PROBE_DUMP")) {
            FILE *dump=fopen(getenv("S64_PROBE_DUMP"),"wb");
            if(dump) {fwrite(g_dev.rdram.dram,1,g_dev.rdram.dram_size,dump);fclose(dump);}
        }
        fflush(stdout);
        printf("CPU status=%08x a0=%llx a1=%llx a2=%llx a3=%llx sp=%llx ra=%llx RDP_lists=%u\n",
            g_dev.r4300.cp0.regs[CP0_STATUS_REG],(unsigned long long)g_dev.r4300.regs[4],
            (unsigned long long)g_dev.r4300.regs[5],(unsigned long long)g_dev.r4300.regs[6],
            (unsigned long long)g_dev.r4300.regs[7],(unsigned long long)g_dev.r4300.regs[29],
            (unsigned long long)g_dev.r4300.regs[31],rdp_lists);fflush(stdout);
        CoreDoCommand(M64CMD_STOP,0,NULL);
    }
    return 0;
}
int main(int argc, char **argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(crash_report);
    if(argc<4) { fprintf(stderr,"core-probe ROM data-path config-path [seconds] [RAM-MB]\n"); return 2; }
    if(argc>4) duration=atoi(argv[4]);
    tests=env_enabled("S64_PROBE_TESTS");
    auto_input=env_enabled("S64_PROBE_AUTO_INPUT");
    soak=env_enabled("S64_PROBE_SOAK");
    if(soak)SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
    snprintf(statepath,sizeof(statepath),"%s\\roundtrip.st",argv[3]);
    snprintf(badpath,sizeof(badpath),"%s\\truncated.st",argv[3]);
    FILE *f=fopen(argv[1],"rb"); if(!f) return 3;
    fseek(f,0,SEEK_END);long len=ftell(f);rewind(f);
    void *rom=malloc(len);fread(rom,1,len,f);fclose(f);
    CreateDirectoryA(argv[3],NULL);
    if(CoreStartup(0x020001,argv[3],argv[2],NULL,debug,NULL,state)) return 4;
    m64p_handle cfg;ConfigOpenSection("Core",&cfg);
    char savepath[MAX_PATH];snprintf(savepath,sizeof(savepath),"%s\\save",argv[3]);CreateDirectoryA(savepath,NULL);
    ConfigSetParameter(cfg,"SaveSRAMPath",M64TYPE_STRING,savepath);
    ConfigSetParameter(cfg,"SaveStatePath",M64TYPE_STRING,savepath);
    ConfigSetParameter(cfg,"ScreenshotPath",M64TYPE_STRING,savepath);
    int zero=0;ConfigSetParameter(cfg,"OnScreenDisplay",M64TYPE_BOOL,&zero);
    if(argc>5) { int mb=atoi(argv[5]),expanded=mb>8,disable=mb==4;ConfigSetParameter(cfg,"ExpandedRDRAM",M64TYPE_BOOL,&expanded);ConfigSetParameter(cfg,"DisableExtraMem",M64TYPE_BOOL,&disable); }
    if(CoreDoCommand(M64CMD_ROM_OPEN,(int)len,rom)) return 5;
    free(rom);
    CHECK(CoreAttachPlugin(M64PLUGIN_GFX,NULL)==M64ERR_SUCCESS);
    CHECK(CoreAttachPlugin(M64PLUGIN_AUDIO,NULL)==M64ERR_SUCCESS);
    CHECK(CoreAttachPlugin(M64PLUGIN_INPUT,NULL)==M64ERR_SUCCESS);
    CHECK(CoreAttachPlugin(M64PLUGIN_RSP,NULL)==M64ERR_SUCCESS);
    if(auto_input) input.getKeys=test_keys;
    if(env_enabled("S64_PROBE_RSP_ONLY")) {
        gfx.processRDPList=headless_rdp;
        attach_plugin(argv[2],"simple64-rsp-parallel.dll",M64PLUGIN_RSP);
    }
    if(env_enabled("S64_PROBE_TRACE_SP")){original_rsp_cycles=rsp.doRspCycles;rsp.doRspCycles=traced_rsp_cycles;}
    CoreDoCommand(M64CMD_SET_FRAME_CALLBACK,0,frame);
    run_started=GetTickCount64();
    HANDLE thread=CreateThread(NULL,0,watchdog,NULL,0,NULL);
    int rc=CoreDoCommand(M64CMD_EXECUTE,0,NULL);
    InterlockedExchange(&done,1);WaitForSingleObject(thread,2000);CloseHandle(thread);
    printf("RESULT execute=%d errors=%u warnings=%u frames=%u\n",rc,errors,warnings,frames);
    CoreDoCommand(M64CMD_ROM_CLOSE,0,NULL);CoreShutdown();
    if(tests) CHECK(test_stage==3);
    printf("CHECK RESULT failures=%u\n",failures);
    if(soak) {
        CHECK(GetTickCount64()-run_started>=(ULONGLONG)duration*1000);
        CHECK(game_samples>=duration/3);CHECK(map_loads>0);CHECK(input_samples>0);
        printf("SOAK RESULT wall_ms=%llu target_s=%d game_t=%.1f samples=%u map_loads=%u input_polls=%u failures=%u\n",
            GetTickCount64()-run_started,duration,game_seconds,game_samples,map_loads,input_samples,failures);
    }
    return errors || failures ? 1 : rc;
}
