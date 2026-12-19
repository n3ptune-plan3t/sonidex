#include "mpris_bridge.h"

#include <QBuffer>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QtEndian>

namespace {

constexpr quint8 kTypeMeta     = 0x01;
constexpr quint8 kTypeArt      = 0x02;
constexpr quint8 kTypeClearArt = 0x03;

constexpr quint8 kCmdPlayPause = 0x10;
constexpr quint8 kCmdNext      = 0x11;
constexpr quint8 kCmdPrev      = 0x12;

constexpr int kMaxArtDim = 256;

const QString kMprisPrefix = QStringLiteral("org.mpris.MediaPlayer2.");
const QString kMprisPath   = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPlayerIface = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString kPropsIface  = QStringLiteral("org.freedesktop.DBus.Properties");

QByteArray encodeCappedJpeg(const QImage& img) {
    if (img.isNull()) {
        return {};
    }
    QImage scaled = (img.width() > kMaxArtDim || img.height() > kMaxArtDim)
                        ? img.scaled(kMaxArtDim, kMaxArtDim,
                                     Qt::KeepAspectRatio, Qt::SmoothTransformation)
                        : img;
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    scaled.save(&buf, "JPEG", 80);
    return out;
}

} // namespace

MprisBridge::MprisBridge(QObject* parent) : QObject(parent) {
    QDBusConnection::sessionBus().connect(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("NameOwnerChanged"),
        this,
        SLOT(onNameOwnerChanged(QString,QString,QString)));
}

MprisBridge::~MprisBridge() {
    stop();
}

void MprisBridge::start(const QString& host, quint16 ctrlPort) {
    stop();
    m_active = true;
    m_host = host;
    m_port = ctrlPort;
    m_lastArtUrl.clear();

    if (!m_sock) {
        m_sock = new QTcpSocket(this);
        m_sock->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        connect(m_sock, &QTcpSocket::connected, this, &MprisBridge::onSocketConnected);
        connect(m_sock, &QTcpSocket::readyRead, this, &MprisBridge::onSocketReadyRead);
        connect(m_sock, &QTcpSocket::disconnected, this, &MprisBridge::onSocketDisconnected);
    }
    m_sock->connectToHost(m_host, m_port);
    findActivePlayer();
}

void MprisBridge::stop() {
    m_active = false;
    if (m_sock) {
        m_sock->abort();
    }
    m_lastArtUrl.clear();
    emit nowPlayingChanged(QString());
}

void MprisBridge::onSocketConnected() {
    m_lastArtUrl.clear();
    queryAndPushState();
}

void MprisBridge::onSocketDisconnected() {
    // Side-channel is optional; we don't spin a reconnect timer to keep CPU idle.
}

void MprisBridge::onSocketReadyRead() {
    if (!m_sock) {
        return;
    }
    const QByteArray data = m_sock->readAll();
    for (char c : data) {
        const auto cmd = static_cast<quint8>(c);
        if (cmd == kCmdPlayPause) {
            invokePlayerMethod(QStringLiteral("PlayPause"));
        } else if (cmd == kCmdNext) {
            invokePlayerMethod(QStringLiteral("Next"));
        } else if (cmd == kCmdPrev) {
            invokePlayerMethod(QStringLiteral("Previous"));
        }
    }
}

void MprisBridge::onNameOwnerChanged(const QString& name,
                                     const QString& /*oldOwner*/,
                                     const QString& newOwner) {
    if (!m_active || !name.startsWith(kMprisPrefix)) {
        return;
    }
    if (!newOwner.isEmpty() && m_playerService.isEmpty()) {
        subscribePlayer(name);
        queryAndPushState();
    } else if (newOwner.isEmpty() && name == m_playerService) {
        m_playerService.clear();
        m_lastArtUrl.clear();
        findActivePlayer();
    }
}

void MprisBridge::onPropertiesChanged(const QString& iface,
                                      const QVariantMap& /*changed*/,
                                      const QStringList& /*invalidated*/) {
    if (!m_active || iface != kPlayerIface) {
        return;
    }
    queryAndPushState();
}

void MprisBridge::findActivePlayer() {
    auto* dbusIface = QDBusConnection::sessionBus().interface();
    if (!dbusIface) {
        return;
    }
    QDBusReply<QStringList> reply = dbusIface->registeredServiceNames();
    if (!reply.isValid()) {
        return;
    }
    QString fallback;
    for (const QString& svc : reply.value()) {
        if (!svc.startsWith(kMprisPrefix)) {
            continue;
        }
        if (fallback.isEmpty()) {
            fallback = svc;
        }
        QDBusInterface props(svc, kMprisPath, kPropsIface, QDBusConnection::sessionBus());
        QDBusReply<QVariant> st = props.call(QStringLiteral("Get"), kPlayerIface,
                                             QStringLiteral("PlaybackStatus"));
        if (st.isValid() && st.value().toString() == QStringLiteral("Playing")) {
            subscribePlayer(svc);
            queryAndPushState();
            return;
        }
    }
    if (!fallback.isEmpty()) {
        subscribePlayer(fallback);
        queryAndPushState();
    }
}

void MprisBridge::subscribePlayer(const QString& service) {
    if (m_playerService == service) {
        return;
    }
    if (!m_playerService.isEmpty()) {
        QDBusConnection::sessionBus().disconnect(
            m_playerService, kMprisPath, kPropsIface, QStringLiteral("PropertiesChanged"),
            this, SLOT(onPropertiesChanged(QString,QVariantMap,QStringList)));
    }
    m_playerService = service;
    QDBusConnection::sessionBus().connect(
        m_playerService, kMprisPath, kPropsIface, QStringLiteral("PropertiesChanged"),
        this, SLOT(onPropertiesChanged(QString,QVariantMap,QStringList)));
}

void MprisBridge::queryAndPushState() {
    if (!m_active || m_playerService.isEmpty()) {
        emit nowPlayingChanged(QString());
        return;
    }

    QDBusInterface props(m_playerService, kMprisPath, kPropsIface, QDBusConnection::sessionBus());
    QDBusReply<QVariantMap> all = props.call(QStringLiteral("GetAll"), kPlayerIface);
    if (!all.isValid()) {
        return;
    }
    const QVariantMap map = all.value();
    const QString statusStr = map.value(QStringLiteral("PlaybackStatus")).toString();
    const bool playing = (statusStr == QStringLiteral("Playing"));

    QVariantMap meta;
    const QVariant metaVar = map.value(QStringLiteral("Metadata"));
    if (metaVar.canConvert<QDBusArgument>()) {
        metaVar.value<QDBusArgument>() >> meta;
    } else if (metaVar.canConvert<QVariantMap>()) {
        meta = metaVar.toMap();
    }

    const QString title  = meta.value(QStringLiteral("xesam:title")).toString();
    const QStringList artists = meta.value(QStringLiteral("xesam:artist")).toStringList();
    const QString artist = artists.join(QStringLiteral(", "));
    const QString album  = meta.value(QStringLiteral("xesam:album")).toString();
    const QString artUrl = meta.value(QStringLiteral("mpris:artUrl")).toString();

    m_lastTitle = title;
    m_lastArtist = artist;
    m_lastAlbum = album;
    m_lastPlaying = playing;

    if (!title.isEmpty()) {
        emit nowPlayingChanged(artist.isEmpty() ? title : (title + QStringLiteral(" — ") + artist));
    } else {
        emit nowPlayingChanged(QString());
    }

    if (m_sock && m_sock->state() == QAbstractSocket::ConnectedState) {
        QJsonObject obj;
        obj.insert(QStringLiteral("title"), title);
        obj.insert(QStringLiteral("artist"), artist);
        obj.insert(QStringLiteral("album"), album);
        obj.insert(QStringLiteral("playing"), playing);
        sendFrame(kTypeMeta, QJsonDocument(obj).toJson(QJsonDocument::Compact));

        if (artUrl != m_lastArtUrl) {
            m_lastArtUrl = artUrl;
            fetchAndSendArt(artUrl);
        }
    }
}

void MprisBridge::fetchAndSendArt(const QString& artUrl) {
    if (artUrl.isEmpty()) {
        sendFrame(kTypeClearArt, {});
        return;
    }
    const QUrl url(artUrl);
    if (url.isLocalFile()) {
        QImage img(url.toLocalFile());
        const QByteArray jpg = encodeCappedJpeg(img);
        if (!jpg.isEmpty()) {
            sendFrame(kTypeArt, jpg);
        } else {
            sendFrame(kTypeClearArt, {});
        }
        return;
    }
    if (url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https")) {
        if (!m_net) {
            m_net = new QNetworkAccessManager(this);
        }
        QNetworkReply* reply = m_net->get(QNetworkRequest(url));
        const QString expectedUrl = artUrl;
        connect(reply, &QNetworkReply::finished, this, [this, reply, expectedUrl]() {
            reply->deleteLater();
            if (!m_active || m_lastArtUrl != expectedUrl || reply->error() != QNetworkReply::NoError) {
                return;
            }
            QImage img;
            img.loadFromData(reply->readAll());
            const QByteArray jpg = encodeCappedJpeg(img);
            if (!jpg.isEmpty()) {
                sendFrame(kTypeArt, jpg);
            }
        });
    }
}

void MprisBridge::sendFrame(quint8 type, const QByteArray& payload) {
    if (!m_sock || m_sock->state() != QAbstractSocket::ConnectedState) {
        return;
    }
    QByteArray header;
    header.resize(5);
    header[0] = static_cast<char>(type);
    qToBigEndian<quint32>(static_cast<quint32>(payload.size()),
                          reinterpret_cast<uchar*>(header.data() + 1));
    m_sock->write(header);
    if (!payload.isEmpty()) {
        m_sock->write(payload);
    }
}

void MprisBridge::invokePlayerMethod(const QString& method) {
    if (m_playerService.isEmpty()) {
        findActivePlayer();
    }
    if (m_playerService.isEmpty()) {
        return;
    }
    QDBusInterface player(m_playerService, kMprisPath, kPlayerIface, QDBusConnection::sessionBus());
    player.asyncCall(method);
}
