"""Build the flat Test Range as a self-contained, vertex-colored glTF scene."""
from pathlib import Path
import json
import struct
import sys


class Scene:
    def __init__(self):
        self.data = bytearray()
        self.nodes, self.meshes, self.views, self.accessors = [], [], [], []

    def attribute(self, values, fmt, component, kind, **extra):
        offset = len(self.data)
        pack = struct.Struct('<' + fmt).pack
        for value in values:
            self.data.extend(pack(*value))
        self.views.append(dict(buffer=0, byteOffset=offset, byteLength=len(self.data)-offset))
        self.accessors.append(dict(bufferView=len(self.views)-1, componentType=component,
                                   type=kind, count=len(values), **extra))
        return len(self.accessors)-1

    def mesh(self, name, faces):
        positions, normals, colors, triangles = [], [], [], []
        for corners, normal, color in faces:
            i = len(positions)
            positions.extend(corners)
            normals.extend([normal]*4)
            colors.extend([(*color, 255)]*4)
            triangles.extend([(i, i+1, i+2), (i, i+2, i+3)])
        attributes = dict(
            POSITION=self.attribute(positions, '3f', 5126, 'VEC3',
                                    min=list(map(min, zip(*positions))), max=list(map(max, zip(*positions)))),
            NORMAL=self.attribute(normals, '3f', 5126, 'VEC3'),
            COLOR_0=self.attribute(colors, '4B', 5121, 'VEC4', normalized=True))
        indices = self.attribute([(i,) for face in triangles for i in face], 'H', 5123, 'SCALAR')
        self.meshes.append(dict(name=name, primitives=[dict(attributes=attributes, indices=indices)]))
        return len(self.meshes)-1

    def node(self, name, **attributes):
        self.nodes.append(dict(name=name, **attributes))
        return len(self.nodes)-1

    def write(self, path, roots):
        doc = dict(asset=dict(version='2.0'), scene=0, scenes=[dict(name='Test Range', nodes=roots)],
                   nodes=self.nodes, meshes=self.meshes, accessors=self.accessors,
                   bufferViews=self.views, buffers=[dict(byteLength=len(self.data))])
        header = json.dumps(doc, separators=(',', ':')).encode()
        header += b' '*(-len(header) % 4)
        path.write_bytes(struct.pack('<4sIII4s', b'glTF', 2, 28+len(header)+len(self.data),
                                     len(header), b'JSON') + header +
                         struct.pack('<I4s', len(self.data), b'BIN\0') + self.data)


def panel(x, z, width, depth, y, color):
    return [(x,y,z), (x,y,z+depth), (x+width,y,z+depth), (x+width,y,z)], (0,1,0), color


def terrain():
    # Same 125 x 125 height samples as the two yards, twice the pitch.
    for z in range(-496, 496, 8):
        for x in range(-496, 496, 8):
            color = (77, 92, 66)
            if -400 <= x < 400 and -400 <= z < 400:
                color = ((139, 155, 102), (146, 162, 109))[(x//40 + z//40) % 2]
            yield panel(x, z, 8, 8, 0, color)


def markings():
    # Paint sits just above the floor and never changes collision or routes.
    chalk = (235, 226, 171)
    for edge in (-400, 398):
        yield panel(edge, -400, 2, 800, .08, chalk)
        yield panel(-400, edge, 800, 2, .08, chalk)
    for p in range(-400, 400, 20):
        yield panel(p+5, -1.5, 10, 3, .08, chalk)
        yield panel(-1.5, p+5, 3, 10, .08, chalk)
    for edge in (-20, 18):
        yield panel(edge, -20, 2, 40, .08, chalk)
        yield panel(-20, edge, 40, 2, .08, chalk)


def block(x, y, z, w, h, d, color):
    yield panel(x, z, w, d, y+h, color)
    corners = [(x,z), (x+w,z), (x+w,z+d), (x,z+d)]
    for i, (nx,nz) in enumerate(((0,-1), (1,0), (0,1), (-1,0))):
        a,b = corners[i]
        c,e = corners[(i+1)%4]
        yield [(a,y,b), (a,y+h,b), (c,y+h,e), (c,y,e)], (nx,0,nz), color


def brick():
    yield from block(-4, 0, -2, 8, 2, 4, (236, 143, 29))
    for x in (-3, -1, 1, 3):
        for z in (-1, 1):
            yield from block(x-.6, 2, z-.6, 1.2, .55, 1.2, (255, 194, 48))


def build(path):
    scene = Scene()
    ground = scene.node('Terrain', mesh=scene.mesh('Terrain', terrain()))
    paint = scene.node('Scenery', mesh=scene.mesh('Scenery', markings()))
    supply = scene.mesh('brick', brick())
    homes, deposits = [], []
    # Start pairs 0/1 and 2/3 are opposite. Rotate an identical economy
    # around the center, from the nearest truck route to the contested middle.
    for slot, (fx,fz) in enumerate(((0,-1), (0,1), (1,0), (-1,0))):
        def rotate(x, z):
            return [-fz*x-fx*z, 0, fx*x-fz*z]
        homes.append(scene.node(f'{slot} Home', translation=rotate(-324,326)))
        for x,z in ((-358,300), (-354,258), (-244,260), (-165,165), (-48,302), (-48,48)):
            deposits.append(scene.node(f'{len(deposits)+1:03} brick', mesh=supply,
                                       translation=rotate(x,z), rotation=[0,.70710678,0,.70710678] if fx else [0,0,0,1]))
    scene.write(path, [ground, paint, scene.node('Collision'), scene.node('Spawns', children=homes),
                       scene.node('Deposits', children=deposits)])


if __name__ == '__main__':
    build(Path(sys.argv[1]))
