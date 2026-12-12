#include "api/m64p_frontend.h"
#include "api/m64p_config.h"
#include "api/m64p_common.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static ptr_CoreDoCommand command;
static volatile LONG load_result=-1,save_result=-1,finished;
static unsigned frames;
static const char *input_state,*output_state;
static int reject;
static void debug(void *ctx,int level,const char *msg){if(level<=3){printf("[%d] %s\n",level,msg);fflush(stdout);}}
static void state(void *ctx,m64p_core_param p,int v){if(p==M64CORE_STATE_LOADCOMPLETE)InterlockedExchange(&load_result,v);if(p==M64CORE_STATE_SAVECOMPLETE)InterlockedExchange(&save_result,v);}
static void frame(unsigned n){frames++;if(load_result==1 && save_result==-1 && frames==60){InterlockedExchange(&save_result,-2);command(M64CMD_STATE_SAVE,1,(void*)output_state);}if(save_result==1)command(M64CMD_STOP,0,NULL);}
static DWORD WINAPI timer(void *ctx){Sleep(1000);command(M64CMD_STATE_LOAD,0,(void*)input_state);for(int i=0;i<150&&!finished;i++){Sleep(100);if(reject&&load_result>=0){command(M64CMD_STOP,0,NULL);break;}}if(!finished)command(M64CMD_STOP,0,NULL);return 0;}
int main(int argc,char **argv){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    if(argc<7)return 2;
    input_state=argv[5];output_state=argv[6];reject=argc>7;
    HMODULE lib=LoadLibraryExA(argv[1],NULL,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);if(!lib){printf("LOADLIB %lu\n",GetLastError());return 3;}
    ptr_CoreStartup startup=(ptr_CoreStartup)GetProcAddress(lib,"CoreStartup");
    ptr_CoreShutdown shutdown=(ptr_CoreShutdown)GetProcAddress(lib,"CoreShutdown");
    ptr_CoreAttachPlugin attach=(ptr_CoreAttachPlugin)GetProcAddress(lib,"CoreAttachPlugin");
    ptr_ConfigOpenSection open=(ptr_ConfigOpenSection)GetProcAddress(lib,"ConfigOpenSection");
    ptr_ConfigSetParameter set=(ptr_ConfigSetParameter)GetProcAddress(lib,"ConfigSetParameter");
    command=(ptr_CoreDoCommand)GetProcAddress(lib,"CoreDoCommand");
    CreateDirectoryA(argv[4],NULL);
    if(startup(0x020001,argv[4],argv[3],NULL,debug,NULL,state))return 4;
    m64p_handle cfg;open("Core",&cfg);int zero=0;set(cfg,"OnScreenDisplay",M64TYPE_BOOL,&zero);set(cfg,"ExpandedRDRAM",M64TYPE_BOOL,&zero);
    set(cfg,"SaveSRAMPath",M64TYPE_STRING,argv[4]);set(cfg,"SaveStatePath",M64TYPE_STRING,argv[4]);
    FILE *f=fopen(argv[2],"rb");if(!f)return 5;fseek(f,0,SEEK_END);long len=ftell(f);rewind(f);void *b=malloc(len);fread(b,1,len,f);fclose(f);
    if(command(M64CMD_ROM_OPEN,(int)len,b))return 6;free(b);
    attach(M64PLUGIN_GFX,NULL);attach(M64PLUGIN_AUDIO,NULL);attach(M64PLUGIN_INPUT,NULL);attach(M64PLUGIN_RSP,NULL);
    if(getenv("S64_TEST_VIDEO")) {
        HMODULE video=LoadLibraryExA(getenv("S64_TEST_VIDEO"),NULL,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!video)return 7;
        ((ptr_PluginStartup)GetProcAddress(video,"PluginStartup"))(lib,NULL,debug);
        if(attach(M64PLUGIN_GFX,video))return 8;
        char path[MAX_PATH];snprintf(path,sizeof(path),"%s\\simple64-rsp-parallel.dll",argv[3]);
        HMODULE rsp=LoadLibraryExA(path,NULL,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!rsp)return 9;
        ((ptr_PluginStartup)GetProcAddress(rsp,"PluginStartup"))(lib,NULL,debug);
        if(attach(M64PLUGIN_RSP,rsp))return 10;
    }
    command(M64CMD_SET_FRAME_CALLBACK,0,frame);HANDLE t=CreateThread(NULL,0,timer,NULL,0,NULL);
    int rc=command(M64CMD_EXECUTE,0,NULL);InterlockedExchange(&finished,1);WaitForSingleObject(t,2000);CloseHandle(t);
    printf("COMPAT execute=%d loaded=%ld saved=%ld frames=%u reject=%d\n",rc,load_result,save_result,frames,reject);
    command(M64CMD_ROM_CLOSE,0,NULL);shutdown();FreeLibrary(lib);
    return rc|| (reject ? load_result!=0 : load_result!=1||save_result!=1||frames<60);
}
