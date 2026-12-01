#!/usr/bin/env python3
# make_room_model.py - THE SAMPLE ROOM, MADE FOR SankoTV (Camera Phase 3, round 3B, 2026-11-29; the user's
# answer D: "build a simple one yourself as a glTF (walls, floor, ceiling, a window, a door, a table), for
# the checks and for 3E's hand test. Record it as made for SankoTV.").
#
# Everything here is written by this script from numbers in it: no model, picture or code from anywhere
# else, so the files are SankoTV's own. It uses Python's standard library only and writes the same bytes
# every time (no dates, no random numbers).
#
#   python -I make_room_model.py <output folder>
#
# writes
#   sanko_room.glb                       the room as ONE file (its floor's picture inside it)
#   sanko_room_gltf/sanko_room.gltf      the same room as a .gltf with its data and its picture beside it:
#   sanko_room_gltf/sanko_room.bin         three files that name each other
#   sanko_room_gltf/sanko_room_floor.png
#   sanko_table_obj/sanko_table.obj      the room's table alone as an OBJ with its .mtl and a picture
#   sanko_table_obj/sanko_table.mtl
#   sanko_table_obj/sanko_table_top.png
#
# THE ROOM (metres; +Y up; the front is +Z, as SankoTV sees a model at orbit 0): 6 wide, 2.8 high, 5 deep,
# its floor at y = 0 and its middle over the origin. THE WALLS, THE FLOOR AND THE CEILING ARE ONE-SIDED AND
# FACE INWARDS: seen from outside, whichever of them is between the eye and the room is not drawn, so the
# room is open to the eye from every side - turn it and you always look in. A window in the left wall (an
# opening with a frame and a cross: what is behind the layer shows through it), a door in the back wall
# standing a little open, a table with four legs.

import json
import math
import os
import struct
import sys
import zlib

W, H, D = 6.0, 2.8, 5.0  # the room: wide (x), high (y), deep (z)

# The materials: name, base colour (linear numbers as glTF takes them, 0..1), picture or None.
MATERIALS = [
    ("walls", (0.86, 0.83, 0.76), None),
    ("floor", (1.0, 1.0, 1.0), "floor"),
    ("ceiling", (0.95, 0.95, 0.93), None),
    ("window frame", (0.97, 0.97, 0.97), None),
    ("door", (0.45, 0.30, 0.20), None),
    ("door frame", (0.92, 0.92, 0.90), None),
    ("door knob", (0.80, 0.68, 0.30), None),
    ("table top", (0.60, 0.42, 0.25), None),
    ("table apron", (0.50, 0.34, 0.20), None),
    ("table legs", (0.35, 0.24, 0.15), None),
]
MAT = {name: i for i, (name, _, _) in enumerate(MATERIALS)}


class Shapes:
    """Triangles gathered per material: positions, normals, picture coordinates, indices."""

    def __init__(self):
        self.parts = {i: {"p": [], "n": [], "t": [], "i": []} for i in range(len(MATERIALS))}

    def quad(self, material, a, b, c, d, uvs=None):
        """Four corners, anticlockwise seen from the side the face looks to."""
        part = self.parts[MAT[material]]
        ux, uy, uz = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
        vx, vy, vz = (d[0] - a[0], d[1] - a[1], d[2] - a[2])
        nx, ny, nz = (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)
        length = math.sqrt(nx * nx + ny * ny + nz * nz)
        normal = (nx / length, ny / length, nz / length)
        first = len(part["p"])
        for k, corner in enumerate((a, b, c, d)):
            part["p"].append(corner)
            part["n"].append(normal)
            part["t"].append(uvs[k] if uvs else (0.0, 0.0))
        part["i"] += [first, first + 1, first + 2, first, first + 2, first + 3]

    def box(self, material, lo, hi, turn=None):
        """A box from corner `lo` to corner `hi`, its faces looking outwards. `turn`: (degrees, pivot x,
        pivot z) - turned about an upright line through the pivot (a door on its hinge)."""
        x0, y0, z0 = lo
        x1, y1, z1 = hi

        def at(x, y, z):
            if not turn:
                return (x, y, z)
            angle, px, pz = math.radians(turn[0]), turn[1], turn[2]
            dx, dz = x - px, z - pz
            return (px + dx * math.cos(angle) + dz * math.sin(angle), y, pz - dx * math.sin(angle) + dz * math.cos(angle))

        self.quad(material, at(x0, y0, z1), at(x1, y0, z1), at(x1, y1, z1), at(x0, y1, z1))  # front  +Z
        self.quad(material, at(x1, y0, z0), at(x0, y0, z0), at(x0, y1, z0), at(x1, y1, z0))  # back   -Z
        self.quad(material, at(x1, y0, z1), at(x1, y0, z0), at(x1, y1, z0), at(x1, y1, z1))  # right  +X
        self.quad(material, at(x0, y0, z0), at(x0, y0, z1), at(x0, y1, z1), at(x0, y1, z0))  # left   -X
        self.quad(material, at(x0, y1, z1), at(x1, y1, z1), at(x1, y1, z0), at(x0, y1, z0))  # top    +Y
        self.quad(material, at(x0, y0, z0), at(x1, y0, z0), at(x1, y0, z1), at(x0, y0, z1))  # bottom -Y


def table(shapes):
    """The table: a top, an apron under it, four legs. Its middle at (0.6, 0.3), 0.78 high."""
    cx, cz = 0.6, 0.3
    shapes.box("table top", (cx - 0.80, 0.72, cz - 0.45), (cx + 0.80, 0.78, cz + 0.45))
    shapes.box("table apron", (cx - 0.75, 0.60, cz - 0.40), (cx + 0.75, 0.72, cz + 0.40))
    for sx in (-1, 1):
        for sz in (-1, 1):
            lx, lz = cx + sx * 0.71, cz + sz * 0.36
            shapes.box("table legs", (lx - 0.035, 0.0, lz - 0.035), (lx + 0.035, 0.60, lz + 0.035))


def room():
    s = Shapes()
    x0, x1, z0, z1 = -W / 2, W / 2, -D / 2, D / 2

    # The floor (looking up) with its picture - one tile of it to the metre - and the ceiling (looking down).
    s.quad("floor", (x0, 0, z1), (x1, 0, z1), (x1, 0, z0), (x0, 0, z0),
           uvs=[(x0, z1), (x1, z1), (x1, z0), (x0, z0)])
    s.quad("ceiling", (x0, H, z0), (x1, H, z0), (x1, H, z1), (x0, H, z1))

    # The right wall (looking to -X) and the front wall (looking to -Z): plain.
    s.quad("walls", (x1, 0, z0), (x1, 0, z1), (x1, H, z1), (x1, H, z0))
    s.quad("walls", (x1, 0, z1), (x0, 0, z1), (x0, H, z1), (x1, H, z1))

    # The back wall (looking to +Z) around the DOOR's opening: x 1.0 .. 1.9, up to 2.05.
    dx0, dx1, dh = 1.0, 1.9, 2.05
    s.quad("walls", (x0, 0, z0), (dx0, 0, z0), (dx0, H, z0), (x0, H, z0))    # left of the door
    s.quad("walls", (dx1, 0, z0), (x1, 0, z0), (x1, H, z0), (dx1, H, z0))    # right of it
    s.quad("walls", (dx0, dh, z0), (dx1, dh, z0), (dx1, H, z0), (dx0, H, z0))  # above it
    # Its frame: two posts and a head, 6 cm wide, standing 3 cm into the room.
    s.box("door frame", (dx0 - 0.06, 0, z0), (dx0, dh + 0.06, z0 + 0.03))
    s.box("door frame", (dx1, 0, z0), (dx1 + 0.06, dh + 0.06, z0 + 0.03))
    s.box("door frame", (dx0, dh, z0), (dx1, dh + 0.06, z0 + 0.03))
    # The door itself, hinged on the left post, standing 25 degrees open into the room, and its knob.
    hinge = (-25.0, dx0, z0)  # (minus: its free edge comes towards +Z, into the room)
    s.box("door", (dx0, 0.01, z0), (dx1, dh, z0 + 0.04), turn=hinge)
    s.box("door knob", (dx1 - 0.14, 0.98, z0 + 0.04), (dx1 - 0.08, 1.04, z0 + 0.10), turn=hinge)

    # The left wall (looking to +X) around the WINDOW's opening: z -1.0 .. 0.6, y 1.0 .. 2.2.
    wz0, wz1, wy0, wy1 = -1.0, 0.6, 1.0, 2.2
    s.quad("walls", (x0, 0, wz0), (x0, 0, z0), (x0, H, z0), (x0, H, wz0))      # towards the back
    s.quad("walls", (x0, 0, z1), (x0, 0, wz1), (x0, H, wz1), (x0, H, z1))      # towards the front
    s.quad("walls", (x0, 0, wz1), (x0, 0, wz0), (x0, wy0, wz0), (x0, wy0, wz1))  # under the window
    s.quad("walls", (x0, wy1, wz1), (x0, wy1, wz0), (x0, H, wz0), (x0, H, wz1))  # over it
    # Its frame (6 cm, standing 4 cm into the room) and its cross.
    f = 0.06
    s.box("window frame", (x0, wy0 - f, wz0 - f), (x0 + 0.04, wy0, wz1 + f))
    s.box("window frame", (x0, wy1, wz0 - f), (x0 + 0.04, wy1 + f, wz1 + f))
    s.box("window frame", (x0, wy0, wz0 - f), (x0 + 0.04, wy1, wz0))
    s.box("window frame", (x0, wy0, wz1), (x0 + 0.04, wy1, wz1 + f))
    wzm, wym = (wz0 + wz1) / 2, (wy0 + wy1) / 2
    s.box("window frame", (x0, wy0, wzm - 0.02), (x0 + 0.03, wy1, wzm + 0.02))
    s.box("window frame", (x0, wym - 0.02, wz0), (x0 + 0.03, wym + 0.02, wz1))

    table(s)
    return s


# ---- pictures -------------------------------------------------------------------------------------------

def png(width, height, pixel):
    """An 8-bit RGB PNG; pixel(x, y) -> (r, g, b)."""
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        for x in range(width):
            rows += bytes(pixel(x, y))

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))


def floor_picture():
    """One metre of floor, 128 x 128: four tiles in two browns with a dark joint between them."""
    light, dark, joint = (158, 128, 97), (133, 105, 79), (70, 56, 44)

    def pixel(x, y):
        if x % 64 < 2 or y % 64 < 2:
            return joint
        return light if ((x // 64) + (y // 64)) % 2 == 0 else dark

    return png(128, 128, pixel)


def table_top_picture():
    """The OBJ table's top, 64 x 64: boards along it, each a little lighter or darker than the next."""
    def pixel(x, y):
        board = y // 16
        shade = (0, 10, -6, 6)[board % 4]
        if y % 16 == 0:
            return (96, 66, 38)
        return (153 + shade, 107 + shade, 64 + shade)

    return png(64, 64, pixel)


# ---- writers --------------------------------------------------------------------------------------------

def r6(v):
    return round(float(v), 6)


def gltf_document(shapes, buffer_uri, picture_uri, picture_bytes):
    """The glTF JSON and its binary data. picture_uri None: the picture goes into the data (a .glb)."""
    data = bytearray()
    views, accessors, primitives = [], [], []

    def view(blob, target=None):
        while len(data) % 4:
            data.append(0)
        entry = {"buffer": 0, "byteOffset": len(data), "byteLength": len(blob)}
        if target:
            entry["target"] = target
        data.extend(blob)
        views.append(entry)
        return len(views) - 1

    for index in range(len(MATERIALS)):
        part = shapes.parts[index]
        if not part["i"]:
            continue
        count = len(part["p"])
        pos = b"".join(struct.pack("<3f", *p) for p in part["p"])
        nor = b"".join(struct.pack("<3f", *n) for n in part["n"])
        tex = b"".join(struct.pack("<2f", *t) for t in part["t"])
        idx = b"".join(struct.pack("<H", i) for i in part["i"])
        lo = [r6(min(p[k] for p in part["p"])) for k in range(3)]
        hi = [r6(max(p[k] for p in part["p"])) for k in range(3)]
        a_pos = len(accessors)
        accessors.append({"bufferView": view(pos, 34962), "componentType": 5126, "count": count, "type": "VEC3",
                          "min": lo, "max": hi})
        accessors.append({"bufferView": view(nor, 34962), "componentType": 5126, "count": count, "type": "VEC3"})
        attributes = {"POSITION": a_pos, "NORMAL": a_pos + 1}
        if MATERIALS[index][2]:
            accessors.append({"bufferView": view(tex, 34962), "componentType": 5126, "count": count, "type": "VEC2"})
            attributes["TEXCOORD_0"] = len(accessors) - 1
        accessors.append({"bufferView": view(idx, 34963), "componentType": 5123, "count": len(part["i"]),
                          "type": "SCALAR"})
        primitives.append({"attributes": attributes, "indices": len(accessors) - 1, "material": index, "mode": 4})

    materials = []
    for name, colour, picture in MATERIALS:
        pbr = {"baseColorFactor": [r6(colour[0]), r6(colour[1]), r6(colour[2]), 1.0], "metallicFactor": 0.0,
               "roughnessFactor": 0.9}
        if picture:
            pbr["baseColorTexture"] = {"index": 0}
        materials.append({"name": name, "pbrMetallicRoughness": pbr})

    image = {"uri": picture_uri} if picture_uri else {"bufferView": view(picture_bytes), "mimeType": "image/png"}
    while len(data) % 4:
        data.append(0)
    buffer = {"byteLength": len(data)}
    if buffer_uri:
        buffer["uri"] = buffer_uri
    doc = {
        "asset": {"version": "2.0", "generator": "SankoTV make_room_model.py",
                  "copyright": "Made for SankoTV (2026). The sample room: no third-party content."},
        "scene": 0,
        "scenes": [{"name": "Sanko room", "nodes": [0]}],
        "nodes": [{"name": "room", "mesh": 0}],
        "meshes": [{"name": "room", "primitives": primitives}],
        "materials": materials,
        "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}],
        "images": [image],
        "textures": [{"sampler": 0, "source": 0}],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [buffer],
    }
    return json.dumps(doc, sort_keys=True, separators=(",", ":")).encode("utf-8"), bytes(data)


def write(path, blob):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(blob)
    print("%8d bytes  %s" % (len(blob), path))


def write_glb(path, shapes, picture):
    text, data = gltf_document(shapes, None, None, picture)
    while len(text) % 4:
        text += b" "
    blob = (b"glTF" + struct.pack("<II", 2, 12 + 8 + len(text) + 8 + len(data)) + struct.pack("<I", len(text))
            + b"JSON" + text + struct.pack("<I", len(data)) + b"BIN\x00" + data)
    write(path, blob)


def write_gltf(folder, shapes, picture):
    text, data = gltf_document(shapes, "sanko_room.bin", "sanko_room_floor.png", None)
    write(os.path.join(folder, "sanko_room.gltf"), text)
    write(os.path.join(folder, "sanko_room.bin"), data)
    write(os.path.join(folder, "sanko_room_floor.png"), picture)


def write_obj(folder, picture):
    """The table alone: an OBJ with four-cornered faces, its .mtl, and a picture on its top."""
    s = Shapes()
    table(s)
    names = {"table top": "top", "table apron": "apron", "table legs": "legs"}
    lines = ["# The sample table, made for SankoTV (2026): no third-party content.", "mtllib sanko_table.mtl", "o table"]
    p = t = n = 1
    for material in ("table top", "table apron", "table legs"):
        part = s.parts[MAT[material]]
        lines.append("usemtl " + names[material])
        for q in range(0, len(part["p"]), 4):
            corners, normal = part["p"][q:q + 4], part["n"][q]
            for c in corners:
                lines.append("v %.6f %.6f %.6f" % c)
            # The picture runs along the top: one of it to the top's whole face (OBJ counts v from the bottom).
            for u, v in ((0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)):
                lines.append("vt %.6f %.6f" % (u, v))
            lines.append("vn %.6f %.6f %.6f" % normal)
            lines.append("f %d/%d/%d %d/%d/%d %d/%d/%d %d/%d/%d" % (p, t, n, p + 1, t + 1, n, p + 2, t + 2, n, p + 3, t + 3, n))
            p += 4
            t += 4
            n += 1
    mtl = ["# The sample table's materials, made for SankoTV (2026)."]
    for material in ("table top", "table apron", "table legs"):
        colour = MATERIALS[MAT[material]][1]
        mtl += ["", "newmtl " + names[material]]
        if material == "table top":
            mtl += ["Kd 1.000000 1.000000 1.000000", "map_Kd sanko_table_top.png"]
        else:
            mtl.append("Kd %.6f %.6f %.6f" % colour)
    write(os.path.join(folder, "sanko_table.obj"), ("\n".join(lines) + "\n").encode("ascii"))
    write(os.path.join(folder, "sanko_table.mtl"), ("\n".join(mtl) + "\n").encode("ascii"))
    write(os.path.join(folder, "sanko_table_top.png"), picture)


def main():
    if len(sys.argv) != 2:
        sys.stderr.write("usage: python -I make_room_model.py <output folder>\n")
        return 2
    out = sys.argv[1]
    shapes = room()
    floor = floor_picture()
    write_glb(os.path.join(out, "sanko_room.glb"), shapes, floor)
    write_gltf(os.path.join(out, "sanko_room_gltf"), shapes, floor)
    write_obj(os.path.join(out, "sanko_table_obj"), table_top_picture())
    triangles = sum(len(part["i"]) // 3 for part in shapes.parts.values())
    print("the room: %d triangles, %d materials" % (triangles, len(MATERIALS)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
