// TEMPORARY DEVELOPER RECORDER — see DevRecorder.h for the removal recipe.
// The freeze watchdog (round FR): see FreezeWatchdog.h.

#include "FreezeWatchdog.h"

#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QStringList>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <map>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#endif

namespace devrec {

namespace {

constexpr int kMaxFrames = 48;       // frames read from one sample
constexpr int kFastSamples = 40;     // one every kSampleMs for the first 10 s of a freeze ...
constexpr int kSlowSampleMs = 1000;  // ... then one a second
constexpr int kMaxSamples = 120;     // and no more than this for one freeze
constexpr qint64 kPausedMs = 1000;   // the watchdog's own wake-up this late: the whole process was paused
constexpr int kStackKey = 12;        // two samples are the same stack when their first frames are

#ifdef Q_OS_WIN
// THE STOPPED THREAD, READ: its registers and its stack, copied while it is suspended. Nothing in here takes a lock or
// asks for memory (the thread may be holding the heap's own lock); the thread is resumed whatever happens. Plain data
// only, so that a structured exception ends the read and not the app. Returns the bytes copied (0: nothing read).
size_t readStopped(HANDLE thread, CONTEXT *ctx, quint64 low, quint64 high, unsigned char *buffer, size_t capacity)
{
    if (SuspendThread(thread) == DWORD(-1))
        return 0;
    size_t used = 0;
    __try {
        if (GetThreadContext(thread, ctx) && ctx->Rsp >= low && ctx->Rsp < high) {
            used = size_t(high - ctx->Rsp);
            if (used > capacity)
                used = capacity;
            std::memcpy(buffer, reinterpret_cast<const void *>(ctx->Rsp), used);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        used = 0;
    }
    ResumeThread(thread);
    return used;
}

// THE WALK, on the copy (the thread runs again by now) with the system's unwind tables. Plain data only, as above: a
// value that turns out not to be what the tables say ends the walk. Returns the frames found.
int walkCopy(CONTEXT *ctx, quint64 copyLo, quint64 copyHi, quint64 *frames, int maxFrames)
{
    int n = 0;
    __try {
        while (n < maxFrames && ctx->Rip != 0) {
            frames[n++] = ctx->Rip;
            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx->Rip, &imageBase, nullptr);
            if (fn) {
                PVOID handlerData = nullptr;
                DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx->Rip, fn, ctx, &handlerData, &establisher,
                                 nullptr);
            } else {
                // A leaf function: its return address is at the top of the stack.
                if (ctx->Rsp < copyLo || ctx->Rsp + 8 > copyHi)
                    break;
                std::memcpy(&ctx->Rip, reinterpret_cast<const void *>(ctx->Rsp), 8);
                ctx->Rsp += 8;
            }
            if (ctx->Rsp < copyLo || ctx->Rsp >= copyHi)
                break; // the walk has left the copied stack
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return n;
}

// The copy is walked as if it were the stack: every value in it that pointed into the live stack is moved to point
// into the copy, and so are the registers. (A number that only happens to look like a stack address is moved too; it
// can only make one walk end early.)
void moveIntoCopy(CONTEXT *ctx, unsigned char *copy, size_t used, quint64 liveRsp)
{
    const quint64 copyLo = quint64(copy);
    auto moved = [&](DWORD64 v) -> DWORD64 {
        return (v >= liveRsp && v < liveRsp + used) ? v - liveRsp + copyLo : v;
    };
    for (size_t i = 0; i + 8 <= used; i += 8) {
        quint64 v;
        std::memcpy(&v, copy + i, 8);
        const quint64 m = moved(v);
        if (m != v)
            std::memcpy(copy + i, &m, 8);
    }
    ctx->Rsp = moved(ctx->Rsp);
    ctx->Rbp = moved(ctx->Rbp);
    ctx->Rbx = moved(ctx->Rbx);
    ctx->Rsi = moved(ctx->Rsi);
    ctx->Rdi = moved(ctx->Rdi);
    ctx->R12 = moved(ctx->R12);
    ctx->R13 = moved(ctx->R13);
    ctx->R14 = moved(ctx->R14);
    ctx->R15 = moved(ctx->R15);
}

// The module holding `address`: its file name and where it is loaded (no dbghelp needed).
QString moduleOf(quint64 address, quint64 *base)
{
    HMODULE module = nullptr;
    *base = 0;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &module)
        || !module)
        return QString();
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(module, path, MAX_PATH);
    *base = quint64(module);
    return QFileInfo(QString::fromWCharArray(path)).fileName();
}
#endif

// Windows' symbol library, shared since round 4E1b by the watchdog's thread and the recorder's writer: whether it was
// loaded, and the one lock every call into it takes (dbghelp is not safe on two threads at once).
std::mutex g_symbolsLock;
bool g_symbolsTried = false;
bool g_symbolsReady = false;

// A library loaded since the last freeze, made known to the symbol library (when it is loaded at all).
void refreshSymbolModules()
{
#ifdef Q_OS_WIN
    std::lock_guard<std::mutex> lock(g_symbolsLock);
    if (g_symbolsReady)
        SymRefreshModuleList(GetCurrentProcess());
#endif
}

} // namespace

QStringList callStackHere(int skip)
{
    QStringList addresses;
#ifdef Q_OS_WIN
    void *frames[kMaxFrames] = {};
    // `skip` frames above the caller, and this function's own frame.
    const USHORT n = RtlCaptureStackBackTrace(DWORD(qMax(0, skip) + 1), DWORD(kMaxFrames), frames, nullptr);
    for (USHORT i = 0; i < n; ++i) // a return address names the call before it: one byte back
        addresses << QStringLiteral("0x%1").arg(quint64(frames[i]) - 1, 0, 16);
#else
    Q_UNUSED(skip);
#endif
    return addresses;
}

qint64 FreezeWatchdog::steadyMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

FreezeWatchdog::~FreezeWatchdog()
{
    stop();
}

void FreezeWatchdog::start(Sink sink, std::function<double()> sessionMs)
{
    if (m_running)
        return;
    m_sink = std::move(sink);
    m_sessionMs = std::move(sessionMs);
#ifdef Q_OS_WIN
    // The thread to watch is this one (the caller's: the main thread).
    m_threadHandle = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE,
                                GetCurrentThreadId());
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    m_stackLow = low;
    m_stackHigh = high;
    // The copy is made once, now: never while the thread is stopped.
    m_copy.assign(size_t(std::min<quint64>(high - low, quint64(8) << 20)), 0);
#endif
    m_lastBeat.store(steadyMs());
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = false;
    }
    m_running = true;
    m_thread = std::thread([this] { run(); });
}

void FreezeWatchdog::stop()
{
    if (!m_running)
        return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_wake.notify_all();
    if (m_thread.joinable())
        m_thread.join();
    m_running = false;
#ifdef Q_OS_WIN
    if (m_threadHandle)
        CloseHandle(static_cast<HANDLE>(m_threadHandle));
#endif
    m_threadHandle = nullptr;
}

void FreezeWatchdog::beat()
{
    m_lastBeat.store(steadyMs(), std::memory_order_relaxed);
}

void FreezeWatchdog::run()
{
#ifdef Q_OS_WIN
    SetThreadDescription(GetCurrentThread(), L"devrecWatchdog");
#endif
    qint64 lastWake = steadyMs();
    bool inFreeze = false, waitBeat = false;
    qint64 freezeBeat = 0, nextSample = 0, waitFrom = 0;
    double startedAt = 0.0;
    int freeze = 0, samples = 0;

    // A freeze ends when its thread beats again: how long it lasted, its samples, and its stacks with how often each
    // was seen (most often first).
    auto endFreeze = [&](qint64 lastedMs, bool paused) {
        std::map<QString, std::pair<int, QStringList>> seen;
        for (const QStringList &frames : m_stacks) {
            const QString key = frames.mid(0, kStackKey).join(QLatin1Char('\n'));
            auto &entry = seen[key];
            if (entry.first++ == 0)
                entry.second = frames;
        }
        std::vector<std::pair<int, QStringList>> sorted;
        for (const auto &kv : seen)
            sorted.push_back(kv.second);
        std::stable_sort(sorted.begin(), sorted.end(),
                         [](const auto &a, const auto &b) { return a.first > b.first; });
        QJsonArray stacks;
        for (size_t i = 0; i < sorted.size() && i < 5; ++i) {
            QJsonObject s;
            s.insert(QLatin1String("n"), sorted[i].first);
            s.insert(QLatin1String("frames"), QJsonArray::fromStringList(sorted[i].second.mid(0, 24)));
            stacks.append(s);
        }
        QJsonObject o;
        o.insert(QLatin1String("freeze"), freeze);
        o.insert(QLatin1String("startedAt"), startedAt);
        o.insert(QLatin1String("ms"), double(lastedMs));
        o.insert(QLatin1String("samples"), samples);
        o.insert(QLatin1String("stacks"), stacks);
        if (paused)
            o.insert(QLatin1String("endedByPause"), true);
        m_sink(QStringLiteral("freezeEnd"), o);
        m_stacks.clear();
    };

    for (;;) {
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_wake.wait_for(lock, std::chrono::milliseconds(50), [this] { return m_stop; });
            if (m_stop)
                break;
        }
        const qint64 now = steadyMs();
        const qint64 beat = m_lastBeat.load(std::memory_order_relaxed);
        const bool paused = now - lastWake > kPausedMs;
        lastWake = now;
        if (paused) {
            // The watchdog itself was not running: the whole process was paused (the PC asleep, a debugger). Not a
            // freeze; one under way ends where it was, and the next beat says the thread runs.
            if (inFreeze) {
                endFreeze(beat != freezeBeat ? beat - freezeBeat : now - freezeBeat, true);
                inFreeze = false;
            }
            waitBeat = true;
            waitFrom = beat;
            continue;
        }
        if (waitBeat) {
            if (beat == waitFrom)
                continue;
            waitBeat = false;
        }
        if (inFreeze) {
            if (beat != freezeBeat) {
                endFreeze(beat - freezeBeat, false);
                inFreeze = false;
            } else if (now >= nextSample && samples < kMaxSamples) {
                sample(freeze, double(now - freezeBeat));
                ++samples;
                nextSample = now + (samples < kFastSamples ? kSampleMs : kSlowSampleMs);
            }
            continue;
        }
        if (beat > 0 && now - beat > kFreezeMs) {
            inFreeze = true;
            freezeBeat = beat;
            freeze = ++m_freezes;
            samples = 0;
            m_stacks.clear();
            startedAt = m_sessionMs() - double(now - beat);
            QJsonObject o;
            o.insert(QLatin1String("freeze"), freeze);
            o.insert(QLatin1String("startedAt"), startedAt);
            o.insert(QLatin1String("detectedAfterMs"), double(now - beat));
            m_sink(QStringLiteral("freezeStart"), o);
            refreshSymbolModules(); // a library loaded since the last freeze
            sample(freeze, double(now - beat));
            ++samples;
            nextSample = now + kSampleMs;
        }
    }
    if (inFreeze) // stopped during a freeze: the last beat says how long it was
        endFreeze(m_lastBeat.load() - freezeBeat, false);
}

void FreezeWatchdog::sample(int freeze, double atMs)
{
#ifdef Q_OS_WIN
    HANDLE thread = static_cast<HANDLE>(m_threadHandle);
    if (!thread || m_copy.empty())
        return;
    CONTEXT *ctx = static_cast<CONTEXT *>(_aligned_malloc(sizeof(CONTEXT), 16));
    if (!ctx)
        return;
    std::memset(ctx, 0, sizeof(CONTEXT));
    ctx->ContextFlags = CONTEXT_FULL;
    const size_t used = readStopped(thread, ctx, m_stackLow, m_stackHigh, m_copy.data(), m_copy.size());
    quint64 addresses[kMaxFrames] = {};
    int n = 0;
    if (used > 0) {
        const quint64 liveRsp = ctx->Rsp;
        moveIntoCopy(ctx, m_copy.data(), used, liveRsp);
        n = walkCopy(ctx, quint64(m_copy.data()), quint64(m_copy.data()) + used, addresses, kMaxFrames);
    }
    _aligned_free(ctx);
    if (n == 0)
        return;
    // The names, now that the thread runs again. A return address names the call before it: one byte back.
    QStringList frames;
    QString appFrame;
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const QString exe = QFileInfo(QString::fromWCharArray(exePath)).fileName();
    for (int i = 0; i < n; ++i) {
        const QString name = nameOfAddress(addresses[i] - (i > 0 ? 1 : 0));
        frames << name;
        if (appFrame.isEmpty() && name.startsWith(exe + QLatin1Char('!')))
            appFrame = name;
    }
    m_stacks.push_back(frames);
    m_samplesTotal.fetch_add(1);
    QJsonObject o;
    o.insert(QLatin1String("freeze"), freeze);
    o.insert(QLatin1String("atMs"), atMs);
    o.insert(QLatin1String("frames"), QJsonArray::fromStringList(frames));
    if (!appFrame.isEmpty())
        o.insert(QLatin1String("appFrame"), appFrame);
    m_sink(QStringLiteral("freezeSample"), o);
#else
    Q_UNUSED(freeze);
    Q_UNUSED(atMs);
#endif
}

// "module!function+0xoffset (file:line)" when the module's symbols are there (SankoTV's own .pdb, beside the exe);
// "module!export+0xoffset [+0xRVA]" for a library with exports only (Qt's: the name may be the nearest export, the RVA
// is exact); "module+0xRVA" when nothing names it.
QString nameOfAddress(quint64 address)
{
#ifdef Q_OS_WIN
    std::lock_guard<std::mutex> lock(g_symbolsLock); // the watchdog's thread and the recorder's writer
    static QHash<quint64, QString> names;              // under the lock
    const auto found = names.constFind(address);
    if (found != names.cend())
        return found.value();
    HANDLE process = GetCurrentProcess();
    if (!g_symbolsTried) {
        g_symbolsTried = true;
        // dbghelp.dll from Windows' own folder (the app delay-loads it: this is its first use).
        if (LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS
                          | SYMOPT_NO_PROMPTS);
            // FALSE when a crash handler of a test initialised it first: it can still be asked.
            SymInitialize(process, nullptr, TRUE);
            g_symbolsReady = true;
        }
    }
    quint64 base = 0;
    const QString module = moduleOf(address, &base);
    QString text = module.isEmpty() ? QStringLiteral("0x%1").arg(address, 0, 16)
                                    : QStringLiteral("%1+0x%2").arg(module).arg(address - base, 0, 16);
    if (g_symbolsReady && !module.isEmpty()) {
        // The wide-character calls, named as such: what the plain names stand for depends on the build's macros, and
        // read as 8-bit text a wide name is its first letter.
        alignas(8) char buffer[sizeof(SYMBOL_INFOW) + 512 * sizeof(wchar_t)] = {};
        auto *symbol = reinterpret_cast<SYMBOL_INFOW *>(buffer);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFOW);
        symbol->MaxNameLen = 511;
        DWORD64 displacement = 0;
        if (SymFromAddrW(process, address, &displacement, symbol)) {
            text = QStringLiteral("%1!%2+0x%3")
                       .arg(module, QString::fromWCharArray(symbol->Name,
                                                            int(qMin(symbol->NameLen, symbol->MaxNameLen))))
                       .arg(quint64(displacement), 0, 16);
            IMAGEHLP_LINEW64 line = {};
            line.SizeOfStruct = sizeof(line);
            DWORD lineDisplacement = 0;
            if (SymGetLineFromAddrW64(process, address, &lineDisplacement, &line) && line.FileName)
                text += QStringLiteral(" (%1:%2)")
                            .arg(QFileInfo(QString::fromWCharArray(line.FileName)).fileName())
                            .arg(line.LineNumber);
            else
                text += QStringLiteral(" [+0x%1]").arg(address - base, 0, 16);
        }
    }
    names.insert(address, text);
    return text;
#else
    return QStringLiteral("0x%1").arg(address, 0, 16);
#endif
}

} // namespace devrec
