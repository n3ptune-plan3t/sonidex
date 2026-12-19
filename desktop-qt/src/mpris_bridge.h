#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QTcpSocket>
#include <QVariantMap>

// Event-driven MPRIS2 <-> Android MediaBridge client (port + 1).
// Zero polling timers: subscribes to D-Bus PropertiesChanged / NameOwnerChanged
// signals and forwards compact metadata + capped 256x256 JPEG artwork only when
// the track changes. Executes 1-byte Prev/PlayPause/Next commands from Android.
class MprisBridge : public QObject {
    Q_OBJECT
public:
    explicit MprisBridge(QObject* parent = nullptr);
    ~MprisBridge() override;

    void start(const QString& host, quint16 ctrlPort);
    void stop();

signals:
    void nowPlayingChanged(const QString& summary);

private slots:
    void onSocketConnected();
    void onSocketReadyRead();
    void onSocketDisconnected();
    void onPropertiesChanged(const QString& iface, const QVariantMap& changed,
                             const QStringList& invalidated);
    void onNameOwnerChanged(const QString& name, const QString& oldOwner,
                            const QString& newOwner);

private:
    void findActivePlayer();
    void subscribePlayer(const QString& service);
    void queryAndPushState();
    void sendFrame(quint8 type, const QByteArray& payload);
    void fetchAndSendArt(const QString& artUrl);
    void invokePlayerMethod(const QString& method);

    bool m_active = false;
    QString m_host;
    quint16 m_port = 8081;

    QTcpSocket* m_sock = nullptr;
    QNetworkAccessManager* m_net = nullptr;

    QString m_playerService;
    QString m_lastTitle;
    QString m_lastArtist;
    QString m_lastAlbum;
    QString m_lastArtUrl;
    bool    m_lastPlaying = false;
};
