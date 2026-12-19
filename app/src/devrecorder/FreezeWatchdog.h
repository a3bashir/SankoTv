#pragma once

// TEMPORARY DEVELOPER RECORDER — see DevRecorder.h for the removal recipe.
//
// THE FREEZE WATCHDOG (round FR, 2026-12-12; the user's answers to the review of recording 20261210-091948: 47 freezes
// of the window, four of 5-6 s, whose cause the recording could not show). While a recording runs, a thread of its own
// watches the recorder's 10 ms heartbeat on the main thread. When the main thread has not beaten for more than
// kFreezeMs (500 ms) it is FROZEN: the watchdog then reads what that thread is doing - its call stack with the
// functions' names - every kSampleMs (250 ms) until it beats again, and writes:
//   freezeStart   {freeze, startedAt (session ms of the last beat), detectedAfterMs}
//   freezeSample  {freeze, atMs (since the freeze began), frames [...], appFrame}  - one per sample
//   freezeEnd     {freeze, startedAt, ms (how long it lasted), samples, stacks [{n, frames [...]}]}
// (The recorder's writer adds the screenshot taken just before the freeze to freezeStart and freezeEnd, and keeps the
// screenshots around every freeze.) A developer tool, not a user control.
//
// HOW A STACK IS READ WITHOUT RISK TO THE APP: the main thread is suspended only for as long as it takes to read its
// registers and copy its stack (no lock taken, no memory asked for while it is stopped - it may be holding the heap's
// own lock), then resumed; the copy is unwound afterwards with the system's unwind tables, and the addresses named with
// Windows' dbghelp.dll (delay-loaded in the app: loaded at the first freeze). A pause of the whole process (the PC
// asleep, a debugger) is not a freeze: the watchdog's own clock jumps too, and it waits for the next beat.

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace devrec {

// A code address named as the freeze records name it: "module!function+0xoffset (file:line)", or less when nothing
// names it. One lock for every caller: Windows' symbol library (dbghelp) is not safe on two threads at once - the
// watchdog's, and since round 4E1b the recorder's writer naming the "unsaved" record's call stack.
QString nameOfAddress(quint64 address);

// The calling thread's own call stack as bare return addresses, `skip` frames above the caller left out - cheap (no
// names; name them later, off the app's thread, with nameOfAddress). Empty where there is no way to read it.
QStringList callStackHere(int skip);

class FreezeWatchdog
{
public:
    static constexpr int kFreezeMs = 500;
    static constexpr int kSampleMs = 250;

    // `sink` is called on the watchdog's thread (never while the main thread is stopped); `sessionMs` gives the
    // recording's clock. Call start() and stop() on the thread to watch.
    using Sink = std::function<void(const QString &type, const QJsonObject &data)>;
    FreezeWatchdog() = default;
    ~FreezeWatchdog();
    void start(Sink sink, std::function<double()> sessionMs);
    void stop();
    // The watched thread's heartbeat (the recorder's probe, every 10 ms).
    void beat();
    bool running() const { return m_running; }
    int freezesForTest() const { return m_freezes.load(); }
    int samplesForTest() const { return m_samplesTotal.load(); }

private:
    void run();
    void sample(int freeze, double atMs);
    static qint64 steadyMs();

    Sink m_sink;
    std::function<double()> m_sessionMs;
    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_stop = false;
    bool m_running = false;
    std::atomic<qint64> m_lastBeat{0};
    std::atomic<int> m_freezes{0};
    std::atomic<int> m_samplesTotal{0};
    // The watched thread (Windows): its handle and its stack's bounds; the stack copy, made once.
    void *m_threadHandle = nullptr;
    quint64 m_stackLow = 0, m_stackHigh = 0;
    std::vector<unsigned char> m_copy;
    // One freeze's samples, for its end record.
    std::vector<QStringList> m_stacks;
};

} // namespace devrec
