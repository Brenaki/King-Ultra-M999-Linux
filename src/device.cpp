#include "device.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

namespace m999 {

namespace {

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Each reply waits at most this long; the mouse answers in a few ms.
constexpr int ReplyTimeoutMs = 1000;

} // namespace

Found findDevice(const QString &sysClass) {
    Found wired, wireless;
    // The configuration interface is the one whose report descriptor opens
    // the vendor usage page 0xFF1C, usage 0x92.
    static const QByteArray usage = QByteArray::fromHex("061cff0992");
    for (const QString &node : QDir(sysClass).entryList({"hidraw*"}, QDir::Dirs | QDir::System)) {
        const QString base = sysClass + "/" + node + "/device/";
        const QByteArray uevent = readFile(base + "uevent");
        const bool isMouse = uevent.contains("HID_ID=0003:0000320F:000022A4");
        const bool isReceiver = uevent.contains("HID_ID=0003:0000320F:0000226F");
        if (!isMouse && !isReceiver)
            continue;
        if (!readFile(base + "report_descriptor").contains(usage))
            continue;
        Found &slot = isMouse ? wired : wireless;
        slot.path = "/dev/" + node;
        slot.wireless = isReceiver;
    }
    return wired.path.isEmpty() ? wireless : wired;
}

HidrawTransport::HidrawTransport(const Found &found) : m_wireless(found.wireless) {
    m_fd = ::open(QFile::encodeName(found.path).constData(), O_RDWR | O_CLOEXEC);
    if (m_fd < 0) {
        if (errno == EACCES || errno == EPERM)
            throw DeviceError(DeviceError::Permission,
                              QStringLiteral("no permission to open %1").arg(found.path));
        throw DeviceError(DeviceError::Io,
                          QStringLiteral("cannot open %1: %2").arg(found.path, QString::fromLocal8Bit(strerror(errno))));
    }
}

HidrawTransport::~HidrawTransport() {
    if (m_fd >= 0)
        ::close(m_fd);
}

QByteArray HidrawTransport::transfer(const QByteArray &packet) {
    char buffer[PacketSize];
    // Input reports the mouse sent on its own would be taken for the reply.
    pollfd pfd{m_fd, POLLIN, 0};
    while (::poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN)) {
        if (::read(m_fd, buffer, sizeof buffer) <= 0)
            break;
    }
    if (::write(m_fd, packet.constData(), packet.size()) != packet.size())
        throw DeviceError(DeviceError::Io, QStringLiteral("the mouse stopped answering (write failed)"));
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ReplyTimeoutMs) {
        pfd.revents = 0;
        const int ready = ::poll(&pfd, 1, int(ReplyTimeoutMs - timer.elapsed()));
        if (ready <= 0)
            break;
        const ssize_t n = ::read(m_fd, buffer, sizeof buffer);
        if (n <= 0)
            throw DeviceError(DeviceError::Io, QStringLiteral("the mouse was unplugged"));
        const QByteArray reply(buffer, int(n));
        if (n > 7 && buffer[0] == 0x04 && buffer[3] == packet[3])
            return reply;
        // 0xAA is how the receiver says the mouse is off or out of range.
        if (n > 3 && quint8(buffer[3]) == 0xAA && m_wireless)
            throw DeviceError(DeviceError::Missing, QStringLiteral("the receiver is plugged in, but the mouse is off or out of range"));
    }
    throw DeviceError(DeviceError::Io, QStringLiteral("no answer from the mouse to command 0x%1")
                                           .arg(quint8(packet[3]), 2, 16, QChar('0')));
}

std::unique_ptr<Transport> openDevice() {
    const Found found = findDevice();
    if (found.path.isEmpty())
        throw DeviceError(DeviceError::Missing, QStringLiteral("no M999 found: plug in the mouse or its receiver"));
    return std::make_unique<HidrawTransport>(found);
}

QByteArray Device::command(quint8 cmd, quint8 length, quint16 offset, const QByteArray &data) {
    const QByteArray reply = m_transport.transfer(packet(cmd, length, offset, data));
    if (reply.size() < 8 + length)
        throw DeviceError(DeviceError::Io, QStringLiteral("short reply to command 0x%1").arg(cmd, 2, 16, QChar('0')));
    if (quint8(reply[7]) == 0xFF || quint8(reply[7]) == 0xFE)
        throw DeviceError(DeviceError::Refused, QStringLiteral("the mouse refused command 0x%1 at offset %2")
                                                    .arg(cmd, 2, 16, QChar('0'))
                                                    .arg(offset));
    return reply.mid(8, length);
}

QByteArray Device::readArea(quint8 cmd, int size, int chunk) {
    QByteArray out;
    for (int at = 0; at < size; at += chunk) {
        const int n = qMin(chunk, size - at);
        out += command(cmd, quint8(n), quint16(at));
    }
    return out;
}

void Device::writeArea(quint8 cmd, const QByteArray &bytes, int chunk) {
    for (int at = 0; at < bytes.size(); at += chunk) {
        const QByteArray part = bytes.mid(at, chunk);
        command(cmd, quint8(part.size()), quint16(at), part);
    }
}

// Every exchange is wrapped in Begin and End, as the vendor's app does; End
// is sent even when something in between failed.
Header Device::readHeader() {
    command(Begin);
    try {
        const auto header = Header::parse(readArea(ReadHeader, 0x22, m_transport.maxData()));
        command(End);
        if (!header)
            throw DeviceError(DeviceError::Io, QStringLiteral("the device did not answer like an M999"));
        return *header;
    } catch (...) {
        try { command(End); } catch (...) {}
        throw;
    }
}

QByteArray Device::readRecord() {
    command(Begin);
    try {
        const QByteArray record = readArea(ReadRecord, RecordSize, m_transport.maxData());
        command(End);
        return record;
    } catch (...) {
        try { command(End); } catch (...) {}
        throw;
    }
}

void Device::writeRecord(const QByteArray &record) {
    if (record.size() != RecordSize)
        throw DeviceError(DeviceError::Io, QStringLiteral("a settings record is %1 bytes").arg(RecordSize));
    command(Begin);
    try {
        writeArea(WriteRecord, record, m_transport.maxData());
        command(End);
    } catch (...) {
        try { command(End); } catch (...) {}
        throw;
    }
}

// Keymap chunks hold whole entries of 3 bytes: 54 by cable, 24 by radio.
static int keymapChunk(const Transport &transport) { return transport.maxData() / 3 * 3; }

QByteArray Device::readKeymap(int keys) {
    command(Begin);
    try {
        const QByteArray keymap = readArea(ReadKeymap, keys * 3, keymapChunk(m_transport));
        command(End);
        return keymap;
    } catch (...) {
        try { command(End); } catch (...) {}
        throw;
    }
}

void Device::writeKeymap(const QByteArray &keymap) {
    if (keymap.isEmpty() || keymap.size() % 3)
        throw DeviceError(DeviceError::Io, QStringLiteral("a keymap is 3 bytes per key"));
    command(Begin);
    try {
        writeArea(WriteKeymap, keymap, keymapChunk(m_transport));
        command(End);
    } catch (...) {
        try { command(End); } catch (...) {}
        throw;
    }
}

Snapshot Device::read() {
    Snapshot s;
    s.header = readHeader();
    if (s.header.keys <= 0 || s.header.keys > 128)
        throw DeviceError(DeviceError::Io, QStringLiteral("the mouse reported %1 keys").arg(s.header.keys));
    s.record = Record(readRecord());
    s.keymap = readKeymap(s.header.keys);
    return s;
}

void Device::write(const Snapshot &before, const Snapshot &after) {
    const bool record = before.record != after.record;
    const bool keymap = before.keymap != after.keymap;
    if (record) {
        backup(before.record.bytes(), "record");
        writeRecord(after.record.bytes());
    }
    if (keymap) {
        backup(before.keymap, "keymap");
        writeKeymap(after.keymap);
    }
    if (record && readRecord() != after.record.bytes())
        throw DeviceError(DeviceError::Io, QStringLiteral("the mouse holds other settings than were written"));
    if (keymap && readKeymap(after.keymap.size() / 3) != after.keymap)
        throw DeviceError(DeviceError::Io, QStringLiteral("the mouse holds other buttons than were written"));
}

QString backup(const QByteArray &bytes, const QString &kind) {
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/m999/backups";
    QDir().mkpath(folder);
    const QString path = folder + "/" + kind + "-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz") + ".bin";
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        throw DeviceError(DeviceError::Io, QStringLiteral("cannot save a backup in %1").arg(folder));
    return path;
}

} // namespace m999
