#pragma once

#include <memory>

#include "cli.h"
#include "device.h"

namespace m999 {

// A mouse in memory that answers like the real one: the tests drive it, and
// `M999_DEMO=1 m999 open` shows the window with it, for screenshots.
class SimulatedMouse : public Transport {
public:
    SimulatedMouse();
    QByteArray transfer(const QByteArray &packet) override;
    QString name() const override { return QStringLiteral("wired"); }

    QByteArray header, record, keymap;
    QList<QByteArray> sent;   // every packet, for the tests
    int failWritesAfter = -1; // refuse writes after this many, to test errors
};

// The settings a new M999 ships with.
QByteArray factoryRecord();
QByteArray factoryKeymap();

// Opens the same simulated mouse every time, as the real one keeps its
// settings between opens.
Opener simulatedOpener(std::shared_ptr<SimulatedMouse> mouse);

} // namespace m999
