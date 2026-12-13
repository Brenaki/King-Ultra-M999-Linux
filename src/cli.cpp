#include "cli.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace m999 {

QString usage() {
    return QStringLiteral(
        "Usage: m999 <command> [--json] [--dry-run]\n"
        "\n"
        "Configure the Redragon M999 mouse. Every change is saved to the mouse,\n"
        "read back to check it, and the old settings are kept in\n"
        "~/.local/state/m999/backups.\n"
        "\n"
        "  open                      open the window\n"
        "  show                      print the settings\n"
        "  dpi STAGE VALUE           set a stage's DPI (50 to 26000, steps of 50)\n"
        "  stage STAGE               make a stage the active one\n"
        "  enable STAGE | disable STAGE\n"
        "                            turn a stage on or off in the DPI cycle\n"
        "  color STAGE RRGGBB        set a stage's light color\n"
        "  polling HZ                125, 250, 500 or 1000\n"
        "  debounce MS               6, 8 or 12\n"
        "  lod MM                    lift-off distance: 1 or 2\n"
        "  ripple on|off             ripple control\n"
        "  angle on|off              angle snapping (straight-line correction)\n"
        "  sleep wireless|bluetooth LEVEL1 LEVEL2\n"
        "                            minutes before light and deep sleep:\n"
        "                            1 2 3 5 10 15, and 30 for the deep one\n"
        "  buttons                   print what each button does\n"
        "  button BUTTON FUNCTION    remap a button: left, middle, right, back,\n"
        "                            forward or dpi, to a function from\n"
        "                            `m999 functions` or a key, as key:ctrl+c\n"
        "  functions                 list the functions a button can have\n"
        "  restore FILE              write back a backup\n"
        "  udev                      print the udev rule that lets the window\n"
        "                            open the mouse without sudo\n"
        "\n"
        "  --json      answer in JSON\n"
        "  --dry-run   show what would change without writing\n");
}

QString udevRule() {
    return QStringLiteral(
        "# Redragon M999: lets the logged-in user configure the mouse.\n"
        "SUBSYSTEM==\"hidraw\", ATTRS{idVendor}==\"320f\", ATTRS{idProduct}==\"22a4\", TAG+=\"uaccess\"\n"
        "SUBSYSTEM==\"hidraw\", ATTRS{idVendor}==\"320f\", ATTRS{idProduct}==\"226f\", TAG+=\"uaccess\"\n");
}

namespace {

QJsonObject toJson(const Snapshot &s) {
    QJsonObject o;
    const Record &r = s.record;
    o["polling"] = r.polling();
    o["debounce"] = r.debounce();
    o["lod"] = r.liftOff();
    o["ripple"] = r.ripple();
    o["angle"] = r.angleSnap();
    o["activeStage"] = r.activeStage() + 1;
    QJsonArray stages;
    for (int i = 0; i < StageCount; ++i) {
        const Stage st = r.stage(i);
        stages.append(QJsonObject{{"stage", i + 1}, {"enabled", st.enabled}, {"dpi", st.dpi},
                                  {"color", st.color.name().mid(1)}});
    }
    o["stages"] = stages;
    o["sleep"] = QJsonObject{
        {"wireless", QJsonArray{r.sleep(Sleep::Wireless1), r.sleep(Sleep::Wireless2)}},
        {"bluetooth", QJsonArray{r.sleep(Sleep::Bluetooth1), r.sleep(Sleep::Bluetooth2)}}};
    QJsonObject map;
    for (const Button &b : buttons())
        map[b.id] = idForCode(s.keymap.mid(b.index * 3, 3));
    o["buttons"] = map;
    o["sensor"] = QStringLiteral("0x%1").arg(s.header.sensor, 4, 16, QChar('0'));
    o["maxDpi"] = s.header.maxDpi;
    return o;
}

void printSettings(const Snapshot &s, const QString &through, QTextStream &out) {
    const Record &r = s.record;
    out << "M999 (" << through << ")\n";
    out << "  polling rate    " << r.polling() << " Hz\n";
    out << "  debounce        " << r.debounce() << " ms\n";
    out << "  lift-off        " << r.liftOff() << " mm\n";
    out << "  ripple control  " << (r.ripple() ? "on" : "off") << "\n";
    out << "  angle snapping  " << (r.angleSnap() ? "on" : "off") << "\n";
    out << "  sleep, 2.4G     " << r.sleep(Sleep::Wireless1) << " min, deep " << r.sleep(Sleep::Wireless2) << " min\n";
    out << "  sleep, BT       " << r.sleep(Sleep::Bluetooth1) << " min, deep " << r.sleep(Sleep::Bluetooth2) << " min\n";
    out << "  DPI stages\n";
    for (int i = 0; i < StageCount; ++i) {
        const Stage st = r.stage(i);
        out << "    " << (r.activeStage() == i ? "> " : "  ") << i + 1 << "  ";
        if (st.enabled)
            out << QString::number(st.dpi).rightJustified(5) << " DPI  " << st.color.name().mid(1) << "\n";
        else
            out << "  off\n";
    }
}

void printButtons(const Snapshot &s, QTextStream &out) {
    for (const Button &b : buttons())
        out << "  " << b.id.leftJustified(9) << idForCode(s.keymap.mid(b.index * 3, 3)) << "\n";
}

bool onOff(const QString &word, bool *value) {
    if (word == "on" || word == "1" || word == "true") {
        *value = true;
        return true;
    }
    if (word == "off" || word == "0" || word == "false") {
        *value = false;
        return true;
    }
    return false;
}

int stageArgument(const QString &word, QString *error) {
    bool ok = false;
    const int n = word.toInt(&ok);
    if (!ok || n < 1 || n > StageCount) {
        *error = QStringLiteral("stage must be 1 to 7");
        return -1;
    }
    return n - 1;
}

QStringList changes(const Snapshot &a, const Snapshot &b) {
    QStringList list;
    const QByteArray &x = a.record.bytes(), &y = b.record.bytes();
    for (int i = 0; i < x.size() && i < y.size(); ++i)
        if (x[i] != y[i])
            list << QStringLiteral("record 0x%1: %2 -> %3")
                        .arg(i, 2, 16, QChar('0'))
                        .arg(quint8(x[i]), 2, 16, QChar('0'))
                        .arg(quint8(y[i]), 2, 16, QChar('0'));
    for (int i = 0; i + 2 < a.keymap.size() && i + 2 < b.keymap.size(); i += 3)
        if (a.keymap.mid(i, 3) != b.keymap.mid(i, 3))
            list << QStringLiteral("key %1: %2 -> %3")
                        .arg(i / 3)
                        .arg(idForCode(a.keymap.mid(i, 3)), idForCode(b.keymap.mid(i, 3)));
    return list;
}

} // namespace

int runCli(const QStringList &arguments, QTextStream &out, QTextStream &err, const Opener &open) {
    QStringList args = arguments;
    const bool json = args.removeAll("--json") > 0;
    const bool dryRun = args.removeAll("--dry-run") > 0;
    auto fail = [&](const QString &message) {
        if (json)
            err << QJsonDocument(QJsonObject{{"error", message}}).toJson(QJsonDocument::Compact) << "\n";
        else
            err << "m999: " << message << "\n";
        err.flush();
        return 1;
    };

    if (args.isEmpty() || args[0] == "help" || args[0] == "--help" || args[0] == "-h") {
        out << usage();
        return 0;
    }
    const QString command = args.takeFirst();
    if (command == "udev") {
        out << udevRule();
        return 0;
    }
    if (command == "functions") {
        if (json) {
            QJsonArray list;
            for (const Function &f : functions())
                list.append(QJsonObject{{"id", f.id}, {"group", f.group}});
            out << QJsonDocument(list).toJson(QJsonDocument::Compact) << "\n";
            return 0;
        }
        QString group;
        for (const Function &f : functions()) {
            if (f.group != group)
                out << (group.isEmpty() ? "" : "\n") << f.group << ":\n";
            group = f.group;
            out << "  " << f.id << "\n";
        }
        out << "\nkeyboard: key:COMBO, as key:ctrl+c, key:f5, key:super+shift+s\n"
            << "  keys: " << keyNames().join(' ') << "\n";
        return 0;
    }

    static const QStringList known{"show", "buttons", "dpi", "stage", "enable", "disable", "color", "polling",
                                   "debounce", "lod", "ripple", "angle", "sleep", "button", "restore"};
    if (!known.contains(command))
        return fail(QStringLiteral("unknown command \"%1\"; see m999 --help").arg(command));

    // Check the arguments before touching the mouse.
    static const QHash<QString, int> wanted{{"show", 0}, {"buttons", 0}, {"dpi", 2}, {"stage", 1}, {"enable", 1},
                                            {"disable", 1}, {"color", 2}, {"polling", 1}, {"debounce", 1},
                                            {"lod", 1}, {"ripple", 1}, {"angle", 1}, {"sleep", 3}, {"button", 2},
                                            {"restore", 1}};
    if (args.size() != wanted.value(command))
        return fail(QStringLiteral("%1 takes %2 argument(s); see m999 --help").arg(command).arg(wanted.value(command)));

    QByteArray restoreBytes;
    if (command == "restore") {
        QFile file(args[0]);
        if (!file.open(QIODevice::ReadOnly))
            return fail(QStringLiteral("cannot read %1").arg(args[0]));
        restoreBytes = file.readAll();
        if (restoreBytes.size() != RecordSize && (restoreBytes.isEmpty() || restoreBytes.size() % 3))
            return fail(QStringLiteral("%1 is neither a settings record nor a keymap backup").arg(args[0]));
    }

    try {
        std::unique_ptr<Transport> transport = open();
        Device device(*transport);
        const Snapshot before = device.read();

        if (command == "show" || command == "buttons") {
            if (json) {
                out << QJsonDocument(toJson(before)).toJson(QJsonDocument::Compact) << "\n";
                return 0;
            }
            if (command == "show") {
                printSettings(before, transport->name(), out);
                out << "  buttons\n";
            }
            printButtons(before, out);
            return 0;
        }

        Snapshot after = before;
        Record &r = after.record;
        QString error;
        if (command == "dpi") {
            const int stage = stageArgument(args[0], &error);
            bool ok = false;
            const int dpi = args[1].toInt(&ok);
            if (stage >= 0)
                error = ok ? r.setStageDpi(stage, dpi, before.header.maxDpi, before.header.dpiStep)
                           : QStringLiteral("DPI must be a number");
        } else if (command == "stage") {
            const int stage = stageArgument(args[0], &error);
            if (stage >= 0)
                error = r.setActiveStage(stage);
        } else if (command == "enable" || command == "disable") {
            const int stage = stageArgument(args[0], &error);
            if (stage >= 0)
                error = r.setStageEnabled(stage, command == "enable");
        } else if (command == "color") {
            const int stage = stageArgument(args[0], &error);
            QString hex = args[1];
            if (hex.startsWith('#'))
                hex.remove(0, 1);
            const QColor color = hex.size() == 6 ? QColor("#" + hex) : QColor();
            if (stage >= 0)
                error = r.setStageColor(stage, color);
        } else if (command == "polling") {
            error = r.setPolling(args[0].toInt());
        } else if (command == "debounce") {
            error = r.setDebounce(args[0].toInt());
        } else if (command == "lod") {
            error = r.setLiftOff(args[0].remove("mm").toInt());
        } else if (command == "ripple" || command == "angle") {
            bool on = false;
            if (!onOff(args[0], &on))
                error = QStringLiteral("%1 takes on or off").arg(command);
            else if (command == "ripple")
                r.setRipple(on);
            else
                r.setAngleSnap(on);
        } else if (command == "sleep") {
            const bool bt = args[0] == "bluetooth" || args[0] == "bt";
            if (!bt && args[0] != "wireless" && args[0] != "2.4g" && args[0] != "rf")
                error = QStringLiteral("sleep takes wireless or bluetooth");
            else
                error = r.setSleep(bt ? Sleep::Bluetooth1 : Sleep::Wireless1, args[1].toInt());
            if (error.isEmpty())
                error = r.setSleep(bt ? Sleep::Bluetooth2 : Sleep::Wireless2, args[2].toInt());
        } else if (command == "button") {
            const Button *button = nullptr;
            for (const Button &b : buttons())
                if (b.id == args[0] || QString::number(b.index + 1) == args[0])
                    button = &b;
            const auto function = functionForId(args[1]);
            if (!button)
                error = QStringLiteral("button must be left, middle, right, back, forward or dpi");
            else if (!function)
                error = QStringLiteral("unknown function \"%1\"; see m999 functions").arg(args[1]);
            else
                after.keymap.replace(button->index * 3, 3, function->code);
        } else if (command == "restore") {
            if (restoreBytes.size() == RecordSize)
                after.record = Record(restoreBytes);
            else if (restoreBytes.size() == before.keymap.size())
                after.keymap = restoreBytes;
            else
                error = QStringLiteral("the backup holds %1 keys; the mouse has %2")
                            .arg(restoreBytes.size() / 3)
                            .arg(before.keymap.size() / 3);
        }
        if (!error.isEmpty())
            return fail(error);

        const QStringList changed = changes(before, after);
        if (!dryRun && !changed.isEmpty())
            device.write(before, after);
        if (json) {
            out << QJsonDocument(QJsonObject{{"changed", QJsonArray::fromStringList(changed)},
                                             {"written", !dryRun && !changed.isEmpty()},
                                             {"settings", toJson(after)}})
                       .toJson(QJsonDocument::Compact)
                << "\n";
        } else if (changed.isEmpty()) {
            out << "Nothing to change: the mouse already has that.\n";
        } else {
            for (const QString &line : changed)
                out << "  " << line << "\n";
            out << (dryRun ? "Dry run: nothing written.\n" : "Written and checked.\n");
        }
        return 0;
    } catch (const DeviceError &e) {
        QString message = QString::fromStdString(e.what());
        if (e.kind == DeviceError::Permission)
            message += QStringLiteral("; install the udev rule (m999 udev) or run with sudo");
        return fail(message);
    }
}

} // namespace m999
