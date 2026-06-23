#include "MainWindow.h"
#include "FantasyButton.h"
#include "PatchManager.h"

#include <QPainter>
#include <QLinearGradient>
#include <QRadialGradient>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QDesktopServices>
#include <QUrl>
#include <QProcess>
#include <QMouseEvent>
#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>
#include <QIcon>

#include "LauncherConfig.h"
#include "SettingsDialog.h"
#include "ServerStatus.h"
#include "TrayManager.h"
#include "NewsPanel.h"
#include "LauncherLog.h"

#include <QCloseEvent>
#include <QTimerEvent>
#include <QRandomGenerator>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

// ════════════════════════════════════════════════════════════════
//  Helpers
// ════════════════════════════════════════════════════════════════
static QString formatBytes(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1048576)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1073741824)
        return QStringLiteral("%1 MB").arg(bytes / 1048576.0, 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(bytes / 1073741824.0, 0, 'f', 2);
}

// ════════════════════════════════════════════════════════════════
//  Constructor / Destructor
// ════════════════════════════════════════════════════════════════
MainWindow::MainWindow(QWidget* parent)
    : QWidget(parent)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint);
    setFixedSize(1100, 700);
    setWindowTitle("Homec Launcher");

    // ── Configuration (loaded before UI so widgets can read it) ──
    m_config = new LauncherConfig;

    // Load assets (graceful fallback when images are missing)
    m_background.load("assets/background.png");
    m_characterArt.load("assets/character.png");

    setupUI();
    applyStyles();

    // ── Patch system ────────────────────────────────────────
    m_patchMgr = new PatchManager(this);
    m_patchMgr->setManifestUrl(m_config->manifestUrl());
    m_patchMgr->setBaseDownloadUrl(m_config->baseDownloadUrl());
    m_patchMgr->setGameDirectory(m_config->gameDirectory());

    connect(m_patchMgr, &PatchManager::manifestLoaded,
            this, &MainWindow::onManifestLoaded);
    connect(m_patchMgr, &PatchManager::validationComplete,
            this, &MainWindow::onValidationComplete);
    connect(m_patchMgr, &PatchManager::downloadProgress,
            this, &MainWindow::onDownloadProgress);
    connect(m_patchMgr, &PatchManager::downloadFileStarted,
            this, &MainWindow::onDownloadFileStarted);
    connect(m_patchMgr, &PatchManager::patchComplete,
            this, &MainWindow::onPatchComplete);
    connect(m_patchMgr, &PatchManager::upToDate,
            this, &MainWindow::onUpToDate);
    connect(m_patchMgr, &PatchManager::errorOccurred,
            this, &MainWindow::onError);

    // ── News panel (triggered after manifest loads) ─────────
    connect(m_patchMgr, &PatchManager::manifestLoaded, this, [this](auto&&...) {
        m_newsPanel->setUrl(m_config->newsUrl());
        m_newsPanel->refresh();
    });
    connect(m_newsPanel, &NewsPanel::loaded,
            this, &MainWindow::onNewsLoaded);

    m_patchMgr->checkForUpdates();

    // ── Server status monitor ───────────────────────────────
    m_serverStatus = new ServerStatus(this);
    m_serverStatus->setUrl(m_config->manifestUrl());
    connect(m_serverStatus, &ServerStatus::statusChanged,
            this, &MainWindow::onServerStatusChanged);
    m_serverStatus->start(30000);

    // ── System tray ────────────────────────────────────────
    m_tray = new TrayManager(this, this);
    connect(m_tray, &TrayManager::showRequested,
            this, &MainWindow::onTrayShowRequested);
    connect(m_tray, &TrayManager::quitRequested,
            this, [this] { m_tray = nullptr; close(); QApplication::quit(); });

    // ── Particle system (gold dust floating) ───────────────
    m_particles.resize(40);
    auto* rng = QRandomGenerator::global();
    for (auto& p : m_particles) {
        p.x = rng->bounded(1100);
        p.y = rng->bounded(700);
        p.vx = (rng->generateDouble() - 0.5) * 0.4;
        p.vy = -0.15 - rng->generateDouble() * 0.3;
        p.alpha = rng->generateDouble();
        p.alphaSpeed = 0.005 + rng->generateDouble() * 0.015;
        p.size = 1.5 + rng->generateDouble() * 2.5;
    }
    m_particleTimerId = startTimer(33); // ~30 fps

    // ── Logging ────────────────────────────────────────
    LauncherLog::init("launcher.log");
    LauncherLog::info("Launcher started");
}

MainWindow::~MainWindow()
{
    LauncherLog::info("Launcher closing");
    LauncherLog::shutdown();
    delete m_config;
}

// ════════════════════════════════════════════════════════════════
//  UI construction
// ════════════════════════════════════════════════════════════════
void MainWindow::setupUI()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(3, 3, 3, 3);
    root->setSpacing(0);

    // ── Top bar ─────────────────────────────────────────────
    auto* topBar = new QWidget;
    topBar->setObjectName("topBar");
    topBar->setFixedHeight(50);
    {
        auto* h = new QHBoxLayout(topBar);
        h->setContentsMargins(12, 0, 12, 0);
        h->setSpacing(6);

        m_minimizeBtn = new FantasyButton(
            QString::fromUtf8("\xe2\x80\x94"),          // "—"
            FantasyButton::WindowCtrl);
        m_minimizeBtn->setFixedSize(28, 22);

        m_closeBtn = new FantasyButton(
            QString::fromUtf8("\xe2\x9c\x95"),          // "✕"
            FantasyButton::WindowCtrl);
        m_closeBtn->setFixedSize(28, 22);

        m_titleLabel = new QLabel("HOMEC ONLINE");
        m_titleLabel->setObjectName("titleLabel");
        m_titleLabel->setAlignment(Qt::AlignCenter);

        m_welcomeLabel = new QLabel("WELCOME, USER");
        m_welcomeLabel->setObjectName("welcomeLabel");

        m_settingsBtn = new FantasyButton(
            QString::fromUtf8("\xe2\x9a\x99"),          // "⚙"
            FantasyButton::WindowCtrl);
        m_settingsBtn->setFixedSize(28, 22);

        h->addWidget(m_minimizeBtn);
        h->addWidget(m_closeBtn);
        h->addStretch();
        h->addWidget(m_titleLabel);
        h->addStretch();
        h->addWidget(m_welcomeLabel);
        h->addSpacing(6);
        h->addWidget(m_settingsBtn);

        connect(m_minimizeBtn, &QPushButton::clicked,
                this, &QWidget::showMinimized);
        connect(m_closeBtn, &QPushButton::clicked,
                this, &QWidget::close);
        connect(m_settingsBtn, &QPushButton::clicked,
                this, &MainWindow::onSettingsClicked);
    }
    root->addWidget(topBar);

    // ── Content row ─────────────────────────────────────────
    auto* contentRow = new QWidget;
    {
        auto* h = new QHBoxLayout(contentRow);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(0);

        // ─ Left menu panel ──────────────────────────────────
        auto* leftPanel = new QWidget;
        leftPanel->setObjectName("leftPanel");
        leftPanel->setFixedWidth(170);
        {
            auto* v = new QVBoxLayout(leftPanel);
            v->setContentsMargins(12, 24, 12, 24);
            v->setSpacing(10);

            m_websiteBtn = new FantasyButton("WEBSITE", FantasyButton::Menu);
            m_forumBtn   = new FantasyButton("FORUM",   FantasyButton::Menu);
            m_socialBtn  = new FantasyButton("SOCIAL",  FantasyButton::Menu);
            m_voteBtn    = new FantasyButton("VOTE",    FantasyButton::Menu);

            // Load icons if asset files exist
            auto tryIcon = [](FantasyButton* btn, const QString& path) {
                if (QFileInfo::exists(path))
                    btn->setIcon(QIcon(path));
            };
            tryIcon(m_websiteBtn, "assets/icon_website.png");
            tryIcon(m_forumBtn,   "assets/icon_forum.png");
            tryIcon(m_socialBtn,  "assets/icon_social.png");
            tryIcon(m_voteBtn,    "assets/icon_vote.png");

            v->addWidget(m_websiteBtn);
            v->addWidget(m_forumBtn);
            v->addWidget(m_socialBtn);
            v->addWidget(m_voteBtn);
            v->addStretch();

            // Server status indicator
            auto* statusSep = new QFrame;
            statusSep->setFrameShape(QFrame::HLine);
            statusSep->setObjectName("goldSep");
            statusSep->setFixedHeight(1);
            v->addWidget(statusSep);
            v->addSpacing(6);
            {
                auto* sh = new QHBoxLayout;
                sh->setSpacing(6);
                m_serverDot = new QLabel;
                m_serverDot->setObjectName("serverDot");
                m_serverDot->setFixedSize(10, 10);
                m_serverText = new QLabel("CHECKING...");
                m_serverText->setObjectName("serverText");
                sh->addWidget(m_serverDot);
                sh->addWidget(m_serverText);
                sh->addStretch();
                v->addLayout(sh);
            }

            connect(m_websiteBtn, &QPushButton::clicked, this, [this] {
                QDesktopServices::openUrl(QUrl(m_config->websiteUrl()));
            });
            connect(m_forumBtn, &QPushButton::clicked, this, [this] {
                QDesktopServices::openUrl(QUrl(m_config->forumUrl()));
            });
            connect(m_socialBtn, &QPushButton::clicked, this, [this] {
                QDesktopServices::openUrl(QUrl(m_config->socialUrl()));
            });
            connect(m_voteBtn, &QPushButton::clicked, this, [this] {
                QDesktopServices::openUrl(QUrl(m_config->voteUrl()));
            });
        }
        h->addWidget(leftPanel);

        // ─ Center area (patch panel) ────────────────────────
        auto* centerWidget = new QWidget;
        {
            auto* cv = new QVBoxLayout(centerWidget);
            cv->setContentsMargins(24, 16, 24, 16);
            cv->addStretch(1);

            // Patch panel container
            m_patchPanel = new QWidget;
            m_patchPanel->setObjectName("patchPanel");
            m_patchPanel->setFixedSize(460, 320);
            {
                auto* pv = new QVBoxLayout(m_patchPanel);
                pv->setContentsMargins(18, 14, 18, 14);
                pv->setSpacing(8);

                m_patchTitle = new QLabel(
                    QString::fromUtf8("\xe2\x9a\xa1 PATCH STATUS"));
                m_patchTitle->setObjectName("patchTitle");

                auto* sep = new QFrame;
                sep->setFrameShape(QFrame::HLine);
                sep->setObjectName("goldSep");
                sep->setFixedHeight(1);

                m_patchBanner = new QLabel("CHECKING FOR UPDATES...");
                m_patchBanner->setObjectName("patchBanner");
                m_patchBanner->setAlignment(Qt::AlignCenter);
                m_patchBanner->setFixedHeight(34);

                m_patchVersion = new QLabel();
                m_patchVersion->setObjectName("patchVersion");

                m_progressBar = new QProgressBar;
                m_progressBar->setObjectName("patchProgress");
                m_progressBar->setFixedHeight(22);
                m_progressBar->setRange(0, 100);
                m_progressBar->setValue(0);
                m_progressBar->setTextVisible(false);

                m_progressPct = new QLabel("0 %");
                m_progressPct->setObjectName("progressPct");
                m_progressPct->setAlignment(Qt::AlignCenter);

                m_patchFile = new QLabel();
                m_patchFile->setObjectName("patchFile");

                m_patchSize = new QLabel();
                m_patchSize->setObjectName("patchSize");

                m_dontShowBtn = new FantasyButton(
                    "DON'T SHOW", FantasyButton::Action);
                m_dontShowBtn->setFixedSize(110, 28);
                connect(m_dontShowBtn, &QPushButton::clicked,
                        this, &MainWindow::onDontShowClicked);

                pv->addWidget(m_patchTitle);
                pv->addWidget(sep);
                pv->addSpacing(4);
                pv->addWidget(m_patchBanner);
                pv->addWidget(m_patchVersion);
                pv->addSpacing(4);
                pv->addWidget(m_progressBar);
                pv->addWidget(m_progressPct);
                pv->addWidget(m_patchFile);
                pv->addWidget(m_patchSize);
                pv->addStretch();
                {
                    auto* btnRow = new QHBoxLayout;
                    m_retryBtn = new FantasyButton("RETRY", FantasyButton::Action);
                    m_retryBtn->setFixedSize(90, 28);
                    m_retryBtn->setVisible(false);
                    connect(m_retryBtn, &QPushButton::clicked,
                            this, &MainWindow::onRetryClicked);
                    btnRow->addWidget(m_retryBtn);
                    btnRow->addStretch();
                    btnRow->addWidget(m_dontShowBtn);
                    pv->addLayout(btnRow);
                }
            }

            // Golden glow drop shadow on the panel
            auto* glow = new QGraphicsDropShadowEffect;
            glow->setBlurRadius(28);
            glow->setColor(QColor(200, 168, 80, 70));
            glow->setOffset(0, 0);
            m_patchPanel->setGraphicsEffect(glow);

            if (!m_config->showPatchNotes())
                m_patchPanel->setVisible(false);

            cv->addWidget(m_patchPanel, 0, Qt::AlignCenter);
            cv->addStretch(2);
        }
        h->addWidget(centerWidget, 1);

        // ─ Right side – character art + news panel ───────────
        auto* rightPanel = new QWidget;
        rightPanel->setFixedWidth(280);
        {
            auto* rv = new QVBoxLayout(rightPanel);
            rv->setContentsMargins(0, 0, 0, 0);
            rv->setSpacing(0);

            m_characterLabel = new QLabel;
            m_characterLabel->setObjectName("characterArea");
            m_characterLabel->setAlignment(
                Qt::AlignBottom | Qt::AlignHCenter);
            m_characterLabel->setFixedHeight(240);
            if (!m_characterArt.isNull()) {
                m_characterLabel->setPixmap(m_characterArt.scaled(
                    260, 220, Qt::KeepAspectRatio,
                    Qt::SmoothTransformation));
            }
            rv->addWidget(m_characterLabel);

            m_newsPanel = new NewsPanel;
            rv->addWidget(m_newsPanel, 1);
        }
        h->addWidget(rightPanel);
    }
    root->addWidget(contentRow, 1);

    // ── Bottom bar ──────────────────────────────────────────
    auto* bottomBar = new QWidget;
    bottomBar->setObjectName("bottomBar");
    bottomBar->setFixedHeight(68);
    {
        auto* h = new QHBoxLayout(bottomBar);
        h->setContentsMargins(20, 0, 20, 0);
        h->setSpacing(12);

        m_footerProgress = new QLabel("Initializing...");
        m_footerProgress->setObjectName("footerProgress");
        h->addWidget(m_footerProgress);
        h->addStretch();

        m_playBtn = new FantasyButton(
            QString::fromUtf8("\xe2\x96\xb6  P L A Y"),    // "▶  P L A Y"
            FantasyButton::Play);
        m_playBtn->setFixedSize(220, 50);
        m_playBtn->setEnabled(false);
        connect(m_playBtn, &QPushButton::clicked,
                this, &MainWindow::onPlayClicked);

        m_quitBtn = new FantasyButton("QUIT", FantasyButton::Quit);
        m_quitBtn->setFixedSize(100, 40);
        connect(m_quitBtn, &QPushButton::clicked,
                this, &MainWindow::onQuitClicked);

        h->addWidget(m_playBtn);
        h->addSpacing(8);
        h->addWidget(m_quitBtn);
        h->addStretch();

        m_supportBtn = new FantasyButton("SUPPORT", FantasyButton::WindowCtrl);
        m_supportBtn->setFixedSize(68, 22);
        connect(m_supportBtn, &QPushButton::clicked, this, [this] {
            QDesktopServices::openUrl(QUrl(m_config->supportUrl()));
        });
        m_forumsBtn = new FantasyButton("FORUMS", FantasyButton::WindowCtrl);
        m_forumsBtn->setFixedSize(62, 22);
        connect(m_forumsBtn, &QPushButton::clicked, this, [this] {
            QDesktopServices::openUrl(QUrl(m_config->forumUrl()));
        });
        h->addWidget(m_supportBtn);
        h->addSpacing(4);
        h->addWidget(m_forumsBtn);
        h->addSpacing(12);

        m_footerVersion = new QLabel("v1.0.0");
        m_footerVersion->setObjectName("footerVersion");
        h->addWidget(m_footerVersion);
    }
    root->addWidget(bottomBar);
}

// ════════════════════════════════════════════════════════════════
//  Qt Style Sheets – dark-fantasy MMORPG theme
// ════════════════════════════════════════════════════════════════
void MainWindow::applyStyles()
{
    setStyleSheet(QStringLiteral(R"(

    /* ── Top bar ─────────────────────────────────────── */
    #topBar {
        background: qlineargradient(x1:0,y1:0,x2:0,y2:1,
            stop:0 rgba(22,20,14,240), stop:1 rgba(14,12,8,240));
        border-bottom: 1px solid #5a4a2a;
    }
    #titleLabel {
        color: #d4af37;
        font-size: 18px;
        font-weight: bold;
        letter-spacing: 5px;
    }
    #welcomeLabel {
        color: #a89878;
        font-size: 10px;
        letter-spacing: 2px;
    }

    /* ── Left panel ──────────────────────────────────── */
    #leftPanel {
        background: rgba(14,12,8,180);
        border-right: 1px solid rgba(90,74,42,140);
    }

    /* ── Patch panel ─────────────────────────────────── */
    #patchPanel {
        background: rgba(16,14,9,230);
        border: 2px solid #5a4a2a;
        border-radius: 6px;
    }
    #patchTitle {
        color: #d4af37;
        font-size: 13px;
        font-weight: bold;
        letter-spacing: 2px;
    }
    #goldSep {
        background: #5a4a2a;
        border: none;
    }
    #patchBanner {
        background: rgba(200,168,80,25);
        border: 1px solid rgba(200,168,80,80);
        border-radius: 3px;
        color: #f0d878;
        font-size: 11px;
        font-weight: bold;
        letter-spacing: 1px;
        padding: 4px;
    }
    #patchVersion {
        color: #c8a850;
        font-size: 11px;
        letter-spacing: 1px;
    }

    /* ── Progress bar ────────────────────────────────── */
    #patchProgress {
        background: rgba(28,24,14,220);
        border: 1px solid #5a4a2a;
        border-radius: 3px;
    }
    #patchProgress::chunk {
        background: qlineargradient(x1:0,y1:0,x2:0,y2:1,
            stop:0 #7bc86c, stop:0.5 #4a8c3f, stop:1 #3a6b2a);
        border-radius: 2px;
    }
    #progressPct {
        color: #7bc86c;
        font-size: 11px;
        font-weight: bold;
    }
    #patchFile, #patchSize {
        color: #a89878;
        font-size: 10px;
    }

    /* ── Character area ──────────────────────────────── */
    #characterArea {
        background: transparent;
        color: #3d3425;
        font-size: 16px;
        letter-spacing: 4px;
    }

    /* ── Bottom bar ──────────────────────────────────── */
    #bottomBar {
        background: qlineargradient(x1:0,y1:0,x2:0,y2:1,
            stop:0 rgba(14,12,8,240), stop:1 rgba(22,20,14,240));
        border-top: 1px solid #5a4a2a;
    }
    #footerProgress {
        color: #a89878;
        font-size: 10px;
    }
    #footerVersion {
        color: #5a4a2a;
        font-size: 10px;
    }

    /* ── Server status ─────────────────────────────── */
    #serverDot {
        background: #5a4a2a;
        border-radius: 5px;
        border: 1px solid #3d3425;
    }
    #serverText {
        color: #a89878;
        font-size: 9px;
        font-weight: bold;
        letter-spacing: 1px;
    }

    /* ── News panel ──────────────────────────────────── */
    #newsPanelTitle {
        color: #d4af37;
        font-size: 11px;
        font-weight: bold;
        letter-spacing: 2px;
    }
    #newsScroll {
        background: rgba(14,12,8,160);
        border: none;
    }
    #newsScroll QScrollBar:vertical {
        background: rgba(14,12,8,180);
        width: 8px;
        margin: 0;
    }
    #newsScroll QScrollBar::handle:vertical {
        background: #5a4a2a;
        border-radius: 3px;
        min-height: 30px;
    }
    #newsScroll QScrollBar::add-line:vertical,
    #newsScroll QScrollBar::sub-line:vertical {
        height: 0;
    }
    #newsCard {
        background: rgba(22,20,14,200);
        border: 1px solid rgba(90,74,42,100);
        border-radius: 4px;
    }

    )"));
}

// ════════════════════════════════════════════════════════════════
//  Custom painting – background, borders, decorations
// ════════════════════════════════════════════════════════════════
void MainWindow::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRect r = rect();

    // ── Background ──────────────────────────────────────────
    if (!m_background.isNull()) {
        p.drawPixmap(r, m_background.scaled(
            r.size(), Qt::KeepAspectRatioByExpanding,
            Qt::SmoothTransformation));
    } else {
        // Dark forest gradient fallback
        QLinearGradient bg(0, 0, r.width(), r.height());
        bg.setColorAt(0.00, QColor(10, 14,  7));
        bg.setColorAt(0.35, QColor(16, 20, 10));
        bg.setColorAt(0.65, QColor(20, 16,  9));
        bg.setColorAt(1.00, QColor(14, 10,  7));
        p.fillRect(r, bg);

        // Vignette overlay
        QRadialGradient vig(r.center(), r.width() * 0.72);
        vig.setColorAt(0.00, QColor(0, 0, 0, 0));
        vig.setColorAt(0.65, QColor(0, 0, 0, 30));
        vig.setColorAt(1.00, QColor(0, 0, 0, 140));
        p.fillRect(r, vig);

        // Subtle green ambient glow (top-left)
        QRadialGradient amb(r.width() * 0.15, r.height() * 0.35,
                            r.width() * 0.45);
        amb.setColorAt(0.0, QColor(25, 55, 18, 50));
        amb.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.fillRect(r, amb);

        // Warm amber glow (bottom-right, faint)
        QRadialGradient warm(r.width() * 0.85, r.height() * 0.70,
                             r.width() * 0.35);
        warm.setColorAt(0.0, QColor(60, 40, 15, 35));
        warm.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.fillRect(r, warm);
    }

    // ── Ornamental outer border ─────────────────────────────
    p.setPen(QPen(QColor(90, 74, 42), 2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r.adjusted(1, 1, -2, -2));

    // Thin inner accent
    p.setPen(QPen(QColor(139, 115, 85, 80), 1));
    p.drawRect(r.adjusted(4, 4, -5, -5));

    // ── Corner jewel decorations ────────────────────────────
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(200, 168, 80, 160));
    const QPoint corners[] = {
        {8, 8},
        {r.width() - 9, 8},
        {8, r.height() - 9},
        {r.width() - 9, r.height() - 9}
    };
    for (const auto& pt : corners)
        p.drawEllipse(pt, 5, 5);

    // Inner glow ring on each corner jewel
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(200, 168, 80, 60), 1));
    for (const auto& pt : corners)
        p.drawEllipse(pt, 8, 8);

    // ── Decorative top/bottom center filigree lines ─────────
    const int cx = r.width() / 2;
    p.setPen(QPen(QColor(139, 115, 85, 100), 1));
    // Top center
    p.drawLine(cx - 120, 6, cx + 120, 6);
    p.setPen(QPen(QColor(200, 168, 80, 80), 1));
    p.drawLine(cx - 80, 8, cx + 80, 8);
    // Bottom center
    p.setPen(QPen(QColor(139, 115, 85, 100), 1));
    p.drawLine(cx - 120, r.height() - 7, cx + 120, r.height() - 7);
    p.setPen(QPen(QColor(200, 168, 80, 80), 1));
    p.drawLine(cx - 80, r.height() - 9, cx + 80, r.height() - 9);

    // ── Floating gold dust particles ─────────────────────────
    p.setPen(Qt::NoPen);
    for (const auto& pt : m_particles) {
        const int a = static_cast<int>(pt.alpha * 120);
        p.setBrush(QColor(200, 168, 80, a));
        const float sz = pt.size;
        p.drawEllipse(QPointF(pt.x, pt.y), sz, sz);
        // Faint glow ring
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(200, 168, 80, a / 3), 0.5));
        p.drawEllipse(QPointF(pt.x, pt.y), sz + 1.5, sz + 1.5);
        p.setPen(Qt::NoPen);
    }
}

// ════════════════════════════════════════════════════════════════
//  Frameless window dragging
// ════════════════════════════════════════════════════════════════
void MainWindow::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragPos  = e->globalPosition().toPoint()
                     - frameGeometry().topLeft();
    }
    QWidget::mousePressEvent(e);
}

void MainWindow::mouseMoveEvent(QMouseEvent* e)
{
    if (m_dragging && (e->buttons() & Qt::LeftButton))
        move(e->globalPosition().toPoint() - m_dragPos);
    QWidget::mouseMoveEvent(e);
}

void MainWindow::mouseReleaseEvent(QMouseEvent* e)
{
    m_dragging = false;
    QWidget::mouseReleaseEvent(e);
}

// ════════════════════════════════════════════════════════════════
//  Close event – minimize to tray instead of quitting
// ════════════════════════════════════════════════════════════════
void MainWindow::closeEvent(QCloseEvent* e)
{
    if (m_tray && m_tray->isAvailable() && m_config->minimizeOnPlay()) {
        // Only intercept when the user clicks the X button;
        // tray "Quit" sets m_tray to nullptr so we fall through.
        hide();
        m_tray->showBalloon("Homec Launcher",
                            "Launcher is still running in the system tray.");
        LauncherLog::info("Minimized to tray");
        e->ignore();
        return;
    }
    LauncherLog::info("Window closed");
    e->accept();
}

// ════════════════════════════════════════════════════════════════
//  Timer event – update floating gold dust particles
// ════════════════════════════════════════════════════════════════
void MainWindow::timerEvent(QTimerEvent* e)
{
    if (e->timerId() != m_particleTimerId) {
        QWidget::timerEvent(e);
        return;
    }

    auto* rng = QRandomGenerator::global();
    for (auto& p : m_particles) {
        p.x += p.vx;
        p.y += p.vy;
        p.alpha += p.alphaSpeed;
        if (p.alpha >= 1.0 || p.alpha <= 0.0)
            p.alphaSpeed = -p.alphaSpeed;

        // Wrap around edges
        if (p.y < -5) {
            p.y = height() + 5;
            p.x = rng->bounded(width());
        }
        if (p.x < -5)  p.x = width() + 5;
        if (p.x > width() + 5) p.x = -5.0f;
    }
    update();   // trigger repaint
}

// ════════════════════════════════════════════════════════════════
//  Patch-system slots
// ════════════════════════════════════════════════════════════════
void MainWindow::onManifestLoaded(const QString& version, int fileCount)
{
    m_config->setLastKnownVersion(version);
    LauncherLog::info(QStringLiteral("Manifest loaded: v%1, %2 files")
                          .arg(version).arg(fileCount));
    m_patchVersion->setText(
        QStringLiteral("VER. %1 PATCH NOTES").arg(version));
    m_footerVersion->setText(QStringLiteral("v%1").arg(version));
    m_patchBanner->setText(
        QStringLiteral("NEW PATCH AVAILABLE  \xe2\x80\x94  %1 file(s)")
            .arg(fileCount));
    m_footerProgress->setText("Validating local files...");
}

void MainWindow::onValidationComplete(int filesToUpdate)
{
    if (filesToUpdate > 0) {
        m_patchBanner->setText(
            QStringLiteral("UPDATING %1 FILE(S)...").arg(filesToUpdate));
        m_footerProgress->setText("Starting download...");
        m_patchMgr->startPatching();
    }
}

void MainWindow::onDownloadProgress(qint64 downloaded, qint64 total, int pct)
{
    m_progressBar->setValue(pct);
    m_progressPct->setText(QStringLiteral("%1 %").arg(pct));
    m_patchSize->setText(
        QStringLiteral("%1 / %2")
            .arg(formatBytes(downloaded), formatBytes(total)));
    m_footerProgress->setText(
        QStringLiteral("Downloading... %1%").arg(pct));
}

void MainWindow::onDownloadFileStarted(const QString& fileName)
{
    m_patchFile->setText(fileName);
}

void MainWindow::onPatchComplete(bool success)
{
    LauncherLog::info(QStringLiteral("Patch complete: %1")
                          .arg(success ? "success" : "failed"));
    if (success) {
        m_patchBanner->setText(
            QString::fromUtf8("\xe2\x9c\x93  ALL FILES UP TO DATE"));
        m_progressBar->setValue(100);
        m_progressPct->setText("100 %");
        m_footerProgress->setText("Ready to play!");
        m_playBtn->setEnabled(true);
    } else {
        m_patchBanner->setText(
            QString::fromUtf8(
                "\xe2\x9c\x97  PATCH FAILED \xe2\x80\x94 RETRY"));
        m_footerProgress->setText("Error during patching.");
        m_retryBtn->setVisible(true);
    }
}

void MainWindow::onUpToDate()
{
    m_patchBanner->setText(
        QString::fromUtf8("\xe2\x9c\x93  ALL FILES UP TO DATE"));
    m_progressBar->setValue(100);
    m_progressPct->setText("100 %");
    m_patchFile->clear();
    m_patchSize->clear();
    m_footerProgress->setText("Ready to play!");
    m_playBtn->setEnabled(true);
}

void MainWindow::onError(const QString& error)
{
    LauncherLog::error("Patch error: " + error);
    m_patchBanner->setText(
        QString::fromUtf8("\xe2\x9c\x97  ERROR"));
    m_patchFile->setText(error);
    m_footerProgress->setText("Error: " + error);
}

// ════════════════════════════════════════════════════════════════
//  Button handlers
// ════════════════════════════════════════════════════════════════
void MainWindow::onPlayClicked()  { launchGame(); }
void MainWindow::onQuitClicked()
{
    m_tray = nullptr;      // prevent closeEvent from hiding to tray
    close();
    QApplication::quit();  // ensure event loop exits
}

void MainWindow::onDontShowClicked()
{
    m_patchPanel->setVisible(false);
    m_config->setShowPatchNotes(false);
}

// ════════════════════════════════════════════════════════════════
//  Settings / Retry / Server status
// ════════════════════════════════════════════════════════════════
void MainWindow::onSettingsClicked()
{
    SettingsDialog dlg(m_config, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_patchMgr->setManifestUrl(m_config->manifestUrl());
        m_patchMgr->setBaseDownloadUrl(m_config->baseDownloadUrl());
        m_patchMgr->setGameDirectory(m_config->gameDirectory());
        m_serverStatus->setUrl(m_config->manifestUrl());
        m_patchPanel->setVisible(m_config->showPatchNotes());
    }
}

void MainWindow::onRetryClicked()
{
    LauncherLog::info("Retry clicked");
    m_retryBtn->setVisible(false);
    m_progressBar->setValue(0);
    m_progressPct->setText("0 %");
    m_patchBanner->setText("CHECKING FOR UPDATES...");
    m_footerProgress->setText("Retrying...");
    m_patchFile->clear();
    m_patchSize->clear();
    m_patchMgr->checkForUpdates();
}

void MainWindow::onServerStatusChanged(bool online, const QString& /*message*/)
{
    if (online) {
        m_serverDot->setStyleSheet(
            "background:#4a8c3f; border-radius:5px; border:1px solid #7bc86c;");
        m_serverText->setText("ONLINE");
        m_serverText->setStyleSheet(
            "color:#7bc86c; font-size:9px; font-weight:bold; letter-spacing:1px;");
    } else {
        m_serverDot->setStyleSheet(
            "background:#8b2020; border-radius:5px; border:1px solid #c04040;");
        m_serverText->setText("OFFLINE");
        m_serverText->setStyleSheet(
            "color:#c04040; font-size:9px; font-weight:bold; letter-spacing:1px;");
    }
}

// ════════════════════════════════════════════════════════════════
//  Game launch
// ════════════════════════════════════════════════════════════════
void MainWindow::launchGame()
{
    QString gameDir = m_config->gameDirectory();
    // Resolve relative paths against the application directory
    if (QDir::isRelativePath(gameDir))
        gameDir = QCoreApplication::applicationDirPath() + "/" + gameDir;

    const QString exe = gameDir + "/" + m_config->gameExecutable();

    if (!QFileInfo::exists(exe)) {
        m_footerProgress->setText("Error: game executable not found!");
        LauncherLog::error("Game exe not found: " + exe);
        return;
    }

    #ifdef Q_OS_WIN
    // Use CREATE_NEW_CONSOLE so console apps get a visible window
    QProcess proc;
    proc.setProgram(exe);
    proc.setWorkingDirectory(QFileInfo(exe).absolutePath());
    proc.setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *args) {
            args->flags |= CREATE_NEW_CONSOLE;
        });
    proc.startDetached();
#else
    QProcess::startDetached(exe, {}, QFileInfo(exe).absolutePath());
#endif
    LauncherLog::info("Game launched: " + exe);

    if (m_config->minimizeOnPlay())
        showMinimized();
    else
        close();
}

// ════════════════════════════════════════════════════════════════
//  Tray & News
// ════════════════════════════════════════════════════════════════
void MainWindow::onTrayShowRequested()
{
    showNormal();
    activateWindow();
    raise();
}

void MainWindow::onNewsLoaded(int count)
{
    LauncherLog::info(QStringLiteral("Loaded %1 news entries").arg(count));
}
