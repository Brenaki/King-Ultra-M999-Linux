#include "protocol.h"

#include <QHash>
#include <QtAlgorithms>

namespace m999 {

QByteArray packet(quint8 command, quint8 length, quint16 offset, const QByteArray &data) {
    QByteArray p(PacketSize, '\0');
    p[0] = 0x04;
    p[3] = char(command);
    p[4] = char(length);
    p[5] = char(offset & 0xFF);
    p[6] = char(offset >> 8);
    for (int i = 0; i < data.size() && i < MaxData; ++i)
        p[8 + i] = data[i];
    const quint16 sum = checksum(p);
    p[1] = char(sum & 0xFF);
    p[2] = char(sum >> 8);
    return p;
}

quint16 checksum(const QByteArray &packet) {
    quint32 sum = 0;
    for (int i = 3; i < packet.size(); ++i)
        sum += quint8(packet[i]);
    return quint16(sum & 0xFFFF);
}

std::optional<Header> Header::parse(const QByteArray &b) {
    // The header starts with the magic 0xAA 0x55.
    if (b.size() < 14 || quint8(b[0]) != 0xAA || quint8(b[1]) != 0x55)
        return std::nullopt;
    Header h;
    h.keys = quint8(b[5]);
    h.sensor = quint8(b[9]) | quint8(b[10]) << 8;
    h.dpiStep = quint8(b[11]) ? quint8(b[11]) : 50;
    const int steps = quint8(b[12]) | quint8(b[13]) << 8;
    h.maxDpi = steps ? steps * h.dpiStep : 26000;
    return h;
}

const QList<int> &pollingRates() {
    static const QList<int> rates{125, 250, 500, 1000};
    return rates;
}

const QList<int> &debounceTimes() {
    static const QList<int> times{6, 8, 12};
    return times;
}

const QList<int> &liftOffDistances() {
    static const QList<int> distances{1, 2};
    return distances;
}

const QList<int> &sleepMinutes(int level) {
    // The vendor's app offers 30 minutes only for the second, deeper level.
    static const QList<int> first{1, 2, 3, 5, 10, 15};
    static const QList<int> second{1, 2, 3, 5, 10, 15, 30};
    return level == 2 ? second : first;
}

int sleepOffset(Sleep which) {
    switch (which) {
    case Sleep::Bluetooth1: return offset::BtSleep1;
    case Sleep::Bluetooth2: return offset::BtSleep2;
    case Sleep::Wireless1: return offset::RfSleep1;
    case Sleep::Wireless2: return offset::RfSleep2;
    }
    return offset::RfSleep1;
}

int sleepLevel(Sleep which) {
    return which == Sleep::Bluetooth2 || which == Sleep::Wireless2 ? 2 : 1;
}

namespace {
int valueAt(const QList<int> &values, int index) {
    return index >= 0 && index < values.size() ? values[index] : 0;
}
} // namespace

int Record::polling() const { return valueAt(pollingRates(), byte(offset::Polling)); }
int Record::debounce() const { return valueAt(debounceTimes(), byte(offset::Debounce)); }
int Record::liftOff() const { return valueAt(liftOffDistances(), byte(offset::Lod)); }

Stage Record::stage(int index) const {
    Stage s;
    if (index < 0 || index >= StageCount || !isValid())
        return s;
    const int at = stageAt(index);
    s.enabled = byte(at) != 0;
    // Y is the resolution the mouse uses: the vendor's template leaves
    // unrelated numbers in X while X and Y are linked.
    s.dpi = byte(at + 4) | byte(at + 5) << 8;
    s.color = QColor(byte(at + 6), byte(at + 7), byte(at + 8));
    return s;
}

int Record::enabledStages() const {
    int n = 0;
    for (int i = 0; i < StageCount; ++i)
        n += stage(i).enabled ? 1 : 0;
    return n;
}

QString Record::setPolling(int hz) {
    const int index = pollingRates().indexOf(hz);
    if (index < 0)
        return QStringLiteral("polling rate must be 125, 250, 500 or 1000 Hz");
    setByte(offset::Polling, quint8(index));
    return {};
}

QString Record::setDebounce(int ms) {
    const int index = debounceTimes().indexOf(ms);
    if (index < 0)
        return QStringLiteral("debounce must be 6, 8 or 12 ms");
    setByte(offset::Debounce, quint8(index));
    return {};
}

QString Record::setLiftOff(int mm) {
    const int index = liftOffDistances().indexOf(mm);
    if (index < 0)
        return QStringLiteral("lift-off distance must be 1 or 2 mm");
    setByte(offset::Lod, quint8(index));
    return {};
}

QString Record::setSleep(Sleep which, int minutes) {
    if (!sleepMinutes(sleepLevel(which)).contains(minutes))
        return sleepLevel(which) == 2 ? QStringLiteral("sleep must be 1, 2, 3, 5, 10, 15 or 30 minutes")
                                      : QStringLiteral("sleep must be 1, 2, 3, 5, 10 or 15 minutes");
    setByte(sleepOffset(which), quint8(minutes));
    return {};
}

QString Record::setActiveStage(int index) {
    if (index < 0 || index >= StageCount)
        return QStringLiteral("stage must be 1 to 7");
    if (!stage(index).enabled)
        return QStringLiteral("stage %1 is turned off").arg(index + 1);
    setByte(offset::ActiveStage, quint8(index));
    return {};
}

QString Record::setStageEnabled(int index, bool enabled) {
    if (index < 0 || index >= StageCount)
        return QStringLiteral("stage must be 1 to 7");
    if (!enabled && stage(index).enabled && enabledStages() == 1)
        return QStringLiteral("at least one stage stays on");
    const int at = stageAt(index);
    setByte(at, enabled ? 1 : 0);
    // Turning off the stage in use moves the mouse on to the next one that
    // is on, as the DPI button would.
    if (!enabled && activeStage() == index) {
        for (int step = 1; step < StageCount; ++step) {
            const int next = (index + step) % StageCount;
            if (stage(next).enabled) {
                setByte(offset::ActiveStage, quint8(next));
                break;
            }
        }
    }
    // A stage turned on for the first time has no resolution yet.
    if (enabled && stage(index).dpi < MinDpi)
        setStageDpi(index, 800);
    return {};
}

QString Record::setStageDpi(int index, int dpi, int maxDpi, int step) {
    if (index < 0 || index >= StageCount)
        return QStringLiteral("stage must be 1 to 7");
    if (dpi < MinDpi || dpi > maxDpi || dpi % step != 0)
        return QStringLiteral("DPI must be %1 to %2, in steps of %3").arg(MinDpi).arg(maxDpi).arg(step);
    const int at = stageAt(index);
    // X and Y stay linked (the xy byte at 0): both get the same resolution.
    setByte(at + 1, 0);
    setByte(at + 2, quint8(dpi & 0xFF));
    setByte(at + 3, quint8(dpi >> 8));
    setByte(at + 4, quint8(dpi & 0xFF));
    setByte(at + 5, quint8(dpi >> 8));
    return {};
}

QString Record::setStageColor(int index, const QColor &color) {
    if (index < 0 || index >= StageCount)
        return QStringLiteral("stage must be 1 to 7");
    if (!color.isValid())
        return QStringLiteral("color must be RRGGBB, as in ff8800");
    const int at = stageAt(index);
    setByte(at + 6, quint8(color.red()));
    setByte(at + 7, quint8(color.green()));
    setByte(at + 8, quint8(color.blue()));
    return {};
}

// --- Button functions ----------------------------------------------------

namespace {

QByteArray code(quint8 a, quint8 b, quint8 c) {
    QByteArray bytes(3, '\0');
    bytes[0] = char(a);
    bytes[1] = char(b);
    bytes[2] = char(c);
    return bytes;
}

// HID keyboard usages by name, as the command line spells them.
const QList<QPair<QString, quint8>> &keyTable() {
    static const QList<QPair<QString, quint8>> table = [] {
        QList<QPair<QString, quint8>> t;
        for (char c = 'a'; c <= 'z'; ++c)
            t.append({QString(QChar(c)), quint8(0x04 + (c - 'a'))});
        for (int d = 1; d <= 9; ++d)
            t.append({QString::number(d), quint8(0x1E + d - 1)});
        t.append({"0", 0x27});
        const QList<QPair<QString, quint8>> named{
            {"enter", 0x28}, {"esc", 0x29}, {"backspace", 0x2A}, {"tab", 0x2B}, {"space", 0x2C},
            {"minus", 0x2D}, {"equal", 0x2E}, {"leftbracket", 0x2F}, {"rightbracket", 0x30},
            {"backslash", 0x31}, {"semicolon", 0x33}, {"quote", 0x34}, {"grave", 0x35}, {"comma", 0x36},
            {"period", 0x37}, {"slash", 0x38}, {"capslock", 0x39}};
        t.append(named);
        for (int f = 1; f <= 12; ++f)
            t.append({QStringLiteral("f%1").arg(f), quint8(0x3A + f - 1)});
        const QList<QPair<QString, quint8>> more{
            {"print", 0x46}, {"scrolllock", 0x47}, {"pause", 0x48}, {"insert", 0x49}, {"home", 0x4A},
            {"pageup", 0x4B}, {"delete", 0x4C}, {"end", 0x4D}, {"pagedown", 0x4E}, {"right", 0x4F},
            {"left", 0x50}, {"down", 0x51}, {"up", 0x52}, {"numlock", 0x53}, {"kp-divide", 0x54},
            {"kp-multiply", 0x55}, {"kp-minus", 0x56}, {"kp-plus", 0x57}, {"kp-enter", 0x58},
            {"kp-1", 0x59}, {"kp-2", 0x5A}, {"kp-3", 0x5B}, {"kp-4", 0x5C}, {"kp-5", 0x5D},
            {"kp-6", 0x5E}, {"kp-7", 0x5F}, {"kp-8", 0x60}, {"kp-9", 0x61}, {"kp-0", 0x62},
            {"kp-period", 0x63}, {"menu", 0x65}};
        t.append(more);
        return t;
    }();
    return table;
}

// Modifier bits in the second byte, left side first.
const QList<QPair<QString, quint8>> &modifierTable() {
    static const QList<QPair<QString, quint8>> table{
        {"ctrl", 0x01}, {"shift", 0x02}, {"alt", 0x04}, {"super", 0x08},
        {"rctrl", 0x10}, {"rshift", 0x20}, {"ralt", 0x40}, {"rsuper", 0x80}};
    return table;
}

} // namespace

const QList<Function> &functions() {
    // From the vendor driver's own tables; the mouse buttons follow the HID
    // button bits (1 left, 2 right, 4 middle, 8 back, 16 forward).
    static const QList<Function> list{
        {"left", "mouse", code(0x10, 0x01, 0)},
        {"right", "mouse", code(0x10, 0x02, 0)},
        {"middle", "mouse", code(0x10, 0x04, 0)},
        {"back", "mouse", code(0x10, 0x08, 0)},
        {"forward", "mouse", code(0x10, 0x10, 0)},
        {"dpi-up", "dpi", code(0x13, 0x01, 0)},
        {"dpi-down", "dpi", code(0x13, 0x02, 0)},
        {"dpi-cycle", "dpi", code(0x13, 0x03, 0)},
        {"play-pause", "media", code(0x30, 0xCD, 0x00)},
        {"stop", "media", code(0x30, 0xB7, 0x00)},
        {"previous", "media", code(0x30, 0xB6, 0x00)},
        {"next", "media", code(0x30, 0xB5, 0x00)},
        {"volume-down", "media", code(0x30, 0xEA, 0x00)},
        {"volume-up", "media", code(0x30, 0xE9, 0x00)},
        {"mute", "media", code(0x30, 0xE2, 0x00)},
        {"media-player", "media", code(0x30, 0x83, 0x01)},
        {"browser-home", "media", code(0x30, 0x23, 0x02)},
        {"browser-back", "media", code(0x30, 0x24, 0x02)},
        {"browser-forward", "media", code(0x30, 0x25, 0x02)},
        {"browser-refresh", "media", code(0x30, 0x27, 0x02)},
        {"browser-stop", "media", code(0x30, 0x26, 0x02)},
        {"browser-search", "media", code(0x30, 0x21, 0x02)},
        {"browser-favorites", "media", code(0x30, 0x2A, 0x02)},
        {"file-manager", "media", code(0x30, 0x94, 0x01)},
        {"calculator", "media", code(0x30, 0x92, 0x01)},
        {"mail", "media", code(0x30, 0x8A, 0x01)},
        {"power", "system", code(0x40, 0x01, 0)},
        {"sleep", "system", code(0x40, 0x02, 0)},
        {"wake", "system", code(0x40, 0x04, 0)},
        {"disabled", "off", code(0xA0, 0x00, 0)},
    };
    return list;
}

std::optional<QByteArray> keyCode(const QString &combo) {
    const QStringList parts = combo.toLower().split('+', Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return std::nullopt;
    quint8 modifiers = 0, usage = 0;
    for (const QString &part : parts) {
        bool known = false;
        for (const auto &[name, bit] : modifierTable()) {
            if (part == name || (part == "control" && name == "ctrl") || (part == "win" && name == "super")) {
                modifiers |= bit;
                known = true;
            }
        }
        if (known)
            continue;
        if (usage)   // one key besides the modifiers
            return std::nullopt;
        for (const auto &[name, value] : keyTable())
            if (part == name)
                usage = value;
        if (!usage)
            return std::nullopt;
    }
    return code(0x20, modifiers, usage);
}

QString keyCombo(quint8 modifiers, quint8 usage) {
    QStringList parts;
    for (const auto &[name, bit] : modifierTable())
        if (modifiers & bit)
            parts << name;
    for (const auto &[name, value] : keyTable())
        if (value == usage)
            parts << name;
    if (usage && parts.size() == int(qPopulationCount(modifiers)))
        parts << QStringLiteral("0x%1").arg(usage, 2, 16, QChar('0'));
    return parts.join('+');
}

QStringList keyNames() {
    QStringList names;
    for (const auto &[name, value] : modifierTable())
        names << name;
    for (const auto &[name, value] : keyTable())
        names << name;
    return names;
}

std::optional<Function> functionForId(const QString &id) {
    for (const Function &f : functions())
        if (f.id == id)
            return f;
    if (id.startsWith("key:")) {
        if (auto bytes = keyCode(id.mid(4)))
            return Function{"key:" + id.mid(4).toLower(), "keyboard", *bytes};
    }
    return std::nullopt;
}

QString idForCode(const QByteArray &bytes) {
    for (const Function &f : functions())
        if (f.code == bytes)
            return f.id;
    if (bytes.size() == 3 && quint8(bytes[0]) == 0x20) {
        const QString combo = keyCombo(quint8(bytes[1]), quint8(bytes[2]));
        if (!combo.isEmpty() && !combo.contains("0x"))
            return "key:" + combo;
    }
    return "raw:" + QString::fromLatin1(bytes.toHex());
}

const QList<Button> &buttons() {
    // The order of the mouse's own keymap, as read from the device.
    static const QList<Button> list{
        {0, "left"}, {1, "middle"}, {2, "right"}, {3, "back"}, {4, "forward"}, {5, "dpi"}};
    return list;
}

} // namespace m999
