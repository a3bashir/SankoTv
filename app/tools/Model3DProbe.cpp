// SankoModel3DProbe - THE MEASURING TOOL OF CAMERA PHASE 3, ROUND 3A (Figma C3-1 section 7: "measured on
// your machine with the sample models: the time to import, to draw a full picture and a half-size one, and
// the memory"). A tool, not a check: it prints what it measured and judges nothing; its exit code says
// only whether every model could be read and drawn. It opens no window.
//
//   SankoModel3DProbe [--sizes=WxH,WxH...] <report.txt> <pictures-folder> <model> [<model> ...]
//
// Per model: three reads from disk (the first with whatever the disk had cached), the model's sizes, then
// at each picture size the first picture (the model's copy sent to the graphics card, then drawn and
// brought back) and 24 more while the eye goes round it, 5 degrees a picture - the middle and the slowest
// of each part. The process's own memory is read from Windows before and after each step.

#include "ModelRenderer.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QTextStream>

#include <algorithm>
#include <cstdio>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace {

struct Memory
{
    double privateMb = 0, workingMb = 0;
};

Memory memoryNow()
{
    Memory m;
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX counters;
    ZeroMemory(&counters, sizeof(counters));
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters), sizeof(counters))) {
        m.privateMb = double(counters.PrivateUsage) / (1024.0 * 1024.0);
        m.workingMb = double(counters.WorkingSetSize) / (1024.0 * 1024.0);
    }
#endif
    return m;
}

QString mb(qint64 bytes)
{
    return QString::number(double(bytes) / (1024.0 * 1024.0), 'f', 1);
}

QString ms(double value)
{
    return QString::number(value, 'f', value < 10 ? 2 : 1);
}

double middle(QVector<double> values)
{
    if (values.isEmpty())
        return 0;
    std::sort(values.begin(), values.end());
    return values.at(values.size() / 2);
}

double slowest(const QVector<double> &values)
{
    double most = 0;
    for (double v : values)
        most = qMax(most, v);
    return most;
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QStringList args = app.arguments();
    // --sizes=2687x1080,1344x540 : the picture sizes to draw at, in this order (the first is the one saved).
    // Without it: a 1920 x 1080 project's stage with its default margin and a 4K one, each with its half.
    QVector<QSize> sizes{QSize(2687, 1080), QSize(1344, 540), QSize(3840, 2160), QSize(1920, 1080)};
    // --smoothing=4 | 2 | 0 : the samples taken per pixel at the model's edges (4 without it).
    int smoothing = 4;
    for (int i = args.size() - 1; i >= 1; --i)
        if (args.at(i).startsWith(QLatin1String("--smoothing="))) {
            smoothing = args.at(i).mid(12).toInt();
            args.removeAt(i);
        }
    for (int i = args.size() - 1; i >= 1; --i) {
        if (!args.at(i).startsWith(QLatin1String("--sizes=")))
            continue;
        sizes.clear();
        for (const QString &one : args.at(i).mid(8).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const QStringList wh = one.split(QLatin1Char('x'));
            if (wh.size() == 2 && wh.at(0).toInt() > 0 && wh.at(1).toInt() > 0)
                sizes << QSize(wh.at(0).toInt(), wh.at(1).toInt());
        }
        args.removeAt(i);
    }
    if (args.size() < 4 || sizes.isEmpty()) {
        fprintf(stderr, "usage: SankoModel3DProbe [--sizes=WxH,WxH...] <report.txt> <pictures-folder> <model> [<model> ...]\n");
        return 2;
    }
    QFile reportFile(args.at(1));
    if (!reportFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        fprintf(stderr, "cannot write %s\n", qPrintable(args.at(1)));
        return 2;
    }
    QTextStream out(&reportFile);
    const QString pictures = args.at(2);
    QDir().mkpath(pictures);
    // (The default sizes: 2687 x 1080 as C3-1 section 8 counts a 1920 x 1080 project's stage with its default
    // margin, and 3840 x 2160; each followed by its half - the picture that follows the pen while turning.)
    QStringList sizeNames;
    for (const QSize &s : std::as_const(sizes))
        sizeNames << QStringLiteral("%1 x %2").arg(s.width()).arg(s.height());

    int failures = 0;
    {
        sanko3d::ModelRenderer renderer;
        renderer.setSmoothing(smoothing);
        QString why;
        const Memory atStart = memoryNow();
        QElapsedTimer startClock;
        startClock.start();
        const bool ready = renderer.ready(&why);
        const double readyMs = startClock.nsecsElapsed() / 1e6;
        out << "SANKOTV 3D ENGINE PROBE (Camera Phase 3, round 3A) - measurements, not checks\n";
        out << "build: " <<
#ifdef QT_DEBUG
            "Debug"
#else
            "Release"
#endif
            << ", Qt " << qVersion() << "\n";
        out << "draws with: " << (ready ? renderer.driver() : QStringLiteral("NOTHING - ") + why) << "\n";
        if (ready) {
            out << "software OpenGL (Qt's opengl32sw.dll): " << (renderer.softwareDriver() ? "YES" : "no")
                << "; largest picture side " << renderer.largestSide() << " px; edge smoothing "
                << renderer.smoothing() << " samples a pixel\n";
            out << "the OpenGL context and the drawing program made in " << ms(readyMs) << " ms (once per run of the app)\n";
        }
        const Memory afterReady = memoryNow();
        out << "process memory: at start " << QString::number(atStart.privateMb, 'f', 1) << " MB private, after the context "
            << QString::number(afterReady.privateMb, 'f', 1) << " MB\n\n";
        if (!ready)
            ++failures;

        for (int a = 3; a < args.size(); ++a) {
            const QString path = args.at(a);
            out << "==== " << QFileInfo(path).fileName() << "  (" << QDir::toNativeSeparators(path) << ")\n";
            const Memory beforeRead = memoryNow();
            sanko3d::Model model;
            QString error;
            QVector<double> readTotals;
            bool read = true;
            for (int run = 0; run < 3 && read; ++run) {
                sanko3d::Model fresh;
                sanko3d::ReadTiming timing;
                QElapsedTimer clock;
                clock.start();
                read = sanko3d::readModel(path, &fresh, &error, &timing);
                const double total = clock.nsecsElapsed() / 1e6;
                if (!read)
                    break;
                readTotals << total;
                out << "  import, read " << (run + 1) << ": " << ms(total) << " ms  (the file " << ms(timing.fileMs)
                    << ", corners and triangles " << ms(timing.geometryMs) << ", pictures " << ms(timing.texturesMs)
                    << "); files read " << mb(timing.fileBytes) << " MB\n";
                if (run == 2)
                    model = fresh;
            }
            if (!read) {
                out << "  NOT READ: " << error << "\n\n";
                ++failures;
                continue;
            }
            const Memory afterRead = memoryNow();
            out << "  format " << model.format << "; " << model.triangleCount() << " triangles, " << model.vertices.size()
                << " corners, " << model.parts.size() << " parts, " << model.materials.size() << " materials, "
                << model.textures.size() << " pictures";
            for (const QImage &t : std::as_const(model.textures))
                out << " " << t.width() << "x" << t.height();
            out << "\n";
            const QVector3D box = model.boundsMax - model.boundsMin;
            out << "  its box " << box.x() << " x " << box.y() << " x " << box.z() << " (its own units)\n";
            for (const QString &note : std::as_const(model.notes))
                out << "  note: " << note << "\n";
            out << "  in memory: corners and triangles " << mb(model.geometryBytes()) << " MB, pictures "
                << mb(model.textureBytes()) << " MB; the process grew " << QString::number(afterRead.privateMb - beforeRead.privateMb, 'f', 1)
                << " MB private while reading (" << QString::number(beforeRead.privateMb, 'f', 1) << " -> "
                << QString::number(afterRead.privateMb, 'f', 1) << ")\n";
            if (!ready) {
                out << "\n";
                continue;
            }

            sanko3d::View view;
            view.orbitDeg = 30.0f;
            view.tiltDeg = 15.0f;
            for (int s = 0; s < sizes.size(); ++s) {
                const QSize size = sizes.at(s);
                renderer.forget(model.id); // each size starts cold: the first picture's cost is the whole of it
                QElapsedTimer clock;
                clock.start();
                QString drawError;
                const QImage first = renderer.draw(model, view, size, &drawError);
                const double firstTotal = clock.nsecsElapsed() / 1e6;
                if (first.isNull()) {
                    out << "  " << sizeNames.at(s) << ": NOT DRAWN: " << drawError << "\n";
                    ++failures;
                    continue;
                }
                const sanko3d::ModelRenderer::Timing firstTiming = renderer.lastTiming();
                QVector<double> draws, reads, totals;
                sanko3d::View turning = view;
                for (int i = 0; i < 24; ++i) {
                    turning.orbitDeg = view.orbitDeg + 5.0f * (i + 1);
                    clock.restart();
                    const QImage picture = renderer.draw(model, turning, size);
                    totals << clock.nsecsElapsed() / 1e6;
                    draws << renderer.lastTiming().drawMs;
                    reads << renderer.lastTiming().readMs;
                    if (picture.isNull())
                        ++failures;
                }
                out << "  " << sizeNames.at(s) << ": first picture " << ms(firstTotal) << " ms (to the graphics card "
                    << ms(firstTiming.uploadMs) << ", drawn " << ms(firstTiming.drawMs) << ", brought back "
                    << ms(firstTiming.readMs) << "); then while turning, middle of 24: " << ms(middle(totals))
                    << " ms a picture (drawn " << ms(middle(draws)) << ", brought back " << ms(middle(reads))
                    << "), slowest " << ms(slowest(totals)) << " ms; the picture " << mb(first.sizeInBytes())
                    << " MB, drawing surfaces on the card " << mb(renderer.surfaceBytes()) << " MB; the process "
                    << QString::number(memoryNow().privateMb, 'f', 1) << " MB private now\n";
                if (s == 0) {
                    const QString file = QDir(pictures).filePath(model.name + QStringLiteral("_") + model.format
                                                                 + QStringLiteral(".png"));
                    // Over a mid grey, so the see-through ground and the model's edge can be judged by eye.
                    QImage shown(first.size(), QImage::Format_RGB32);
                    shown.fill(QColor(0x60, 0x60, 0x66));
                    {
                        QPainter painter(&shown);
                        painter.drawImage(0, 0, first);
                    }
                    shown.save(file);
                    out << "  picture saved: " << QDir::toNativeSeparators(file) << "\n";
                }
            }
            const Memory afterDraw = memoryNow();
            out << "  the model's copy on the graphics card " << mb(renderer.cardBytes(model.id))
                << " MB (its pictures with their smaller copies)\n";
            out << "  the process, private: " << QString::number(afterDraw.privateMb, 'f', 1) << " MB after drawing";
            renderer.rest();
            const Memory afterRest = memoryNow();
            out << "; " << QString::number(afterRest.privateMb, 'f', 1) << " MB with the drawing surfaces let go";
            renderer.forget(model.id);
            model = sanko3d::Model();
            const Memory afterFree = memoryNow();
            out << "; " << QString::number(afterFree.privateMb, 'f', 1) << " MB with the model let go too\n\n";
            out.flush();
        }
        out << "process memory with every model let go, the renderer and its OpenGL context still there: "
            << QString::number(memoryNow().privateMb, 'f', 1) << " MB private\n";
    }
    // The renderer is gone here, and its OpenGL context with it: what the graphics driver held inside this
    // process should come back.
    out << "process memory with the renderer and its OpenGL context closed: "
        << QString::number(memoryNow().privateMb, 'f', 1) << " MB private\n";
    out << (failures ? "SOMETHING COULD NOT BE READ OR DRAWN: see above\n" : "every model read and drawn\n");
    reportFile.close();
    return failures ? 1 : 0;
}
