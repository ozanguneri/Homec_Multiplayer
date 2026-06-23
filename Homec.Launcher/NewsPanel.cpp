#include "NewsPanel.h"

#include <QVBoxLayout>
#include <QScrollArea>
#include <QLabel>
#include <QFrame>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

// ────────────────────────────────────────────────────────────────
NewsPanel::NewsPanel(QWidget* parent)
	: QWidget(parent)
	, m_nam(new QNetworkAccessManager(this))
{
	auto* root = new QVBoxLayout(this);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);

	// Title
	auto* titleLbl = new QLabel(
		QString::fromUtf8("\xf0\x9f\x93\x9c  NEWS & UPDATES"));
	titleLbl->setObjectName("newsPanelTitle");
	titleLbl->setAlignment(Qt::AlignCenter);
	titleLbl->setFixedHeight(28);
	root->addWidget(titleLbl);

	auto* sep = new QFrame;
	sep->setFrameShape(QFrame::HLine);
	sep->setObjectName("goldSep");
	sep->setFixedHeight(1);
	root->addWidget(sep);

	// Scroll area
	m_scroll = new QScrollArea;
	m_scroll->setObjectName("newsScroll");
	m_scroll->setWidgetResizable(true);
	m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

	auto* inner = new QWidget;
	m_cardLayout = new QVBoxLayout(inner);
	m_cardLayout->setContentsMargins(6, 6, 6, 6);
	m_cardLayout->setSpacing(8);
	m_cardLayout->addStretch();

	m_scroll->setWidget(inner);
	root->addWidget(m_scroll, 1);
}

// ────────────────────────────────────────────────────────────────
void NewsPanel::setUrl(const QString& url)
{
	m_url = url;
}

void NewsPanel::refresh()
{
	if (m_url.isEmpty())
		return;

	QUrl url(m_url);
	QNetworkRequest req(url);

	req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	QNetworkReply* reply = m_nam->get(req);

	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		reply->deleteLater();

		if (reply->error() != QNetworkReply::NoError) {
			emit fetchError(reply->errorString());
			return;
		}

		const QByteArray data = reply->readAll();
		const QJsonDocument doc = QJsonDocument::fromJson(data);
		if (!doc.isObject()) {
			emit fetchError("Invalid news format.");
			return;
		}

		const QJsonArray arr = doc.object().value("news").toArray();
		QVector<NewsEntry> entries;
		entries.reserve(arr.size());

		for (const QJsonValue& val : arr) {
			const QJsonObject obj = val.toObject();
			NewsEntry e;
			e.title = obj.value("title").toString();
			e.date = obj.value("date").toString();
			e.body = obj.value("body").toString();
			e.type = obj.value("type").toString("info");
			entries.append(e);
		}

		buildCards(entries);
		emit loaded(entries.size());
		});
}

// ────────────────────────────────────────────────────────────────
void NewsPanel::buildCards(const QVector<NewsEntry>& entries)
{
	// Remove old cards
	while (m_cardLayout->count() > 1) {   // keep the trailing stretch
		QLayoutItem* item = m_cardLayout->takeAt(0);
		if (item->widget())
			item->widget()->deleteLater();
		delete item;
	}

	for (const auto& entry : entries)
		m_cardLayout->insertWidget(m_cardLayout->count() - 1, createCard(entry));
}

QWidget* NewsPanel::createCard(const NewsEntry& entry)
{
	auto* card = new QWidget;
	card->setObjectName("newsCard");
	auto* v = new QVBoxLayout(card);
	v->setContentsMargins(10, 8, 10, 8);
	v->setSpacing(4);

	// Type badge colour
	QString badgeColor = "#a89878";
	if (entry.type == "patch")
		badgeColor = "#7bc86c";
	else if (entry.type == "event")
		badgeColor = "#d4af37";

	// Header row: badge + date
	auto* header = new QHBoxLayout;
	auto* badge = new QLabel(entry.type.toUpper());
	badge->setStyleSheet(
		QStringLiteral("color:%1; font-size:8px; font-weight:bold; "
			"letter-spacing:1px; background:rgba(0,0,0,80); "
			"border-radius:2px; padding:1px 5px;")
		.arg(badgeColor));
	auto* dateLbl = new QLabel(entry.date);
	dateLbl->setStyleSheet("color:#5a4a2a; font-size:9px;");
	dateLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	header->addWidget(badge);
	header->addStretch();
	header->addWidget(dateLbl);
	v->addLayout(header);

	// Title
	auto* title = new QLabel(entry.title);
	title->setStyleSheet("color:#d4af37; font-size:11px; font-weight:bold;");
	title->setWordWrap(true);
	v->addWidget(title);

	// Body
	auto* body = new QLabel(entry.body);
	body->setStyleSheet("color:#c8b898; font-size:10px;");
	body->setWordWrap(true);
	v->addWidget(body);

	return card;
}
