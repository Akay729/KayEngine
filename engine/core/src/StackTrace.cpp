// SPDX-License-Identifier: MIT
#include "kay/core/StackTrace.h"

#include "kay/core/Config.h"

#if defined(KAY_PLATFORM_LINUX)
#    include <algorithm>
#    include <cerrno>
#    include <charconv>
#    include <cstddef>
#    include <cstdlib>
#    include <format>
#    include <iterator>
#    include <optional>
#    include <system_error>

#    include <cxxabi.h>
#    include <elf.h>
#    include <fcntl.h>
#    include <sys/mman.h>
#    include <sys/stat.h>
#    include <sys/uio.h>
#    include <ucontext.h>
#    include <unistd.h>
#    include <unwind.h>
#endif

namespace kay
{
#if defined(KAY_PLATFORM_LINUX)
// Everything here but toString() may run in a signal handler, after a crash that can have happened anywhere,
// even in malloc or in the dynamic linker. So it uses system calls and memory on the stack only. That rules
// out dladdr(), which takes the linker's lock and knows only the functions a program exports: the modules are
// read from /proc/self/maps and the names from their ELF files.
namespace
{
static_assert(sizeof(void*) == 8, "the ELF files are read as 64-bit ones");

// Longer names, usually of templates, are cut.
constexpr usize kMaxNameLength = 300;

// A file mapped for reading; empty when it cannot be.
class MappedFile
{
public:
    MappedFile() = default;
    explicit MappedFile(const char* path)
    {
        const int file = ::open(path, O_RDONLY | O_CLOEXEC);
        if (file < 0)
        {
            return;
        }
        struct stat status{};
        if (::fstat(file, &status) == 0 && S_ISREG(status.st_mode) && status.st_size > 0)
        {
            const usize size = static_cast<usize>(status.st_size);
            void* const data = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0);
            if (data != MAP_FAILED)
            {
                m_data = static_cast<const std::byte*>(data);
                m_size = size;
            }
        }
        ::close(file); // the mapping stays
    }
    ~MappedFile() { reset(); }
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
    MappedFile(MappedFile&&) = delete;
    MappedFile& operator=(MappedFile&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            m_data = other.m_data;
            m_size = other.m_size;
            other.m_data = nullptr;
            other.m_size = 0;
        }
        return *this;
    }

    // `count` items at `offset`; empty when they are not all inside the file, which may be damaged.
    template <typename T>
    [[nodiscard]] std::span<const T> items(u64 offset, u64 count) const
    {
        if (offset % alignof(T) != 0 || offset > m_size || count > (m_size - offset) / sizeof(T))
        {
            return {};
        }
        const void* const first = m_data + offset;
        return {static_cast<const T*>(first), static_cast<usize>(count)};
    }

private:
    void reset()
    {
        if (m_data != nullptr)
        {
            ::munmap(const_cast<std::byte*>(m_data), m_size);
        }
    }

    const std::byte* m_data = nullptr;
    usize m_size = 0;
};

// The part of a program or library that holds an address.
struct Module
{
    u64 start = 0; // of the mapping, in memory
    u64 end = 0;
    u64 fileOffset = 0;           // of the mapping, in the file
    std::array<char, 512> path{}; // NUL-terminated; empty for memory that comes from no file
    bool program = false;         // the program itself, not a library
    MappedFile file;

    [[nodiscard]] bool contains(u64 address) const { return address >= start && address < end; }
    [[nodiscard]] std::string_view name() const
    {
        const std::string_view whole(path.data());
        return whole.substr(whole.rfind('/') + 1); // npos + 1 is 0
    }
};

// One call, ready to be written.
struct Call
{
    usize index = 0;
    std::string_view name;   // as the compiler wrote it; empty when unknown
    std::string_view module; // empty when unknown
    u64 address = 0;         // inside the module's file, as addr2line wants it; in memory without a module
    bool program = false;
};

// Reads a number in base 16 and drops it from `text`, with the character after it.
u64 takeHexadecimal(std::string_view& text)
{
    u64 value = 0;
    const std::from_chars_result parsed = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    const usize length = static_cast<usize>(parsed.ptr - text.data());
    text.remove_prefix(std::min(length + 1, text.size()));
    return value;
}

// Fills `module` from a line of /proc/self/maps, "start-end permissions offset device inode   path", when it
// holds `address`.
bool parseMapping(std::string_view line, u64 address, Module& module)
{
    const u64 start = takeHexadecimal(line);
    const u64 end = takeHexadecimal(line);
    if (address < start || address >= end)
    {
        return false;
    }
    line.remove_prefix(std::min(line.find(' ') + 1, line.size())); // the permissions
    module.start = start;
    module.end = end;
    module.fileOffset = takeHexadecimal(line);
    // The path is the only part with a slash; "[vdso]" and the like have none.
    const usize path = line.find_first_of("/[");
    const std::string_view found = path == std::string_view::npos ? std::string_view{} : line.substr(path);
    module.path = {};
    found.copy(module.path.data(), module.path.size() - 1);
    return true;
}

// Finds the module that holds `address`. False when no mapping does.
bool findModule(u64 address, Module& module)
{
    const int maps = ::open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (maps < 0)
    {
        return false;
    }
    bool found = false;
    std::array<char, 1024> buffer; // longer lines, that is longer paths, are cut
    usize used = 0;
    bool skipping = false; // the rest of a line that did not fit
    while (!found)
    {
        const ssize_t count = ::read(maps, buffer.data() + used, buffer.size() - used);
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count <= 0)
        {
            break;
        }
        used += static_cast<usize>(count);
        std::string_view text(buffer.data(), used);
        for (usize newline = text.find('\n'); newline != std::string_view::npos && !found;
             newline = text.find('\n'))
        {
            found = !skipping && parseMapping(text.substr(0, newline), address, module);
            skipping = false;
            text.remove_prefix(newline + 1);
        }
        if (!found && text.size() == buffer.size())
        {
            found = !skipping && parseMapping(text, address, module);
            skipping = true;
            text = {};
        }
        std::copy(text.begin(), text.end(), buffer.begin());
        used = text.size();
    }
    ::close(maps);
    if (!found)
    {
        return false;
    }

    // The program is opened through /proc/self/exe: a build may have replaced its file since it started.
    std::array<char, 512> program{};
    const ssize_t length = ::readlink("/proc/self/exe", program.data(), program.size() - 1);
    module.program = length > 0 && std::string_view(program.data()) == std::string_view(module.path.data());
    module.file = MappedFile(module.program ? "/proc/self/exe" : module.path.data());
    return true;
}

// The address that the file of `module` gives to what is at `address` in memory; nullopt when the file cannot
// be read.
std::optional<u64> addressInFile(const Module& module, u64 address)
{
    const std::span<const Elf64_Ehdr> header = module.file.items<Elf64_Ehdr>(0, 1);
    if (header.empty() || !std::equal(ELFMAG, ELFMAG + SELFMAG, header[0].e_ident) ||
        header[0].e_ident[EI_CLASS] != ELFCLASS64 || header[0].e_phentsize != sizeof(Elf64_Phdr))
    {
        return std::nullopt;
    }
    const u64 offset = address - module.start + module.fileOffset;
    for (const Elf64_Phdr& segment : module.file.items<Elf64_Phdr>(header[0].e_phoff, header[0].e_phnum))
    {
        if (segment.p_type == PT_LOAD && (segment.p_flags & PF_X) != 0 && offset >= segment.p_offset &&
            offset - segment.p_offset < segment.p_filesz)
        {
            return offset - segment.p_offset + segment.p_vaddr;
        }
    }
    return std::nullopt;
}

// The function at `address`, an address in the file; empty when no symbol says.
std::string_view functionAt(const MappedFile& file, u64 address)
{
    const std::span<const Elf64_Ehdr> header = file.items<Elf64_Ehdr>(0, 1);
    if (header.empty() || header[0].e_shentsize != sizeof(Elf64_Shdr))
    {
        return {};
    }
    const std::span<const Elf64_Shdr> sections = file.items<Elf64_Shdr>(header[0].e_shoff, header[0].e_shnum);
    // The whole table first; a stripped file has only the functions it exports.
    for (const u32 wanted : {u32{SHT_SYMTAB}, u32{SHT_DYNSYM}})
    {
        for (const Elf64_Shdr& section : sections)
        {
            if (section.sh_type != wanted || section.sh_link >= sections.size())
            {
                continue;
            }
            const Elf64_Shdr& strings = sections[section.sh_link];
            const std::span<const char> names = file.items<char>(strings.sh_offset, strings.sh_size);
            for (const Elf64_Sym& symbol :
                 file.items<Elf64_Sym>(section.sh_offset, section.sh_size / sizeof(Elf64_Sym)))
            {
                if (ELF64_ST_TYPE(symbol.st_info) != STT_FUNC || symbol.st_shndx == SHN_UNDEF ||
                    address < symbol.st_value || address - symbol.st_value >= symbol.st_size ||
                    symbol.st_name >= names.size())
                {
                    continue;
                }
                const std::span<const char> rest = names.subspan(symbol.st_name);
                return {rest.data(),
                        static_cast<usize>(std::find(rest.begin(), rest.end(), '\0') - rest.begin())};
            }
        }
    }
    return {};
}

// Calls `use(call)` for each address. The views in the call last until `use` returns.
template <typename Use>
void forEachCall(std::span<const u64> addresses, Use use)
{
    Module module; // of the call before: the next one is often in the same
    for (usize i = 0; i < addresses.size(); ++i)
    {
        Call call;
        call.index = i;
        call.address = addresses[i];
        if (module.contains(addresses[i]) || findModule(addresses[i], module))
        {
            call.module = module.name();
            if (const std::optional<u64> address = addressInFile(module, addresses[i]))
            {
                call.address = *address;
                call.program = module.program;
                call.name = functionAt(module.file, *address);
            }
            else
            {
                call.address = addresses[i] - module.start; // the vDSO, or code made while running
            }
        }
        use(call);
    }
}

// Appends text to a buffer on the stack and hands it over in one piece, without allocating.
class LineWriter
{
public:
    LineWriter(StackTrace::WriteFn write, void* userData) : m_write(write), m_userData(userData) {}

    void append(std::string_view text)
    {
        while (!text.empty())
        {
            if (m_size == m_buffer.size())
            {
                flush();
            }
            const usize count = text.copy(m_buffer.data() + m_size, m_buffer.size() - m_size);
            m_size += count;
            text.remove_prefix(count);
        }
    }
    void append(u64 value, int base)
    {
        std::array<char, 24> digits;
        const std::to_chars_result result =
            std::to_chars(digits.data(), digits.data() + digits.size(), value, base);
        append(std::string_view(digits.data(), static_cast<usize>(result.ptr - digits.data())));
    }
    void flush()
    {
        if (m_size > 0)
        {
            m_write(std::string_view(m_buffer.data(), m_size), m_userData);
            m_size = 0;
        }
    }

private:
    StackTrace::WriteFn m_write;
    void* m_userData;
    std::array<char, 512> m_buffer;
    usize m_size = 0;
};

struct UnwindState
{
    std::array<u64, StackTrace::kMaxCalls>& addresses;
    usize& count;
    usize skip; // calls still to be left out
    u64 from;   // leave out what comes before this address; 0: nothing
};

_Unwind_Reason_Code collectCall(_Unwind_Context* context, void* userData)
{
    UnwindState& state = *static_cast<UnwindState*>(userData);
    int beforeInstruction = 0;
    const u64 next = _Unwind_GetIPInfo(context, &beforeInstruction);
    if (next == 0)
    {
        return _URC_END_OF_STACK;
    }
    // The address after a call may already belong to the next line, or to the next function when the one
    // called never returns: one byte before is still the call. Code that a signal interrupted has no call.
    const u64 address = beforeInstruction != 0 ? next : next - 1;
    if (state.skip > 0)
    {
        --state.skip;
        return _URC_NO_REASON;
    }
    if (state.from != 0)
    {
        if (address != state.from)
        {
            return _URC_NO_REASON;
        }
        state.from = 0;
    }
    state.addresses[state.count] = address;
    ++state.count;
    return state.count < state.addresses.size() ? _URC_NO_REASON : _URC_END_OF_STACK;
}

// Copies the 8 bytes at `address` of this process; 0 when they cannot be read, instead of a second crash.
u64 readWord(u64 address)
{
    u64 value = 0;
    const iovec local{&value, sizeof(value)};
    const iovec remote{reinterpret_cast<void*>(address), sizeof(value)};
    const ssize_t count = ::process_vm_readv(::getpid(), &local, 1, &remote, 1, 0);
    return count == static_cast<ssize_t>(sizeof(value)) ? value : 0;
}

std::string readableName(std::string_view name)
{
    std::string text(name);
    int status = 0;
    char* const readable = abi::__cxa_demangle(text.c_str(), nullptr, nullptr, &status);
    if (readable != nullptr)
    {
        text = readable;
        std::free(readable);
    }
    if (text.size() > kMaxNameLength)
    {
        text.resize(kMaxNameLength);
        text += "...";
    }
    return text;
}

// The path of the program, for the addr2line command.
std::string_view programPath(std::array<char, 512>& buffer)
{
    const ssize_t length = ::readlink("/proc/self/exe", buffer.data(), buffer.size());
    return {buffer.data(), length > 0 ? static_cast<usize>(length) : 0};
}
} // namespace

[[gnu::noinline]] StackTrace StackTrace::capture()
{
    StackTrace trace;
    UnwindState state{trace.m_addresses, trace.m_count, 1, 0}; // the first call is this function's
    _Unwind_Backtrace(&collectCall, &state);
    return trace;
}

StackTrace StackTrace::captureInterrupted(const void* context)
{
    StackTrace trace;
    const mcontext_t& registers = static_cast<const ucontext_t*>(context)->uc_mcontext;
#    if defined(__x86_64__)
    const u64 interrupted = static_cast<u64>(registers.gregs[REG_RIP]);
    // Where the caller continues, when the function has not run any instruction yet.
    const u64 returnAddress = readWord(static_cast<u64>(registers.gregs[REG_RSP]));
#    elif defined(__aarch64__)
    const u64 interrupted = registers.pc;
    const u64 returnAddress = registers.regs[30];
#    else
#        error "StackTrace::captureInterrupted: add the registers of this architecture"
#    endif
    if (interrupted != 0)
    {
        UnwindState state{trace.m_addresses, trace.m_count, 0, interrupted};
        _Unwind_Backtrace(&collectCall, &state);
    }
    if (trace.m_count == 0)
    {
        trace.m_addresses[trace.m_count++] = interrupted;
    }
    // A call to an address with no code, such as a null function pointer: nothing says how to go on from
    // there, but the caller is known.
    Module module;
    if (trace.m_count == 1 && returnAddress != 0 && !findModule(interrupted, module) &&
        findModule(returnAddress, module))
    {
        trace.m_addresses[trace.m_count++] = returnAddress - 1;
    }
    return trace;
}

std::string StackTrace::toString() const
{
    std::string text;
    std::string programCalls;
    forEachCall(addresses(),
                [&text, &programCalls](const Call& call)
                {
                    const std::string name = call.name.empty() ? std::string("?") : readableName(call.name);
                    std::format_to(std::back_inserter(text), "{}    #{:<2} {} [{}{}0x{:x}]",
                                   call.index == 0 ? "" : "\n", call.index, name, call.module,
                                   call.module.empty() ? "" : "+", call.address);
                    if (call.program)
                    {
                        std::format_to(std::back_inserter(programCalls), " 0x{:x}", call.address);
                    }
                });
    if (!programCalls.empty())
    {
        std::array<char, 512> path;
        std::format_to(std::back_inserter(text), "\n    addr2line -Cfipe '{}'{}", programPath(path),
                       programCalls);
    }
    return text;
}

void StackTrace::write(WriteFn output, void* userData) const
{
    LineWriter line(output, userData);
    bool anyInProgram = false;
    forEachCall(addresses(),
                [&line, &anyInProgram](const Call& call)
                {
                    line.append("    #");
                    line.append(call.index, 10);
                    line.append(call.index < 10 ? "  " : " ");
                    line.append(call.name.empty() ? std::string_view("?")
                                                  : call.name.substr(0, kMaxNameLength));
                    line.append(" [");
                    line.append(call.module);
                    line.append(call.module.empty() ? "0x" : "+0x");
                    line.append(call.address, 16);
                    line.append("]\n");
                    line.flush();
                    anyInProgram = anyInProgram || call.program;
                });
    if (!anyInProgram)
    {
        return;
    }
    std::array<char, 512> path;
    line.append("    addr2line -Cfipe '");
    line.append(programPath(path));
    line.append("'");
    forEachCall(addresses(),
                [&line](const Call& call)
                {
                    if (call.program)
                    {
                        line.append(" 0x");
                        line.append(call.address, 16);
                    }
                });
    line.append("\n");
    line.flush();
}
#else
StackTrace StackTrace::capture()
{
    return {};
}

StackTrace StackTrace::captureInterrupted(const void*)
{
    return {};
}

std::string StackTrace::toString() const
{
    return {};
}

void StackTrace::write(WriteFn, void*) const {}
#endif
} // namespace kay
