/**
 * @file BiosLibrary.cpp
 * @brief Kernel calls that are a small C library: memory, strings, numbers, sorting and the console.
 *
 * The real ones have faults, and software was written against them. Those that
 * change a result are kept and noted; those that write past the end are not.
 */

#include "system/RecompiledEnvironment.hpp"
#include "system/bios/Bios.hpp"
#include "util/Logger.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace {

/// No text or block can be longer than RAM; past that a pointer was wrong.
constexpr p_word kLongest = SystemMemory::kRAMSize;

} // namespace

// ── Heap ─────────────────────────────────────────────────────────────────────

void Bios::heapInit(Heap &heap, p_word address, p_word size) {
    heap = {address & ~3u, (address + size) & ~3u};
    if (heap.end - heap.start < 8 || heap.end < heap.start) {
        heap = {};
        return;
    }
    memory_.writeWord(heap.start, (heap.end - heap.start - 4) | 1);
}

p_word Bios::heapAllocate(Heap &heap, p_word size) {
    size = std::max<p_word>((size + 3) & ~3u, 4);
    if (size > kLongest)
        return 0;
    for (p_word at = heap.start; at != 0 && at < heap.end;) {
        p_word header = memory_.readWord(at);
        if ((header & 1) == 0) {
            at += 4 + header;
            continue;
        }
        // Free blocks next to each other become one here, not when freed.
        p_word room = header & ~3u;
        while (at + 4 + room < heap.end) {
            const p_word next = memory_.readWord(at + 4 + room);
            if ((next & 1) == 0)
                break;
            room += 4 + (next & ~3u);
        }
        if (room < size) {
            memory_.writeWord(at, room | 1);
            at += 4 + room;
            continue;
        }
        if (room >= size + 8) {
            memory_.writeWord(at + 4 + size, (room - size - 4) | 1);
            room = size;
        }
        memory_.writeWord(at, room);
        return at + 4;
    }
    return 0;
}

void Bios::heapFree(p_word block) {
    if (block != 0)
        memory_.writeWord(block - 4, memory_.readWord(block - 4) | 1);
}

// ── Memory ───────────────────────────────────────────────────────────────────

p_word Bios::fill(p_word to, p_byte value, p_word size) {
    if (to == 0 || size == 0 || size > kLongest)
        return 0;
    for (p_word i = 0; i < size; ++i)
        memory_.writeByte(to + i, value);
    return to;
}

p_word Bios::copy(p_word to, p_word from, p_word size) {
    if (to != 0 && size <= kLongest)
        for (p_word i = 0; i < size; ++i)
            memory_.writeByte(to + i, memory_.readByte(from + i));
    return to;
}

p_word Bios::move(p_word to, p_word from, p_word size) {
    if (to == 0 || size > kLongest)
        return to;
    if (to <= from)
        return copy(to, from, size);
    for (p_word i = size; i-- != 0;)
        memory_.writeByte(to + i, memory_.readByte(from + i));
    return to;
}

/// A fault that is kept: the difference is taken one byte after the first
/// that differs.
p_word Bios::compare(p_word a, p_word b, p_word size) {
    if (a == 0 || b == 0)
        return 0;
    for (p_word i = 0; i < std::min(size, kLongest); ++i)
        if (memory_.readByte(a + i) != memory_.readByte(b + i))
            return p_word{memory_.readByte(a + i + 1)} - memory_.readByte(b + i + 1);
    return 0;
}

// ── Strings ──────────────────────────────────────────────────────────────────

p_word Bios::length(p_word text) const {
    p_word size = 0;
    while (text != 0 && size < kLongest && memory_.readByte(text + size) != 0)
        ++size;
    return size;
}

p_word Bios::compareText(p_word a, p_word b, p_word most) {
    if (a == 0 || b == 0)
        return a == b ? 0 : a == 0 ? ~p_word{0} : 1;
    const auto at = [this](p_word address) { return static_cast<std::int32_t>(static_cast<std::int8_t>(memory_.readByte(address))); };
    for (p_word i = 0; i < std::min(most, kLongest); ++i) {
        const std::int32_t left = at(a + i), right = at(b + i);
        if (left != right)
            return static_cast<p_word>(left - right);
        if (left == 0)
            break;
    }
    return 0;
}

p_word Bios::copyText(p_word to, p_word from, p_word most, bool pad) {
    if (to == 0 || from == 0)
        return 0;
    bool ended = false;
    for (p_word i = 0; i < std::min(most, kLongest); ++i) {
        const p_byte c = ended ? p_byte{0} : memory_.readByte(from + i);
        memory_.writeByte(to + i, c);
        ended = ended || c == 0;
        if (ended && !pad)
            break;
    }
    return to;
}

p_word Bios::findCharacter(p_word text, p_byte wanted, bool last) {
    p_word found = 0;
    for (p_word i = 0; text != 0 && i < kLongest; ++i) {
        const p_byte c = memory_.readByte(text + i);
        if (c == wanted) {
            found = text + i;
            if (!last)
                break;
        }
        if (c == 0)
            break;
    }
    return found;
}

/// How far @p text goes on with characters that are, or are not, in @p list.
p_word Bios::span(p_word text, p_word list, bool inList) {
    p_word i = 0;
    for (; text != 0 && i < kLongest; ++i) {
        const p_byte c = memory_.readByte(text + i);
        if (c == 0 || (findCharacter(list, c, false) != 0) != inList)
            break;
    }
    return i;
}

p_word Bios::nextToken(p_word text, p_word list) {
    // The text is taken apart in a copy of the kernel's.
    constexpr p_word kBuffer = 0x8000C000;
    if (text != 0) {
        copyText(kBuffer, text, 0x100, false);
        memory_.writeByte(kBuffer + 0xFF, 0);
        nextToken_ = kBuffer;
    }
    if (nextToken_ == 0 || memory_.readByte(nextToken_) == 0)
        return 0;
    const p_word token = nextToken_;
    p_word       at    = token + span(token, list, false);
    if (memory_.readByte(at) != 0) {
        memory_.writeByte(at++, 0);
        at += span(at, list, true);
    }
    nextToken_ = at;
    return token;
}

/// A fault that is kept: after a match that breaks off, the search goes on from
/// there instead of one after its start. "aab" is not found in "aaab".
p_word Bios::findText(p_word text, p_word wanted) {
    const p_word size = length(wanted);
    p_word       at   = text;
    while (text != 0 && wanted != 0 && memory_.readByte(at) != 0) {
        p_word same = 0;
        while (same < size && memory_.readByte(at + same) == memory_.readByte(wanted + same))
            ++same;
        if (same == size)
            return at;
        at += std::max<p_word>(same, 1);
    }
    return 0;
}

// ── Numbers ──────────────────────────────────────────────────────────────────

/// strtol and its relatives. "0x", "0b" and "o" at the front choose the base,
/// whatever was asked for; @p octalByZero makes a leading 0 do that for octal.
p_word Bios::number(p_word text, p_word endPointer, p_word base, bool sign, bool octalByZero) {
    if (text == 0)
        return 0;
    p_word     at = text;
    const auto c  = [this, &at](p_word offset = 0) { return static_cast<char>(memory_.readByte(at + offset)); };
    while ((c() >= 9 && c() <= 13) || c() == ' ')
        ++at;
    const bool negative = sign && c() == '-';
    if (negative)
        ++at;
    if (base < 2 || base > 36)
        base = 10;
    if (c() == '0' && (c(1) == 'x' || c(1) == 'X')) {
        base = 16;
        at += 2;
    } else if (c() == '0' && (c(1) == 'b' || c(1) == 'B')) {
        base = 2;
        at += 2;
    } else if (octalByZero ? c() == '0' : c() == 'o' || c() == 'O') {
        base = 8;
        ++at;
    }
    p_word value = 0;
    for (;; ++at) {
        const char   digit = c();
        const p_word worth = digit >= '0' && digit <= '9'   ? static_cast<p_word>(digit - '0')
                             : digit >= 'A' && digit <= 'Z' ? static_cast<p_word>(digit - 'A' + 10)
                             : digit >= 'a' && digit <= 'z' ? static_cast<p_word>(digit - 'a' + 10)
                                                            : 99;
        if (worth >= base)
            break;
        value = value * base + worth;
    }
    if (endPointer != 0)
        memory_.writeWord(endPointer, at);
    return negative ? 0 - value : value;
}

// ── Sorting ──────────────────────────────────────────────────────────────────

/// A heap sort: it ends whatever the program's comparison says.
void Bios::sort(p_word base, p_word count, p_word width, p_word callback) {
    if (count < 2 || width == 0 || count > kLongest / width)
        return;
    const auto item  = [=](p_word index) { return base + index * width; };
    const auto below = [&](p_word a, p_word b) { return static_cast<std::int32_t>(callProgram(callback, item(a), item(b))) < 0; };
    const auto swap  = [&](p_word a, p_word b) {
        for (p_word i = 0; i < width; ++i) {
            const p_byte kept = memory_.readByte(item(a) + i);
            memory_.writeByte(item(a) + i, memory_.readByte(item(b) + i));
            memory_.writeByte(item(b) + i, kept);
        }
    };
    const auto sink = [&](p_word root, p_word size) {
        for (p_word child = 2 * root + 1; child < size; child = 2 * root + 1) {
            if (child + 1 < size && below(child, child + 1))
                ++child;
            if (!below(root, child))
                return;
            swap(root, child);
            root = child;
        }
    };
    for (p_word root = count / 2; root-- != 0;)
        sink(root, count);
    for (p_word last = count - 1; last != 0; --last) {
        swap(0, last);
        sink(0, last);
    }
}

p_word Bios::search(bool sorted) {
    const p_word key = argument(0), base = argument(1), count = argument(2), width = argument(3), callback = argument(4);
    if (!sorted) {
        for (p_word i = 0; i < count; ++i)
            if (callProgram(callback, key, base + i * width) == 0)
                return base + i * width;
        return 0;
    }
    for (p_word low = 0, high = count; low < high;) {
        const p_word       middle = low + (high - low) / 2;
        const std::int32_t order  = static_cast<std::int32_t>(callProgram(callback, key, base + middle * width));
        if (order == 0)
            return base + middle * width;
        (order < 0 ? high : low) = order < 0 ? middle : middle + 1;
    }
    return 0;
}

// ── Console ──────────────────────────────────────────────────────────────────

void Bios::write(char character) {
    constexpr std::size_t kLongestLine = 1024;
    if (character != '\n' && character != '\r')
        line_ += character;
    if (character != '\n' && line_.size() < kLongestLine)
        return;
    if (console_)
        console_(line_);
    else
        Logger::log("[tty] %s", line_.c_str());
    line_.clear();
}

void Bios::print(p_word format) {
    unsigned   next = 1;
    const auto take = [this, &next] { return argument(next++); };
    p_word     size = 0;
    const auto put  = [this, &size](std::string_view text) {
        for (const char c : text)
            write(c);
        size += static_cast<p_word>(text.size());
    };
    for (p_word at = format; at != 0 && memory_.readByte(at) != 0; ++at) {
        char c = static_cast<char>(memory_.readByte(at));
        if (c != '%') {
            put({&c, 1});
            continue;
        }
        const auto read = [this, &at] { return static_cast<char>(memory_.readByte(++at)); };
        std::string flags;
        for (c = read(); c == '-' || c == '+' || c == ' ' || c == '#' || c == '0'; c = read())
            flags += c;
        // Width and precision, each a number or an argument.
        const auto amount = [&]() -> int {
            if (c == '*') {
                c = read();
                return static_cast<int>(take());
            }
            int value = 0;
            for (; c >= '0' && c <= '9'; c = read())
                value = std::min(value * 10 + (c - '0'), 1000);
            return value;
        };
        int width = amount(), precision = -1;
        if (width < 0) {
            flags += '-';
            width = -width;
        }
        if (c == '.') {
            c         = read();
            precision = amount();
        }
        bool half = false;
        for (; c == 'h' || c == 'l' || c == 'L'; c = read())
            half = c == 'h';
        width     = std::min(width, 1000);
        precision = std::min(precision, 1000);

        std::string spec = "%" + flags + "*.*";
        char        text[1100];
        const auto  show = [&](auto value) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
            std::snprintf(text, sizeof text, spec.c_str(), width, precision, value);
#pragma GCC diagnostic pop
            put(text);
        };
        switch (c) {
            case 'd':
            case 'i':
            case 'D': {
                const p_word value = take();
                spec += 'd';
                show(half ? static_cast<int>(static_cast<std::int16_t>(value)) : static_cast<int>(value));
                break;
            }
            case 'u':
            case 'U':
            case 'o':
            case 'O':
            case 'x':
            case 'X':
            case 'p': {
                const p_word value = take();
                spec += c == 'U' ? 'u' : c == 'O' ? 'o' : c == 'p' ? 'x' : c;
                // Half a word is taken for signed: a fault of the kernel's.
                show(half ? static_cast<unsigned>(static_cast<std::int16_t>(value)) : static_cast<unsigned>(value));
                break;
            }
            case 'c': {
                const std::string character(1, static_cast<char>(take()));
                const std::string padding(static_cast<std::size_t>(std::max(width - 1, 0)), ' ');
                const bool        left = flags.find('-') != std::string::npos;
                put(left ? character + padding : padding + character);
                break;
            }
            case 's': {
                const p_word address = take();
                std::string  value   = address == 0 ? "<NULL>" : "";
                for (p_word i = 0; address != 0 && i < 1000 && memory_.readByte(address + i) != 0; ++i)
                    value += static_cast<char>(memory_.readByte(address + i));
                spec += 's';
                show(value.c_str());
                break;
            }
            case 'n': memory_.writeWord(take(), size); break;
            case 0:   return; // the format ends in the middle
            default:  put({&c, 1}); break;
        }
    }
    give(size);
}
