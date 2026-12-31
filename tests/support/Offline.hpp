#pragma once

#include "system/PlaystationEnvironment.hpp"

#include <utility>

/// A base for consoles that a test boots: without remote access, whose port only one
/// program at a time can have.
template <typename Environment = PlaystationEnvironment>
class Offline : public Environment {
    public:
    template <typename... Arguments>
    explicit Offline(Arguments &&...arguments) : Environment(std::forward<Arguments>(arguments)...) {
        this->setRemotePort(0);
    }
};
