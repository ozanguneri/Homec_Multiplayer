#pragma once

#include <QWidget>
#include <QPixmap>
#include <QPoint>
#include <QVector>

class QLabel;
class QProgressBar;
class QTimer;
class PatchManager;
class FantasyButton;
class LauncherConfig;
class ServerStatus;
class TrayManager;
class NewsPanel;

/// Main application window – frameless, custom-painted dark-fantasy launcher.
class MainWindow : public QWidget
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void timerEvent(QTimerEvent* event) override;

private slots:
    // Patch lifecycle
    void onManifestLoaded(const QString& version, int fileCount);
    void onValidationComplete(int filesToUpdate);
    void onDownloadProgress(qint64 downloaded, qint64 total, int percent);
    void onDownloadFileStarted(const QString& fileName);
    void onPatchComplete(bool success);
    void onUpToDate();
    void onError(const QString& error);

    // Button actions
    void onPlayClicked();
    void onQuitClicked();
    void onDontShowClicked();
    void onSettingsClicked();
    void onRetryClicked();
    void onServerStatusChanged(bool online, const QString& message);
    void onTrayShowRequested();
    void onNewsLoaded(int count);

private:
    void setupUI();
    void applyStyles();
    void launchGame();

    // Frameless drag state
    QPoint m_dragPos;
    bool   m_dragging = false;

    // Asset pixmaps (loaded on construction, fallback if missing)
    QPixmap m_background;
    QPixmap m_characterArt;

    // ── Top bar ───────────────────────────────
    QLabel*        m_titleLabel   = nullptr;
    QLabel*        m_welcomeLabel = nullptr;
    FantasyButton* m_settingsBtn  = nullptr;
    FantasyButton* m_minimizeBtn  = nullptr;
    FantasyButton* m_closeBtn     = nullptr;

    // ── Left menu ─────────────────────────────
    FantasyButton* m_websiteBtn = nullptr;
    FantasyButton* m_forumBtn   = nullptr;
    FantasyButton* m_socialBtn  = nullptr;
    FantasyButton* m_voteBtn    = nullptr;

    // ── Patch panel ───────────────────────────
    QWidget*       m_patchPanel   = nullptr;
    QLabel*        m_patchTitle   = nullptr;
    QLabel*        m_patchBanner  = nullptr;
    QLabel*        m_patchVersion = nullptr;
    QProgressBar*  m_progressBar  = nullptr;
    QLabel*        m_progressPct  = nullptr;
    QLabel*        m_patchFile    = nullptr;
    QLabel*        m_patchSize    = nullptr;
    FantasyButton* m_dontShowBtn  = nullptr;

    // ── Bottom bar ────────────────────────────
    FantasyButton* m_playBtn        = nullptr;
    FantasyButton* m_quitBtn        = nullptr;
    QLabel*        m_footerProgress = nullptr;
    QLabel*        m_footerVersion  = nullptr;

    // ── Character art area ────────────────────
    QLabel* m_characterLabel = nullptr;

    // ── Server status ─────────────────────────
    QLabel*        m_serverDot  = nullptr;
    QLabel*        m_serverText = nullptr;

    // ── Retry (visible on patch failure) ──────
    FantasyButton* m_retryBtn = nullptr;

    // ── Footer links ──────────────────────────
    FantasyButton* m_supportBtn = nullptr;
    FantasyButton* m_forumsBtn  = nullptr;

    // ── Config & services ─────────────────────
    LauncherConfig* m_config       = nullptr;
    ServerStatus*   m_serverStatus = nullptr;
    PatchManager*   m_patchMgr     = nullptr;
    TrayManager*    m_tray         = nullptr;
    NewsPanel*      m_newsPanel    = nullptr;

    // ── Particle system (gold dust) ───────────
    struct Particle {
        float x, y;
        float vx, vy;
        float alpha;
        float alphaSpeed;
        float size;
    };
    QVector<Particle> m_particles;
    int m_particleTimerId = 0;
};
