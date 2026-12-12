#include "expandedrdramaction.h"
#include "ui_mainwindow.h"
#include <QApplication>
#include <QLibrary>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <cstdio>
#include <windows.h>

static unsigned failures,errors;
#define CHECK(x) do { if(!(x)){std::fprintf(stderr,"FAIL: %s\n",#x);failures++;} } while(0)
static m64p_error failedSave(const char *) { return M64ERR_FILES; }
static void coreDebug(void *,int level,const char *message) { if(level==1)std::fprintf(stderr,"core: %s\n",message); }

int main(int argc,char **argv)
{
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    if(argc<3)return 2;
    QLibrary core(QString::fromLocal8Bit(argv[1]));
    if(!core.load()){std::fprintf(stderr,"%s\n",qPrintable(core.errorString()));return 3;}
#define RESOLVE(name) name=reinterpret_cast<ptr_##name>(core.resolve(#name));CHECK(name!=nullptr)
    RESOLVE(CoreStartup);RESOLVE(CoreShutdown);RESOLVE(ConfigOpenSection);
    RESOLVE(ConfigGetParameterType);RESOLVE(ConfigGetParamBool);
    RESOLVE(ConfigSetParameter);RESOLVE(ConfigSaveSection);
    if(failures)return 4;
    QTemporaryDir config(QDir(QCoreApplication::applicationDirPath()).filePath("expanded-ram-check-XXXXXX"));
    CHECK(config.isValid());
    // Start with a writable, isolated user configuration.
    const auto directPath=QDir::toNativeSeparators(config.path()+"/mupen64plus.cfg").toStdWString();
    FILE *direct=_wfopen(directPath.c_str(),L"wb");
    CHECK(direct!=nullptr);
    if(direct){std::fputs("[Core]\nVersion = 1.010000\nExpandedRDRAM = False\nDisableExtraMem = False\n",direct);std::fclose(direct);}
    const QByteArray configPath=QDir::toNativeSeparators(config.path()).toUtf8();
    auto startup=[&]{return CoreStartup(0x020001,configPath.constData(),argv[2],nullptr,coreDebug,nullptr,nullptr);};
    CHECK(startup()==M64ERR_SUCCESS);
    CHECK(ConfigSaveSection("Core")==M64ERR_SUCCESS);
    bool editable=true;
    QMainWindow window;Ui::MainWindow ui;ui.setupUi(&window);
    ExpandedRdramAction action(ui.menuSettings,ui.actionController_Configuration,
        [&]{return editable;},[&](const QString &){errors++;});
    CHECK(ui.menuSettings->actions().contains(&action));
    CHECK(action.isCheckable());CHECK(!action.isChecked());CHECK(action.isEnabled());
    m64p_handle handle;CHECK(ConfigOpenSection("Core",&handle)==M64ERR_SUCCESS);
    action.trigger();CHECK(action.isChecked());CHECK(ConfigGetParamBool(handle,"ExpandedRDRAM"));
    CHECK(CoreShutdown()==M64ERR_SUCCESS);CHECK(startup()==M64ERR_SUCCESS);
    auto exportConfig=[&](const char *mode){
        if(argc>3){
            const QString dir=QDir(QString::fromLocal8Bit(argv[3])).filePath(mode);
            CHECK(QDir().mkpath(dir));
            CHECK(QFile::copy(config.path()+"/mupen64plus.cfg",dir+"/mupen64plus.cfg"));
        }
    };
    exportConfig("on");
    CHECK(ConfigOpenSection("Core",&handle)==M64ERR_SUCCESS);action.refresh();
    CHECK(action.isChecked());CHECK(ConfigGetParamBool(handle,"ExpandedRDRAM"));
    editable=false;action.refresh();CHECK(!action.isEnabled());
    // Even a stale enabled action must not edit memory while a worker is active.
    action.setEnabled(true);action.trigger();
    CHECK(action.isChecked());CHECK(!action.isEnabled());CHECK(ConfigGetParamBool(handle,"ExpandedRDRAM"));
    editable=true;action.refresh();action.trigger();
    CHECK(!action.isChecked());CHECK(!ConfigGetParamBool(handle,"ExpandedRDRAM"));
    CHECK(CoreShutdown()==M64ERR_SUCCESS);CHECK(startup()==M64ERR_SUCCESS);
    exportConfig("off");
    CHECK(ConfigOpenSection("Core",&handle)==M64ERR_SUCCESS);action.refresh();CHECK(!action.isChecked());
    const int yes=1;
    ConfigSetParameter(handle,"DisableExtraMem",M64TYPE_BOOL,&yes);
    action.refresh();CHECK(!action.isChecked());CHECK(ConfigGetParamBool(handle,"DisableExtraMem"));
    action.trigger();CHECK(action.isChecked());CHECK(!ConfigGetParamBool(handle,"DisableExtraMem"));
    action.trigger();CHECK(!action.isChecked());
    const auto save=ConfigSaveSection;ConfigSaveSection=failedSave;
    ConfigSetParameter(handle,"DisableExtraMem",M64TYPE_BOOL,&yes);
    action.trigger();CHECK(!action.isChecked());CHECK(!ConfigGetParamBool(handle,"ExpandedRDRAM"));
    CHECK(ConfigGetParamBool(handle,"DisableExtraMem"));CHECK(errors==1);
    ConfigSaveSection=save;
    CHECK(CoreShutdown()==M64ERR_SUCCESS);
    std::printf("%s: Settings checkbox, on/off persistence, active-game guard, 4 MiB selection and failed-save rollback\n",failures?"FAIL":"PASS");
    return failures?1:0;
}
