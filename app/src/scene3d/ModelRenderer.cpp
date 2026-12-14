#include "ModelRenderer.h"

#include <QElapsedTimer>
#include <QHash>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QPainter>
#include <QSurfaceFormat>

#include <cmath>
#include <limits>

#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif
#ifndef GL_MAX_SAMPLES
#define GL_MAX_SAMPLES 0x8D57
#endif
#ifndef GL_MIRRORED_REPEAT
#define GL_MIRRORED_REPEAT 0x8370
#endif
#ifndef GL_R8
#define GL_R8 0x8229
#endif
#ifndef GL_R32F
#define GL_R32F 0x822E
#endif
#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif
#ifndef GL_COLOR_ATTACHMENT1
#define GL_COLOR_ATTACHMENT1 0x8CE1
#endif
#ifndef GL_DEPTH_CLAMP
#define GL_DEPTH_CLAMP 0x864F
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
uniform int uLook;   // 0 shaded, 1 clay, 2 flat (View3D.h, Look)
uniform float uClay; // the grey a clay model is
out vec4 fragColor;
void main()
{
    vec4 colour = uBase;
    if (uHasTexture != 0)
        colour *= texture(uTexture, vUv);
    if (uCutoff >= 0.0 && colour.a < uCutoff)
        discard;
    if (uLook == 2) { // FLAT: its colours as they are stored, no light
        fragColor = vec4(colour.rgb, 1.0);
        return;
    }
    vec3 normal = normalize(vNormal);
    if (uBothSides != 0 && dot(normal, uEye - vPosition) < 0.0)
        normal = -normal;
    float light = uAmbient + (1.0 - uAmbient) * max(dot(normal, uSun), 0.0);
    if (uLook == 1) // CLAY: one grey under the same light
        colour.rgb = vec3(uClay);
    fragColor = vec4(colour.rgb * light, 1.0);
}
)";

// THE OUTLINE LOOK (round 3D): black lines on white, in four steps on the graphics card.
//  1 The model is drawn into two pictures with no smoothing: what each pixel's surface faces (its normal,
//    in the eye's space, alpha 1 where the model is) and how far it is from the eye.
//  2 SEEDS: a pixel is on an edge when a neighbour (left, right, above, below) is not the model while it
//    is, or the two surfaces turn from one another by more than kCreaseDegrees (a sharp edge), or the
//    neighbour lies much further or nearer than this pixel's own surface, carried on as a plane, would be
//    there (one thing standing in front of another, kDepthJump). Both pixels of such a pair are seeds, so
//    a line is centred on its edge.
//  3, 4 Each pixel's distance to the nearest seed - along its row, then down the columns: exact - makes
//    the line: black within half the line's width of an edge, with a soft last pixel; white where the model
//    is, nothing where it is not.
// It is all done at twice the picture's size when the card has the room, and averaged down: smooth lines.
const char *kSurfaceVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
uniform mat4 uPicture;
uniform mat4 uToEye;
out vec3 vEyePosition;
out vec3 vEyeNormal;
out vec2 vUv;
void main()
{
    vEyePosition = (uToEye * vec4(aPosition, 1.0)).xyz;
    vEyeNormal = mat3(uToEye) * aNormal;
    vUv = aUv;
    gl_Position = uPicture * vec4(aPosition, 1.0);
}
)";

const char *kSurfaceFragmentShader = R"(#version 330 core
in vec3 vEyePosition;
in vec3 vEyeNormal;
in vec2 vUv;
uniform vec4 uBase;
uniform sampler2D uTexture;
uniform int uHasTexture;
uniform float uCutoff;
layout(location = 0) out vec4 outNormal;
layout(location = 1) out float outDistance;
void main()
{
    if (uCutoff >= 0.0) {
        float alpha = uBase.a;
        if (uHasTexture != 0)
            alpha *= texture(uTexture, vUv).a;
        if (alpha < uCutoff)
            discard;
    }
    vec3 normal = normalize(vEyeNormal);
    if (dot(normal, vEyePosition) > 0.0)
        normal = -normal; // whichever way its triangle winds, the side seen is the side that counts
    outNormal = vec4(normal, 1.0); // (a 16-bit float surface: kept as it is, no 0..1 squeeze)
    outDistance = -vEyePosition.z;
}
)";

// One triangle over the whole picture, from the corner's number alone.
const char *kWholeVertexShader = R"(#version 330 core
void main()
{
    vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char *kSeedFragmentShader = R"(#version 330 core
uniform sampler2D uNormal;
uniform sampler2D uDistance;
uniform vec2 uSize;
uniform vec2 uRayAdd;   // a pixel's place in the picture (-1..1 each way) to its line of sight:
uniform vec2 uRayTimes; //   (place + uRayAdd) * uRayTimes, -1  times its distance is where it is, in the eye's space
uniform float uCrease;  // the cosine of the sharp edge's angle
uniform float uJump;
out float outSeed;
vec3 sightOf(ivec2 at)
{
    vec2 place = (vec2(at) + 0.5) / uSize * 2.0 - 1.0;
    return vec3((place + uRayAdd) * uRayTimes, -1.0);
}
// True when the surface at `far`, `farDistance` from the eye, is not where the plane of the surface at
// `near` would be along its line of sight.
bool offPlane(vec3 normal, vec3 nearPlace, vec3 farSight, float farDistance)
{
    float along = dot(normal, farSight);
    if (along > -0.02 * length(farSight))
        return false; // that plane is seen from its edge there: it says nothing
    float expected = dot(normal, nearPlace) / along;
    return expected > 0.0 && abs(farDistance - expected) > uJump * min(farDistance, expected);
}
void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy);
    ivec2 last = ivec2(uSize) - 1;
    vec4 mine = texelFetch(uNormal, at, 0);
    bool model = mine.a > 0.5;
    vec3 normal = model ? normalize(mine.xyz) : vec3(0.0, 0.0, 1.0);
    float myDistance = texelFetch(uDistance, at, 0).r;
    vec3 sight = sightOf(at);
    float edge = 0.0;
    const ivec2 steps[4] = ivec2[4](ivec2(1, 0), ivec2(-1, 0), ivec2(0, 1), ivec2(0, -1));
    for (int i = 0; i < 4; ++i) {
        ivec2 other = clamp(at + steps[i], ivec2(0), last);
        vec4 theirs = texelFetch(uNormal, other, 0);
        if (model != (theirs.a > 0.5)) {
            edge = 1.0; // the model's outer edge
            continue;
        }
        if (!model)
            continue;
        vec3 theirNormal = normalize(theirs.xyz);
        if (dot(normal, theirNormal) < uCrease) {
            edge = 1.0; // a sharp edge
            continue;
        }
        float theirDistance = texelFetch(uDistance, other, 0).r;
        vec3 theirSight = sightOf(other);
        if (offPlane(normal, sight * myDistance, theirSight, theirDistance)
            || offPlane(theirNormal, theirSight * theirDistance, sight, myDistance))
            edge = 1.0; // one thing in front of another
    }
    outSeed = edge;
}
)";

// Along its row: how many pixels to the nearest seed (255: none within reach).
const char *kAcrossFragmentShader = R"(#version 330 core
uniform sampler2D uSeed;
uniform vec2 uSize;
uniform int uReach;
out float outAcross;
void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy);
    int last = int(uSize.x) - 1;
    int nearest = 255;
    for (int dx = 0; dx <= uReach; ++dx) {
        if (texelFetch(uSeed, ivec2(min(at.x + dx, last), at.y), 0).r > 0.5
            || texelFetch(uSeed, ivec2(max(at.x - dx, 0), at.y), 0).r > 0.5) {
            nearest = dx;
            break;
        }
    }
    outAcross = float(nearest) / 255.0;
}
)";

// Down the columns: the nearest seed anywhere, and the pixel's colour - premultiplied, as every picture
// here: black on the line, white where the model is, nothing elsewhere. With uOnlyLines (round 3E, the
// Lines switch): the line alone, black, and nothing elsewhere - laid over the look's picture after.
const char *kLineFragmentShader = R"(#version 330 core
uniform sampler2D uAcross;
uniform sampler2D uNormal;
uniform vec2 uSize;
uniform int uReach;
uniform float uHalf; // half the line's width, in these pixels
uniform int uOnlyLines;
out vec4 fragColor;
void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy);
    int last = int(uSize.y) - 1;
    float nearest = 1.0e9;
    for (int dy = -uReach; dy <= uReach; ++dy) {
        int y = at.y + dy;
        if (y < 0 || y > last)
            continue;
        float across = floor(texelFetch(uAcross, ivec2(at.x, y), 0).r * 255.0 + 0.5);
        if (across > 254.5)
            continue;
        nearest = min(nearest, across * across + float(dy * dy));
    }
    float line = clamp(uHalf - sqrt(nearest), 0.0, 1.0);
    if (uOnlyLines == 1) {
        fragColor = vec4(0.0, 0.0, 0.0, line);
        return;
    }
    float model = texelFetch(uNormal, at, 0).a > 0.5 ? 1.0 : 0.0;
    fragColor = vec4(vec3(model * (1.0 - line)), max(model, line));
}
)";

// THE SET'S SHADERS (round 4A): the colour and the outline's surface shaders as they are, with `invariant gl_Position`,
// so that the depth every model leaves in the set's first pass is met exactly by its own second pass (GL_LEQUAL) - a
// model is drawn where it is the nearest and nowhere else. And a card: its quad's depth alone, with a 1 where a model
// lies in front of it.
const char *kSetVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
uniform mat4 uPicture;
out vec3 vPosition;
out vec3 vNormal;
out vec2 vUv;
invariant gl_Position;
void main()
{
    vPosition = aPosition;
    vNormal = aNormal;
    vUv = aUv;
    gl_Position = uPicture * vec4(aPosition, 1.0);
}
)";

const char *kSetSurfaceVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
uniform mat4 uPicture;
uniform mat4 uToEye;
out vec3 vEyePosition;
out vec3 vEyeNormal;
out vec2 vUv;
invariant gl_Position;
void main()
{
    vEyePosition = (uToEye * vec4(aPosition, 1.0)).xyz;
    vEyeNormal = mat3(uToEye) * aNormal;
    vUv = aUv;
    gl_Position = uPicture * vec4(aPosition, 1.0);
}
)";

const char *kCardVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPosition;
uniform mat4 uPicture;
void main()
{
    gl_Position = uPicture * vec4(aPosition, 1.0);
}
)";

const char *kCardFragmentShader = R"(#version 330 core
out vec4 fragColor;
void main()
{
    fragColor = vec4(1.0);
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
    // THE OUTLINE LOOK'S (round 3D), made only when an outline is drawn: `lineTimes` times the picture's
    // size each way (2 when the card has the room, else 1).
    int lineTimes = 0;
    GLuint surfaceFbo = 0, surfaceNormal = 0, surfaceDistance = 0, surfaceDepth = 0; // step 1
    GLuint seedFbo = 0, seedTexture = 0;                                             // step 2
    GLuint acrossFbo = 0, acrossTexture = 0;                                         // step 3
    GLuint lineFbo = 0, lineTexture = 0;                                             // step 4
};

// The bytes of the outline's surfaces for each of their pixels: the normals 8 (four 16-bit floats), the
// distances 4, the depth 4, the seeds 1, the row distances 1, the lines 4.
constexpr qint64 kLineBytesAPixel = 22;
// Twice the size each way only while that is no more than this many pixels (16 million: 288 MB).
constexpr qint64 kLineMostPixels = 16ll * 1000 * 1000;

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
          uAmbient = -1, uCutoff = -1, uLook = -1, uClay = -1;
    // The outline look's four programs (round 3D) and the empty corner list its whole-picture steps draw.
    GLuint surfaceProgram = 0, seedProgram = 0, acrossProgram = 0, lineProgram = 0, wholeVao = 0;
    GLint sPicture = -1, sToEye = -1, sBase = -1, sTexture = -1, sHasTexture = -1, sCutoff = -1;
    GLint eNormal = -1, eDistance = -1, eSize = -1, eRayAdd = -1, eRayTimes = -1, eCrease = -1, eJump = -1;
    GLint aSeed = -1, aSize = -1, aReach = -1;
    GLint lAcross = -1, lNormal = -1, lSize = -1, lReach = -1, lHalf = -1, lOnlyLines = -1;
    GLint maxTexture = 0, maxSurface = 0, maxSamples = 0;
    int samplesWanted = 4;
    QHash<quint64, CardModel> models;
    Surfaces surfaces;
    Timing timing;
    // THE SET'S (round 4A): its programs, made at its first drawing, and the cards' surfaces - a one-byte colour and a
    // depth, at the picture's size times the edge's.
    GLuint setProgram = 0, setSurfaceProgram = 0, cardProgram = 0;
    QSize maskSize;
    GLuint maskFbo = 0, maskColour = 0, maskDepth = 0;
    SetTiming setTiming;

    bool makeSetPrograms(QString *log)
    {
        if (cardProgram)
            return true;
        const GLuint colour = link(kSetVertexShader, kFragmentShader, log);
        const GLuint surface = colour ? link(kSetSurfaceVertexShader, kSurfaceFragmentShader, log) : 0;
        const GLuint card = surface ? link(kCardVertexShader, kCardFragmentShader, log) : 0;
        if (!card) {
            for (const GLuint made : {colour, surface})
                if (made)
                    f->glDeleteProgram(made);
            return false;
        }
        setProgram = colour;
        setSurfaceProgram = surface;
        cardProgram = card;
        return true;
    }

    void freeMask()
    {
        if (maskFbo)
            f->glDeleteFramebuffers(1, &maskFbo);
        const GLuint buffers[2] = {maskColour, maskDepth};
        f->glDeleteRenderbuffers(2, buffers);
        maskFbo = maskColour = maskDepth = 0;
        maskSize = QSize();
    }

    bool ensureMask(const QSize &size, QString *error)
    {
        if (maskFbo && maskSize == size)
            return true;
        freeMask();
        f->glGenRenderbuffers(1, &maskColour);
        f->glBindRenderbuffer(GL_RENDERBUFFER, maskColour);
        f->glRenderbufferStorage(GL_RENDERBUFFER, GL_R8, size.width(), size.height());
        f->glGenRenderbuffers(1, &maskDepth);
        f->glBindRenderbuffer(GL_RENDERBUFFER, maskDepth);
        f->glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, size.width(), size.height());
        f->glBindRenderbuffer(GL_RENDERBUFFER, 0);
        f->glGenFramebuffers(1, &maskFbo);
        f->glBindFramebuffer(GL_FRAMEBUFFER, maskFbo);
        f->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, maskColour);
        f->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, maskDepth);
        const bool ok = f->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        f->glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!ok) {
            freeMask();
            if (error)
                *error = QStringLiteral("The graphics card could not make the depth picture's surface of %1 x %2 pixels")
                             .arg(size.width())
                             .arg(size.height());
            return false;
        }
        maskSize = size;
        return true;
    }

    // A model's copy on the card: the one kept by its id, or made now into `once` (a model with no id).
    CardModel *cardOf(const Model &model, CardModel *once)
    {
        if (model.id == 0) {
            *once = upload(model);
            return once;
        }
        auto kept = models.find(model.id);
        if (kept == models.end())
            kept = models.insert(model.id, upload(model));
        return &kept.value();
    }

    // Every part of `model` through `program`: its material's colour, cut-out and picture set per part (the uniforms
    // of the colour program, or the surface program's), as drawOnce draws them.
    void drawParts(const Model &model, const CardModel &card, GLuint prog, bool surface)
    {
        const GLint base = f->glGetUniformLocation(prog, "uBase");
        const GLint cutoff = f->glGetUniformLocation(prog, "uCutoff");
        const GLint hasTexture = f->glGetUniformLocation(prog, "uHasTexture");
        const GLint bothSides = surface ? -1 : f->glGetUniformLocation(prog, "uBothSides");
        f->glActiveTexture(GL_TEXTURE0);
        f->glBindVertexArray(card.vao);
        for (const Part &part : model.parts) {
            const Material material = model.materials.value(part.material);
            if (material.doubleSided)
                f->glDisable(GL_CULL_FACE);
            else
                f->glEnable(GL_CULL_FACE);
            if (bothSides >= 0)
                f->glUniform1i(bothSides, material.doubleSided ? 1 : 0);
            f->glUniform4f(base, material.base.x(), material.base.y(), material.base.z(), material.base.w());
            f->glUniform1f(cutoff, material.cutOut ? material.cutoff : -1.0f);
            const bool pictured = material.texture >= 0 && material.texture < card.textures.size();
            f->glUniform1i(hasTexture, pictured ? 1 : 0);
            if (pictured) {
                f->glBindTexture(GL_TEXTURE_2D, card.textures.at(material.texture));
                f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapOf(material.wrapU));
                f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapOf(material.wrapV));
            }
            f->glDrawElements(GL_TRIANGLES, GLsizei(part.count), GL_UNSIGNED_INT,
                              reinterpret_cast<const void *>(quintptr(part.first) * sizeof(quint32)));
        }
        f->glBindVertexArray(0);
        f->glBindTexture(GL_TEXTURE_2D, 0);
    }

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

    // A program of the two shaders; 0 with `*log` when the driver refuses one.
    GLuint link(const char *vertex, const char *fragment, QString *log)
    {
        const GLuint vs = compile(GL_VERTEX_SHADER, vertex, log);
        const GLuint fs = vs ? compile(GL_FRAGMENT_SHADER, fragment, log) : 0;
        if (!vs || !fs) {
            if (vs)
                f->glDeleteShader(vs);
            return 0;
        }
        GLuint made = f->glCreateProgram();
        f->glAttachShader(made, vs);
        f->glAttachShader(made, fs);
        f->glLinkProgram(made);
        f->glDeleteShader(vs);
        f->glDeleteShader(fs);
        GLint status = 0;
        f->glGetProgramiv(made, GL_LINK_STATUS, &status);
        if (!status) {
            char text[2048] = {0};
            f->glGetProgramInfoLog(made, sizeof(text) - 1, nullptr, text);
            *log = QString::fromLatin1(text);
            f->glDeleteProgram(made);
            return 0;
        }
        return made;
    }

    // The outline look's programs, made the first time an outline is drawn.
    bool makeLinePrograms(QString *log)
    {
        if (lineProgram)
            return true;
        const GLuint surface = link(kSurfaceVertexShader, kSurfaceFragmentShader, log);
        const GLuint seed = surface ? link(kWholeVertexShader, kSeedFragmentShader, log) : 0;
        const GLuint across = seed ? link(kWholeVertexShader, kAcrossFragmentShader, log) : 0;
        const GLuint line = across ? link(kWholeVertexShader, kLineFragmentShader, log) : 0;
        if (!line) {
            for (const GLuint made : {surface, seed, across})
                if (made)
                    f->glDeleteProgram(made);
            return false;
        }
        surfaceProgram = surface;
        seedProgram = seed;
        acrossProgram = across;
        lineProgram = line;
        sPicture = f->glGetUniformLocation(surface, "uPicture");
        sToEye = f->glGetUniformLocation(surface, "uToEye");
        sBase = f->glGetUniformLocation(surface, "uBase");
        sTexture = f->glGetUniformLocation(surface, "uTexture");
        sHasTexture = f->glGetUniformLocation(surface, "uHasTexture");
        sCutoff = f->glGetUniformLocation(surface, "uCutoff");
        eNormal = f->glGetUniformLocation(seed, "uNormal");
        eDistance = f->glGetUniformLocation(seed, "uDistance");
        eSize = f->glGetUniformLocation(seed, "uSize");
        eRayAdd = f->glGetUniformLocation(seed, "uRayAdd");
        eRayTimes = f->glGetUniformLocation(seed, "uRayTimes");
        eCrease = f->glGetUniformLocation(seed, "uCrease");
        eJump = f->glGetUniformLocation(seed, "uJump");
        aSeed = f->glGetUniformLocation(across, "uSeed");
        aSize = f->glGetUniformLocation(across, "uSize");
        aReach = f->glGetUniformLocation(across, "uReach");
        lAcross = f->glGetUniformLocation(line, "uAcross");
        lNormal = f->glGetUniformLocation(line, "uNormal");
        lSize = f->glGetUniformLocation(line, "uSize");
        lReach = f->glGetUniformLocation(line, "uReach");
        lHalf = f->glGetUniformLocation(line, "uHalf");
        lOnlyLines = f->glGetUniformLocation(line, "uOnlyLines");
        f->glGenVertexArrays(1, &wholeVao);
        return true;
    }

    bool makeProgram(QString *log)
    {
        program = link(kVertexShader, kFragmentShader, log);
        if (!program)
            return false;
        uLook = f->glGetUniformLocation(program, "uLook");
        uClay = f->glGetUniformLocation(program, "uClay");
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

    void freeLineSurfaces()
    {
        const GLuint fbos[4] = {surfaces.surfaceFbo, surfaces.seedFbo, surfaces.acrossFbo, surfaces.lineFbo};
        f->glDeleteFramebuffers(4, fbos); // (a name of 0 is passed over)
        const GLuint textures[5] = {surfaces.surfaceNormal, surfaces.surfaceDistance, surfaces.seedTexture,
                                    surfaces.acrossTexture, surfaces.lineTexture};
        f->glDeleteTextures(5, textures);
        if (surfaces.surfaceDepth)
            f->glDeleteRenderbuffers(1, &surfaces.surfaceDepth);
        surfaces.lineTimes = 0;
        surfaces.surfaceFbo = surfaces.seedFbo = surfaces.acrossFbo = surfaces.lineFbo = 0;
        surfaces.surfaceNormal = surfaces.surfaceDistance = surfaces.seedTexture = surfaces.acrossTexture = 0;
        surfaces.lineTexture = surfaces.surfaceDepth = 0;
    }

    void freeSurfaces()
    {
        freeLineSurfaces();
        if (surfaces.smoothFbo)
            f->glDeleteFramebuffers(1, &surfaces.smoothFbo);
        if (surfaces.plainFbo)
            f->glDeleteFramebuffers(1, &surfaces.plainFbo);
        const GLuint buffers[3] = {surfaces.smoothColour, surfaces.smoothDepth, surfaces.plainColour};
        f->glDeleteRenderbuffers(3, buffers);
        surfaces = Surfaces();
    }

    // How many times the picture's size the outline is worked at: 2 when this card takes it, else 1.
    int lineTimesFor(const QSize &size) const
    {
        const bool room = size.width() * 2 <= maxSurface && size.height() * 2 <= maxSurface
            && qint64(size.width()) * size.height() * 4 <= kLineMostPixels;
        return room ? 2 : 1;
    }

    // The outline look's surfaces for a picture of `size` (the plain surfaces are there already).
    bool ensureLineSurfaces(const QSize &size, QString *error)
    {
        const int times = lineTimesFor(size);
        if (surfaces.lineFbo && surfaces.lineTimes == times)
            return true; // (freed with the others whenever the size changes)
        freeLineSurfaces();
        const GLsizei w = size.width() * times, h = size.height() * times;
        auto texture = [&](GLint kind, GLenum form, GLenum type) {
            GLuint made = 0;
            f->glGenTextures(1, &made);
            f->glBindTexture(GL_TEXTURE_2D, made);
            f->glTexImage2D(GL_TEXTURE_2D, 0, kind, w, h, 0, form, type, nullptr);
            f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            return made;
        };
        auto surface = [&](GLuint colour) {
            GLuint made = 0;
            f->glGenFramebuffers(1, &made);
            f->glBindFramebuffer(GL_FRAMEBUFFER, made);
            f->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colour, 0);
            return made;
        };
        surfaces.surfaceNormal = texture(GL_RGBA16F, GL_RGBA, GL_FLOAT);
        surfaces.surfaceDistance = texture(GL_R32F, GL_RED, GL_FLOAT);
        surfaces.seedTexture = texture(GL_R8, GL_RED, GL_UNSIGNED_BYTE);
        surfaces.acrossTexture = texture(GL_R8, GL_RED, GL_UNSIGNED_BYTE);
        surfaces.lineTexture = texture(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
        f->glBindTexture(GL_TEXTURE_2D, 0);
        f->glGenRenderbuffers(1, &surfaces.surfaceDepth);
        f->glBindRenderbuffer(GL_RENDERBUFFER, surfaces.surfaceDepth);
        f->glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        f->glBindRenderbuffer(GL_RENDERBUFFER, 0);
        surfaces.surfaceFbo = surface(surfaces.surfaceNormal);
        f->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, surfaces.surfaceDistance, 0);
        f->glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, surfaces.surfaceDepth);
        bool ok = f->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        surfaces.seedFbo = surface(surfaces.seedTexture);
        ok = ok && f->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        surfaces.acrossFbo = surface(surfaces.acrossTexture);
        ok = ok && f->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        surfaces.lineFbo = surface(surfaces.lineTexture);
        ok = ok && f->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        f->glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (!ok) {
            freeLineSurfaces();
            if (error)
                *error = QStringLiteral("The graphics card could not make the outline's drawing surfaces of %1 x %2 "
                                        "pixels")
                             .arg(w)
                             .arg(h);
            return false;
        }
        surfaces.lineTimes = times;
        return true;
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
            d->freeMask();
            for (const GLuint made : {d->program, d->surfaceProgram, d->seedProgram, d->acrossProgram, d->lineProgram,
                                      d->setProgram, d->setSurfaceProgram, d->cardProgram})
                if (made)
                    d->f->glDeleteProgram(made);
            if (d->wholeVao)
                d->f->glDeleteVertexArrays(1, &d->wholeVao);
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
    if (!d->ok || (!d->surfaces.smoothFbo && !d->maskFbo))
        return;
    Private::Current current(d.get());
    if (current.ok) {
        d->freeSurfaces();
        d->freeMask(); // the set's (round 4A)
    }
}

qint64 ModelRenderer::cardBytes(quint64 modelId) const
{
    return d->models.value(modelId).bytes;
}

qint64 ModelRenderer::surfaceBytes() const
{
    // (No surfaces: nothing. Until round 3D this said 12 bytes then - a size nobody has set is -1 x -1,
    // which multiplies to one pixel: the (m3s) check's first run, 2026-12-01.)
    if (!d->surfaces.smoothFbo || d->surfaces.size.isEmpty())
        return 0;
    const qint64 pixels = qint64(d->surfaces.size.width()) * d->surfaces.size.height();
    // colour and depth, each `samples` to a pixel, plus the plain colour the picture is read from
    // (and, after an outline was drawn at this size, its own surfaces - round 3D)
    const qint64 lines = pixels * d->surfaces.lineTimes * d->surfaces.lineTimes * kLineBytesAPixel;
    return pixels <= 0 ? 0 : pixels * 4 * (2 * qMax(1, d->surfaces.samples) + 1) + lines;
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
    if (!view.lines || view.look == Look::Outline)
        return drawOnce(model, view, frame, part, size, false, error);
    // THE LINES OVER THE LOOK (round 3E): the look drawn as it is, then the Outline's lines alone - the same
    // view, the same rectangle, the same size - laid over it. Both pictures are premultiplied; the lines
    // are black, see-through where there is none.
    View look = view;
    look.lines = false;
    QImage picture = drawOnce(model, look, frame, part, size, false, error);
    if (picture.isNull())
        return picture;
    const Timing first = d->timing;
    View ink = view;
    ink.look = Look::Outline;
    ink.lines = false;
    const QImage lines = drawOnce(model, ink, frame, part, size, true, error);
    if (lines.isNull())
        return lines;
    {
        QPainter painter(&picture);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        painter.drawImage(0, 0, lines);
    }
    d->timing.uploadMs += first.uploadMs;
    d->timing.drawMs += first.drawMs;
    d->timing.readMs += first.readMs;
    return picture;
}

QImage ModelRenderer::drawOnce(const Model &model, const View &view, const QSize &frame, const QRectF &part,
                               const QSize &size, bool onlyLines, QString *error)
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
    const bool outline = view.look == Look::Outline;
    if (outline) {
        QString log;
        if (!d->makeLinePrograms(&log))
            return fail(QStringLiteral("The graphics driver refused SankoTV's outline drawing program: %1").arg(log));
        if (!d->ensureLineSurfaces(size, error))
            return QImage();
    }

    clock.start();
    const int times = outline ? d->surfaces.lineTimes : 1;
    const QSize drawn = size * times;
    f->glBindFramebuffer(GL_FRAMEBUFFER, outline ? d->surfaces.surfaceFbo : d->surfaces.smoothFbo);
    if (outline) {
        const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
        f->glDrawBuffers(2, both);
    }
    f->glViewport(0, 0, drawn.width(), drawn.height());
    f->glDisable(GL_BLEND);
    f->glDisable(GL_SCISSOR_TEST);
    f->glEnable(GL_DEPTH_TEST);
    f->glDepthFunc(GL_LESS);
    f->glDepthMask(GL_TRUE);
    f->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (outline)
        f->glDisable(GL_MULTISAMPLE);
    else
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
    const QMatrix4x4 lensToPicture = flip * partMatrix(frame, part) * lensMatrix(model, view, frame);
    const QMatrix4x4 picture = lensToPicture * eye;
    const QVector3D eyeAt = eye.inverted().map(QVector3D(0.0f, 0.0f, 0.0f));
    const QVector3D sun = view.sun.normalized();
    if (outline) {
        f->glUseProgram(d->surfaceProgram);
        f->glUniformMatrix4fv(d->sPicture, 1, GL_FALSE, picture.constData());
        f->glUniformMatrix4fv(d->sToEye, 1, GL_FALSE, eye.constData());
        f->glUniform1i(d->sTexture, 0);
    } else {
        f->glUseProgram(d->program);
        f->glUniformMatrix4fv(d->uPicture, 1, GL_FALSE, picture.constData());
        f->glUniform3f(d->uEye, eyeAt.x(), eyeAt.y(), eyeAt.z());
        f->glUniform3f(d->uSun, sun.x(), sun.y(), sun.z());
        f->glUniform1f(d->uAmbient, qBound(0.0f, view.ambient, 1.0f));
        f->glUniform1i(d->uTexture, 0);
        f->glUniform1i(d->uLook, view.look == Look::Clay ? 1 : view.look == Look::Flat ? 2 : 0);
        f->glUniform1f(d->uClay, kClayGrey);
    }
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
        if (!outline)
            f->glUniform1i(d->uBothSides, material.doubleSided ? 1 : 0);
        f->glUniform4f(outline ? d->sBase : d->uBase, material.base.x(), material.base.y(), material.base.z(),
                       material.base.w());
        f->glUniform1f(outline ? d->sCutoff : d->uCutoff, material.cutOut ? material.cutoff : -1.0f);
        const bool pictured = material.texture >= 0 && material.texture < card->textures.size();
        f->glUniform1i(outline ? d->sHasTexture : d->uHasTexture, pictured ? 1 : 0);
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
    if (outline) {
        // THE LINES (see the shaders): seeds, the distance along each row, then down the columns with
        // the colour - each step one triangle over the whole picture, reading the step before.
        const GLenum one[1] = {GL_COLOR_ATTACHMENT0};
        const float w = float(drawn.width()), h = float(drawn.height());
        const float half = qBound(kLineLeast, view.lineWidth, kLineMost) * 0.5f * float(times);
        const int reach = qMin(120, int(std::ceil(half)) + 1);
        f->glDisable(GL_DEPTH_TEST);
        f->glDisable(GL_CULL_FACE);
        f->glBindVertexArray(d->wholeVao);
        // 2 the seeds
        f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.seedFbo);
        f->glDrawBuffers(1, one);
        f->glUseProgram(d->seedProgram);
        f->glActiveTexture(GL_TEXTURE1);
        f->glBindTexture(GL_TEXTURE_2D, d->surfaces.surfaceDistance);
        f->glActiveTexture(GL_TEXTURE0);
        f->glBindTexture(GL_TEXTURE_2D, d->surfaces.surfaceNormal);
        f->glUniform1i(d->eNormal, 0);
        f->glUniform1i(d->eDistance, 1);
        f->glUniform2f(d->eSize, w, h);
        // A pixel's place in the picture to its line of sight in the eye's space: with x = the place across
        // (-1 .. 1), x * depth = m00 * X + m02 * Z and depth = -Z, so X = depth * (x + m02) / m00; y the same.
        f->glUniform2f(d->eRayAdd, lensToPicture(0, 2), lensToPicture(1, 2));
        f->glUniform2f(d->eRayTimes, 1.0f / lensToPicture(0, 0), 1.0f / lensToPicture(1, 1));
        f->glUniform1f(d->eCrease, std::cos(qDegreesToRadians(kCreaseDegrees)));
        f->glUniform1f(d->eJump, kDepthJump);
        f->glDrawArrays(GL_TRIANGLES, 0, 3);
        // 3 along the rows
        f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.acrossFbo);
        f->glDrawBuffers(1, one);
        f->glUseProgram(d->acrossProgram);
        f->glBindTexture(GL_TEXTURE_2D, d->surfaces.seedTexture);
        f->glUniform1i(d->aSeed, 0);
        f->glUniform2f(d->aSize, w, h);
        f->glUniform1i(d->aReach, reach);
        f->glDrawArrays(GL_TRIANGLES, 0, 3);
        // 4 down the columns, and the colour
        f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.lineFbo);
        f->glDrawBuffers(1, one);
        f->glUseProgram(d->lineProgram);
        f->glBindTexture(GL_TEXTURE_2D, d->surfaces.acrossTexture);
        f->glActiveTexture(GL_TEXTURE1);
        f->glBindTexture(GL_TEXTURE_2D, d->surfaces.surfaceNormal);
        f->glUniform1i(d->lAcross, 0);
        f->glUniform1i(d->lNormal, 1);
        f->glUniform2f(d->lSize, w, h);
        f->glUniform1i(d->lReach, reach);
        f->glUniform1f(d->lHalf, half);
        f->glUniform1i(d->lOnlyLines, onlyLines ? 1 : 0);
        f->glDrawArrays(GL_TRIANGLES, 0, 3);
        f->glBindTexture(GL_TEXTURE_2D, 0);
        f->glActiveTexture(GL_TEXTURE0);
        f->glBindTexture(GL_TEXTURE_2D, 0);
        f->glBindVertexArray(0);
    }
    f->glUseProgram(0);
    // The samples of each pixel averaged into the plain surface (an edge pixel: part model, part nothing -
    // colour and alpha together, which is the premultiplied form the picture is kept in). An outline
    // worked at twice the size is averaged down the same way: four pixels into one.
    f->glBindFramebuffer(GL_READ_FRAMEBUFFER, outline ? d->surfaces.lineFbo : d->surfaces.smoothFbo);
    f->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, d->surfaces.plainFbo);
    f->glBlitFramebuffer(0, 0, drawn.width(), drawn.height(), 0, 0, size.width(), size.height(), GL_COLOR_BUFFER_BIT,
                         times > 1 ? GL_LINEAR : GL_NEAREST);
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

// --- THE SET (round 4A) ------------------------------------------------------------------------------------------

ModelRenderer::SetTiming ModelRenderer::lastSetTiming() const
{
    return d->setTiming;
}

qint64 ModelRenderer::setSurfaceBytes() const
{
    // the one-byte colour and the 4-byte depth of the cards' surface
    return d->maskFbo ? qint64(d->maskSize.width()) * d->maskSize.height() * 5 : 0;
}

SetPictures ModelRenderer::drawSet(const QVector<SetModel> &models, const SetView &view, const QVector<SetCard> &cards,
                                   int edgeTimes, bool wantDistance, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return SetPictures();
    };
    QString why;
    if (!ready(&why))
        return fail(why);
    const QSize size = view.size;
    if (size.width() < 1 || size.height() < 1)
        return fail(QStringLiteral("A picture needs a size"));
    const int times = edgeTimes >= 2 ? 2 : 1;
    const QSize maskSize = size * times;
    if (maskSize.width() > d->maxSurface || maskSize.height() > d->maxSurface)
        return fail(QStringLiteral("%1 x %2 pixels is larger than this graphics card draws (%3)")
                        .arg(maskSize.width())
                        .arg(maskSize.height())
                        .arg(d->maxSurface));
    Private::Current current(d.get());
    if (!current.ok)
        return fail(QStringLiteral("The graphics driver did not let SankoTV draw"));
    QString log;
    if (!d->makeSetPrograms(&log))
        return fail(QStringLiteral("The graphics driver refused SankoTV's set drawing program: %1").arg(log));
    QOpenGLExtraFunctions *f = d->f;
    d->setTiming = SetTiming();
    QElapsedTimer clock, readClock;
    double readMs = 0.0;

    SetPictures out;
    out.pictures.resize(models.size());
    out.hidden.resize(cards.size());

    // The models' copies on the card, and how near and far the set lies in front of the eye: the planes hug it, so
    // the depth has its steps where the models are; a model wholly behind the eye is not drawn.
    QVector<CardModel> onces(models.size());
    QVector<CardModel *> copies(models.size(), nullptr);
    QVector<QMatrix4x4> toEyes(models.size());
    float nearest = std::numeric_limits<float>::max(), farthest = 0.0f;
    for (int i = 0; i < models.size(); ++i) {
        const SetModel &m = models.at(i);
        if (!m.model || m.model->indices.isEmpty() || m.model->vertices.isEmpty())
            continue;
        toEyes[i] = view.toEye * m.place;
        const QVector3D c = toEyes[i].map(m.model->centre());
        const float stretch = qMax(toEyes[i].mapVector(QVector3D(1, 0, 0)).length(),
                                   qMax(toEyes[i].mapVector(QVector3D(0, 1, 0)).length(),
                                        toEyes[i].mapVector(QVector3D(0, 0, 1)).length()));
        const float r = m.model->radius() * stretch * 1.05f + 1e-4f;
        if (-c.z() + r <= 0.0f)
            continue; // wholly behind the eye
        copies[i] = d->cardOf(*m.model, &onces[i]);
        nearest = qMin(nearest, -c.z() - r);
        farthest = qMax(farthest, -c.z() + r);
    }
    struct FreeOnces
    {
        Private *d;
        QVector<CardModel> *onces;
        ~FreeOnces()
        {
            for (CardModel &m : *onces)
                if (m.vao)
                    d->freeModel(m);
        }
    } freeOnces{d.get(), &onces};
    const float nearPlane = qMax(kSetNear, nearest);
    const float farPlane = qMax(farthest, nearPlane * 1.5f);
    // THE LENS AS A PINHOLE, drawn upside down as drawOnce draws (the rows come back top first): x on the picture is
    // centre.x + focal x / -z, y (down) centre.y - focal y / -z.
    const float W = float(size.width()), H = float(size.height()), fo = float(view.focal);
    const QMatrix4x4 lens(2.0f * fo / W, 0.0f, -(2.0f * float(view.centre.x()) / W - 1.0f), 0.0f, //
                          0.0f, -2.0f * fo / H, 1.0f - 2.0f * float(view.centre.y()) / H, 0.0f, //
                          0.0f, 0.0f, -(farPlane + nearPlane) / (farPlane - nearPlane),
                          -2.0f * farPlane * nearPlane / (farPlane - nearPlane), //
                          0.0f, 0.0f, -1.0f, 0.0f);

    const GLint cPicture = f->glGetUniformLocation(d->setProgram, "uPicture");
    const GLint cEye = f->glGetUniformLocation(d->setProgram, "uEye");
    const GLint cSun = f->glGetUniformLocation(d->setProgram, "uSun");
    const GLint cAmbient = f->glGetUniformLocation(d->setProgram, "uAmbient");
    const GLint cTexture = f->glGetUniformLocation(d->setProgram, "uTexture");
    const GLint cLook = f->glGetUniformLocation(d->setProgram, "uLook");
    const GLint cClay = f->glGetUniformLocation(d->setProgram, "uClay");
    auto colourUniforms = [&](int i) {
        const SetModel &m = models.at(i);
        f->glUniformMatrix4fv(cPicture, 1, GL_FALSE, (lens * toEyes[i]).constData());
        const QVector3D eyeAt = toEyes[i].inverted().map(QVector3D(0.0f, 0.0f, 0.0f));
        f->glUniform3f(cEye, eyeAt.x(), eyeAt.y(), eyeAt.z());
        const QVector3D sun = m.view.sun.normalized();
        f->glUniform3f(cSun, sun.x(), sun.y(), sun.z());
        f->glUniform1f(cAmbient, qBound(0.0f, m.view.ambient, 1.0f));
        f->glUniform1i(cTexture, 0);
        f->glUniform1i(cLook, m.view.look == Look::Clay ? 1 : m.view.look == Look::Flat ? 2 : 0);
        f->glUniform1f(cClay, kClayGrey);
    };
    auto readPicture = [&](GLuint from, const QSize &drawn, bool smoothDown) {
        f->glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
        f->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, d->surfaces.plainFbo);
        f->glBlitFramebuffer(0, 0, drawn.width(), drawn.height(), 0, 0, size.width(), size.height(),
                             GL_COLOR_BUFFER_BIT, smoothDown ? GL_LINEAR : GL_NEAREST);
        readClock.start();
        QImage image(size, QImage::Format_RGBA8888_Premultiplied);
        f->glBindFramebuffer(GL_READ_FRAMEBUFFER, d->surfaces.plainFbo);
        f->glReadBuffer(GL_COLOR_ATTACHMENT0);
        f->glPixelStorei(GL_PACK_ALIGNMENT, 4);
        f->glReadPixels(0, 0, size.width(), size.height(), GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
        readMs += readClock.nsecsElapsed() / 1e6;
        return image;
    };

    clock.start();
    bool anyModel = false;
    for (CardModel *c : std::as_const(copies))
        anyModel = anyModel || c;
    if (anyModel) {
        if (!d->ensureSurfaces(size, error))
            return SetPictures();
        // 1 THE SET'S DEPTH: every model, no colour.
        f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.smoothFbo);
        f->glViewport(0, 0, size.width(), size.height());
        f->glDisable(GL_BLEND);
        f->glDisable(GL_SCISSOR_TEST);
        f->glEnable(GL_MULTISAMPLE);
        f->glFrontFace(GL_CW);
        f->glCullFace(GL_BACK);
        f->glEnable(GL_DEPTH_TEST);
        f->glDepthFunc(GL_LESS);
        f->glDepthMask(GL_TRUE);
        f->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        f->glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        f->glClearDepthf(1.0f);
        f->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        f->glUseProgram(d->setProgram);
        f->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        for (int i = 0; i < models.size(); ++i)
            if (copies[i]) {
                colourUniforms(i);
                d->drawParts(*models.at(i).model, *copies[i], d->setProgram, false);
            }
        // 2 EACH MODEL WHERE IT IS THE NEAREST (its own depth meets the set's exactly: invariant gl_Position).
        f->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        f->glDepthMask(GL_FALSE);
        f->glDepthFunc(GL_LEQUAL);
        for (int i = 0; i < models.size(); ++i) {
            if (!copies[i] || models.at(i).view.look == Look::Outline)
                continue;
            f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.smoothFbo);
            f->glUseProgram(d->setProgram);
            f->glClear(GL_COLOR_BUFFER_BIT);
            colourUniforms(i);
            d->drawParts(*models.at(i).model, *copies[i], d->setProgram, false);
            out.pictures[i] = readPicture(d->surfaces.smoothFbo, size, false);
        }
        // 3 THE OUTLINE'S MODELS AND LINES (round 3D's four steps, each model's surface where it is the nearest).
        bool lineDepthDone = false;
        for (int i = 0; i < models.size(); ++i) {
            const View &v = models.at(i).view;
            const bool outline = v.look == Look::Outline;
            if (!copies[i] || !(outline || v.lines))
                continue;
            if (!d->makeLinePrograms(&log))
                return fail(QStringLiteral("The graphics driver refused SankoTV's outline drawing program: %1").arg(log));
            if (!d->ensureLineSurfaces(size, error))
                return SetPictures();
            const int lt = d->surfaces.lineTimes;
            const QSize drawn = size * lt;
            const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
            const GLenum one[1] = {GL_COLOR_ATTACHMENT0};
            f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.surfaceFbo);
            f->glDrawBuffers(2, both);
            f->glViewport(0, 0, drawn.width(), drawn.height());
            f->glDisable(GL_MULTISAMPLE);
            f->glEnable(GL_DEPTH_TEST);
            f->glUseProgram(d->setSurfaceProgram);
            const GLint sPic = f->glGetUniformLocation(d->setSurfaceProgram, "uPicture");
            const GLint sEye = f->glGetUniformLocation(d->setSurfaceProgram, "uToEye");
            f->glUniform1i(f->glGetUniformLocation(d->setSurfaceProgram, "uTexture"), 0);
            if (!lineDepthDone) {
                // the set's depth at the outline's size, once
                f->glDepthMask(GL_TRUE);
                f->glDepthFunc(GL_LESS);
                f->glClearDepthf(1.0f);
                f->glClear(GL_DEPTH_BUFFER_BIT);
                f->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                for (int j = 0; j < models.size(); ++j)
                    if (copies[j]) {
                        f->glUniformMatrix4fv(sPic, 1, GL_FALSE, (lens * toEyes[j]).constData());
                        f->glUniformMatrix4fv(sEye, 1, GL_FALSE, toEyes[j].constData());
                        d->drawParts(*models.at(j).model, *copies[j], d->setSurfaceProgram, true);
                    }
                lineDepthDone = true;
            }
            f->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            f->glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
            f->glClear(GL_COLOR_BUFFER_BIT);
            f->glDepthMask(GL_FALSE);
            f->glDepthFunc(GL_LEQUAL);
            f->glUniformMatrix4fv(sPic, 1, GL_FALSE, (lens * toEyes[i]).constData());
            f->glUniformMatrix4fv(sEye, 1, GL_FALSE, toEyes[i].constData());
            d->drawParts(*models.at(i).model, *copies[i], d->setSurfaceProgram, true);
            // the seeds, along the rows, down the columns (drawOnce's steps 2 to 4)
            const float w = float(drawn.width()), h = float(drawn.height());
            const float half = qBound(kLineLeast, v.lineWidth, kLineMost) * 0.5f * float(lt);
            const int reach = qMin(120, int(std::ceil(half)) + 1);
            f->glDisable(GL_DEPTH_TEST);
            f->glDisable(GL_CULL_FACE);
            f->glBindVertexArray(d->wholeVao);
            f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.seedFbo);
            f->glDrawBuffers(1, one);
            f->glUseProgram(d->seedProgram);
            f->glActiveTexture(GL_TEXTURE1);
            f->glBindTexture(GL_TEXTURE_2D, d->surfaces.surfaceDistance);
            f->glActiveTexture(GL_TEXTURE0);
            f->glBindTexture(GL_TEXTURE_2D, d->surfaces.surfaceNormal);
            f->glUniform1i(d->eNormal, 0);
            f->glUniform1i(d->eDistance, 1);
            f->glUniform2f(d->eSize, w, h);
            f->glUniform2f(d->eRayAdd, lens(0, 2), lens(1, 2));
            f->glUniform2f(d->eRayTimes, 1.0f / lens(0, 0), 1.0f / lens(1, 1));
            f->glUniform1f(d->eCrease, std::cos(qDegreesToRadians(kCreaseDegrees)));
            f->glUniform1f(d->eJump, kDepthJump);
            f->glDrawArrays(GL_TRIANGLES, 0, 3);
            f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.acrossFbo);
            f->glDrawBuffers(1, one);
            f->glUseProgram(d->acrossProgram);
            f->glBindTexture(GL_TEXTURE_2D, d->surfaces.seedTexture);
            f->glUniform1i(d->aSeed, 0);
            f->glUniform2f(d->aSize, w, h);
            f->glUniform1i(d->aReach, reach);
            f->glDrawArrays(GL_TRIANGLES, 0, 3);
            f->glBindFramebuffer(GL_FRAMEBUFFER, d->surfaces.lineFbo);
            f->glDrawBuffers(1, one);
            f->glUseProgram(d->lineProgram);
            f->glBindTexture(GL_TEXTURE_2D, d->surfaces.acrossTexture);
            f->glActiveTexture(GL_TEXTURE1);
            f->glBindTexture(GL_TEXTURE_2D, d->surfaces.surfaceNormal);
            f->glUniform1i(d->lAcross, 0);
            f->glUniform1i(d->lNormal, 1);
            f->glUniform2f(d->lSize, w, h);
            f->glUniform1i(d->lReach, reach);
            f->glUniform1f(d->lHalf, half);
            f->glUniform1i(d->lOnlyLines, outline ? 0 : 1);
            f->glDrawArrays(GL_TRIANGLES, 0, 3);
            f->glBindTexture(GL_TEXTURE_2D, 0);
            f->glActiveTexture(GL_TEXTURE0);
            f->glBindTexture(GL_TEXTURE_2D, 0);
            f->glBindVertexArray(0);
            f->glEnable(GL_DEPTH_TEST);
            const QImage lines = readPicture(d->surfaces.lineFbo, drawn, lt > 1);
            if (outline) {
                out.pictures[i] = lines;
            } else if (!out.pictures[i].isNull()) { // THE LINES OVER THE LOOK (round 3E)
                QPainter painter(&out.pictures[i]);
                painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
                painter.drawImage(0, 0, lines);
            }
        }
    }
    for (int i = 0; i < models.size(); ++i)
        if (out.pictures[i].isNull()) {
            out.pictures[i] = QImage(size, QImage::Format_RGBA8888_Premultiplied);
            out.pictures[i].fill(Qt::transparent);
        }
    d->setTiming.modelsMs = clock.nsecsElapsed() / 1e6;

    // 4 THE DEPTH PICTURE AND THE CARDS' MASKS: the models' depth at the edge's size, then each card's quad - pulled
    // a hair towards the eye, never cut by the near or far plane (its depth clamped) - marks where a model lies in
    // front of it.
    clock.start();
    if (!cards.isEmpty() || wantDistance) {
        if (!d->ensureMask(maskSize, error))
            return SetPictures();
        f->glBindFramebuffer(GL_FRAMEBUFFER, d->maskFbo);
        f->glViewport(0, 0, maskSize.width(), maskSize.height());
        f->glDisable(GL_BLEND);
        f->glDisable(GL_SCISSOR_TEST);
        f->glDisable(GL_MULTISAMPLE);
        f->glFrontFace(GL_CW);
        f->glCullFace(GL_BACK);
        f->glEnable(GL_DEPTH_TEST);
        f->glDepthFunc(GL_LESS);
        f->glDepthMask(GL_TRUE);
        f->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        f->glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        f->glClearDepthf(1.0f);
        f->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        f->glUseProgram(d->setProgram);
        f->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        for (int i = 0; i < models.size(); ++i)
            if (copies[i]) {
                colourUniforms(i);
                d->drawParts(*models.at(i).model, *copies[i], d->setProgram, false);
            }
        f->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        if (wantDistance) {
            readClock.start();
            QVector<float> depth(qsizetype(maskSize.width()) * maskSize.height());
            f->glPixelStorei(GL_PACK_ALIGNMENT, 4);
            f->glReadPixels(0, 0, maskSize.width(), maskSize.height(), GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
            readMs += readClock.nsecsElapsed() / 1e6;
            const float n = nearPlane, fa = farPlane;
            for (float &v : depth)
                v = v >= 1.0f || !anyModel ? std::numeric_limits<float>::infinity()
                                          : 2.0f * n * fa / ((fa + n) - (2.0f * v - 1.0f) * (fa - n));
            out.distance = depth;
            out.distanceSize = maskSize;
        }
        if (!cards.isEmpty()) {
            GLuint vao = 0, vbo = 0;
            f->glGenVertexArrays(1, &vao);
            f->glBindVertexArray(vao);
            f->glGenBuffers(1, &vbo);
            f->glBindBuffer(GL_ARRAY_BUFFER, vbo);
            f->glEnableVertexAttribArray(0);
            f->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
            f->glUseProgram(d->cardProgram);
            f->glUniformMatrix4fv(f->glGetUniformLocation(d->cardProgram, "uPicture"), 1, GL_FALSE,
                                  (lens * view.toEye).constData());
            f->glEnable(GL_DEPTH_CLAMP);
            f->glDisable(GL_CULL_FACE);
            f->glDepthMask(GL_FALSE);
            f->glDepthFunc(GL_GREATER);
            const QVector3D eye = view.toEye.inverted().map(QVector3D(0.0f, 0.0f, 0.0f));
            for (int c = 0; c < cards.size(); ++c) {
                f->glClear(GL_COLOR_BUFFER_BIT);
                float corners[12];
                for (int k = 0; k < 4; ++k) {
                    const QVector3D p = eye + (cards.at(c).corners[k] - eye) * (1.0f - kCardHair);
                    corners[k * 3] = p.x();
                    corners[k * 3 + 1] = p.y();
                    corners[k * 3 + 2] = p.z();
                }
                f->glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STREAM_DRAW);
                f->glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                readClock.start();
                QImage mask(maskSize, QImage::Format_Grayscale8);
                f->glReadBuffer(GL_COLOR_ATTACHMENT0);
                f->glPixelStorei(GL_PACK_ALIGNMENT, 4);
                f->glReadPixels(0, 0, maskSize.width(), maskSize.height(), GL_RED, GL_UNSIGNED_BYTE, mask.bits());
                readMs += readClock.nsecsElapsed() / 1e6;
                if (times == 1) {
                    out.hidden[c] = mask;
                } else {
                    // the smooth edge: four samples a pixel, averaged
                    QImage cover(size, QImage::Format_Grayscale8);
                    for (int y = 0; y < size.height(); ++y) {
                        const uchar *r0 = mask.constScanLine(2 * y), *r1 = mask.constScanLine(2 * y + 1);
                        uchar *o = cover.scanLine(y);
                        for (int x = 0; x < size.width(); ++x)
                            o[x] = uchar((r0[2 * x] + r0[2 * x + 1] + r1[2 * x] + r1[2 * x + 1] + 2) / 4);
                    }
                    out.hidden[c] = cover;
                }
            }
            f->glDisable(GL_DEPTH_CLAMP);
            f->glDepthFunc(GL_LESS);
            f->glDepthMask(GL_TRUE);
            f->glBindVertexArray(0);
            f->glDeleteBuffers(1, &vbo);
            f->glDeleteVertexArrays(1, &vao);
        }
        f->glUseProgram(0);
    }
    f->glBindFramebuffer(GL_FRAMEBUFFER, 0);
    d->setTiming.masksMs = clock.nsecsElapsed() / 1e6;
    d->setTiming.readMs = readMs;
    return out;
}

} // namespace sanko3d
