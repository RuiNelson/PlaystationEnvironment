#pragma once

#include "data_types.hpp"
#include "system/cdrom/DiscImage.hpp"
#include "system/controllers/MemoryCard.hpp"

#include <array>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

class RecompiledEnvironment;
struct CpuState;
class SystemMemory;

/**
 * @brief The console's kernel, for recompiled programs: its functions written
 *        natively, working on the program's registers and RAM.
 *
 * A program calls the kernel by jumping to A0h, B0h or C0h with the function's
 * number in T1, or with a syscall instruction. The environment sends those here.
 * No BIOS image is needed.
 *
 * What software may look at is in RAM where the real kernel has it: the three
 * jump tables, which can be patched, the table of tables at 100h, and the
 * event, thread and exception blocks it leads to.
 *
 * Functions that are not there are logged once by name and return 0.
 */
class Bios {
    public:
    explicit Bios(RecompiledEnvironment &environment);

    /// Power-on: sets up kernel memory. RAM must have been cleared.
    void reset();

    /// How a program goes on after a kernel call.
    enum class Flow {
        Return, ///< back to the caller, at RA
        Call,   ///< to the function at PC, which returns to the caller: a patched table entry
        Jump,   ///< to PC, which is not where the call came from: longjmp or another thread
    };

    /// Whether jumping to @p address is a kernel call.
    static bool isEntry(p_word address);
    /// Carries out the call that jumping to @p address makes.
    Flow call(p_word address);
    /// The syscall instruction. PC must be that of the instruction after it,
    /// which is where Flow::Return goes on.
    Flow syscall();
    /// The break instruction, which the kernel takes for a crash.
    void breakpoint(p_word code);

    /// Everything the kernel does on an interrupt: saves the registers, runs the
    /// handlers and events, and puts the registers of the current thread back.
    void handleInterrupt();

    void deliverEvent(p_word eventClass, p_word spec);

    /// Where the program's console output goes, a line at a time; the log by default.
    void setConsole(std::function<void(std::string_view line)> console) {
        console_ = std::move(console);
    }

    /// What a function is called, for logs: "A(3Fh) printf".
    static std::string nameOf(p_word table, unsigned number);

    private:
    /// Thrown by ReturnFromException to leave the handlers.
    struct ReturnFromException {};

    /// Memory handed out in blocks. Each has a word before it with its size, and
    /// bit 0 set when it is free, as in the real kernel.
    struct Heap {
        p_word start = 0;
        p_word end   = 0;
    };

    Flow callEntry(p_word address);
    Flow callA(unsigned number);
    Flow callB(unsigned number);
    Flow callC(unsigned number);
    Flow unknown(p_word table, unsigned number);

    p_word argument(unsigned index) const;
    void   give(p_word value);
    p_word callProgram(p_word address, p_word a0 = 0, p_word a1 = 0);

    // Memory and strings
    void   heapInit(Heap &heap, p_word address, p_word size);
    p_word heapAllocate(Heap &heap, p_word size);
    void   heapFree(p_word block);
    p_word fill(p_word to, p_byte value, p_word size);
    p_word copy(p_word to, p_word from, p_word size);
    p_word move(p_word to, p_word from, p_word size);
    p_word compare(p_word a, p_word b, p_word size);
    p_word length(p_word text) const;
    p_word compareText(p_word a, p_word b, p_word most);
    p_word copyText(p_word to, p_word from, p_word most, bool pad);
    p_word findCharacter(p_word text, p_byte wanted, bool last);
    p_word span(p_word text, p_word list, bool inList);
    p_word nextToken(p_word text, p_word list);
    p_word findText(p_word text, p_word wanted);
    p_word number(p_word text, p_word endPointer, p_word base, bool sign, bool octalByZero);
    void   sort(p_word base, p_word count, p_word width, p_word callback);
    p_word search(bool sorted);

    // Console
    void   write(char character);
    void   print(p_word format);
    void   systemError(const char *what);

    // GPU
    p_word gpuSync();

    // Events, threads, interrupts
    p_word openEvent(p_word eventClass, p_word spec, p_word mode, p_word function);
    p_word eventBlock(p_word handle) const;
    p_word waitEvent(p_word handle);
    p_word testEvent(p_word handle);
    void   undeliverEvent(p_word eventClass, p_word spec);
    p_word openThread(p_word pc, p_word sp, p_word gp);
    Flow   changeThread(p_word block, p_word returnTo);
    p_word currentThread() const;
    void   saveThread(p_word pc);
    void   loadThread();
    void   runHandlers();
    void   saveJump(p_word buffer);
    void   loadJump(p_word buffer);
    void   timerInterrupt(unsigned timer);

    p_word initTimer(unsigned timer, p_word reload, p_word flags);

    // Files, programs and the disc drive
    struct OpenFile {
        enum class Device : p_byte { None, Disc, Card };

        Device device       = Device::None; ///< None when it is not open
        p_word port         = 0;            ///< of the card
        bool   asynchronous = false;
        int    sector       = 0; ///< on the disc; on a card the file's first block, from 0
        p_word size         = 0;
        p_word position     = 0;
        p_word error        = 0;
    };
    /// Commands for the drive, one after the other.
    struct DiscWork {
        std::vector<std::vector<p_byte>> commands;
        std::size_t                      at          = 0;
        p_word                           destination = 0; ///< of the sectors read
        p_word                           sectors     = 0; ///< still to come
        p_word                           words       = 0; ///< in each
        p_word                           statusTo    = 0; ///< where Nop's answer goes; 0 for nowhere
        bool                             waitedFor   = false; ///< or else it ends with an event
        bool                             over        = false;
        bool                             failed      = false;
    };
    std::string                text(p_word address) const;
    p_word                     writeText(p_word to, std::string_view from);
    std::optional<std::string> discPath(const std::string &name) const;
    void                       sendToDrive(const std::vector<p_byte> &command);
    bool                       startDiscWork(DiscWork work);
    void                       stepDiscWork();
    bool                       doDiscWork(DiscWork work);
    bool                       readSectors(int sector, p_word count, p_word destination);
    p_word                     discFunction(unsigned number, p_word a0, p_word a1, p_word a2);
    OpenFile                  *file(p_word handle);
    p_word                     failFile(p_word error);
    p_word                     addFile(const OpenFile &open);
    p_word                     openFile(p_word name, p_word mode);
    p_word                     readFile(p_word handle, p_word to, p_word length);
    p_word                     seekFile(p_word handle, p_word offset, p_word from);
    p_word                     closeFile(p_word handle);
    p_word                     firstFile(p_word name, p_word entry);
    p_word                     nextFile(p_word entry);
    bool                       loadProgram(p_word name, p_word header, bool body);
    void                       execute(p_word header, p_word a0, p_word a1);
    void                       loadAndExecute(p_word name, p_word stack, p_word offset);

    // Memory cards. A port is 00h or 10h, for slot 0 or 1.
    struct CardSlot {
        enum class What : p_byte { Look, Read, Write };
        /// What a program has started and is told the end of by an event.
        enum class Job : p_byte { None, Look, Load, Format, File };

        p_byte             status = 1; ///< for _card_status()
        What               what   = What::Look;
        p_word             port = 0, sector = 0;
        p_word             address = 0; ///< in RAM; 0 to use only data
        MemoryCard::Sector data{};
        bool               anyCard = false; ///< a new one too, after _new_card()
        p_word             result = 0; ///< the event's spec
        Job                job    = Job::None;
        p_word             handle = 0; ///< of Job::File
        p_word             left   = 0; ///< sectors, with the one under way
    };
    /// One of the 15 in the directory.
    struct CardEntry {
        p_byte      state = 0xA0; ///< free
        p_word      size  = 0;    ///< only in a file's first block, as the name
        p_half      next  = 0xFFFF;
        std::string name;

        MemoryCard::Sector sector() const;
    };
    using CardDirectory = std::array<CardEntry, 15>;
    struct CardPath {
        p_word      port;
        std::string name;
    };
    enum class CardChange : p_byte { Erase, Undelete, Rename };

    void   resetCards();
    bool   startCard(p_word port, CardSlot::What what, p_word sector, p_word address, const MemoryCard::Sector &data = {});
    void   stepCards();
    p_word waitForCard(p_word port);
    p_word readCard(p_word port, p_word sector, p_word address);
    p_word writeCard(p_word port, p_word sector, const MemoryCard::Sector &data);
    void   clearCardEvents();
    void   endCardJob(CardSlot &slot, p_word spec);
    void   continueCardJob(CardSlot &slot);
    bool   lookAtCard(p_word port);
    bool   loadCard(p_word port);

    static MemoryCard::Sector formattedSector(unsigned number);
    CardDirectory             cardDirectory(p_word port);
    static std::vector<int>   cardBlocks(const CardDirectory &entries, int first);
    static int  findOnCard(const CardDirectory &entries, const std::string &name, bool deleted, int from = 0);
    bool        writeCardEntries(p_word port, const CardDirectory &entries, const std::vector<int> &blocks);
    p_word      cardSector(const OpenFile &open);

    static std::optional<CardPath> cardPath(const std::string &name);
    bool   openCard(p_word port);
    bool   prepareCard(p_word port);
    bool   formatCard(p_word port);
    p_word openCardFile(const CardPath &path, p_word mode);
    p_word transferCardFile(p_word handle, p_word address, p_word length, bool toCard);
    p_word changeCardFile(CardChange change, p_word name, p_word newName = 0);
    p_word formatDevice(p_word name);
    p_word firstCardFile(const CardPath &path, p_word entry);
    p_word nextCardFile(p_word entry);
    void   initCards();
    void   startCards();
    p_word cardFunction(unsigned number, p_word a0, p_word a1, p_word a2);
    p_word testCard(p_word port);

    // Pads
    void   initPads(p_word first, p_word firstSize, p_word second, p_word secondSize);
    void   readPads();
    p_word padWord() const;

    RecompiledEnvironment &environment_;
    CpuState              &cpu_;
    SystemMemory          &memory_;

    std::function<void(std::string_view)> console_;
    std::string                           line_; ///< console output not yet ended
    std::set<p_word>                      reported_;

    Heap                  kernelHeap_;
    Heap                  heap_;
    p_word                random_    = 0;
    p_word                hook_      = 0; ///< HookEntryInt's buffer; 0 for none
    p_word                nextToken_ = 0;
    std::array<bool, 4>   clearTimer_{}; ///< the handler acknowledges timers 0-2 and VBlank itself
    bool                  clearPad_ = false; ///< the pad handler acknowledges VBlank
    bool                  padsStarted_ = false;
    std::array<p_word, 2> padBuffer_{};
    p_word                padWordAt_ = 0; ///< PAD_init2's address for the buttons; 0 for none
    std::array<bool, 11>  autoAcknowledge_{};

    std::array<OpenFile, 16>     files_{};
    p_word                       fileError_ = 0;
    std::string                  directory_; ///< on the disc
    std::vector<DiscImage::File> search_;    ///< firstfile's directory
    std::string                  searchName_;
    std::size_t                  searchAt_ = 0;
    std::optional<DiscWork>      discWork_;
    std::array<p_byte, 2>        discError_{};
    std::set<std::string>        reportedNames_;

    std::array<CardSlot, 2> cards_{};
    unsigned                cardTurn_     = 0; ///< the slot looked at last
    std::uint64_t           cardFrame_    = 0; ///< when that was
    p_word                  cardPort_     = 0;
    bool                    allowNewCard_ = false; ///< for the next sector
    bool                    cardFormat_   = false; ///< cards that are not formatted get so
    bool                    cardPads_     = false; ///< StartCARD2 starts the pads too
    bool                    cardsStarted_ = false;
    bool                    findDeleted_  = false;
    std::optional<p_word>   searchCard_; ///< firstfile's port, if it was for a card
};
