#include "ModelRenderer.h"

#include <QElapsedTimer>
#include <QHash>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QSurfaceFormat>

#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif
#ifndef GL_MAX_SAMPLES
#define GL_MAX_SAMPLES 0x8D57
#endif
#ifndef GL_MIRRORED_REPEAT
#define GL_MIRRORED_REPEAT 0x8370
#endif

namespace sanko3d {

namespace {

// THE TWO SHADERS (GLSL 3.30). The light is the sum View3D.h's lightOn() does: the even light, plus the
// sun's share by how squarely the surface faces it - worked on the colours as they are stored (no gamma
// step: the picture is a drawing aid, and the base colour comes out as the file gives it where the sun is
// square on). A surface drawn from both sides takes the normal that faces the eye, whichever way its
// triangle winds (an OBJ's faces wind either way in the wild).
const char *kVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
uniform mat4 uPicture;
out vec3 vPosition;
out vec3 vNormal;
out vec2 vUv;
void main()
{
    vPosition = aPosition;
    vNormal = aNormal;
    vUv = aUv;
    gl_Position = uPicture * vec4(aPosition, 1.0);
}
)";

const char *kFragmentShader = R"(#version 330 core
in vec3 vPosition;
in vec3 vNormal;
in vec2 vUv;
uniform vec4 uBase;
uniform sampler2D uTexture;
uniform int uHasTexture;
uniform int uBothSides;
uniform vec3 uEye;
uniform vec3 uSun;
uniform float uAmbient;
uniform float uCutoff;
out vec4 fragColor;
void main()
{
    vec4 colour = uBase;
    if (uHasTexture != 0)
        colour *= texture(uTexture, vUv);
    if (uCutoff >= 0.0 && colour.a < uCutoff)
        discard;
    vec3 normal = normalize(vNormal);
    if (uBothSides != 0 && dot(normal, uEye - vPosition) < 0.0)
        normal = -normal;
    float light = uAmbient + (1.0 - uAmbient) * max(dot(normal, uSun), 0.0);
    fragColor = vec4(colour.rgb * light, 1.0);
}
)";

struct CardModel
{
    GLuint vao = 0, vbo = 0, ibo = 0;
    QVector<GLuint> textures;
    qint64 bytes = 0;
};

struct Surfaces
{
    QSize size;
    int samples = 0;
    GLuint smoothFbo = 0, smoothColour = 0, smoothDepth = 0; // drawn into, several samples a pixel
    GLuint plainFbo = 0, plainColour = 0;                   // the samples averaged, read back from here
};

GLint wrapOf(Wrap wrap)
{
    return wrap == Wrap::Clamp ? GL_CLAMP_TO_EDGE : wrap == Wrap::Mirror ? GL_MIRRORED_REPEAT : GL_REPEAT;
}

} // namespace

struct ModelRenderer::Private
{
    bool tried = false, ok = false, software = false;
    QString why, driverText;
    QOpenGLContext *context = nullptr;
    QOffscreenSurface *surface = nullptr;
    QOpenGLExtraFunctions *f = nullptr;
    GLuint program = 0;
    GLint uPicture = -1, uBase = -1, uTexture = -1, uHasTexture = -1, uBothSides = -1, uEye = -1, uSun = -1,
          uAmbient = -1, uCutoff = -1;
    GLint maxTexture = 0, maxSurface = 0, maxSamples = 0;
    int samplesWanted = 4;
    QHash<quint64, CardModel> models;
    Surfaces surfaces;
    Timing timing;

    // The context made current for one call, and whatever was current before put back after it.
    struct Current
    {
        QOpenGLContext *before = QOpenGLContext::currentContext();
        QSurface *beforeSurface = before ? before->surface() : nullptr;
        Private *d;
        bool ok;
        explicit Current(Private *p) : d(p), ok(p->context && p->surface && p->context->makeCurrent(p->surface)) {}
        ~Current()
        {
            if (ok)
                d->context->doneCurrent();
            if (before && before != d->context && beforeSurface)
                before->makeCurrent(beforeSurface);
        }
    };

    GLuint compile(GLenum kind, const char *source, QString *log)
    {
        const GLuint shader = f->glCreateShader(kind);
        f->glShaderSource(shader, 1, &source, nullptr);
        f->glCompileShader(shader);
        GLint status = 0;
        f->glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
        if (!status) {
            char text[2048] = {0};
            f->glGetShaderInfoLog(shader, sizeof(text) - 1, nullptr, text);
            *log = QString::fromLatin1(text);
            f->glDeleteShader(shader);
            return 0;
        }
        return shader;
    }

    bool makeProgram(QString *log)
    {
        const GLuint vs = compile(GL_VERTEX_SHADER, kVertexShader, log);
        const GLuint fs = vs ? compile(GL_FRAGMENT_SHADER, kFragmentShader, log) : 0;
        if (!vs || !fs) {
            if (vs)
                f->glDeleteShader(vs);
            return false;
        }
        program = f->glCreateProgram();
        f->glAttachShader(program, vs);
        f->glAttachShader(program, fs);
        f->glLinkProgram(program);
        f->glDeleteShader(vs);
        f->glDeleteShader(fs);
        GLint status = 0;
        f->glGetProgramiv(program, GL_LINK_STATUS, &status);
        if (!status) {
            char text[2048] = {0};
            f->glGetProgramInfoLog(program, sizeof(text) - 1, nullptr, text);
            *log = QString::fromLatin1(text);
            f->glDeleteProgram(program);
            program = 0;
            return false;
        }
        uPicture = f->glGetUniformLocation(program, "uPicture");
        uBase = f->glGetUniformLocation(program, "uBase");
        uTexture = f->glGetUniformLocation(program, "uTexture");
        uHasTexture = f->glGetUniformLocation(program, "uHasTexture");
        uBothSides = f->glGetUniformLocation(program, "uBothSides");
        uEye = f->glGetUniformLocation(program, "uEye");
        uSun = f->glGetUniformLocation(program, "uSun");
        uAmbient = f->glGetUniformLocation(program, "uAmbient");
        uCutoff = f->glGetUniformLocation(program, "uCutoff");
        return true;
    }

    void freeModel(CardModel &m)
    {
        if (m.vao)
            f->glDeleteVertexArrays(1, &m.vao);
        if (m.vbo)
            f->glDeleteBuffers(1, &m.vbo);
        if (m.ibo)
            f->glDeleteBuffers(1, &m.ibo);
        if (!m.textures.isEmpty())
            f->glDeleteTextures(GLsizei(m.textures.size()), m.textures.constData());
        m = CardModel();
    }

    void freeSurfaces()
    {
        if (surfaces.smoothFbo)
            f->glDeleteFramebuffers(1, &surfaces.smoothFbo);
        if (surfaces.plainFbo)
            f->glDeleteFramebuffers(1, &surfaces.plainFbo);
        const GLuint buffers[3] = {surfaces.smoothColour, surfaces.smoothDepth, surfaces.plainColour};
        f->glDeleteRenderbuffers(3, buffers);
        surfaces = Surfaces();
    }

    // The model's copy on the graphics card: its corners, its triangles, and each picture with its
    // smaller copies (for a surface seen small or at a slant).
    CardModel upload(const Model &model)
    {
        CardModel m;
        f->glGenVertexArrays(1, &m.vao);
        f->glBindVertexArray(m.vao);
        f->glGenBuffers(1, &m.vbo);
        f->glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        f->glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(model.vertices.size() * qsizetype(sizeof(Vertex))),
                        model.vertices.constData(), GL_STATIC_DRAW);
        const GLsizei stride = GLsizei(sizeof(Vertex));
        f->glEnableVertexAttribArray(0);
        f->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(quintptr(0)));
        f->glEnableVertexAttribArray(1);
        f->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(quintptr(12)));
        f->glEnableVertexAttribArray(2);
        f->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void *>(quintptr(24)));
        f->glGenBuffers(1, &m.ibo);
        f->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
        f->glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(model.indices.size() * qsizetype(sizeof(quint32))),
                        model.indices.constData(), GL_STATIC_DRAW);
        f->glBindVertexArray(0);
        m.bytes = model.geometryBytes();
        f->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        for (const QImage &stored : model.textures) {
            QImage picture = stored;
            if (picture.width() > maxTexture || picture.height() > maxTexture)
                picture = picture.scaled(maxTexture, maxTexture, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            if (picture.format() != QImage::Format_RGBA8888)
                picture = picture.convertToFormat(QImage::Format_RGBA8888); // the bytes go to the card as RGBA
            GLuint texture = 0;
            f->glGenTextures(1, &texture);
            f->glBindTexture(GL_TEXTURE_2D, texture);
            // Row 0 of the QImage (its top) goes in as the texture's first row, v = 0: the model's way.
            f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, picture.width(), picture.height(), 0, GL_RGBA,
                            GL_UNSIGNED_BYTE, picture.constBits());
            f->glGenerateMipmap(GL_TEXTURE_2D);
            f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            m.textures.append(texture);
            m.bytes += qint64(picture.width()) * picture.height() * 4 * 4 / 3;
        }
        f->glBindTexture(GL_TEXTURE_2D, 0);
        return m;
    }

    bool ensureSurfaces(const QSize &size, QString *error)
    {
        const int samples = qBound(0, qMin(int(maxSamples), samplesWanted), 4);
        if (surfaces.smoothFbo && surfaces.size == size && surfaces.samples == samples)
            return true;
        freeSurfaces();
        surfaces.size = size;
        surfaces.samples = samples;
        const GLsizei w = size.width(), h = size.height();
        f->glGenRenderbuffers(1, &surfaces.smoothColour);
        f->glBindRenderbuffer(GL_RENDERBUFFER, surfaces.smoothColour);
        f->glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
        f->glGenRenderbuffers(1, &surfaces.smoothDepth);
        f->glBindRenderbuffer(GL_RENDERBUFFER, surfaces.smoothDepth);
        f->glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
        f->glGenFramebuffers(1, &surfaces.smoothFbo);
        f->glBindFramebuffer(GL_FRAMEBUFFER, surfaces.smoothFbo);
        f->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, surfaces.smoothColour);
        f->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, surfaces.smoothDepth);
        const bool smoothOk = f->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        f->glGenRenderbuffers(1, &surfaces.plainColour);
        f->glBindRenderbuffer(GL_RENDERBUFFER, surfaces.plainColour);
        f->glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
        f->glGenFramebuffers(1, &surfaces.plainFbo);
        f->glBindFramebuffer(GL_FRAMEBUFFER, surfaces.plainFbo);
        f->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, surfaces.plainColour);
        const bool plainOk = f->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        f->glBindFramebuffer(GL_FRAMEBUFFER, 0);
        f->glBindRenderbuffer(GL_RENDERBUFFER, 0);
        if (!smoothOk || !plainOk) {
            freeSurfaces();
            if (error)
                *error = QStringLiteral("The graphics card could not make a drawing surface of %1 x %2 pixels")
                             .arg(size.width())
                             .arg(size.height());
            return false;
        }
        return true;
    }
};

ModelRenderer::ModelRenderer() : d(new Private) {}

ModelRenderer::~ModelRenderer()
{
    if (d->context && d->surface) {
        Private::Current current(d.get());
        if (current.ok) {
            for (CardModel &m : d->models)
                d->freeModel(m);
            d->freeSurfaces();
            if (d->program)
                d->f->glDeleteProgram(d->program);
        }
    }
    delete d->context;
    delete d->surface;
}

bool ModelRenderer::ready(QString *why)
{
    if (!d->tried) {
        d->tried = true;
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        format.setDepthBufferSize(24);
        d->context = new QOpenGLContext;
        d->context->setFormat(format);
        const QString noOpenGl = QStringLiteral("This computer's graphics driver has no OpenGL 3.3, which SankoTV's 3D "
                                                "layers are drawn with: update the graphics driver");
        if (!d->context->create()) {
            d->why = noOpenGl;
        } else {
            d->surface = new QOffscreenSurface;
            d->surface->setFormat(d->context->format());
            d->surface->create();
            Private::Current current(d.get());
            const QSurfaceFormat got = d->context->format();
            if (!d->surface->isValid() || !current.ok) {
                d->why = noOpenGl;
            } else if (got.majorVersion() < 3 || (got.majorVersion() == 3 && got.minorVersion() < 3)) {
                d->why = QStringLiteral("This computer's graphics driver offers OpenGL %1.%2; SankoTV's 3D layers need "
                                        "3.3: update the graphics driver")
                             .arg(got.majorVersion())
                             .arg(got.minorVersion());
            } else {
                d->f = d->context->extraFunctions();
                const QString card = QString::fromLatin1(reinterpret_cast<const char *>(d->f->glGetString(GL_RENDERER)));
                const QString version = QString::fromLatin1(reinterpret_cast<const char *>(d->f->glGetString(GL_VERSION)));
                d->driverText = card + QStringLiteral(" - OpenGL ") + version;
                d->software = card.contains(QLatin1String("llvmpipe"), Qt::CaseInsensitive)
                    || card.contains(QLatin1String("softpipe"), Qt::CaseInsensitive)
                    || card.contains(QLatin1String("GDI Generic"), Qt::CaseInsensitive)
                    || card.contains(QLatin1String("SwiftShader"), Qt::CaseInsensitive);
                d->f->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &d->maxTexture);
                d->f->glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &d->maxSurface);
                d->f->glGetIntegerv(GL_MAX_SAMPLES, &d->maxSamples);
                QString log;
                if (d->makeProgram(&log))
                    d->ok = true;
                else
                    d->why = QStringLiteral("The graphics driver refused SankoTV's 3D drawing program: %1").arg(log);
            }
        }
    }
    if (!d->ok && why)
        *why = d->why;
    return d->ok;
}

QString ModelRenderer::driver() const
{
    return d->driverText;
}

bool ModelRenderer::softwareDriver() const
{
    return d->software;
}

int ModelRenderer::largestSide() const
{
    return d->maxSurface;
}

void ModelRenderer::setSmoothing(int samples)
{
    d->samplesWanted = samples >= 4 ? 4 : samples >= 2 ? 2 : 0;
}

int ModelRenderer::smoothing() const
{
    return d->samplesWanted;
}

void ModelRenderer::forget(quint64 modelId)
{
    const auto it = d->models.find(modelId);
    if (it == d->models.end() || !d->ok)
        return;
    Private::Current current(d.get());
    if (current.ok)
        d->freeModel(it.value());
    d->models.erase(it);
}

void ModelRenderer::rest()
{
    if (!d->ok || !d->surfaces.smoothFbo)
        return;
    Private::Current current(d.get());
    if (current.ok)
        d->freeSurfaces();
}

qint64 ModelRenderer::cardBytes(quint64 modelId) const
{
    return d->models.value(modelId).bytes;
}

qint64 ModelRenderer::surfaceBytes() const
{
    const qint64 pixels = qint64(d->surfaces.size.width()) * d->surfaces.size.height();
    // colour and depth, each `samples` to a pixel, plus the plain colour the picture is read from
    return pixels <= 0 ? 0 : pixels * 4 * (2 * qMax(1, d->surfaces.samples) + 1);
}

ModelRenderer::Timing ModelRenderer::lastTiming() const
{
    return d->timing;
}

QImage ModelRenderer::draw(const Model &model, const View &view, const QSize &size, QString *error)
{
    return drawPart(model, view, size, QRect(QPoint(0, 0), size), error);
}

QImage ModelRenderer::drawPart(const Model &model, const View &view, const QSize &frame, const QRect &part,
                               QString *error)
{
    return drawPartSized(model, view, frame, QRectF(part), part.size(), error);
}

QImage ModelRenderer::drawPartSized(const Model &model, const View &view, const QSize &frame, const QRectF &part,
                                    const QSize &size, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return QImage();
    };
    QString why;
    if (!ready(&why))
        return fail(why);
    if (size.width() < 1 || size.height() < 1 || frame.width() < 1 || frame.height() < 1 || part.width() <= 0.0
        || part.height() <= 0.0)
        return fail(QStringLiteral("A picture needs a size"));
    if (size.width() > d->maxSurface || size.height() > d->maxSurface)
        return fail(QStringLiteral("%1 x %2 pixels is larger than this graphics card draws (%3)")
                        .arg(size.width())
                        .arg(size.height())
                        .arg(d->maxSurface));
    if (model.indices.isEmpty() || model.vertices.isEmpty())
        return fail(QStringLiteral("The model has no surfaces to show"));
    Private::Current current(d.get());
    if (!current.ok)
        return fail(QStringLiteral("The graphics driver did not let SankoTV draw"));
    QOpenGLExtraFunctions *f = d->f;
    d->timing = Timing();
    QElapsedTimer clock;

    // The model's copy on the card, kept by its id. A model with NO id (0: made by hand, not by a reader)
    // cannot be told from another such: its copy is made for this one draw and freed after it.
    CardModel once;
    CardModel *card = nullptr;
    if (model.id != 0) {
        auto kept = d->models.find(model.id);
        if (kept == d->models.end()) {
            clock.start();
            kept = d->models.insert(model.id, d->upload(model));
            f->glFinish();
            d->timing.uploadMs = clock.nsecsElapsed() / 1e6;
        }
        card = &kept.value();
    } else {
        clock.start();
        once = d->upload(model);
        f->glFinish();
        d->timing.uploadMs = clock.nsecsElapsed() / 1e6;
        card = &once;
    }
    struct FreeOnce
    {
        Private *d;
        CardModel *once;
        ~FreeOnce()
        {
            if (once->vao)
                d->freeModel(*once);
        }
    } freeOnce{d.get(), &once};
    if (!d->ensureSurfaces(size, error))
        return QImage();

    clock.start();
    f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.smoothFbo);
    f->glViewport(0, 0, size.width(), size.height());
    f->glDisable(GL_BLEND);
    f->glDisable(GL_SCISSOR_TEST);
    f->glEnable(GL_DEPTH_TEST);
    f->glDepthFunc(GL_LESS);
    f->glDepthMask(GL_TRUE);
    f->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    f->glEnable(GL_MULTISAMPLE);
    f->glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    f->glClearDepthf(1.0f);
    f->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // DRAWN UPSIDE DOWN ON PURPOSE: OpenGL hands a picture back bottom row first, a QImage keeps its top
    // row first. Flipping the picture's y here makes the rows come back in the QImage's order with no
    // second pass over them; the flip turns every triangle's winding over, so "front" is clockwise.
    // (The view is the FRAME's; the part drawn is cut from it, or reaches past it - partMatrix.)
    const QMatrix4x4 eye = eyeMatrix(model, view, frame);
    QMatrix4x4 flip;
    flip.scale(1.0f, -1.0f, 1.0f);
    const QMatrix4x4 picture = flip * partMatrix(frame, part) * lensMatrix(model, view, frame) * eye;
    const QVector3D eyeAt = eye.inverted().map(QVector3D(0.0f, 0.0f, 0.0f));
    const QVector3D sun = view.sun.normalized();
    f->glUseProgram(d->program);
    f->glUniformMatrix4fv(d->uPicture, 1, GL_FALSE, picture.constData());
    f->glUniform3f(d->uEye, eyeAt.x(), eyeAt.y(), eyeAt.z());
    f->glUniform3f(d->uSun, sun.x(), sun.y(), sun.z());
    f->glUniform1f(d->uAmbient, qBound(0.0f, view.ambient, 1.0f));
    f->glUniform1i(d->uTexture, 0);
    f->glActiveTexture(GL_TEXTURE0);
    f->glFrontFace(GL_CW);
    f->glCullFace(GL_BACK);
    f->glBindVertexArray(card->vao);
    for (const Part &part : model.parts) {
        const Material material = model.materials.value(part.material);
        if (material.doubleSided)
            f->glDisable(GL_CULL_FACE);
        else
            f->glEnable(GL_CULL_FACE);
        f->glUniform1i(d->uBothSides, material.doubleSided ? 1 : 0);
        f->glUniform4f(d->uBase, material.base.x(), material.base.y(), material.base.z(), material.base.w());
        f->glUniform1f(d->uCutoff, material.cutOut ? material.cutoff : -1.0f);
        const bool pictured = material.texture >= 0 && material.texture < card->textures.size();
        f->glUniform1i(d->uHasTexture, pictured ? 1 : 0);
        if (pictured) {
            f->glBindTexture(GL_TEXTURE_2D, card->textures.at(material.texture));
            f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapOf(material.wrapU));
            f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapOf(material.wrapV));
        }
        f->glDrawElements(GL_TRIANGLES, GLsizei(part.count), GL_UNSIGNED_INT,
                          reinterpret_cast<const void *>(quintptr(part.first) * sizeof(quint32)));
    }
    f->glBindVertexArray(0);
    f->glBindTexture(GL_TEXTURE_2D, 0);
    f->glUseProgram(0);
    // The samples of each pixel averaged into the plain surface (an edge pixel: part model, part nothing -
    // colour and alpha together, which is the premultiplied form the picture is kept in).
    f->glBindFramebuffer(GL_READ_FRAMEBUFFER, d->surfaces.smoothFbo);
    f->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, d->surfaces.plainFbo);
    f->glBlitFramebuffer(0, 0, size.width(), size.height(), 0, 0, size.width(), size.height(), GL_COLOR_BUFFER_BIT,
                         GL_NEAREST);
    f->glFinish();
    d->timing.drawMs = clock.nsecsElapsed() / 1e6;

    clock.start();
    QImage image(size, QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) {
        f->glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return fail(QStringLiteral("Not enough memory for a picture of %1 x %2 pixels").arg(size.width()).arg(size.height()));
    }
    f->glBindFramebuffer(GL_READ_FRAMEBUFFER, d->surfaces.plainFbo);
    f->glReadBuffer(GL_COLOR_ATTACHMENT0);
    f->glPixelStorei(GL_PACK_ALIGNMENT, 4);
    f->glReadPixels(0, 0, size.width(), size.height(), GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
    f->glBindFramebuffer(GL_FRAMEBUFFER, 0);
    d->timing.readMs = clock.nsecsElapsed() / 1e6;
    return image;
}

} // namespace sanko3d
