#pragma once

// The configuration protocol of the Redragon M999 (USB 320f:22a4, and its
// 2.4G receiver 320f:226f), reverse-engineered from the vendor's Windows
// driver and checked against the real mouse. Everything here is pure data
// handling: no device I/O, so the tests cover it without a mouse.

#include <QByteArray>
#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace m999 {

// Every packet is 64 bytes on report 4 of the vendor interface (usage page
// 0xFF1C, usage 0x92): [0]=4, [1..2]=sum of bytes 3..63 (little endian),
// [3]=command, [4]=length, [5..6]=offset (little endian), [7]=status (0xFF in
// a reply means the device refused), [8..63]=up to 56 bytes of data.
constexpr int PacketSize = 64;
constexpr int MaxData = 56;
// The 2.4G receiver passes only the first 24 data bytes of a packet over the
// radio and zeroes the rest, so through it every read and write goes in
// pieces of this size. Measured on a real receiver: 24 reads back intact, 25
// does not.
constexpr int MaxRadioData = 24;

enum Command : quint8 {
    Begin = 0x01,
    End = 0x02,
    ReadHeader = 0x03,
    ReadRecord = 0x05,
    WriteRecord = 0x06,
    ReadKeymap = 0x07,
    WriteKeymap = 0x09,
};

QByteArray packet(quint8 command, quint8 length = 0, quint16 offset = 0, const QByteArray &data = {});
quint16 checksum(const QByteArray &packet);

// The 34-byte header answered by ReadHeader.
struct Header {
    int keys = 0;     // entries in the keymap, 3 bytes each
    int sensor = 0;
    int dpiStep = 50;
    int maxDpi = 26000;
    static std::optional<Header> parse(const QByteArray &bytes);
};

// The 87-byte settings record of profile 0, read with ReadRecord and written
// with WriteRecord at offset 0.
namespace offset {
constexpr int Polling = 0x0B;
constexpr int ActiveStage = 0x0C;
constexpr int Stages = 0x0E;   // 7 stages of 9 bytes: enabled, xy, X, Y, R, G, B
constexpr int StageSize = 9;
constexpr int BtSleep1 = 0x4D;
constexpr int BtSleep2 = 0x4E;
constexpr int RfSleep1 = 0x4F;
constexpr int RfSleep2 = 0x50;
constexpr int Debounce = 0x51;
constexpr int Lod = 0x52;
constexpr int AngleSnap = 0x53;
constexpr int Ripple = 0x54;
} // namespace offset

constexpr int RecordSize = 0x57;
constexpr int StageCount = 7;
constexpr int MinDpi = 50;

// The values each setting takes, in the order the device numbers them.
const QList<int> &pollingRates();       // Hz
const QList<int> &debounceTimes();      // ms
const QList<int> &liftOffDistances();   // mm
const QList<int> &sleepMinutes(int level);   // level 1 or 2

enum class Sleep { Bluetooth1, Bluetooth2, Wireless1, Wireless2 };
int sleepOffset(Sleep which);
int sleepLevel(Sleep which);

struct Stage {
    bool enabled = false;
    int dpi = 0;
    QColor color;
};

class Record {
public:
    Record() = default;
    explicit Record(const QByteArray &bytes) : m_bytes(bytes) {}

    bool isValid() const { return m_bytes.size() == RecordSize; }
    const QByteArray &bytes() const { return m_bytes; }

    int polling() const;        // Hz, or 0 when the byte holds no known rate
    int debounce() const;       // ms, or 0
    int liftOff() const;        // mm, or 0
    bool ripple() const { return byte(offset::Ripple) != 0; }
    bool angleSnap() const { return byte(offset::AngleSnap) != 0; }
    int sleep(Sleep which) const { return byte(sleepOffset(which)); }
    int activeStage() const { return byte(offset::ActiveStage); }
    Stage stage(int index) const;
    int enabledStages() const;

    // Each setter answers an error message, or an empty string when the
    // value is one the mouse takes.
    QString setPolling(int hz);
    QString setDebounce(int ms);
    QString setLiftOff(int mm);
    void setRipple(bool on) { setByte(offset::Ripple, on ? 1 : 0); }
    void setAngleSnap(bool on) { setByte(offset::AngleSnap, on ? 1 : 0); }
    QString setSleep(Sleep which, int minutes);
    QString setActiveStage(int index);
    QString setStageEnabled(int index, bool enabled);
    QString setStageDpi(int index, int dpi, int maxDpi = 26000, int step = 50);
    QString setStageColor(int index, const QColor &color);

    bool operator==(const Record &other) const { return m_bytes == other.m_bytes; }
    bool operator!=(const Record &other) const { return m_bytes != other.m_bytes; }

private:
    quint8 byte(int at) const { return at < m_bytes.size() ? quint8(m_bytes[at]) : 0; }
    void setByte(int at, quint8 value) { if (at < m_bytes.size()) m_bytes[at] = char(value); }
    int stageAt(int index) const { return offset::Stages + index * offset::StageSize; }

    QByteArray m_bytes;
};

// What a button does: 3 bytes in the keymap. A function has a stable id for
// the command line ("left", "volume-up", "key:ctrl+c") and a group for the
// window's menu.
struct Function {
    QString id;
    QString group;   // mouse, dpi, media, system, keyboard, off, other
    QByteArray code;
};

const QList<Function> &functions();
// The function for an id, a keyboard shortcut ("key:ctrl+shift+f5") included.
std::optional<Function> functionForId(const QString &id);
// The id for 3 keymap bytes: a known function, a keyboard shortcut, or
// "raw:a03000" for anything else.
QString idForCode(const QByteArray &code);
// A keyboard shortcut as 3 bytes: 0x20, modifier bits, HID usage.
std::optional<QByteArray> keyCode(const QString &combo);
QString keyCombo(quint8 modifiers, quint8 usage);
QStringList keyNames();

// The mouse's physical buttons, by keymap index. The wheel's two entries
// follow them and are left alone.
struct Button {
    int index;
    QString id;   // left, right, middle, back, forward, dpi
};
const QList<Button> &buttons();

} // namespace m999
