/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/flat_set.h"

namespace MTP {

class Instance;

namespace details {

// OwpenGram: a signed-out account with no server picked yet makes no
// network connection at all. Its instance never starts a session or asks
// for the config; picking a server creates a new instance. Main thread.

struct NetworkHoldState {
	bool holdNext = false;
	base::flat_set<const Instance*> held;
};

[[nodiscard]] inline NetworkHoldState &NetworkHold() {
	static auto result = NetworkHoldState();
	return result;
}

// Applies to the next MTP::Instance constructed.
inline void HoldNextInstanceNetwork(bool held) {
	NetworkHold().holdNext = held;
}

[[nodiscard]] inline bool TakeNextInstanceNetworkHold() {
	return std::exchange(NetworkHold().holdNext, false);
}

inline void SetInstanceNetworkHeld(const Instance *instance, bool held) {
	if (held) {
		NetworkHold().held.emplace(instance);
	} else {
		NetworkHold().held.remove(instance);
	}
}

[[nodiscard]] inline bool InstanceNetworkHeld(const Instance *instance) {
	return NetworkHold().held.contains(instance);
}

} // namespace details
} // namespace MTP
