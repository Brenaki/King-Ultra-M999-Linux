#pragma once

#include <QStringList>
#include <QTextStream>
#include <functional>
#include <memory>

#include "device.h"

namespace m999 {

// The command line: every setting the window has, with no display needed.
// Answers the exit code: 0 when it did what was asked, 1 otherwise, with the
// reason on stderr.
using Opener = std::function<std::unique_ptr<Transport>()>;
int runCli(const QStringList &arguments, QTextStream &out, QTextStream &err, const Opener &open = openDevice);

QString usage();
QString udevRule();

} // namespace m999
