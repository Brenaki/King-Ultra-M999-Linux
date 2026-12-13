#pragma once

// Talks to the mouse: finds its configuration interface among the hidraw
// nodes, and reads and writes the settings record and the keymap over it.

#include <QByteArray>
#include <QString>
#include <memory>
#include <stdexcept>

#include "protocol.h"

namespace m999 {

// A failure the window and the command line report as it is.
struct DeviceError : std::runtime_error {
    enum Kind { Missing, Permission, Io, Refused };
    DeviceError(Kind kind, const QString &message) : std::runtime_error(message.toStdString()), kind(kind) {}
    Kind kind;
};

// One request and its reply. The real one is a hidraw node; the tests use a
// mouse simulated in memory.
class Transport {
public:
    virtual ~Transport() = default;
    // Sends a 64-byte packet and answers the reply to the same command.
    virtual QByteArray transfer(const QByteArray &packet) = 0;
    // What the window says it is connected through.
    virtual QString name() const = 0;
    // The most data bytes one packet carries intact.
    virtual int maxData() const { return MaxData; }
};

struct Found {
    QString path;       // /dev/hidrawN, empty when no mouse is plugged in
    bool wireless = false;
};

// The configuration interface of a plugged-in M999 or its receiver. The
// wired mouse is preferred when both are present.
Found findDevice(const QString &sysClass = "/sys/class/hidraw");

class HidrawTransport : public Transport {
public:
    explicit HidrawTransport(const Found &found);
    ~HidrawTransport() override;
    QByteArray transfer(const QByteArray &packet) override;
    QString name() const override { return m_wireless ? QStringLiteral("wireless") : QStringLiteral("wired"); }
    int maxData() const override { return m_wireless ? MaxRadioData : MaxData; }

private:
    int m_fd = -1;
    bool m_wireless = false;
};

std::unique_ptr<Transport> openDevice();

// What the mouse holds: its header, the settings record and the keymap.
struct Snapshot {
    Header header;
    Record record;
    QByteArray keymap;
};

class Device {
public:
    explicit Device(Transport &transport) : m_transport(transport) {}

    Snapshot read();
    // Writes what changed from `before`, reads it back, and throws unless the
    // mouse now holds exactly `after`.
    void write(const Snapshot &before, const Snapshot &after);

    QByteArray readRecord();
    void writeRecord(const QByteArray &record);
    QByteArray readKeymap(int keys);
    void writeKeymap(const QByteArray &keymap);
    Header readHeader();

private:
    QByteArray command(quint8 cmd, quint8 length = 0, quint16 offset = 0, const QByteArray &data = {});
    QByteArray readArea(quint8 cmd, int size, int chunk);
    void writeArea(quint8 cmd, const QByteArray &bytes, int chunk);

    Transport &m_transport;
};

// Saves the bytes a write replaces in ~/.local/state/m999/backups, so a
// change can be undone with `m999 restore`. Answers the file written.
QString backup(const QByteArray &bytes, const QString &kind);

} // namespace m999
