"""Build the two independently positioned parts of the team beacon."""
from math import cos, sin, tau
from pathlib import Path
import json
import struct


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
        doc = dict(asset=dict(version='2.0'), scene=0, scenes=[dict(name=path.stem, nodes=roots)],
                   nodes=self.nodes, meshes=self.meshes, accessors=self.accessors,
                   bufferViews=self.views, buffers=[dict(byteLength=len(self.data))])
        header = json.dumps(doc, separators=(',', ':')).encode()
        header += b' '*(-len(header) % 4)
        path.write_bytes(struct.pack('<4sIII4s', b'glTF', 2, 28+len(header)+len(self.data),
                                     len(header), b'JSON') + header +
                         struct.pack('<I4s', len(self.data), b'BIN\0') + self.data)


def arrow():
    # Tip at the origin. The trim and facets multiply the selected team color.
    outer = [(0, 0), (3.6, 4), (1.65, 4), (1.65, 8), (-1.65, 8), (-1.65, 4), (-3.6, 4)]
    inner = [(0, .6), (2.66, 3.6), (1.25, 3.6), (1.25, 7.6),
             (-1.25, 7.6), (-1.25, 3.6), (-2.66, 3.6)]
    front = (0, 0, 1)
    for i in range(7):
        j = (i + 1) % 7
        rim = outer[i], outer[j], inner[j], inner[i]
        yield [(x, y, 0) for x, y in rim], front, (27, 27, 27)
    for sign, shade in [(1, 199), (-1, 255)]:
        for face in [[(0, .6), (2.66, 3.6), (1.25, 3.6), (0, 2.55)],
                     [(0, 2.55), (1.25, 3.6), (1.25, 7.6), (0, 7.6)]]:
            if sign < 0:
                face.reverse()
            yield [(sign*x, y, 0) for x, y in face], front, (shade,)*3


def ring():
    # Split the bands into short arcs so the runtime can drape them over hills.
    for i in range(48):
        a, b = i*tau/48, (i+1)*tau/48
        for r, s, shade in [(4.2, 4.36, 35), (4.36, 4.84, 255), (4.84, 5, 35)]:
            yield [(d*cos(t), 0, d*sin(t)) for t, d in [(a,r), (b,r), (b,s), (a,s)]], (0,1,0), (shade,)*3
        if i % 12 in (0, 11):
            yield [(d*cos(t), 0, d*sin(t)) for t, d in [(a,3.2), (b,3.2), (b,4.2), (a,4.2)]], (0,1,0), (255,)*3


if __name__ == '__main__':
    scene = Scene()
    parts = [scene.node(name, mesh=scene.mesh(name, faces)) for name, faces in
             [('Arrow', arrow()), ('Ring', ring())]]
    scene.write(Path(__file__).resolve().parents[1]/'assets/models/marker.glb', parts)
