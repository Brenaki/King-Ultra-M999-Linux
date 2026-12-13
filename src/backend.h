#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantList>

#include "cli.h"
#include "device.h"

// The window's view of the mouse: what it holds, the edits not yet written,
// and whether it can be reached at all. Edits stay in the window until
// apply() writes them; every read and write runs off the GUI thread.
class Backend : public QObject {
    Q_OBJECT
    // searching, ready, missing, permission or error
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(QString connection READ connection NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    // What the last apply() did: "", "saved" or "failed" (see problem).
    Q_PROPERTY(QString outcome READ outcome NOTIFY changed)

    Q_PROPERTY(int polling READ polling NOTIFY changed)
    Q_PROPERTY(int debounce READ debounce NOTIFY changed)
    Q_PROPERTY(int liftOff READ liftOff NOTIFY changed)
    Q_PROPERTY(bool ripple READ ripple NOTIFY changed)
    Q_PROPERTY(bool angleSnap READ angleSnap NOTIFY changed)
    Q_PROPERTY(int activeStage READ activeStage NOTIFY changed)
    Q_PROPERTY(QVariantList stages READ stages NOTIFY changed)
    Q_PROPERTY(QVariantList sleep READ sleep NOTIFY changed)
    Q_PROPERTY(QVariantList buttons READ buttons NOTIFY changed)
    Q_PROPERTY(int maxDpi READ maxDpi NOTIFY changed)
    Q_PROPERTY(int dpiStep READ dpiStep NOTIFY changed)

    Q_PROPERTY(QVariantList functions READ functions CONSTANT)
    Q_PROPERTY(QVariantList pollingRates READ pollingRates CONSTANT)
    Q_PROPERTY(QVariantList debounceTimes READ debounceTimes CONSTANT)
    Q_PROPERTY(QVariantList liftOffDistances READ liftOffDistances CONSTANT)
    Q_PROPERTY(QVariantList lightSleepMinutes READ lightSleepMinutes CONSTANT)
    Q_PROPERTY(QVariantList deepSleepMinutes READ deepSleepMinutes CONSTANT)
    Q_PROPERTY(QString udevRule READ udevRule CONSTANT)

public:
    // Tests hand in a simulated mouse and no hotplug watching.
    explicit Backend(m999::Opener open = m999::openDevice, bool watchHotplug = true, QObject *parent = nullptr);
    ~Backend() override;

    QString state() const { return m_state; }
    QString problem() const { return m_problem; }
    QString connection() const { return m_connection; }
    bool busy() const { return m_busy; }
    bool dirty() const;
    QString outcome() const { return m_outcome; }

    int polling() const { return m_edit.record.polling(); }
    int debounce() const { return m_edit.record.debounce(); }
    int liftOff() const { return m_edit.record.liftOff(); }
    bool ripple() const { return m_edit.record.ripple(); }
    bool angleSnap() const { return m_edit.record.angleSnap(); }
    int activeStage() const { return m_edit.record.activeStage(); }
    QVariantList stages() const;
    QVariantList sleep() const;
    QVariantList buttons() const;
    int maxDpi() const { return m_edit.header.maxDpi; }
    int dpiStep() const { return m_edit.header.dpiStep; }

    QVariantList functions() const;
    QVariantList pollingRates() const;
    QVariantList debounceTimes() const;
    QVariantList liftOffDistances() const;
    QVariantList lightSleepMinutes() const;
    QVariantList deepSleepMinutes() const;
    QString udevRule() const { return m999::udevRule(); }

    Q_INVOKABLE void reload();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void revert();

    Q_INVOKABLE void setPolling(int hz);
    Q_INVOKABLE void setDebounce(int ms);
    Q_INVOKABLE void setLiftOff(int mm);
    Q_INVOKABLE void setRipple(bool on);
    Q_INVOKABLE void setAngleSnap(bool on);
    // which: 0 and 1 for 2.4G light and deep sleep, 2 and 3 for Bluetooth.
    Q_INVOKABLE void setSleep(int which, int minutes);
    Q_INVOKABLE void setActiveStage(int index);
    Q_INVOKABLE void setStageEnabled(int index, bool enabled);
    Q_INVOKABLE void setStageDpi(int index, int dpi);
    Q_INVOKABLE void setStageColor(int index, const QColor &color);
    Q_INVOKABLE void setButton(int button, const QString &function);

    // The function id for a key pressed in the window ("key:ctrl+c"), or ""
    // for a key the mouse can't send.
    Q_INVOKABLE QString keyFunction(int key, int modifiers) const;

signals:
    void changed();
    // A setting the mouse doesn't take, said in English for the window to
    // show; nothing changes.
    void rejected(const QString &reason);
    // An apply() that reached the mouse and checked out, or one that didn't.
    void saved();
    void failed();

private:
    struct Result {
        m999::Snapshot snapshot;
        QString connection;
        QString state;
        QString problem;
    };
    void run(std::function<Result()> work);
    void finished();
    void edit(const std::function<QString(m999::Snapshot &)> &change);
    void hotplug();

    m999::Opener m_open;
    m999::Snapshot m_device;   // what the mouse holds
    m999::Snapshot m_edit;     // what the window shows
    QString m_state = "searching";
    QString m_problem;
    QString m_connection;
    QString m_outcome;
    bool m_busy = false;
    bool m_applying = false;
    QFutureWatcher<Result> m_watcher;
    QFileSystemWatcher m_devices;
    QTimer m_settle;
};
