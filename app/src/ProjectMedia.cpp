#include "ProjectMedia.h"

#include "ProjectIO.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStorageInfo>
#include <QVector>

namespace ProjectMedia {

namespace {

const qint64 kBlock = 4 * 1024 * 1024;
qint64 g_writeLimitForTest = -1;

QString megabytes(qint64 bytes)
{
    return QStringLiteral("%1 MB").arg(qMax<qint64>(1, (bytes + 524288) / 1048576));
}

Adoption failed(const QString &file, const QString &reason)
{
    Adoption a;
    a.outcome = Adoption::Failed;
    a.failedFile = QDir::toNativeSeparators(file);
    a.reason = reason;
    return a;
}

enum class Compared { Same, Different, Cancelled };

// Byte for byte. Two files of the same name and the same size are the
// common case of "this one again", and a guess from size and date would
// decide which recording a project plays. A file that cannot be read is
// Different: its name is stepped past, never trusted.
Compared compare(const QString &a, const QString &b, qint64 size,
                 const Progress &progress)
{
    QFile fa(a), fb(b);
    if (!fa.open(QIODevice::ReadOnly) || !fb.open(QIODevice::ReadOnly))
        return Compared::Different;
    qint64 done = 0;
    for (;;) {
        const QByteArray ba = fa.read(kBlock);
        const QByteArray bb = fb.read(kBlock);
        if (ba != bb)
            return Compared::Different;
        if (ba.isEmpty())
            break;
        done += ba.size();
        if (progress && !progress(done, size))
            return Compared::Cancelled;
    }
    return fa.error() == QFile::NoError && fb.error() == QFile::NoError
        ? Compared::Same
        : Compared::Different;
}

// "first take.wav", 3 -> "first take (3).wav"
QString numbered(const QString &fileName, int n)
{
    if (n <= 1)
        return fileName;
    const QFileInfo info(fileName);
    const QString suffix = info.suffix();
    return suffix.isEmpty()
        ? QStringLiteral("%1 (%2)").arg(fileName).arg(n)
        : QStringLiteral("%1 (%2).%3").arg(info.completeBaseName()).arg(n).arg(suffix);
}

} // namespace

QString assetsFolder(const QString &projectFilePath)
{
    return QDir::cleanPath(QFileInfo(projectFilePath).absolutePath()
                           + QStringLiteral("/")
                           + ProjectIO::assetSubdirFor(projectFilePath));
}

bool isInAssets(const QString &file, const QString &projectFilePath)
{
    if (file.isEmpty() || projectFilePath.isEmpty())
        return false;
    return QDir::cleanPath(QFileInfo(file).absolutePath())
               .compare(assetsFolder(projectFilePath), Qt::CaseInsensitive) == 0;
}

QString storedName(const QString &fileInAssets, const QString &projectFilePath)
{
    return ProjectIO::assetSubdirFor(projectFilePath) + QStringLiteral("/")
        + QFileInfo(fileInAssets).fileName();
}

QString freeName(const QString &projectFilePath, const QString &fileName)
{
    const QString folder = assetsFolder(projectFilePath) + QStringLiteral("/");
    for (int n = 1; n < 10000; ++n) {
        const QString candidate = numbered(fileName, n);
        if (!QFileInfo::exists(folder + candidate))
            return candidate;
    }
    return fileName;
}

void setWriteLimitForTest(qint64 bytes)
{
    g_writeLimitForTest = bytes;
}

Adoption adopt(const QString &source, const QString &projectFilePath,
               const Progress &progress)
{
    const QFileInfo src(source);
    if (!src.isFile())
        return failed(source, QStringLiteral("The file could not be found."));

    // CHECKED, as the save's own mkpath is: it fails when a FILE of that
    // name is in the way, when the location is read-only, or when the path
    // is too long.
    const QString folder = assetsFolder(projectFilePath);
    if (!QDir().mkpath(folder))
        return failed(folder,
                      QStringLiteral("The folder for this project's files could "
                                     "not be created. A file of the same name "
                                     "may be in the way, the location may be "
                                     "read-only, or the path may be too long."));

    Adoption result;
    if (isInAssets(src.absoluteFilePath(), projectFilePath)) {
        // Picked from the project's own folder (an earlier track, say):
        // it is already where it belongs.
        result.outcome = Adoption::InPlace;
        result.file = QDir::cleanPath(src.absoluteFilePath());
        return result;
    }

    // THE NAME. The file's own, unless something else has it.
    const qint64 size = src.size();
    QString target;
    for (int n = 1; n < 10000 && target.isEmpty(); ++n) {
        const QString candidate =
            folder + QStringLiteral("/") + numbered(src.fileName(), n);
        const QFileInfo there(candidate);
        if (!there.exists()) {
            target = candidate;
            break;
        }
        if (!there.isFile() || there.size() != size)
            continue; // someone else's name
        switch (compare(src.absoluteFilePath(), candidate, size, progress)) {
        case Compared::Same:
            result.outcome = Adoption::Reused;
            result.file = candidate;
            return result;
        case Compared::Cancelled:
            result.outcome = Adoption::Cancelled;
            return result;
        case Compared::Different:
            break;
        }
    }
    if (target.isEmpty())
        return failed(folder + QStringLiteral("/") + src.fileName(),
                      QStringLiteral("No free name could be found for it in "
                                     "the project's folder."));

    // Room for it, asked BEFORE writing: filling the disk the project is
    // saved on is worse than refusing the import.
    const QStorageInfo disk(folder);
    if (disk.isValid() && disk.isReady() && disk.bytesAvailable() >= 0
        && disk.bytesAvailable() < size + 16 * 1024 * 1024)
        return failed(target,
                      QStringLiteral("There is not enough free space: the file "
                                     "is %1 and the disk has %2 free.")
                          .arg(megabytes(size), megabytes(disk.bytesAvailable())));

    QFile in(src.absoluteFilePath());
    if (!in.open(QIODevice::ReadOnly))
        return failed(source,
                      QStringLiteral("The file could not be read. It may be "
                                     "open in another program."));
    QSaveFile out(target);
    out.setDirectWriteFallback(false); // a half file under the real name: never
    if (!out.open(QIODevice::WriteOnly))
        return failed(target,
                      QStringLiteral("The file could not be created in the "
                                     "project's folder. The folder may be "
                                     "read-only."));
    qint64 done = 0;
    QByteArray block;
    for (;;) {
        block = in.read(kBlock);
        if (block.isEmpty())
            break;
        const bool full = g_writeLimitForTest >= 0
            && done + block.size() > g_writeLimitForTest;
        if (full || out.write(block) != block.size()) {
            out.cancelWriting();
            return failed(target,
                          QStringLiteral("Only part of the file could be "
                                         "written. The disk may be full."));
        }
        done += block.size();
        if (progress && !progress(done, size)) {
            out.cancelWriting();
            result.outcome = Adoption::Cancelled;
            return result;
        }
    }
    if (in.error() != QFile::NoError || done != size) {
        out.cancelWriting();
        return failed(source,
                      QStringLiteral("The file could not be read to the end."));
    }
    if (!out.commit())
        return failed(target,
                      QStringLiteral("The copy could not be completed: %1")
                          .arg(out.errorString()));
    result.outcome = Adoption::Copied;
    result.file = target;
    return result;
}

// ---- a 3D model's files (round 3B) ---------------------------------------------------------

namespace {

// One file of a model: where it is, and its place beside the model's own file ("room.bin",
// "textures/wall.jpg").
struct ModelPart
{
    QString source;
    QString place;
    qint64 size = 0;
};

// The place of `file` beside the model's file, or empty when it lies outside the model's folder.
QString placeBeside(const QDir &modelDir, const QString &file)
{
    const QString place = QDir::cleanPath(modelDir.relativeFilePath(QFileInfo(file).absoluteFilePath()));
    if (place.isEmpty() || place == QLatin1String(".") || place.startsWith(QLatin1String(".."))
        || QDir::isAbsolutePath(place))
        return QString();
    return place;
}

} // namespace

QString modelsFolder(const QString &projectFilePath)
{
    return assetsFolder(projectFilePath) + QStringLiteral("/models");
}

bool isInModels(const QString &modelFile, const QString &projectFilePath)
{
    if (modelFile.isEmpty() || projectFilePath.isEmpty())
        return false;
    const QString folder = modelsFolder(projectFilePath) + QStringLiteral("/");
    const QString file = QDir::cleanPath(QFileInfo(modelFile).absoluteFilePath());
    // In a model's folder there: "<models>/<model>/<file...>", never a file straight in "<models>".
    return file.startsWith(folder, Qt::CaseInsensitive) && file.mid(folder.size()).contains(QLatin1Char('/'));
}

QString storedModelName(const QString &modelFileInModels, const QString &projectFilePath)
{
    return QDir::cleanPath(QDir(QFileInfo(projectFilePath).absolutePath())
                               .relativeFilePath(QFileInfo(modelFileInModels).absoluteFilePath()));
}

QString freeModelFolder(const QString &projectFilePath, const QString &name)
{
    const QString folder = modelsFolder(projectFilePath) + QStringLiteral("/");
    for (int n = 1; n < 10000; ++n) {
        const QString candidate = n <= 1 ? name : QStringLiteral("%1 (%2)").arg(name).arg(n);
        if (!QFileInfo::exists(folder + candidate))
            return candidate;
    }
    return name;
}

Adoption adoptModel(const QString &modelFile, const QStringList &files, const QString &projectFilePath,
                    const Progress &progress, QStringList *leftOutside)
{
    const QFileInfo model(modelFile);
    if (!model.isFile())
        return failed(modelFile, QStringLiteral("The model's file could not be found."));
    Adoption result;
    if (isInModels(model.absoluteFilePath(), projectFilePath)) {
        // Picked from the project's own models folder: it is already where it belongs.
        result.outcome = Adoption::InPlace;
        result.file = QDir::cleanPath(model.absoluteFilePath());
        return result;
    }

    // THE SET: the model's own file first, then each other file once, at its place beside it. One that
    // lies outside the model's folder has no such place and stays where it is.
    const QDir modelDir(model.absolutePath());
    QVector<ModelPart> parts;
    parts.append(ModelPart{QDir::cleanPath(model.absoluteFilePath()), model.fileName(), model.size()});
    qint64 total = model.size();
    for (const QString &file : files) {
        const QFileInfo info(file);
        const QString absolute = QDir::cleanPath(info.absoluteFilePath());
        if (absolute.compare(parts.first().source, Qt::CaseInsensitive) == 0)
            continue;
        bool known = false;
        for (const ModelPart &part : std::as_const(parts))
            known = known || part.source.compare(absolute, Qt::CaseInsensitive) == 0;
        if (known)
            continue;
        if (!info.isFile())
            return failed(file, QStringLiteral("A file the model is read from could not be found."));
        const QString place = placeBeside(modelDir, absolute);
        if (place.isEmpty()) {
            if (leftOutside)
                leftOutside->append(QDir::toNativeSeparators(absolute));
            continue;
        }
        parts.append(ModelPart{absolute, place, info.size()});
        total += info.size();
    }

    const QString folder = modelsFolder(projectFilePath);
    if (!QDir().mkpath(folder))
        return failed(folder,
                      QStringLiteral("The folder for this project's 3D models could not be created. A file "
                                     "of the same name may be in the way, the location may be read-only, "
                                     "or the path may be too long."));

    // THE FOLDER'S NAME: the model's own, unless something else has it. A folder already there that
    // holds this very set - every file, byte for byte - is the model: reused.
    qint64 compared = 0;
    QString target;
    for (int n = 1; n < 10000 && target.isEmpty(); ++n) {
        const QString name = n <= 1 ? model.completeBaseName()
                                    : QStringLiteral("%1 (%2)").arg(model.completeBaseName()).arg(n);
        const QString candidate = folder + QStringLiteral("/") + name;
        const QFileInfo there(candidate);
        if (!there.exists()) {
            target = candidate;
            break;
        }
        if (!there.isDir())
            continue; // a file of that name: someone else's
        bool same = true;
        for (int i = 0; same && i < parts.size(); ++i) {
            const ModelPart &part = parts.at(i);
            const QFileInfo copy(candidate + QStringLiteral("/") + part.place);
            if (!copy.isFile() || copy.size() != part.size) {
                same = false;
                break;
            }
            const qint64 before = compared;
            const Progress step = progress
                ? Progress([&](qint64 done, qint64) { return progress(before + done, total); })
                : Progress();
            switch (compare(part.source, copy.absoluteFilePath(), part.size, step)) {
            case Compared::Same:
                compared += part.size;
                break;
            case Compared::Cancelled:
                result.outcome = Adoption::Cancelled;
                return result;
            case Compared::Different:
                same = false;
                break;
            }
        }
        if (same) {
            result.outcome = Adoption::Reused;
            result.file = candidate + QStringLiteral("/") + model.fileName();
            return result;
        }
        compared = 0;
    }
    if (target.isEmpty())
        return failed(folder + QStringLiteral("/") + model.completeBaseName(),
                      QStringLiteral("No free name could be found for the model in the project's folder."));

    const QStorageInfo disk(folder);
    if (disk.isValid() && disk.isReady() && disk.bytesAvailable() >= 0
        && disk.bytesAvailable() < total + 16 * 1024 * 1024)
        return failed(target, QStringLiteral("There is not enough free space: the model's files are %1 and the "
                                             "disk has %2 free.")
                                  .arg(megabytes(total), megabytes(disk.bytesAvailable())));

    // WRITTEN BESIDE ITS NAME, THEN NAMED: every file into "<name>.part", and only a complete folder
    // takes the model's name. Whatever stops it - a read, a write, the artist - takes the part away.
    QString partFolder;
    for (int n = 1; n < 10000 && partFolder.isEmpty(); ++n) {
        const QString candidate = n <= 1 ? target + QStringLiteral(".part")
                                         : QStringLiteral("%1.part%2").arg(target).arg(n);
        if (!QFileInfo::exists(candidate))
            partFolder = candidate;
    }
    if (partFolder.isEmpty() || !QDir().mkpath(partFolder))
        return failed(target, QStringLiteral("The model's folder could not be created in the project's folder. "
                                             "The folder may be read-only."));
    auto giveUp = [&](const Adoption &why) {
        QDir(partFolder).removeRecursively(); // only what this call wrote
        return why;
    };
    qint64 done = 0;
    for (const ModelPart &part : std::as_const(parts)) {
        const QString to = partFolder + QStringLiteral("/") + part.place;
        if (!QDir().mkpath(QFileInfo(to).absolutePath()))
            return giveUp(failed(to, QStringLiteral("A folder for the model's files could not be created.")));
        QFile in(part.source);
        if (!in.open(QIODevice::ReadOnly))
            return giveUp(failed(part.source, QStringLiteral("The file could not be read. It may be open in "
                                                             "another program.")));
        QFile out(to);
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return giveUp(failed(to, QStringLiteral("The file could not be created in the project's folder. "
                                                    "The folder may be read-only.")));
        qint64 written = 0;
        for (;;) {
            const QByteArray block = in.read(kBlock);
            if (block.isEmpty())
                break;
            const bool full = g_writeLimitForTest >= 0 && done + block.size() > g_writeLimitForTest;
            if (full || out.write(block) != block.size()) {
                out.close();
                return giveUp(failed(to, QStringLiteral("Only part of the file could be written. The disk may "
                                                        "be full.")));
            }
            done += block.size();
            written += block.size();
            if (progress && !progress(done, total)) {
                out.close();
                Adoption cancelled;
                cancelled.outcome = Adoption::Cancelled;
                return giveUp(cancelled);
            }
        }
        if (in.error() != QFile::NoError || written != part.size) {
            out.close();
            return giveUp(failed(part.source, QStringLiteral("The file could not be read to the end.")));
        }
        if (!out.flush()) {
            out.close();
            return giveUp(failed(to, QStringLiteral("The copy could not be completed: %1").arg(out.errorString())));
        }
        out.close();
    }
    if (!QDir().rename(partFolder, target))
        return giveUp(failed(target, QStringLiteral("The model's folder could not be given its name in the "
                                                    "project's folder.")));
    result.outcome = Adoption::Copied;
    result.file = target + QStringLiteral("/") + model.fileName();
    return result;
}

} // namespace ProjectMedia
