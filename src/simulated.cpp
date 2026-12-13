#include "simulated.h"

namespace m999 {

QByteArray factoryRecord() {
    // As read from a real M999, firmware 1.04.
    return QByteArray::fromHex(
        "000104020001 00ff0000 0003 0000"
        "010020032003ff0000"
        "010016032003 0000ff"
        "01003606400600ff00"
        "01005609800c00ffff"
        "0100760c0019ff00cb"
        "0100070200 19ff4000"
        "000000000000000000"
        "030a030a01000000 0001");
}

QByteArray factoryKeymap() {
    QByteArray keymap = QByteArray::fromHex("100100 100400 100200 100800 101000 130300 a03000 a03100");
    while (keymap.size() < 42 * 3)
        keymap += QByteArray::fromHex("a00000");
    return keymap;
}

SimulatedMouse::SimulatedMouse()
    : header(QByteArray::fromHex("aa550000202a181501700032080232000005").leftJustified(34, '\0')),
      record(factoryRecord()), keymap(factoryKeymap()) {}

QByteArray SimulatedMouse::transfer(const QByteArray &packet) {
    sent << packet;
    QByteArray p = packet;
    if (wireless)
        p.replace(8 + MaxRadioData, p.size() - 8 - MaxRadioData, QByteArray(p.size() - 8 - MaxRadioData, '\0'));
    const quint8 cmd = quint8(p[3]);
    const int length = quint8(p[4]);
    const int offset = quint8(p[5]) | quint8(p[6]) << 8;
    QByteArray reply = p;
    reply[7] = 0;
    auto readFrom = [&](const QByteArray &area) {
        if (offset + length > area.size()) {
            reply[7] = char(0xFF);
            return;
        }
        reply.replace(8, length, area.mid(offset, length));
    };
    auto writeTo = [&](QByteArray &area) {
        if (offset + length > area.size() || failWritesAfter == 0) {
            reply[7] = char(0xFF);
            return;
        }
        if (failWritesAfter > 0)
            --failWritesAfter;
        area.replace(offset, length, p.mid(8, length));
    };
    switch (cmd) {
    case Begin:
    case End: break;
    case ReadHeader: readFrom(header); break;
    case ReadRecord: readFrom(record); break;
    case WriteRecord: writeTo(record); break;
    case ReadKeymap: readFrom(keymap); break;
    case WriteKeymap: writeTo(keymap); break;
    default: reply[7] = char(0xFF);
    }
    if (wireless)
        reply.replace(8 + MaxRadioData, reply.size() - 8 - MaxRadioData, QByteArray(reply.size() - 8 - MaxRadioData, '\0'));
    return reply;
}

namespace {
class Shared : public Transport {
public:
    explicit Shared(std::shared_ptr<SimulatedMouse> mouse) : m_mouse(std::move(mouse)) {}
    QByteArray transfer(const QByteArray &packet) override { return m_mouse->transfer(packet); }
    QString name() const override { return m_mouse->name(); }
    int maxData() const override { return m_mouse->maxData(); }

private:
    std::shared_ptr<SimulatedMouse> m_mouse;
};
} // namespace

Opener simulatedOpener(std::shared_ptr<SimulatedMouse> mouse) {
    return [mouse] { return std::unique_ptr<Transport>(new Shared(mouse)); };
}

} // namespace m999
