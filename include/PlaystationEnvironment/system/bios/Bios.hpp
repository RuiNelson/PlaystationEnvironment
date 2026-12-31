#pragma once

#include "data_types.hpp"
#include "system/cdrom/DiscImage.hpp"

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
 * Functions that are not there are logged once by name and return 0. Memory cards
 * are among them for now.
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
        bool   used     = false;
        int    sector   = 0;
        p_word size     = 0;
        p_word position = 0;
        p_word error    = 0;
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
    p_word                     openFile(p_word name);
    p_word                     readFile(p_word handle, p_word to, p_word length);
    p_word                     seekFile(p_word handle, p_word offset, p_word from);
    p_word                     closeFile(p_word handle);
    p_word                     firstFile(p_word name, p_word entry);
    p_word                     nextFile(p_word entry);
    bool                       loadProgram(p_word name, p_word header, bool body);
    void                       execute(p_word header, p_word a0, p_word a1);
    void                       loadAndExecute(p_word name, p_word stack, p_word offset);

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
};
