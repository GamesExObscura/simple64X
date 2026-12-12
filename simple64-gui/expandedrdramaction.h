#ifndef EXPANDEDRDRAMACTION_H
#define EXPANDEDRDRAMACTION_H

#include "interface/core_commands.h"
#include <QAction>
#include <QMenu>
#include <QSignalBlocker>
#include <functional>
#include <utility>

class ExpandedRdramAction : public QAction
{
public:
    ExpandedRdramAction(QMenu *menu, QAction *before,
                        std::function<bool()> canEdit,
                        std::function<void(const QString &)> reportError)
        : QAction(tr("Expanded RAM (63 MiB)"), menu),
          m_canEdit(std::move(canEdit)), m_reportError(std::move(reportError))
    {
        setObjectName("actionExpanded_RDRAM");
        setCheckable(true);
        setToolTip(tr("Use extra RAM for homebrew by default. Per-game settings can override this. Stop emulation before changing RAM."));
        setStatusTip(toolTip());
        menu->insertAction(before, this);
        connect(menu, &QMenu::aboutToShow, this, [this] { refresh(); });
        connect(this, &QAction::triggered, this, [this](bool checked) { save(checked); });
        refresh();
    }

    void refresh()
    {
        setEnabled(false);
        if (!m_canEdit())
            return;
        m64p_handle handle;
        if (!openCore(handle)) {
            m_checked = false;
            restoreCheck();
            return;
        }
        m_checked = (*ConfigGetParamBool)(handle, "ExpandedRDRAM") &&
                    !(*ConfigGetParamBool)(handle, "DisableExtraMem");
        restoreCheck();
        setEnabled(true);
    }

private:
    bool openCore(m64p_handle &handle) const
    {
        m64p_type type;
        return ConfigOpenSection && ConfigGetParameterType && ConfigGetParamBool &&
               ConfigSetParameter && ConfigSaveSection &&
               (*ConfigOpenSection)("Core", &handle) == M64ERR_SUCCESS &&
               (*ConfigGetParameterType)(handle, "ExpandedRDRAM", &type) == M64ERR_SUCCESS &&
               type == M64TYPE_BOOL;
    }

    void restoreCheck()
    {
        const QSignalBlocker blocker(this);
        setChecked(m_checked);
    }

    void save(bool checked)
    {
        m64p_handle handle;
        if (!m_canEdit() || !openCore(handle)) {
            restoreCheck();
            setEnabled(false);
            return;
        }
        const int oldExpanded = (*ConfigGetParamBool)(handle, "ExpandedRDRAM");
        const int oldDisableExtra = (*ConfigGetParamBool)(handle, "DisableExtraMem");
        const int value = checked ? 1 : 0;
        const int no = 0;
        // Selecting 63 MiB replaces the mutually exclusive 4 MiB setting.
        const bool changed = (!checked || (*ConfigSetParameter)(handle, "DisableExtraMem", M64TYPE_BOOL, &no) == M64ERR_SUCCESS) &&
                             (*ConfigSetParameter)(handle, "ExpandedRDRAM", M64TYPE_BOOL, &value) == M64ERR_SUCCESS;
        if (!changed || (*ConfigSaveSection)("Core") != M64ERR_SUCCESS) {
            (*ConfigSetParameter)(handle, "ExpandedRDRAM", M64TYPE_BOOL, &oldExpanded);
            (*ConfigSetParameter)(handle, "DisableExtraMem", M64TYPE_BOOL, &oldDisableExtra);
            (*ConfigSaveSection)("Core");
            refresh();
            m_reportError(tr("Could not save the expanded RAM setting."));
            return;
        }
        refresh();
    }

    std::function<bool()> m_canEdit;
    std::function<void(const QString &)> m_reportError;
    bool m_checked = false;
};

#endif
