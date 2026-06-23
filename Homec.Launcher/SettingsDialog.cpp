#include "SettingsDialog.h"
#include "LauncherConfig.h"
#include "FantasyButton.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QCheckBox>
#include <QFrame>
#include <QFileDialog>
#include <QPainter>
#include <QLinearGradient>

// ────────────────────────────────────────────────────────────────
SettingsDialog::SettingsDialog(LauncherConfig* config, QWidget* parent)
    : QDialog(parent, Qt::FramelessWindowHint | Qt::Dialog)
    , m_config(config)
{
    setFixedSize(520, 460);
    setWindowTitle("Settings");
    setModal(true);

    setupUI();
    applyStyles();

    // Centre on parent window
    if (parent) {
        const QPoint c = parent->geometry().center();
        move(c.x() - width() / 2, c.y() - height() / 2);
    }
}

// ────────────────────────────────────────────────────────────────
void SettingsDialog::setupUI()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 18);
    root->setSpacing(8);

    // Title
    auto* title = new QLabel("SETTINGS");
    title->setObjectName("settingsTitle");
    title->setAlignment(Qt::AlignCenter);
    root->addWidget(title);

    auto* sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setObjectName("goldSep");
    sep->setFixedHeight(1);
    root->addWidget(sep);
    root->addSpacing(6);

    // Helper – add a labelled input row
    auto addField = [&](const QString& label, QLineEdit*& edit,
                        const QString& value) {
        auto* lbl = new QLabel(label);
        lbl->setObjectName("settingsLabel");
        root->addWidget(lbl);
        edit = new QLineEdit(value);
        edit->setObjectName("settingsInput");
        root->addWidget(edit);
    };

    addField("Manifest URL:", m_manifestUrlEdit,
             m_config->manifestUrl());
    addField("Download Base URL:", m_downloadUrlEdit,
             m_config->baseDownloadUrl());

    // Game directory with browse button
    auto* dirLabel = new QLabel("Game Directory:");
    dirLabel->setObjectName("settingsLabel");
    root->addWidget(dirLabel);
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        m_gameDirEdit = new QLineEdit(m_config->gameDirectory());
        m_gameDirEdit->setObjectName("settingsInput");
        m_browseBtn = new FantasyButton("...", FantasyButton::Action);
        m_browseBtn->setFixedSize(36, 28);
        connect(m_browseBtn, &QPushButton::clicked,
                this, &SettingsDialog::onBrowseGameDir);
        row->addWidget(m_gameDirEdit);
        row->addWidget(m_browseBtn);
        root->addLayout(row);
    }

    addField("Game Executable (relative):", m_gameExeEdit,
             m_config->gameExecutable());

    root->addSpacing(8);

    // Check-boxes
    m_minimizeOnPlayChk = new QCheckBox("Minimize launcher when game starts");
    m_minimizeOnPlayChk->setObjectName("settingsCheck");
    m_minimizeOnPlayChk->setChecked(m_config->minimizeOnPlay());
    root->addWidget(m_minimizeOnPlayChk);

    m_showPatchNotesChk = new QCheckBox("Show patch notes panel");
    m_showPatchNotesChk->setObjectName("settingsCheck");
    m_showPatchNotesChk->setChecked(m_config->showPatchNotes());
    root->addWidget(m_showPatchNotesChk);

    root->addStretch();

    // Buttons
    {
        auto* btnRow = new QHBoxLayout;
        btnRow->addStretch();
        m_saveBtn = new FantasyButton("SAVE", FantasyButton::Play);
        m_saveBtn->setFixedSize(120, 36);
        connect(m_saveBtn, &QPushButton::clicked,
                this, &SettingsDialog::onSave);
        m_cancelBtn = new FantasyButton("CANCEL", FantasyButton::Quit);
        m_cancelBtn->setFixedSize(100, 36);
        connect(m_cancelBtn, &QPushButton::clicked,
                this, &QDialog::reject);
        btnRow->addWidget(m_saveBtn);
        btnRow->addSpacing(10);
        btnRow->addWidget(m_cancelBtn);
        btnRow->addStretch();
        root->addLayout(btnRow);
    }
}

// ────────────────────────────────────────────────────────────────
void SettingsDialog::applyStyles()
{
    setStyleSheet(QStringLiteral(R"(
        #settingsTitle {
            color: #d4af37;
            font-size: 16px;
            font-weight: bold;
            letter-spacing: 4px;
        }
        #goldSep {
            background: #5a4a2a;
            border: none;
        }
        #settingsLabel {
            color: #c8a850;
            font-size: 10px;
            font-weight: bold;
            letter-spacing: 1px;
        }
        #settingsInput {
            background: rgba(28,24,14,220);
            border: 1px solid #5a4a2a;
            border-radius: 3px;
            color: #e8dcc8;
            padding: 4px 8px;
            font-size: 11px;
            selection-background-color: #4a8c3f;
        }
        #settingsInput:focus {
            border: 1px solid #c8a850;
        }
        #settingsCheck {
            color: #a89878;
            font-size: 10px;
            spacing: 6px;
        }
        #settingsCheck::indicator {
            width: 14px;
            height: 14px;
            border: 1px solid #5a4a2a;
            border-radius: 2px;
            background: rgba(28,24,14,220);
        }
        #settingsCheck::indicator:checked {
            background: #4a8c3f;
            border-color: #7bc86c;
        }
    )"));
}

// ────────────────────────────────────────────────────────────────
void SettingsDialog::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRect r = rect();

    // Dark gradient background
    QLinearGradient bg(0, 0, 0, r.height());
    bg.setColorAt(0.0, QColor(20, 18, 12));
    bg.setColorAt(1.0, QColor(14, 12, 8));
    p.setBrush(bg);
    p.setPen(QPen(QColor(90, 74, 42), 2));
    p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 6, 6);

    // Inner border accent
    p.setPen(QPen(QColor(139, 115, 85, 60), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r.adjusted(4, 4, -4, -4), 4, 4);
}

// ────────────────────────────────────────────────────────────────
void SettingsDialog::onBrowseGameDir()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, "Select Game Directory", m_gameDirEdit->text());
    if (!dir.isEmpty())
        m_gameDirEdit->setText(dir);
}

void SettingsDialog::onSave()
{
    m_config->setManifestUrl(m_manifestUrlEdit->text());
    m_config->setBaseDownloadUrl(m_downloadUrlEdit->text());
    m_config->setGameDirectory(m_gameDirEdit->text());
    m_config->setGameExecutable(m_gameExeEdit->text());
    m_config->setMinimizeOnPlay(m_minimizeOnPlayChk->isChecked());
    m_config->setShowPatchNotes(m_showPatchNotesChk->isChecked());
    accept();
}
