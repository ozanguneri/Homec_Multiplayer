#pragma once

#include <QDialog>

class QLineEdit;
class QCheckBox;
class LauncherConfig;
class FantasyButton;

/// Dark-fantasy themed settings dialog for configuring the launcher.
class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SettingsDialog(LauncherConfig* config, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;

private slots:
    void onBrowseGameDir();
    void onSave();

private:
    void setupUI();
    void applyStyles();

    LauncherConfig* m_config;

    QLineEdit* m_manifestUrlEdit   = nullptr;
    QLineEdit* m_downloadUrlEdit   = nullptr;
    QLineEdit* m_gameDirEdit       = nullptr;
    QLineEdit* m_gameExeEdit       = nullptr;
    QCheckBox* m_minimizeOnPlayChk = nullptr;
    QCheckBox* m_showPatchNotesChk = nullptr;

    FantasyButton* m_browseBtn = nullptr;
    FantasyButton* m_saveBtn   = nullptr;
    FantasyButton* m_cancelBtn = nullptr;
};
