/**
 * @file InterruptController.cpp
 * @brief I_STAT and I_MASK.
 */

#include "system/cpu/InterruptController.hpp"

void InterruptController::raise(Interrupt source) {
    status_ |= interruptBit(source);
    update();
}

void InterruptController::acknowledge(Interrupt source) {
    status_ &= ~interruptBit(source);
    update();
}

void InterruptController::setMask(p_word mask) {
    mask_ = mask & kSources;
    update();
}

void InterruptController::reset() {
    status_ = 0;
    mask_   = 0;
    update();
}

void InterruptController::update() {
    const p_word now    = status_ & mask_;
    const p_word before = pending_.exchange(now, std::memory_order_acq_rel);
    if ((now & ~before) != 0 && onPending_)
        onPending_();
}

p_word InterruptController::readRegister(p_word address, unsigned) {
    const p_word value = (address & 4) == 0 ? status_ : mask_;
    return value >> (8 * (address & 3));
}

void InterruptController::writeRegister(p_word address, p_word value, unsigned) {
    value <<= 8 * (address & 3);
    if ((address & 4) == 0) {
        status_ &= value;
        update();
    } else {
        setMask(value);
    }
}
