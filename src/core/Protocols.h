// Encoders for the "parsed" protocols of Flipper .ir files.
#pragma once
#include <cstdint>
#include <string>
#include "IrSignal.h"

namespace ch {

// Fills `out` with the signal for a Flipper parsed entry. Returns false when the
// protocol is not supported (the caller shows it as unsupported).
bool encodeParsed(const std::string& protocol, uint32_t address, uint32_t command, IrSignal& out);

// True for the protocol names encodeParsed() understands.
bool isSupportedProtocol(const std::string& protocol);

}  // namespace ch
