// Joining a Wi-Fi network through NetworkManager. The passphrase goes to it
// over D-Bus only, and is never logged.
#pragma once

#include "core/qr.h"

#include <QDBusConnection>

#include <atomic>

namespace omacam {

// A code with everything a join needs, of a kind that can be joined.
bool canJoin(const WifiNetwork &network);
// Why it cannot: empty when it can, or when there is nothing to say.
QString joinRefusal(const WifiNetwork &network);

// Joins NETWORK and waits for the result: a saved profile with the same name
// and passphrase, else a new one, removed again when the join fails. Blocks,
// so not for the window's thread. CANCEL ends the wait, and a new profile that
// is not connected by then is removed.
bool joinWifi(const QDBusConnection &bus, const WifiNetwork &network, const std::atomic_bool &cancel,
              int timeoutMs = 30000,
              const QString &service = QStringLiteral("org.freedesktop.NetworkManager"));

} // namespace omacam
