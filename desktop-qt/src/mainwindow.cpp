#include "mainwindow.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include <QWidget>

#include "mpris_bridge.h"
#include "streamer.h"

namespace {

enum ConnMode {
    ModeUSB = 0,
    ModeWirelessADB = 1,
    ModeWiFiDirect = 2,
};

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Sonidex Streamer"));

    auto* central = new QWidget(this);
    auto* lay = new QVBoxLayout(central);
    lay->setContentsMargins(16, 16, 16, 16);
    lay->setSpacing(6);

    auto* title = new QLabel(QStringLiteral("Sonidex Streamer"), central);
    QFont tf = title->font();
    tf.setPointSize(tf.pointSize() + 4);
    tf.setBold(true);
    title->setFont(tf);
    title->setAlignment(Qt::AlignHCenter);
    lay->addWidget(title);

    lay->addSpacing(8);
    lay->addWidget(new QLabel(QStringLiteral("Connection Mode:"), central));
    m_modeCombo = new QComboBox(central);
    m_modeCombo->addItems({
        QStringLiteral("USB / ADB"),
        QStringLiteral("Wireless ADB"),
        QStringLiteral("WiFi Direct (No ADB)"),
    });
    lay->addWidget(m_modeCombo);

    // Wireless ADB section
    m_wirelessBox = new QWidget(central);
    auto* wLay = new QVBoxLayout(m_wirelessBox);
    wLay->setContentsMargins(0, 6, 0, 0);
    wLay->setSpacing(4);
    wLay->addWidget(new QLabel(QStringLiteral("Device ip:port (Wireless debugging):"), m_wirelessBox));
    m_wirelessEdit = new QLineEdit(m_wirelessBox);
    m_wirelessEdit->setPlaceholderText(QStringLiteral("192.168.1.42:5555"));
    wLay->addWidget(m_wirelessEdit);
    m_connectBtn = new QPushButton(QStringLiteral("Connect"), m_wirelessBox);
    wLay->addWidget(m_connectBtn);
    lay->addWidget(m_wirelessBox);

    // WiFi Direct section
    m_directBox = new QWidget(central);
    auto* dLay = new QVBoxLayout(m_directBox);
    dLay->setContentsMargins(0, 6, 0, 0);
    dLay->setSpacing(4);
    dLay->addWidget(new QLabel(QStringLiteral("Phone IP address (same WiFi network):"), m_directBox));
    m_directEdit = new QLineEdit(m_directBox);
    m_directEdit->setPlaceholderText(QStringLiteral("192.168.1.42"));
    dLay->addWidget(m_directEdit);
    lay->addWidget(m_directBox);

    // ADB device list section
    m_devicesBox = new QWidget(central);
    auto* devLay = new QVBoxLayout(m_devicesBox);
    devLay->setContentsMargins(0, 6, 0, 0);
    devLay->setSpacing(4);
    devLay->addWidget(new QLabel(QStringLiteral("Android Target Device:"), m_devicesBox));
    m_deviceCombo = new QComboBox(m_devicesBox);
    devLay->addWidget(m_deviceCombo);
    m_refreshBtn = new QPushButton(QStringLiteral("Refresh Devices"), m_devicesBox);
    devLay->addWidget(m_refreshBtn);
    lay->addWidget(m_devicesBox);

    // Port
    lay->addSpacing(6);
    lay->addWidget(new QLabel(QStringLiteral("Port (media control uses port + 1):"), central));
    m_portEdit = new QLineEdit(QStringLiteral("8080"), central);
    m_portEdit->setMaxLength(5);
    lay->addWidget(m_portEdit);

    // Latency / power profile
    lay->addSpacing(6);
    lay->addWidget(new QLabel(QStringLiteral("Latency / power profile:"), central));
    m_profileCombo = new QComboBox(central);
    m_profileCombo->addItems({
        QStringLiteral("Low latency (10 ms)"),
        QStringLiteral("Balanced (20 ms)"),
        QStringLiteral("Battery saver (40 ms)"),
    });
    lay->addWidget(m_profileCombo);

    m_silenceCheck = new QCheckBox(QStringLiteral("Pause sending while silent (saves power)"), central);
    m_silenceCheck->setChecked(true);
    lay->addWidget(m_silenceCheck);

    m_mprisCheck = new QCheckBox(QStringLiteral("Send artwork & media controls (MPRIS2)"), central);
    m_mprisCheck->setChecked(true);
    lay->addWidget(m_mprisCheck);

    m_nowPlayingLabel = new QLabel(central);
    m_nowPlayingLabel->setWordWrap(true);
    m_nowPlayingLabel->setVisible(false);
    lay->addWidget(m_nowPlayingLabel);

    lay->addSpacing(8);
    m_statusLabel = new QLabel(QStringLiteral("Ready"), central);
    m_statusLabel->setWordWrap(true);
    lay->addWidget(m_statusLabel);

    m_startBtn = new QPushButton(QStringLiteral("Start Streaming"), central);
    m_startBtn->setDefault(true);
    lay->addWidget(m_startBtn);

    lay->addStretch(1);
    setCentralWidget(central);
    setMinimumWidth(360);

    m_streamer = new Streamer(this);
    m_mpris = new MprisBridge(this);

    connect(m_modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onModeChanged);
    connect(m_refreshBtn, &QPushButton::clicked, this, &MainWindow::onRefreshDevices);
    connect(m_connectBtn, &QPushButton::clicked, this, &MainWindow::onConnectWireless);
    connect(m_startBtn, &QPushButton::clicked, this, &MainWindow::onToggleStream);
    connect(m_profileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onSavePrefs);
    connect(m_silenceCheck, &QCheckBox::toggled, this, &MainWindow::onSavePrefs);
    connect(m_mprisCheck, &QCheckBox::toggled, this, &MainWindow::onSavePrefs);

    connect(m_streamer, &Streamer::statusChanged, m_statusLabel, &QLabel::setText);
    connect(m_streamer, &Streamer::runningChanged, this, &MainWindow::onStreamRunningChanged);
    connect(m_mpris, &MprisBridge::nowPlayingChanged, this, [this](const QString& summary) {
        if (summary.isEmpty()) {
            m_nowPlayingLabel->setVisible(false);
            m_nowPlayingLabel->clear();
        } else {
            m_nowPlayingLabel->setText(QStringLiteral("Now playing: ") + summary);
            m_nowPlayingLabel->setVisible(true);
        }
    });

    loadPrefs();
    onModeChanged(m_modeCombo->currentIndex());
    onRefreshDevices();
}

MainWindow::~MainWindow() {
    stopAll();
}

void MainWindow::loadPrefs() {
    QSettings s(QSettings::IniFormat, QSettings::UserScope,
                QStringLiteral("sonidex"), QStringLiteral("sonidex-qt"));
    const int prof = s.value(QStringLiteral("profile"), 0).toInt();
    if (prof >= 0 && prof < m_profileCombo->count()) {
        m_profileCombo->setCurrentIndex(prof);
    }
    m_silenceCheck->setChecked(s.value(QStringLiteral("silence_suppress"), true).toBool());
    m_mprisCheck->setChecked(s.value(QStringLiteral("mpris_enabled"), true).toBool());
    m_portEdit->setText(s.value(QStringLiteral("port"), QStringLiteral("8080")).toString());
}

void MainWindow::onSavePrefs() {
    QSettings s(QSettings::IniFormat, QSettings::UserScope,
                QStringLiteral("sonidex"), QStringLiteral("sonidex-qt"));
    s.setValue(QStringLiteral("profile"), m_profileCombo->currentIndex());
    s.setValue(QStringLiteral("silence_suppress"), m_silenceCheck->isChecked());
    s.setValue(QStringLiteral("mpris_enabled"), m_mprisCheck->isChecked());
    s.setValue(QStringLiteral("port"), m_portEdit->text().trimmed());
}

void MainWindow::onModeChanged(int index) {
    m_wirelessBox->setVisible(index == ModeWirelessADB);
    m_directBox->setVisible(index == ModeWiFiDirect);
    m_devicesBox->setVisible(index != ModeWiFiDirect);
}

void MainWindow::onRefreshDevices() {
    m_refreshBtn->setEnabled(false);
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc](int exitCode, QProcess::ExitStatus) {
                proc->deleteLater();
                m_refreshBtn->setEnabled(true);
                m_deviceCombo->clear();
                if (exitCode != 0) {
                    m_statusLabel->setText(QStringLiteral("adb not found in PATH."));
                    return;
                }
                const QString out = QString::fromUtf8(proc->readAllStandardOutput());
                const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                for (int i = 1; i < lines.size(); ++i) {
                    const QStringList cols = lines[i].simplified().split(QLatin1Char(' '));
                    if (cols.size() >= 2 && cols[1] == QStringLiteral("device")) {
                        m_deviceCombo->addItem(cols[0]);
                    }
                }
                m_statusLabel->setText(m_deviceCombo->count() > 0
                                           ? QStringLiteral("Select target device.")
                                           : QStringLiteral("No ADB devices found."));
            });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError) {
        proc->deleteLater();
        m_refreshBtn->setEnabled(true);
        m_statusLabel->setText(QStringLiteral("adb not found in PATH."));
    });
    proc->start(QStringLiteral("adb"), {QStringLiteral("devices")});
}

void MainWindow::onConnectWireless() {
    const QString addr = m_wirelessEdit->text().trimmed();
    if (addr.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Enter the device's ip:port first."));
        return;
    }
    m_connectBtn->setEnabled(false);
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc](int exitCode, QProcess::ExitStatus) {
                proc->deleteLater();
                m_connectBtn->setEnabled(true);
                const QString out = QString::fromUtf8(
                    proc->readAllStandardOutput() + proc->readAllStandardError()).toLower();
                if (exitCode != 0 || out.contains(QStringLiteral("unable to connect"))
                    || out.contains(QStringLiteral("failed"))) {
                    m_statusLabel->setText(QStringLiteral("Wireless adb connect failed."));
                    return;
                }
                m_statusLabel->setText(QStringLiteral("Connected. Select the device below."));
                onRefreshDevices();
            });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError) {
        proc->deleteLater();
        m_connectBtn->setEnabled(true);
        m_statusLabel->setText(QStringLiteral("adb not found in PATH."));
    });
    proc->start(QStringLiteral("adb"), {QStringLiteral("connect"), addr});
}

bool MainWindow::runAdbForward(const QString& serial, quint16 port, bool enable) {
    auto fwdOne = [&](quint16 p) {
        QProcess proc;
        QStringList args = {QStringLiteral("-s"), serial, QStringLiteral("forward")};
        if (!enable) {
            args << QStringLiteral("--remove");
        }
        args << (QStringLiteral("tcp:") + QString::number(p));
        if (enable) {
            args << (QStringLiteral("tcp:") + QString::number(p));
        }
        proc.start(QStringLiteral("adb"), args);
        return proc.waitForFinished(5000) && proc.exitCode() == 0;
    };

    bool ok = fwdOne(port);
    if (port < 65535) {
        fwdOne(static_cast<quint16>(port + 1)); // best-effort control side-channel
    }
    return ok;
}

void MainWindow::onToggleStream() {
    if (m_streamer->isRunning()) {
        stopAll();
        m_statusLabel->setText(QStringLiteral("Stream stopped."));
        return;
    }

    onSavePrefs();
    bool ok = false;
    const int portInt = m_portEdit->text().trimmed().toInt(&ok);
    if (!ok || portInt < 1 || portInt > 65535) {
        m_statusLabel->setText(QStringLiteral("Port must be 1-65535."));
        return;
    }
    const auto port = static_cast<quint16>(portInt);
    const int mode = m_modeCombo->currentIndex();

    QString host;
    if (mode == ModeWiFiDirect) {
        host = m_directEdit->text().trimmed();
        if (host.isEmpty()) {
            m_statusLabel->setText(QStringLiteral("Enter the phone's IP address."));
            return;
        }
    } else {
        const QString serial = m_deviceCombo->currentText().trimmed();
        if (!serial.isEmpty()) {
            if (!runAdbForward(serial, port, true)) {
                m_statusLabel->setText(QStringLiteral("ADB forward failed. Check USB debugging."));
                return;
            }
            m_forwardedSerial = serial;
            m_forwardedPort = port;
            m_hasForward = true;
        }
        host = QStringLiteral("127.0.0.1");
    }

    StreamParams p;
    p.host = host;
    p.port = port;
    p.profile = static_cast<LatencyProfile>(m_profileCombo->currentIndex());
    p.suppressSilence = m_silenceCheck->isChecked();
    m_streamer->start(p);

    if (m_mprisCheck->isChecked() && port < 65535) {
        m_mpris->start(host, static_cast<quint16>(port + 1));
    }
}

void MainWindow::stopAll() {
    if (m_mpris) {
        m_mpris->stop();
    }
    if (m_streamer) {
        m_streamer->stop();
    }
    if (m_hasForward) {
        runAdbForward(m_forwardedSerial, m_forwardedPort, false);
        m_hasForward = false;
    }
}

void MainWindow::onStreamRunningChanged(bool running) {
    m_startBtn->setText(running ? QStringLiteral("Stop Streaming")
                                : QStringLiteral("Start Streaming"));
    if (!running && m_mpris) {
        m_mpris->stop();
    }
}
