#include "backend.h"

#include <QtConcurrent/QtConcurrentRun>

using namespace m999;

namespace {

QVariantList toVariantList(const QList<int> &values) {
    QVariantList list;
    for (int v : values)
        list << v;
    return list;
}

} // namespace

Backend::Backend(Opener open, bool watchHotplug, QObject *parent) : QObject(parent), m_open(std::move(open)) {
    connect(&m_watcher, &QFutureWatcher<Result>::finished, this, &Backend::finished);
    // A mouse plugged in or out adds or removes its /dev/hidraw node; the
    // kernel says so through inotify, so nothing polls.
    if (watchHotplug) {
        m_settle.setSingleShot(true);
        m_settle.setInterval(400);
        connect(&m_settle, &QTimer::timeout, this, &Backend::hotplug);
        m_devices.addPath("/dev");
        connect(&m_devices, &QFileSystemWatcher::directoryChanged, &m_settle, qOverload<>(&QTimer::start));
    }
    reload();
}

Backend::~Backend() {
    m_watcher.waitForFinished();
}

bool Backend::dirty() const {
    return m_state == "ready" && (m_edit.record != m_device.record || m_edit.keymap != m_device.keymap);
}

void Backend::run(std::function<Result()> work) {
    m_busy = true;
    emit changed();
    m_watcher.setFuture(QtConcurrent::run([work = std::move(work)] {
        try {
            return work();
        } catch (const DeviceError &e) {
            Result r;
            r.problem = QString::fromStdString(e.what());
            r.state = e.kind == DeviceError::Missing ? "missing" : e.kind == DeviceError::Permission ? "permission" : "error";
            return r;
        }
    }));
}

void Backend::reload() {
    if (m_busy)
        return;
    m_applying = false;
    m_outcome.clear();
    run([open = m_open] {
        std::unique_ptr<Transport> transport = open();
        Device device(*transport);
        return Result{device.read(), transport->name(), "ready", {}};
    });
}

void Backend::apply() {
    if (m_busy || !dirty())
        return;
    m_applying = true;
    m_outcome.clear();
    run([open = m_open, before = m_device, after = m_edit] {
        std::unique_ptr<Transport> transport = open();
        Device device(*transport);
        device.write(before, after);
        return Result{device.read(), transport->name(), "ready", {}};
    });
}

void Backend::finished() {
    const Result r = m_watcher.result();
    m_busy = false;
    const bool applying = m_applying;
    m_applying = false;
    if (r.state == "ready") {
        m_device = r.snapshot;
        m_edit = r.snapshot;
        m_connection = r.connection;
        m_problem.clear();
        m_state = "ready";
        if (applying)
            m_outcome = "saved";
    } else if (applying && r.state == "error") {
        // A write that failed keeps the edits, so the user can try again.
        m_outcome = "failed";
        m_problem = r.problem;
    } else {
        m_state = r.state;
        m_problem = r.problem;
        m_outcome = applying ? "failed" : QString();
    }
    emit changed();
    if (applying && m_outcome == "saved")
        emit saved();
    else if (applying)
        emit failed();
}

void Backend::revert() {
    m_edit = m_device;
    m_outcome.clear();
    emit changed();
}

void Backend::hotplug() {
    // Ignored while the mouse is busy or holds unsaved edits: a node that
    // appears for another device must not throw them away.
    if (m_busy)
        return;
    const bool present = !findDevice().path.isEmpty();
    if (!present && m_state != "missing") {
        m_state = "missing";
        m_problem = QStringLiteral("no M999 found: plug in the mouse or its receiver");
        emit changed();
    } else if (present && m_state != "ready") {
        reload();
    }
}

void Backend::edit(const std::function<QString(Snapshot &)> &change) {
    if (m_state != "ready" || m_busy)
        return;
    Snapshot next = m_edit;
    const QString reason = change(next);
    if (!reason.isEmpty()) {
        emit rejected(reason);
        return;
    }
    m_edit = next;
    m_outcome.clear();
    emit changed();
}

QVariantList Backend::stages() const {
    QVariantList list;
    for (int i = 0; i < StageCount; ++i) {
        const Stage s = m_edit.record.stage(i);
        list << QVariantMap{{"enabled", s.enabled}, {"dpi", s.dpi}, {"color", s.color}};
    }
    return list;
}

QVariantList Backend::sleep() const {
    const Record &r = m_edit.record;
    return {r.sleep(Sleep::Wireless1), r.sleep(Sleep::Wireless2), r.sleep(Sleep::Bluetooth1), r.sleep(Sleep::Bluetooth2)};
}

QVariantList Backend::buttons() const {
    QVariantList list;
    for (const Button &b : m999::buttons())
        list << QVariantMap{{"id", b.id}, {"function", idForCode(m_edit.keymap.mid(b.index * 3, 3))}};
    return list;
}

QVariantList Backend::functions() const {
    QVariantList list;
    for (const Function &f : m999::functions())
        list << QVariantMap{{"id", f.id}, {"group", f.group}};
    return list;
}

QVariantList Backend::pollingRates() const { return toVariantList(m999::pollingRates()); }
QVariantList Backend::debounceTimes() const { return toVariantList(m999::debounceTimes()); }
QVariantList Backend::liftOffDistances() const { return toVariantList(m999::liftOffDistances()); }
QVariantList Backend::lightSleepMinutes() const { return toVariantList(sleepMinutes(1)); }
QVariantList Backend::deepSleepMinutes() const { return toVariantList(sleepMinutes(2)); }

void Backend::setPolling(int hz) { edit([=](Snapshot &s) { return s.record.setPolling(hz); }); }
void Backend::setDebounce(int ms) { edit([=](Snapshot &s) { return s.record.setDebounce(ms); }); }
void Backend::setLiftOff(int mm) { edit([=](Snapshot &s) { return s.record.setLiftOff(mm); }); }
void Backend::setRipple(bool on) { edit([=](Snapshot &s) { s.record.setRipple(on); return QString(); }); }
void Backend::setAngleSnap(bool on) { edit([=](Snapshot &s) { s.record.setAngleSnap(on); return QString(); }); }
void Backend::setActiveStage(int index) { edit([=](Snapshot &s) { return s.record.setActiveStage(index); }); }
void Backend::setStageEnabled(int index, bool on) { edit([=](Snapshot &s) { return s.record.setStageEnabled(index, on); }); }
void Backend::setStageColor(int index, const QColor &color) {
    edit([=](Snapshot &s) { return s.record.setStageColor(index, color); });
}

void Backend::setStageDpi(int index, int dpi) {
    edit([=](Snapshot &s) { return s.record.setStageDpi(index, dpi, s.header.maxDpi, s.header.dpiStep); });
}

void Backend::setSleep(int which, int minutes) {
    static const Sleep order[] = {Sleep::Wireless1, Sleep::Wireless2, Sleep::Bluetooth1, Sleep::Bluetooth2};
    if (which < 0 || which > 3)
        return;
    edit([=](Snapshot &s) { return s.record.setSleep(order[which], minutes); });
}

void Backend::setButton(int button, const QString &function) {
    edit([=](Snapshot &s) {
        const auto f = functionForId(function);
        if (button < 0 || button >= m999::buttons().size() || !f)
            return QStringLiteral("unknown function \"%1\"").arg(function);
        s.keymap.replace(m999::buttons()[button].index * 3, 3, f->code);
        return QString();
    });
}

QString Backend::keyFunction(int key, int modifiers) const {
    static const QHash<int, QString> names{
        {Qt::Key_Return, "enter"}, {Qt::Key_Enter, "enter"}, {Qt::Key_Escape, "esc"},
        {Qt::Key_Backspace, "backspace"}, {Qt::Key_Tab, "tab"}, {Qt::Key_Space, "space"},
        {Qt::Key_Minus, "minus"}, {Qt::Key_Equal, "equal"}, {Qt::Key_BracketLeft, "leftbracket"},
        {Qt::Key_BracketRight, "rightbracket"}, {Qt::Key_Backslash, "backslash"}, {Qt::Key_Semicolon, "semicolon"},
        {Qt::Key_Apostrophe, "quote"}, {Qt::Key_QuoteLeft, "grave"}, {Qt::Key_Comma, "comma"},
        {Qt::Key_Period, "period"}, {Qt::Key_Slash, "slash"}, {Qt::Key_CapsLock, "capslock"},
        {Qt::Key_Print, "print"}, {Qt::Key_ScrollLock, "scrolllock"}, {Qt::Key_Pause, "pause"},
        {Qt::Key_Insert, "insert"}, {Qt::Key_Home, "home"}, {Qt::Key_PageUp, "pageup"},
        {Qt::Key_Delete, "delete"}, {Qt::Key_End, "end"}, {Qt::Key_PageDown, "pagedown"},
        {Qt::Key_Right, "right"}, {Qt::Key_Left, "left"}, {Qt::Key_Down, "down"}, {Qt::Key_Up, "up"},
        {Qt::Key_NumLock, "numlock"}, {Qt::Key_Menu, "menu"}};
    QString name;
    if (key >= Qt::Key_A && key <= Qt::Key_Z)
        name = QChar('a' + (key - Qt::Key_A));
    else if (key >= Qt::Key_0 && key <= Qt::Key_9)
        name = QChar('0' + (key - Qt::Key_0));
    else if (key >= Qt::Key_F1 && key <= Qt::Key_F12)
        name = QStringLiteral("f%1").arg(key - Qt::Key_F1 + 1);
    else
        name = names.value(key);
    if (name.isEmpty())
        return {};
    QStringList parts;
    if (modifiers & Qt::ControlModifier)
        parts << "ctrl";
    if (modifiers & Qt::ShiftModifier)
        parts << "shift";
    if (modifiers & Qt::AltModifier)
        parts << "alt";
    if (modifiers & Qt::MetaModifier)
        parts << "super";
    parts << name;
    return "key:" + parts.join('+');
}
