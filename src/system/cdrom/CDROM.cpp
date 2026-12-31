/**
 * @file CDROM.cpp
 * @brief The disc drive: registers, commands and the disc going round.
 */

#include "system/cdrom/CDROM.hpp"

#include "util/Logger.hpp"

#include <algorithm>
#include <cstdlib>
#include <string_view>
#include <utility>

namespace {

using Cycles = Scheduler::Cycles;

// How long things take, from psx-spx's measurements on a console.
constexpr Cycles kFirstAnswer        = 0xC4E1;
constexpr Cycles kFirstAnswerStopped = 0x5CF4;
constexpr Cycles kFirstAnswerInit    = 0x13CCE;
constexpr Cycles kGetID              = 0x4A00;
constexpr Cycles kPauseIdle          = 0x1DF2;
constexpr Cycles kStop               = 0xD38ACA; ///< at normal speed; nearly twice that at double
constexpr Cycles kStopFast           = 0x18A6076;
constexpr Cycles kStopped            = 0x1D7B;
constexpr Cycles kPauseSectors       = 5;
constexpr Cycles kReadTOC            = Scheduler::kClockHz;
constexpr Cycles kSpinUp             = Scheduler::kClockHz;
/// From an acknowledgement to the next interrupt.
constexpr Cycles kBetweenInterrupts = 2000;
/// While software has not taken a sector and fast loading waits for it.
constexpr Cycles kFastRetry = 2000;

enum Mode : p_byte {
    DoubleSpeed  = 0x80,
    PlayXA       = 0x40,
    WholeSector  = 0x20,
    IgnoreSize   = 0x10,
    Filter       = 0x08,
    Report       = 0x04,
    AutoPause    = 0x02,
    ReadAudio    = 0x01,
};
enum Submode : p_byte { SubmodeAudio = 0x04, SubmodeRealTime = 0x40 };
enum Error : p_byte { SeekFailed = 0x04, LidOpened = 0x08, BadParameter = 0x10, WrongCount = 0x20, BadCommand = 0x40, NotReady = 0x80 };

constexpr std::size_t kParameterRoom = 16;

} // namespace

CDROM::CDROM(Scheduler &scheduler, InterruptController &interrupts) : scheduler_(scheduler), interrupts_(interrupts) {
    scheduler_.setHandler(Scheduler::Event::CDCommand, [this] { onCommand(); });
    scheduler_.setHandler(Scheduler::Event::CDDrive, [this] { onDrive(); });
    scheduler_.setHandler(Scheduler::Event::CDDeliver, [this] { deliver(); });
    scheduler_.setHandler(Scheduler::Event::CDLater, [this] {
        if (const auto what = std::exchange(later_, nullptr))
            second_ = what();
        deliver();
    });
}

/// As the BIOS leaves it when it has started a disc.
void CDROM::reset() {
    for (const auto event : {Scheduler::Event::CDCommand, Scheduler::Event::CDDrive, Scheduler::Event::CDDeliver,
                             Scheduler::Event::CDLater})
        scheduler_.cancel(event);
    bank_ = mask_ = interrupt_ = 0;
    line_ = ready_ = false;
    result_.fill(0);
    resultSize_ = resultAt_ = 0;
    parameters_.clear();
    command_.reset();
    later_ = nullptr;
    second_.reset();
    data_.reset();
    waiting_.clear();
    announced_.clear();
    requested_.clear();
    requestedAt_ = 0;
    state_       = disc_ ? State::Idle : State::Stopped;
    lidOpened_ = lidOpen_ = false;
    setLocation_.reset();
    sector_ = target_ = 0;
    seekForCommand_   = false;
    skip_             = 0;
    playTrack_        = 0;
    mode_             = WholeSector;
    wholeSectors_     = true;
    filter_           = {};
    header_.reset();
    sound_.reset();
    volumeWanted_ = {0x80, 0, 0x80, 0};
}

void CDROM::openLid() {
    if (lidOpen_)
        return;
    lidOpen_ = lidOpened_ = true;
    disc_                 = nullptr;
    stopDrive(State::Stopped);
    later_ = nullptr;
    // Told at once, whatever is going on.
    second_ = Answer{5, {0x11, LidOpened}};
    deliver();
}

void CDROM::closeLid(std::shared_ptr<DiscImage> disc) {
    disc_    = std::move(disc);
    lidOpen_ = false;
    if (disc_ && state_ == State::Stopped) { // it starts to turn, and reads the contents
        target_ = 0;
        seek(State::Idle);
    }
}

// ── Answers ──────────────────────────────────────────────────────────────────

p_byte CDROM::status() const {
    p_byte status = state_ == State::Stopped ? 0 : 0x02;
    status |= state_ == State::Playing ? 0x80 : state_ == State::Seeking ? 0x40 : state_ == State::Reading ? 0x20 : 0;
    return static_cast<p_byte>(status | (lidOpened_ ? 0x10 : 0));
}

void CDROM::answer(p_byte interrupt, Bytes bytes, bool sector) {
    result_.fill(0);
    std::ranges::copy(bytes, result_.begin());
    resultSize_ = static_cast<unsigned>(bytes.size());
    resultAt_   = 0;
    if (sector)
        announced_ = std::move(waiting_);
    interrupt_ = interrupt;
    updateInterrupt();
}

void CDROM::updateInterrupt() {
    const bool line = (interrupt_ & mask_) != 0;
    if (line && !line_)
        interrupts_.raise(Interrupt::CDROM);
    line_ = line;
}

void CDROM::later(Cycles cycles, std::function<Answer()> what) {
    later_ = std::move(what);
    second_.reset();
    scheduler_.schedule(Scheduler::Event::CDLater, scheduler_.now() + cycles);
}

/// The next interrupt, if the one before has been acknowledged.
void CDROM::deliver() {
    if (interrupt_ != 0 || scheduler_.scheduled(Scheduler::Event::CDDeliver))
        return;
    if (ready_) {
        ready_ = false;
        onCommand();
    } else if (second_) {
        const Answer next = *std::exchange(second_, std::nullopt);
        answer(next.interrupt, next.bytes);
    } else if (data_) {
        const Answer next = *std::exchange(data_, std::nullopt);
        answer(next.interrupt, next.bytes, next.sector);
    }
}

void CDROM::deliverSoon() {
    scheduler_.schedule(Scheduler::Event::CDDeliver, scheduler_.now() + kBetweenInterrupts);
}

// ── Commands ─────────────────────────────────────────────────────────────────

std::optional<CDROM::Parameters> CDROM::parametersOf(p_byte command) {
    switch (command) {
        case 0x02: return Parameters{3, 3};
        case 0x03: return Parameters{0, 1};
        case 0x0D: return Parameters{2, 2};
        case 0x0E:
        case 0x12:
        case 0x14: return Parameters{1, 1};
        case 0x19: return Parameters{1, 16};
        case 0x1C: return Parameters{0, 16};
        case 0x1D: return Parameters{2, 2};
        case 0x00:
        case 0x17:
        case 0x18:
        case 0x1F: return std::nullopt;
        default:   return command < 0x1F ? std::optional(Parameters{0, 0}) : std::nullopt;
    }
}

void CDROM::onCommand() {
    if (!command_)
        return;
    if (interrupt_ != 0) { // it waits until that has been acknowledged
        ready_ = true;
        return;
    }
    const p_byte command    = *std::exchange(command_, std::nullopt);
    const Bytes  parameters = std::exchange(parameters_, {});
    const auto   wants      = parametersOf(command);
    if (!wants)
        fail(BadCommand);
    else if (parameters.size() < wants->least || parameters.size() > wants->most)
        fail(WrongCount);
    else
        execute(command, parameters);
}

void CDROM::execute(p_byte command, const Bytes &parameters) {
    const bool needsDisc = (command >= 0x02 && command <= 0x09) || (command >= 0x0B && command <= 0x0D) ||
                           (command >= 0x10 && command <= 0x16) || command == 0x1A || command == 0x1B || command == 0x1D;
    // The start of a new disc is not over until its contents have been read.
    const bool starting = state_ == State::Seeking && afterSeek_ == State::Idle && !seekForCommand_;
    if (needsDisc && (!disc_ || starting))
        return fail(NotReady);
    const auto bcd = [&parameters](std::size_t index) { return fromBCD(parameters[index]); };
    switch (command) {
        case 0x01: // Nop
            acknowledge();
            lidOpened_ = lidOpen_;
            break;
        case 0x02: // Setloc
            if (!isBCD(parameters[0]) || !isBCD(parameters[1]) || !isBCD(parameters[2]) || bcd(1) >= 60 || bcd(2) >= 75)
                return fail(BadParameter);
            setLocation_ = DiscImage::sectorOf({parameters[0], parameters[1], parameters[2]});
            acknowledge();
            break;
        case 0x03: { // Play
            acknowledge();
            skip_                = 0;
            const unsigned track = parameters.empty() ? 0 : bcd(0);
            if (track != 0) {
                const auto &tracks = disc_->tracks();
                const auto  wanted = std::ranges::find(tracks, track, &DiscImage::Track::number);
                // One that does not exist starts the current one again.
                const unsigned now = disc_->position(sector_).track;
                const auto     current = std::ranges::find(tracks, now, &DiscImage::Track::number);
                target_ = wanted != tracks.end() ? wanted->start : current != tracks.end() ? current->start : tracks.back().start;
            } else if (setLocation_) {
                target_ = *setLocation_;
            } else if (state_ == State::Playing || (state_ == State::Seeking && afterSeek_ == State::Playing)) {
                break;
            } else {
                target_ = sector_;
            }
            setLocation_.reset();
            playTrack_ = track;
            seekData_  = false;
            seek(State::Playing);
            break;
        }
        case 0x04: // Forward
        case 0x05: // Backward
            if (state_ != State::Playing)
                return fail(NotReady);
            acknowledge();
            skip_ = command == 0x04 ? 12 : -12;
            break;
        case 0x06: // ReadN
        case 0x1B: // ReadS
            acknowledge();
            if (setLocation_)
                target_ = *std::exchange(setLocation_, std::nullopt);
            else if (state_ == State::Reading || (state_ == State::Seeking && afterSeek_ == State::Reading))
                break;
            else
                target_ = sector_;
            header_.reset();
            seekData_ = true;
            seek(State::Reading);
            break;
        case 0x07: // MotorOn
            if (state_ != State::Stopped)
                return fail(WrongCount);
            acknowledge();
            state_ = State::Idle;
            laterStatus(kSpinUp);
            break;
        case 0x08: { // Stop
            const bool   was  = state_ != State::Stopped;
            const Cycles time = !was ? kStopped : (mode_ & DoubleSpeed) != 0 ? kStopFast : kStop;
            stopDrive(was ? State::Idle : State::Stopped);
            acknowledge();
            later(time, [this] {
                stopDrive(State::Stopped);
                sector_ = 0;
                return Answer{2, {status()}};
            });
            break;
        }
        case 0x09: { // Pause
            const bool active = state_ != State::Idle && state_ != State::Stopped;
            acknowledge(); // with what it was doing
            if (state_ == State::Reading && header_)
                --sector_; // the last one read comes again
            if (state_ == State::Seeking)
                sector_ = target_;
            if (active)
                stopDrive(State::Idle, false);
            laterStatus(active ? kPauseSectors * sectorTime() : kPauseIdle);
            break;
        }
        case 0x0A: // Init
            mode_         = WholeSector;
            wholeSectors_ = true;
            acknowledge();
            stopDrive(state_);
            sound_.setMuted(false);
            setLocation_.reset();
            if (!disc_) {
                laterStatus(kFirstAnswer);
                break;
            }
            target_         = 0;
            seekForCommand_ = true;
            seekData_       = false;
            seek(State::Idle);
            break;
        case 0x0B: // Mute
        case 0x0C: // Demute
            if (beforeSound_)
                beforeSound_();
            sound_.setMuted(command == 0x0B);
            acknowledge();
            break;
        case 0x0D: // Setfilter
            filter_ = {parameters[0], parameters[1]};
            acknowledge();
            break;
        case 0x0E: // Setmode
            mode_ = parameters[0];
            if ((mode_ & IgnoreSize) == 0)
                wholeSectors_ = (mode_ & WholeSector) != 0;
            acknowledge();
            break;
        case 0x0F: answer(3, {status(), mode_, 0, filter_[0], filter_[1]}); break; // Getparam
        case 0x10: // GetlocL
            if (!header_)
                return fail(NotReady);
            answer(3, Bytes(header_->begin(), header_->end()));
            break;
        case 0x11: { // GetlocP
            const auto at = disc_->position(place());
            answer(3, {at.track == 0 ? p_byte{0xAA} : toBCD(at.track), toBCD(at.index), at.inTrack.minute, at.inTrack.second,
                       at.inTrack.sector, at.onDisc.minute, at.onDisc.second, at.onDisc.sector});
            break;
        }
        case 0x12: // SetSession: images have only one
            if (parameters[0] == 0)
                return fail(BadParameter);
            if (state_ == State::Reading || state_ == State::Playing)
                return fail(NotReady);
            acknowledge();
            later(kReadTOC, [this, good = parameters[0] == 1] {
                return good ? Answer{2, {status()}} : Answer{5, {static_cast<p_byte>(status() | 4), BadCommand}};
            });
            break;
        case 0x13: // GetTN
            answer(3, {status(), toBCD(disc_->tracks().front().number), toBCD(disc_->tracks().back().number)});
            break;
        case 0x14: { // GetTD
            const auto track = std::ranges::find(disc_->tracks(), bcd(0), &DiscImage::Track::number);
            if (!isBCD(parameters[0]) || (parameters[0] != 0 && track == disc_->tracks().end()))
                return fail(BadParameter);
            const DiscTime time = DiscImage::timeOf(parameters[0] == 0 ? disc_->leadOut() : track->start);
            answer(3, {status(), time.minute, time.second});
            break;
        }
        case 0x15: // SeekL
        case 0x16: // SeekP
            acknowledge();
            target_ = setLocation_ ? *std::exchange(setLocation_, std::nullopt) : sector_;
            header_.reset();
            seekForCommand_ = true;
            seekData_       = command == 0x15;
            seek(State::Idle);
            break;
        case 0x19: test(parameters); break;
        case 0x1A: // GetID
            acknowledge();
            later(kGetID, [this] {
                if (!disc_)
                    return Answer{5, {0x08, 0x40, 0, 0, 0, 0, 0, 0}};
                if (disc_->tracks().front().audio)
                    return Answer{5, {static_cast<p_byte>(status() | 8), 0x90, 0, 0, 0, 0, 0, 0}};
                const char region = disc_->region() != 0 ? disc_->region() : region_;
                return Answer{2, {status(), 0, 0x20, 0, 'S', 'C', 'E', static_cast<p_byte>(region)}};
            });
            break;
        case 0x1C: { // Reset
            acknowledge();
            const auto interrupt = interrupt_;
            const auto result = result_;
            const auto size   = resultSize_;
            const auto mask   = mask_;
            const auto bank   = bank_;
            const auto line   = line_;
            const bool opened = lidOpened_, open = lidOpen_;
            reset();
            interrupt_  = interrupt;
            result_     = result;
            resultSize_ = size;
            mask_       = mask;
            bank_       = bank;
            line_       = line;
            lidOpened_  = opened;
            lidOpen_    = open;
            break;
        }
        case 0x1D: { // GetQ: of the lead-in, where the table of contents is
            const p_byte point  = parameters[1];
            const auto  &tracks = disc_->tracks();
            const auto   track  = std::ranges::find(tracks, fromBCD(point), &DiscImage::Track::number);
            Bytes        q{0x41, 0, point, 0, 0, 0, 0, 0, 0, 0, 0};
            const auto   setTime = [&q](DiscTime time) {
                q[7] = time.minute;
                q[8] = time.second;
                q[9] = time.sector;
            };
            bool known = parameters[0] == 1;
            if (point == 0xA0) {
                q[7] = toBCD(tracks.front().number);
                q[8] = 0x20;
            } else if (point == 0xA1) {
                q[7] = toBCD(tracks.back().number);
            } else if (point == 0xA2) {
                setTime(DiscImage::timeOf(disc_->leadOut()));
            } else if (isBCD(point) && track != tracks.end()) {
                q[0] = track->audio ? 0x01 : 0x41;
                setTime(DiscImage::timeOf(track->start));
            } else {
                known = false;
            }
            acknowledge();
            stopDrive(State::Idle);
            later(kReadTOC, [this, q, known] {
                return known ? Answer{2, q} : Answer{5, {static_cast<p_byte>(status() | 4), SeekFailed}};
            });
            break;
        }
        case 0x1E: // ReadTOC
            stopDrive(state_ == State::Stopped ? State::Stopped : State::Idle);
            acknowledge();
            laterStatus(kReadTOC);
            break;
        default: fail(BadCommand); break;
    }
}

void CDROM::test(const Bytes &parameters) {
    const auto text = [this](std::string_view words) { answer(3, Bytes(words.begin(), words.end())); };
    switch (parameters[0]) {
        case 0x04: acknowledge(); break;
        case 0x05: { // how often it read the licence, and how often with success
            const p_byte good = disc_ && !disc_->tracks().front().audio ? 1 : 0;
            answer(3, {good, good});
            break;
        }
        case 0x20: answer(3, {0x97, 0x01, 0x10, 0xC2}); break; // the version of a PU-18's
        case 0x21: answer(3, {static_cast<p_byte>(lidOpen_ ? 2 : 0)}); break;
        case 0x22: text(region_ == 'E' ? "for Europe" : region_ == 'I' ? "for Japan" : "for U/C"); break;
        case 0x23:
        case 0x24: text("CXD2545Q"); break;
        case 0x25: text("CXD1815Q"); break;
        default:
            // Moving the parts of the drive about.
            if (parameters[0] <= 0x03 || (parameters[0] >= 0x10 && parameters[0] <= 0x1A))
                acknowledge();
            else
                fail(BadParameter);
            break;
    }
}

// ── The disc ─────────────────────────────────────────────────────────────────

Cycles CDROM::sectorTime() const {
    const Cycles time = Scheduler::kClockHz / DiscImage::kPerSecond;
    return (mode_ & DoubleSpeed) != 0 ? time / 2 : time;
}

/// Roughly: psx-spx has no measurements. A third of a second across the disc, and
/// more than twice that at most.
Cycles CDROM::seekTime(int from, int to) const {
    constexpr int kWholeDisc = 72 * 60 * DiscImage::kPerSecond;
    constexpr int kNear      = 30 * DiscImage::kPerSecond;
    const int     distance   = std::min(std::abs(to - from), kWholeDisc);
    Cycles        time       = 4 * sectorTime() + Scheduler::kClockHz / 3 * static_cast<Cycles>(distance) / kWholeDisc;
    if (distance >= kNear)
        time += Scheduler::kClockHz / 5;
    if (state_ == State::Stopped)
        time += kSpinUp;
    return time / (afterSeek_ == State::Playing ? 1 : fast_);
}

/// The sector passing under the head. When it stays at a place, that is one of the
/// eight before, again and again.
int CDROM::place() const {
    if (state_ == State::Idle)
        return sector_ - 1 - static_cast<int>(scheduler_.now() / sectorTime() % 8);
    return state_ == State::Reading || state_ == State::Playing ? sector_ - 1 : sector_;
}

void CDROM::silence() {
    if (beforeSound_)
        beforeSound_();
    sound_.clear();
}

/// Ends whatever the disc was doing. Sound that has been read already plays on
/// unless @p quiet.
void CDROM::stopDrive(State state, bool quiet) {
    if (quiet)
        silence();
    scheduler_.cancel(Scheduler::Event::CDDrive);
    data_.reset();
    state_          = state;
    seekForCommand_ = false;
}

/// Moves to target_, and then does @p next.
void CDROM::seek(State next) {
    silence();
    data_.reset();
    if (!seekForCommand_ && later_) { // the answer of a command that this one ends
        later_ = nullptr;
        scheduler_.cancel(Scheduler::Event::CDLater);
    }
    afterSeek_        = next;
    const Cycles time = seekTime(sector_, target_);
    state_            = State::Seeking;
    scheduler_.schedule(Scheduler::Event::CDDrive, scheduler_.now() + time);
}

void CDROM::arrive() {
    state_               = State::Idle;
    sector_              = target_;
    const bool answering = std::exchange(seekForCommand_, false);
    const auto at        = disc_->position(target_);
    // Data is found by the headers of its sectors, which audio tracks do not have.
    const bool lost = target_ >= disc_->leadOut() || (seekData_ && at.audio && (mode_ & ReadAudio) == 0);
    if (lost && (answering || afterSeek_ != State::Idle)) {
        state_  = State::Stopped;
        second_ = Answer{5, {static_cast<p_byte>(status() | 4), SeekFailed}};
        deliver();
        return;
    }
    state_ = afterSeek_;
    if (answering) {
        if (seekData_) {
            DiscImage::Sector sector;
            disc_->read(target_, sector);
            header_.emplace();
            std::copy_n(&sector[12], 8, header_->begin());
        }
        second_ = Answer{2, {status()}};
        deliver();
    }
    if (state_ != State::Idle)
        scheduler_.schedule(Scheduler::Event::CDDrive, scheduler_.now() + sectorTime());
}

void CDROM::onDrive() {
    if (state_ == State::Seeking)
        return arrive();
    if (state_ == State::Idle || state_ == State::Stopped)
        return;
    Cycles     next = sectorTime();
    const bool loud = state_ == State::Playing || (mode_ & (PlayXA | ReadAudio)) != 0;
    if (!loud && fast_ > 1) {
        next /= fast_;
        if (data_) { // software still has the one before
            scheduler_.schedule(Scheduler::Event::CDDrive, scheduler_.now() + kFastRetry);
            return;
        }
    }
    if (sector_ >= disc_->leadOut()) {
        const bool playing = state_ == State::Playing;
        stopDrive(playing ? State::Stopped : State::Idle);
        data_ = Answer{4, {status()}};
        deliver();
        return;
    }
    if (state_ == State::Playing)
        playSector();
    else
        readSector();
    if (state_ == State::Reading || state_ == State::Playing)
        scheduler_.schedule(Scheduler::Event::CDDrive, scheduler_.now() + next);
}

void CDROM::readSector() {
    DiscImage::Sector sector;
    disc_->read(sector_, sector);
    const bool audio = disc_->position(sector_).audio;
    ++sector_;
    if (audio) {
        if ((mode_ & ReadAudio) != 0) {
            if (beforeSound_)
                beforeSound_();
            sound_.addAudio(sector, (mode_ & DoubleSpeed) != 0);
        }
        return;
    }
    header_.emplace();
    std::copy_n(&sector[12], 8, header_->begin());

    const bool stream = sector[15] == 2 && (sector[18] & (SubmodeAudio | SubmodeRealTime)) == (SubmodeAudio | SubmodeRealTime);
    const bool wanted = (mode_ & Filter) == 0 || (sector[16] == filter_[0] && sector[17] == filter_[1]);
    if (stream && (mode_ & PlayXA) != 0 && wanted) {
        if (beforeSound_)
            beforeSound_();
        sound_.addXA(sector);
        return;
    }
    if (stream && (mode_ & Filter) != 0)
        return;
    const std::size_t from = wholeSectors_ ? 12 : sector[15] == 1 ? 16 : 24;
    waiting_.assign(sector.begin() + static_cast<std::ptrdiff_t>(from),
                    wholeSectors_ ? sector.end() : sector.begin() + static_cast<std::ptrdiff_t>(from + DiscImage::kDataSize));
    data_ = Answer{1, {static_cast<p_byte>(status() | ((mode_ & IgnoreSize) != 0 ? 8 : 0))}, true};
    deliver();
}

void CDROM::playSector() {
    const auto at = disc_->position(sector_);
    if (playTrack_ == 0)
        playTrack_ = at.track;
    // It stays at the end of the track, so playing on would stop again at once.
    if ((mode_ & AutoPause) != 0 && at.track != playTrack_) {
        const p_byte before = status();
        stopDrive(State::Idle);
        data_ = Answer{4, {before}};
        deliver();
        return;
    }
    playTrack_ = at.track;
    DiscImage::Sector sector;
    disc_->read(sector_, sector);
    if (!at.audio)
        sector.fill(0);
    if (beforeSound_)
        beforeSound_();
    sound_.addAudio(sector, (mode_ & DoubleSpeed) != 0);

    if ((mode_ & Report) != 0 && (at.onDisc.sector & 0xF) == 0) {
        const bool   right = (fromBCD(at.onDisc.second) & 1) != 0;
        int          peak  = 0;
        for (std::size_t i = right ? 2 : 0; i < sector.size(); i += 4)
            peak = std::max(peak, std::abs(int{static_cast<std::int16_t>(sector[i] | sector[i + 1] << 8)}));
        peak              = std::min(peak, 0x7FFF) | (right ? 0x8000 : 0);
        const bool   inTrack = (at.onDisc.sector & 0x10) != 0;
        const auto   time    = inTrack ? at.inTrack : at.onDisc;
        data_ = Answer{1, {status(), toBCD(at.track), toBCD(at.index), time.minute,
                           static_cast<p_byte>(time.second | (inTrack ? 0x80 : 0)), time.sector, static_cast<p_byte>(peak),
                           static_cast<p_byte>(peak >> 8)}};
        deliver();
    }
    sector_ = std::max(sector_ + (skip_ != 0 ? skip_ : 1), 0);
    if (skip_ < 0 && sector_ == 0)
        skip_ = 0;
}

// ── Registers ────────────────────────────────────────────────────────────────

p_byte CDROM::nextData() {
    if (requestedAt_ < requested_.size())
        return requested_[requestedAt_++];
    if (requested_.empty())
        return 0;
    // Past the end the same byte comes again and again.
    return requested_[requested_.size() == DiscImage::kDataSize ? requested_.size() - 8 : requested_.size() - 4];
}

void CDROM::dmaRead(std::span<p_word> words) {
    for (p_word &word : words) {
        word = 0;
        for (unsigned i = 0; i < 4; ++i)
            word |= p_word{nextData()} << (8 * i);
    }
}

p_word CDROM::readRegister(p_word address, unsigned width) {
    // The bus does not count up over these registers: it reads one several times.
    const unsigned index = address & 3;
    p_word         value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= p_word{readByte(index)} << (8 * i);
    return value;
}

void CDROM::writeRegister(p_word address, p_word value, unsigned width) {
    for (unsigned i = 0; i < width; ++i)
        writeByte(address & 3, static_cast<p_byte>(value >> (8 * i)));
}

p_byte CDROM::readByte(unsigned index) {
    switch (index) {
        case 0: {
            p_byte status = bank_;
            status |= sound_.playingXA() ? 0x04 : 0;
            status |= parameters_.empty() ? 0x08 : 0;
            status |= parameters_.size() < kParameterRoom ? 0x10 : 0;
            status |= resultAt_ < resultSize_ ? 0x20 : 0;
            status |= requestedAt_ < requested_.size() ? 0x40 : 0;
            status |= command_ ? 0x80 : 0;
            return status;
        }
        case 1: { // zeros follow the answer, and after 16 bytes it starts again
            const p_byte value = result_[resultAt_ % result_.size()];
            resultAt_          = resultAt_ + 1 == result_.size() ? 0 : resultAt_ + 1;
            if (resultAt_ == 0)
                resultSize_ = 0;
            return value;
        }
        case 2: return nextData();
        default: return static_cast<p_byte>(0xE0 | ((bank_ & 1) != 0 ? interrupt_ : mask_));
    }
}

void CDROM::writeByte(unsigned index, p_byte value) {
    if (index == 0) {
        bank_ = value & 3;
        return;
    }
    switch (bank_ * 4u + index) {
        case 1: // COMMAND
            command_ = value;
            ready_   = false;
            scheduler_.schedule(Scheduler::Event::CDCommand,
                                scheduler_.now() + (value == 0x0A ? kFirstAnswerInit
                                                    : state_ == State::Stopped ? kFirstAnswerStopped
                                                                               : kFirstAnswer));
            break;
        case 2: // PARAMETER
            if (parameters_.size() < kParameterRoom)
                parameters_.push_back(value);
            break;
        case 3: // HCHPCTL
            if ((value & 0x80) == 0) {
                requested_.clear();
                requestedAt_ = 0;
            } else if (requestedAt_ >= requested_.size()) {
                requested_   = announced_;
                requestedAt_ = 0;
            }
            break;
        case 4 + 2: // HINTMSK
            mask_ = value & 0x1F;
            updateInterrupt();
            break;
        case 4 + 3: // HCLRCTL
            if ((value & 0x40) != 0)
                parameters_.clear();
            if (interrupt_ != 0 && (value & 7) != 0) {
                interrupt_ &= static_cast<p_byte>(~value);
                updateInterrupt();
                if (interrupt_ == 0)
                    deliverSoon();
            }
            if ((value & 0x80) != 0) {
                const p_byte bank = bank_;
                silence();
                reset();
                bank_ = bank;
            }
            break;
        case 8 + 2: volumeWanted_[0] = value; break;  // ATV0
        case 8 + 3: volumeWanted_[1] = value; break;  // ATV1
        case 12 + 1: volumeWanted_[2] = value; break; // ATV2
        case 12 + 2: volumeWanted_[3] = value; break; // ATV3
        case 12 + 3: // ADPCTL
            if (beforeSound_)
                beforeSound_();
            sound_.setXAMuted((value & 1) != 0);
            if ((value & 0x20) != 0)
                sound_.setVolume(volumeWanted_);
            break;
        default:
            // WRDATA and CI: sound from main memory, which no known game uses.
            if (!std::exchange(soundMapReported_, true))
                Logger::log("[cdrom] playing XA from memory (sound map) is not there");
            break;
    }
}
