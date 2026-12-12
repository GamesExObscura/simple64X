/* Regression-test command sink. No window, graphics device, or desktop input. */
#define M64P_PLUGIN_PROTOTYPES 1
#include "m64p_common.h"
#include "m64p_plugin.h"
#include <string.h>
#include "rdp-test-parser.h"
static GFX_INFO g;
EXPORT m64p_error CALL PluginStartup(m64p_dynlib_handle h,void *c,void(*d)(void*,int,const char*)){return M64ERR_SUCCESS;}
EXPORT m64p_error CALL PluginShutdown(void){return M64ERR_SUCCESS;}
EXPORT m64p_error CALL PluginGetVersion(m64p_plugin_type *t,int *v,int *a,const char **n,int *c){if(t)*t=M64PLUGIN_GFX;if(v)*v=1;if(a)*a=0x020201;if(n)*n="simple64X headless test sink";if(c)*c=0;return M64ERR_SUCCESS;}
EXPORT int CALL InitiateGFX(GFX_INFO info){g=info;return 1;}
EXPORT int CALL RomOpen(void){return 1;}
EXPORT void CALL RomClosed(void){}
EXPORT void CALL ChangeWindow(void){}
EXPORT void CALL MoveScreen(int x,int y){}
EXPORT void CALL ProcessDList(void){}
EXPORT void CALL ProcessRDPList(void){
    unsigned end=*g.DPC_END_REG;int sync=0;
    for(unsigned a=*g.DPC_CURRENT_REG;a+8<=end;a+=8){
        unsigned word=(*g.DPC_STATUS_REG&1)?((unsigned*)g.DMEM)[(a&0xfff)/4]:((unsigned*)g.RDRAM)[(a&0xfffff8)/4];
        unsigned second=(*g.DPC_STATUS_REG&1)?((unsigned*)g.DMEM)[((a+4)&0xfff)/4]:((unsigned*)g.RDRAM)[((a+4)&0xffffff)/4];
        if(test_rdp_consume(word,second))sync=1;
    }
    *g.DPC_CURRENT_REG=end;*g.DPC_STATUS_REG&=~0x70u;
    if(sync){
        *g.DPC_STATUS_REG&=~8u;
        *g.DPC_CLOCK_REG=test_rdp_clock(*g.VI_H_START_REG,*g.VI_X_SCALE_REG,*g.VI_WIDTH_REG,*g.VI_V_START_REG,*g.VI_Y_SCALE_REG);
        *g.MI_INTR_REG|=0x20;
    }
}
EXPORT void CALL ShowCFB(void){}
EXPORT void CALL UpdateScreen(void){}
EXPORT void CALL ViStatusChanged(void){}
EXPORT void CALL ViWidthChanged(void){}
EXPORT void CALL ReadScreen2(void *p,int *w,int *h,int f){*w=640;*h=480;if(p)memset(p,0,640*480*3);}
EXPORT void CALL SetRenderingCallback(void(*cb)(int)){}
EXPORT void CALL ResizeVideoOutput(int w,int h){}
EXPORT void CALL FullSync(void){}
EXPORT void CALL FBRead(unsigned int a){}
EXPORT void CALL FBWrite(unsigned int a,unsigned int n){}
EXPORT void CALL FBGetFrameBufferInfo(void *p){memset(p,0,6*sizeof(FrameBufferInfo));}
