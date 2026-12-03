
#include "stacktrace.h"

#ifdef __linux__
#include <execinfo.h>
#include <sys/resource.h>
#elif _WIN32
#include <Windows.h>
#endif

#include <algorithm>
#include <array>
#include <vector>

#include "psi/tools/Tools.h"
#ifdef _WIN32
#include "dbg_helper.h"
#endif

namespace psi::thread {

std::string createStacktrace()
{
#ifdef _WIN32
    auto &dbg = dbg_helper::instance();
    if (!dbg.available()) {
        return "Unavailable";
    }

    constexpr USHORT MAX_FRAMES = 64;
    std::array<void *, MAX_FRAMES> frames;

    USHORT count = CaptureStackBackTrace(3, MAX_FRAMES, frames.data(), nullptr);
    if (count == 0) {
        return "No stacktrace";
    }

    dbg.symInitialize();

    std::ostringstream out;

    for (USHORT i = 0; i < count; ++i) {
        DWORD64 addr = reinterpret_cast<DWORD64>(frames[i]);

        char buffer[sizeof(SYMBOL_INFO) + 1024];
        auto *sym = reinterpret_cast<SYMBOL_INFO *>(buffer);
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 1024;

        DWORD64 displacement = 0;

        if (dbg.symFromAddr(addr, &displacement, sym)) {
            out << "[" << i << "] " << sym->Name;

            IMAGEHLP_LINE64 line {};
            line.SizeOfStruct = sizeof(line);
            DWORD lineDisp = 0;

            if (dbg.symGetLineFromAddr64(addr, &lineDisp, &line)) {
                out << ", " << line.FileName << ":" << line.LineNumber;
            }

            out << "\n";
        } else {
            out << "[" << i << "] 0x" << std::hex << addr << std::dec << "\n";
        }
    }

    dbg.symCleanup();
    return out.str();
#else
    return "Not implemented";
#endif
}

#ifdef _WIN32
std::string createStacktrace(const CONTEXT &ctx)
{
    auto &dbg = dbg_helper::instance();
    if (!dbg.available()) {
        return "Unavailable";
    }

    HANDLE thread = GetCurrentThread();

    STACKFRAME64 frame {};
#ifdef _M_X64
    frame.AddrPC.Offset = ctx.Rip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = ctx.Rbp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = ctx.Rsp;
    frame.AddrStack.Mode = AddrModeFlat;
    DWORD imageType = IMAGE_FILE_MACHINE_AMD64;
#else
    frame.AddrPC.Offset = ctx.Eip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = ctx.Ebp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = ctx.Esp;
    frame.AddrStack.Mode = AddrModeFlat;
    DWORD imageType = IMAGE_FILE_MACHINE_I386;
#endif

    CONTEXT walkCtx = ctx;

    std::ostringstream out;

    for (int i = 0; i < 64; ++i) {
        if (!dbg.stackWalk64(imageType, thread, &frame, &walkCtx)) {
            break;
        }

        DWORD64 addr = frame.AddrPC.Offset;
        if (addr == 0) {
            break;
        }

        char buffer[sizeof(SYMBOL_INFO) + 1024];
        auto *sym = reinterpret_cast<SYMBOL_INFO *>(buffer);
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 1024;

        DWORD64 displacement = 0;

        if (dbg.symFromAddr(addr, &displacement, sym)) {
            out << "[" << i << "] " << sym->Name;

            IMAGEHLP_LINE64 line {};
            line.SizeOfStruct = sizeof(line);
            DWORD lineDisp = 0;

            if (dbg.symGetLineFromAddr64(addr, &lineDisp, &line)) {
                out << ", " << line.FileName << ":" << line.LineNumber;
            }

            out << "\n";
        } else {
            out << "[" << i << "] 0x" << std::hex << addr << std::dec << "\n";
        }
    }

    return out.str();
}
#endif // _WIN32

} // namespace psi::thread
