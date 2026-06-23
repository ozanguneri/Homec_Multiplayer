#pragma once

#include <QWidget>
#include <QVector>

class QNetworkAccessManager;
class QLabel;
class QVBoxLayout;
class QScrollArea;

/// Displays news / changelog entries fetched from a remote JSON endpoint.
/// JSON format:  { "news": [ { "title":"...", "date":"...", "body":"...", "type":"patch|event|info" }, ... ] }
class NewsPanel : public QWidget
{
    Q_OBJECT
public:
    explicit NewsPanel(QWidget* parent = nullptr);

    void setUrl(const QString& url);
    void refresh();

signals:
    void loaded(int entryCount);
    void fetchError(const QString& error);

private:
    struct NewsEntry
    {
        QString title;
        QString date;
        QString body;
        QString type;   // "patch", "event", "info"
    };

    void buildCards(const QVector<NewsEntry>& entries);
    QWidget* createCard(const NewsEntry& entry);

    QNetworkAccessManager* m_nam  = nullptr;
    QScrollArea*           m_scroll = nullptr;
    QVBoxLayout*           m_cardLayout = nullptr;
    QString                m_url;
};
