#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QJsonArray>
#include <QSignalSpy>
#include <QtTest>

#include "backend.h"
#include "cli.h"
#include "protocol.h"
#include "simulated.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class M999Tests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    // --- The protocol ------------------------------------------------------

    void packetsCarryTheirChecksum() {
        const QByteArray p = m999::packet(m999::ReadRecord, 56, 0x0102);
        QCOMPARE(p.size(), 64);
        QCOMPARE(quint8(p[0]), quint8(0x04));
        QCOMPARE(quint8(p[3]), quint8(0x05));
        QCOMPARE(quint8(p[4]), quint8(56));
        QCOMPARE(quint8(p[5]), quint8(0x02));
        QCOMPARE(quint8(p[6]), quint8(0x01));
        // The sum of bytes 3 to 63, little endian, as the mouse checks it.
        QCOMPARE(quint8(p[1]) | quint8(p[2]) << 8, 0x05 + 56 + 0x02 + 0x01);
    }

    void headerParsesTheRealOne() {
        const auto header = m999::Header::parse(m999::SimulatedMouse().header);
        QVERIFY(header);
        QCOMPARE(header->keys, 42);
        QCOMPARE(header->sensor, 0x70);
        QCOMPARE(header->dpiStep, 50);
        QCOMPARE(header->maxDpi, 26000);
        QVERIFY(!m999::Header::parse(QByteArray(34, '\0')));
    }

    void recordReadsTheFactorySettings() {
        const m999::Record r(m999::factoryRecord());
        QVERIFY(r.isValid());
        QCOMPARE(r.polling(), 1000);
        QCOMPARE(r.debounce(), 8);
        QCOMPARE(r.liftOff(), 1);
        QVERIFY(!r.ripple());
        QVERIFY(!r.angleSnap());
        QCOMPARE(r.activeStage(), 0);
        QCOMPARE(r.stage(0).dpi, 800);
        QCOMPARE(r.stage(0).color, QColor("#ff0000"));
        QCOMPARE(r.stage(3).dpi, 3200);
        QVERIFY(!r.stage(6).enabled);
        QCOMPARE(r.enabledStages(), 6);
        QCOMPARE(r.sleep(m999::Sleep::Wireless1), 3);
        QCOMPARE(r.sleep(m999::Sleep::Wireless2), 10);
    }

    void recordWritesOnlyTheBytesOfASetting() {
        m999::Record r(m999::factoryRecord());
        const QByteArray before = r.bytes();
        QVERIFY(r.setPolling(500).isEmpty());
        QCOMPARE(quint8(r.bytes()[0x0B]), quint8(2));
        QVERIFY(r.setDebounce(12).isEmpty());
        QCOMPARE(quint8(r.bytes()[0x51]), quint8(2));
        QVERIFY(r.setLiftOff(2).isEmpty());
        QCOMPARE(quint8(r.bytes()[0x52]), quint8(1));
        r.setAngleSnap(true);
        r.setRipple(true);
        QCOMPARE(quint8(r.bytes()[0x53]), quint8(1));
        QCOMPARE(quint8(r.bytes()[0x54]), quint8(1));
        QVERIFY(r.setSleep(m999::Sleep::Bluetooth2, 30).isEmpty());
        QCOMPARE(quint8(r.bytes()[0x4E]), quint8(30));
        QVERIFY(r.setStageDpi(1, 12350).isEmpty());
        QCOMPARE(r.stage(1).dpi, 12350);
        // X and Y are both written, little endian.
        QCOMPARE(r.bytes().mid(0x17 + 2, 4), QByteArray::fromHex("3e303e30"));
        QVERIFY(r.setStageColor(2, QColor("#123456")).isEmpty());
        QCOMPARE(r.bytes().mid(0x20 + 6, 3), QByteArray::fromHex("123456"));
        QCOMPARE(r.bytes().size(), before.size());
        QCOMPARE(r.bytes().left(0x0B), before.left(0x0B));
    }

    void recordRefusesWhatTheMouseDoesNotTake() {
        m999::Record r(m999::factoryRecord());
        const QByteArray before = r.bytes();
        QVERIFY(!r.setPolling(2000).isEmpty());
        QVERIFY(!r.setDebounce(7).isEmpty());
        QVERIFY(!r.setLiftOff(3).isEmpty());
        QVERIFY(!r.setSleep(m999::Sleep::Wireless1, 30).isEmpty());
        QVERIFY(!r.setStageDpi(0, 26050).isEmpty());
        QVERIFY(!r.setStageDpi(0, 825).isEmpty());
        QVERIFY(!r.setStageDpi(0, 0).isEmpty());
        QVERIFY(!r.setActiveStage(6).isEmpty());      // turned off
        QVERIFY(!r.setStageColor(0, QColor()).isEmpty());
        QCOMPARE(r.bytes(), before);
    }

    void turningOffTheStageInUseMovesOn() {
        m999::Record r(m999::factoryRecord());
        QVERIFY(r.setActiveStage(5).isEmpty());
        QVERIFY(r.setStageEnabled(5, false).isEmpty());
        QCOMPARE(r.activeStage(), 0);   // stage 7 is off, so it wraps round
        for (int i = 1; i < 5; ++i)
            QVERIFY(r.setStageEnabled(i, false).isEmpty());
        QVERIFY(!r.setStageEnabled(0, false).isEmpty());   // the last one stays on
    }

    void aStageTurnedOnGetsAResolution() {
        m999::Record r(m999::factoryRecord());
        QVERIFY(r.setStageEnabled(6, true).isEmpty());
        QVERIFY(r.stage(6).enabled);
        QCOMPARE(r.stage(6).dpi, 800);
    }

    void functionsRoundTrip() {
        for (const m999::Function &f : m999::functions())
            QCOMPARE(m999::idForCode(f.code), f.id);
        QCOMPARE(m999::functionForId("volume-up")->code, QByteArray::fromHex("30e900"));
        QCOMPARE(m999::functionForId("key:ctrl+c")->code, QByteArray::fromHex("200106"));
        QCOMPARE(m999::functionForId("key:Super+Shift+S")->code, QByteArray::fromHex("200a16"));
        QCOMPARE(m999::idForCode(QByteArray::fromHex("200a16")), QString("key:shift+super+s"));
        QCOMPARE(m999::idForCode(QByteArray::fromHex("a03000")), QString("raw:a03000"));
        QVERIFY(!m999::functionForId("key:ctrl+nothing"));
        QVERIFY(!m999::functionForId("key:a+b"));
        QVERIFY(!m999::functionForId("jump"));
    }

    void theFactoryKeymapNamesEveryButton() {
        const QByteArray keymap = m999::factoryKeymap();
        QStringList ids;
        for (const m999::Button &b : m999::buttons())
            ids << m999::idForCode(keymap.mid(b.index * 3, 3));
        QCOMPARE(ids, QStringList({"left", "middle", "right", "back", "forward", "dpi-cycle"}));
    }

    // --- The device -----------------------------------------------------

    void deviceReadsAndWritesTheSimulatedMouse() {
        QTemporaryDir state;
        qputenv("XDG_STATE_HOME", state.path().toUtf8());
        m999::SimulatedMouse mouse;
        m999::Device device(mouse);
        const m999::Snapshot before = device.read();
        QCOMPARE(before.record.bytes(), m999::factoryRecord());
        QCOMPARE(before.keymap, m999::factoryKeymap());

        m999::Snapshot after = before;
        QVERIFY(after.record.setPolling(250).isEmpty());
        after.keymap.replace(5 * 3, 3, m999::functionForId("mute")->code);
        mouse.sent.clear();
        device.write(before, after);
        QCOMPARE(mouse.record, after.record.bytes());
        QCOMPARE(mouse.keymap, after.keymap);
        // Each write sits between Begin and End.
        QCOMPARE(quint8(mouse.sent.first()[3]), quint8(m999::Begin));
        // The replaced settings are kept.
        QCOMPARE(QDir(state.path() + "/m999/backups").entryList(QDir::Files).size(), 2);
        qunsetenv("XDG_STATE_HOME");
    }

    void deviceGoesInSmallPiecesThroughTheReceiver() {
        QTemporaryDir state;
        qputenv("XDG_STATE_HOME", state.path().toUtf8());
        m999::SimulatedMouse mouse;
        mouse.wireless = true;
        m999::Device device(mouse);
        // Read in pieces of 56, the stages would come back as zeros.
        const m999::Snapshot before = device.read();
        QCOMPARE(before.record.bytes(), m999::factoryRecord());
        QCOMPARE(before.keymap, m999::factoryKeymap());

        m999::Snapshot after = before;
        QVERIFY(after.record.setStageDpi(5, 12000).isEmpty());
        after.keymap.replace(5 * 3, 3, m999::functionForId("mute")->code);
        device.write(before, after);
        QCOMPARE(mouse.record, after.record.bytes());
        QCOMPARE(mouse.keymap, after.keymap);
        for (const QByteArray &p : mouse.sent)
            QVERIFY(quint8(p[4]) <= m999::MaxRadioData);
        qunsetenv("XDG_STATE_HOME");
    }

    void deviceSaysWhenTheMouseRefuses() {
        QTemporaryDir state;
        qputenv("XDG_STATE_HOME", state.path().toUtf8());
        m999::SimulatedMouse mouse;
        mouse.failWritesAfter = 0;
        m999::Device device(mouse);
        const m999::Snapshot before = device.read();
        m999::Snapshot after = before;
        QVERIFY(after.record.setPolling(125).isEmpty());
        bool refused = false;
        try {
            device.write(before, after);
        } catch (const m999::DeviceError &e) {
            refused = e.kind == m999::DeviceError::Refused;
        }
        QVERIFY(refused);
        // The End that closes the session went out even so.
        QCOMPARE(quint8(mouse.sent.last()[3]), quint8(m999::End));
        QCOMPARE(mouse.record, m999::factoryRecord());
        qunsetenv("XDG_STATE_HOME");
    }

    void findsTheConfigurationInterface() {
        QTemporaryDir sys;
        auto node = [&](const QString &name, const QByteArray &id, const QByteArray &descriptor) {
            QDir(sys.path()).mkpath(name + "/device");
            write(sys.path() + "/" + name + "/device/uevent", "HID_ID=0003:0000320F:0000" + id + "\n");
            write(sys.path() + "/" + name + "/device/report_descriptor", descriptor);
        };
        const QByteArray config = QByteArray::fromHex("05010902a101061cff0992a101");
        node("hidraw3", "226F", config);
        node("hidraw5", "22A4", QByteArray::fromHex("05010902a101"));
        QCOMPARE(m999::findDevice(sys.path()).path, QString("/dev/hidraw3"));
        QVERIFY(m999::findDevice(sys.path()).wireless);
        // The cable wins over the receiver.
        node("hidraw6", "22A4", config);
        QCOMPARE(m999::findDevice(sys.path()).path, QString("/dev/hidraw6"));
        QVERIFY(!m999::findDevice(sys.path()).wireless);
    }

    // --- The command line -------------------------------------------------

    void cliChangesAndReportsSettings() {
        QTemporaryDir state;
        qputenv("XDG_STATE_HOME", state.path().toUtf8());
        auto mouse = std::make_shared<m999::SimulatedMouse>();
        const m999::Opener open = m999::simulatedOpener(mouse);
        auto run = [&](const QStringList &args, QString *output = nullptr, QString *error = nullptr) {
            QString o, e;
            QTextStream out(&o), err(&e);
            const int code = m999::runCli(args, out, err, open);
            out.flush();
            err.flush();
            if (output)
                *output = o;
            if (error)
                *error = e;
            return code;
        };

        QCOMPARE(run({"dpi", "2", "1600"}), 0);
        QCOMPARE(m999::Record(mouse->record).stage(1).dpi, 1600);
        QCOMPARE(run({"color", "2", "#00ff88"}), 0);
        QCOMPARE(m999::Record(mouse->record).stage(1).color, QColor("#00ff88"));
        QCOMPARE(run({"debounce", "12"}), 0);
        QCOMPARE(run({"lod", "2"}), 0);
        QCOMPARE(run({"ripple", "on"}), 0);
        QCOMPARE(run({"angle", "on"}), 0);
        QCOMPARE(run({"sleep", "wireless", "5", "30"}), 0);
        QCOMPARE(run({"button", "dpi", "key:ctrl+c"}), 0);
        QCOMPARE(run({"stage", "3"}), 0);

        QString out;
        QCOMPARE(run({"show", "--json"}, &out), 0);
        const QJsonObject s = QJsonDocument::fromJson(out.toUtf8()).object();
        QCOMPARE(s["debounce"].toInt(), 12);
        QCOMPARE(s["lod"].toInt(), 2);
        QVERIFY(s["ripple"].toBool());
        QVERIFY(s["angle"].toBool());
        QCOMPARE(s["activeStage"].toInt(), 3);
        QCOMPARE(s["sleep"].toObject()["wireless"].toArray(), QJsonArray({5, 30}));
        QCOMPARE(s["buttons"].toObject()["dpi"].toString(), QString("key:ctrl+c"));

        // A dry run changes nothing.
        const QByteArray held = mouse->record;
        QCOMPARE(run({"polling", "125", "--dry-run"}, &out), 0);
        QVERIFY(out.contains("Dry run"));
        QCOMPARE(mouse->record, held);

        // A backup written by the last change undoes it.
        QCOMPARE(run({"polling", "125"}), 0);
        QDir backups(state.path() + "/m999/backups");
        const QStringList records = backups.entryList({"record-*"}, QDir::Files, QDir::Name);
        QVERIFY(!records.isEmpty());
        QCOMPARE(run({"restore", backups.filePath(records.last())}), 0);
        QCOMPARE(mouse->record, held);

        QString error;
        QCOMPARE(run({"polling", "300"}, nullptr, &error), 1);
        QVERIFY(error.contains("125, 250, 500 or 1000"));
        QCOMPARE(run({"button", "left", "jump"}, nullptr, &error), 1);
        QCOMPARE(run({"dance"}, nullptr, &error), 1);
        QCOMPARE(run({"dpi", "1"}, nullptr, &error), 1);
        qunsetenv("XDG_STATE_HOME");
    }

    void cliSaysWhenThereIsNoMouse() {
        QString o, e;
        QTextStream out(&o), err(&e);
        const int code = m999::runCli({"show"}, out, err, []() -> std::unique_ptr<m999::Transport> {
            throw m999::DeviceError(m999::DeviceError::Permission, "no permission to open /dev/hidraw6");
        });
        err.flush();
        QCOMPARE(code, 1);
        QVERIFY(e.contains("udev"));
    }

    // --- The backend ------------------------------------------------------

    void backendEditsThenWrites() {
        QTemporaryDir state;
        qputenv("XDG_STATE_HOME", state.path().toUtf8());
        auto mouse = std::make_shared<m999::SimulatedMouse>();
        Backend backend(m999::simulatedOpener(mouse), false);
        QTRY_COMPARE(backend.state(), QString("ready"));
        QCOMPARE(backend.polling(), 1000);
        QVERIFY(!backend.dirty());

        backend.setPolling(500);
        backend.setButton(5, "volume-up");
        QVERIFY(backend.dirty());
        // Nothing reaches the mouse before apply().
        QCOMPARE(mouse->record, m999::factoryRecord());

        QSignalSpy saved(&backend, &Backend::saved);
        backend.apply();
        QTRY_COMPARE(saved.count(), 1);
        QVERIFY(!backend.dirty());
        QCOMPARE(m999::Record(mouse->record).polling(), 500);
        QCOMPARE(m999::idForCode(mouse->keymap.mid(15, 3)), QString("volume-up"));

        backend.setDebounce(6);
        backend.revert();
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.debounce(), 8);

        QSignalSpy rejected(&backend, &Backend::rejected);
        backend.setPolling(42);
        QCOMPARE(rejected.count(), 1);
        QVERIFY(!backend.dirty());
        qunsetenv("XDG_STATE_HOME");
    }

    void backendReportsAMissingMouse() {
        Backend backend([]() -> std::unique_ptr<m999::Transport> {
            throw m999::DeviceError(m999::DeviceError::Missing, "no M999 found");
        }, false);
        QTRY_COMPARE(backend.state(), QString("missing"));
        QVERIFY(!backend.dirty());
    }

    void keysBecomeShortcuts() {
        Backend backend([]() -> std::unique_ptr<m999::Transport> {
            throw m999::DeviceError(m999::DeviceError::Missing, "no M999 found");
        }, false);
        QCOMPARE(backend.keyFunction(Qt::Key_C, Qt::ControlModifier), QString("key:ctrl+c"));
        QCOMPARE(backend.keyFunction(Qt::Key_F5, Qt::NoModifier), QString("key:f5"));
        QCOMPARE(backend.keyFunction(Qt::Key_Control, Qt::ControlModifier), QString());
        QVERIFY(m999::functionForId(backend.keyFunction(Qt::Key_S, Qt::MetaModifier | Qt::ShiftModifier)));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language, theme and state, so the test never depends on the desktop's.
        QTemporaryDir dir;
        qputenv("XDG_STATE_HOME", dir.path().toUtf8());
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        auto mouse = std::make_shared<m999::SimulatedMouse>();
        Backend backend(m999::simulatedOpener(mouse), false);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTRY_COMPARE(backend.state(), QString("ready"));

        auto *status = item(window->contentItem(), "status");
        QVERIFY(status);
        QCOMPARE(status->property("text").toString(), QString("Connected by cable"));

        // The number keys pick the page.
        QTest::keyClick(window, Qt::Key_3);
        QCOMPARE(window->property("page").toInt(), 2);
        auto *ripple = item(window->contentItem(), "ripple");
        QVERIFY(ripple);
        QVERIFY(!ripple->property("checked").toBool());
        backend.setRipple(true);
        QVERIFY(ripple->property("checked").toBool());

        // Space writes the edits to the mouse.
        QSignalSpy saved(&backend, &Backend::saved);
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(saved.count(), 1);
        QVERIFY(m999::Record(mouse->record).ripple());

        // The function picker opens for a button and sets it.
        QTest::keyClick(window, Qt::Key_2);
        auto *picker = window->findChild<QObject *>("picker");
        QVERIFY(picker);
        QMetaObject::invokeMethod(picker, "choose", Q_ARG(QVariant, 5));
        QTRY_VERIFY(picker->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(backend.buttons()[5].toMap()["function"].toString(), QString("right"));

        // Quitting with unsaved changes asks first; Escape keeps everything.
        auto *quit = window->findChild<QObject *>("quitDialog");
        QTest::keyClick(window, Qt::Key_Q);
        QTRY_VERIFY(quit->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!quit->property("visible").toBool());
        QVERIFY(backend.dirty());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
        qunsetenv("XDG_STATE_HOME");
    }

    void windowSaysWhyTheMouseCantBeOpened() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend([]() -> std::unique_ptr<m999::Transport> {
            throw m999::DeviceError(m999::DeviceError::Permission, "no permission to open /dev/hidraw6");
        }, false);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_COMPARE(backend.state(), QString("permission"));
        auto *title = item(window->contentItem(), "problemTitle");
        QVERIFY(title);
        QCOMPARE(title->property("text").toString(), QString("The mouse can't be opened yet"));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(M999Tests)
#include "m999_tests.moc"
