#pragma once

#include <QMainWindow>
#include <QString>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QWidget;
class Streamer;
class MprisBridge;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

private slots:
    void onModeChanged(int index);
    void onRefreshDevices();
    void onConnectWireless();
    void onToggleStream();
    void onStreamRunningChanged(bool running);
    void onSavePrefs();

private:
    void loadPrefs();
    void stopAll();
    bool runAdbForward(const QString& serial, quint16 port, bool enable);

    QComboBox*   m_modeCombo = nullptr;
    QWidget*     m_wirelessBox = nullptr;
    QLineEdit*   m_wirelessEdit = nullptr;
    QPushButton* m_connectBtn = nullptr;

    QWidget*     m_directBox = nullptr;
    QLineEdit*   m_directEdit = nullptr;

    QWidget*     m_devicesBox = nullptr;
    QComboBox*   m_deviceCombo = nullptr;
    QPushButton* m_refreshBtn = nullptr;

    QLineEdit*   m_portEdit = nullptr;
    QComboBox*   m_profileCombo = nullptr;
    QCheckBox*   m_silenceCheck = nullptr;
    QCheckBox*   m_mprisCheck = nullptr;

    QLabel*      m_nowPlayingLabel = nullptr;
    QLabel*      m_statusLabel = nullptr;
    QPushButton* m_startBtn = nullptr;

    Streamer*    m_streamer = nullptr;
    MprisBridge* m_mpris = nullptr;

    QString      m_forwardedSerial;
    quint16      m_forwardedPort = 0;
    bool         m_hasForward = false;
};
