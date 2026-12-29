"""Bake relief cards for the map picker from the same grid as Yard::field."""
import json
from pathlib import Path
import struct
import sys
import zlib

from battlefields import by_key


def relief(scene):
    data = scene.read_bytes()
    header_size, = struct.unpack_from('<I', data, 12)
    model = json.loads(data[20:20+header_size])
    binary = memoryview(data)[28+header_size:]
    nodes = {node['name']: node for node in model['nodes']}
    mesh = model['meshes'][nodes['Terrain']['mesh']]
    water = nodes.get('Waterline', {}).get('translation', [0, -float('inf'), 0])[1]

    def attribute(index):
        a = model['accessors'][index]
        view = model['bufferViews'][a['bufferView']]
        start = view.get('byteOffset', 0) + a.get('byteOffset', 0)
        types = {5121: 'B', 5123: 'H', 5125: 'I', 5126: 'f'}
        fields = {'SCALAR': 1, 'VEC3': 3, 'VEC4': 4}
        item = struct.Struct('<' + str(fields[a['type']]) + types[a['componentType']])
        if view.get('byteStride', item.size) != item.size:
            raise ValueError('Expected packed terrain attributes')
        return item.iter_unpack(binary[start:start+a['count']*item.size])

    field = by_key[scene.stem]
    pitch = 8 if field.key=='range' else 4
    side = 2*field.extent//pitch
    palette = {
        'yard': {'grass': (111,146,67), 'road': (201,162,92), 'mud': (112,85,63)},
        'attic': {'base': (76,111,42), 'dirt': (157,139,92), 'dirt2': (162,148,101),
                  'hill': (158,151,131), 'hill2': (111,92,62), 'rock': (120,106,85), 'asphalt': (76,72,76)},
        'sandbox': {'base': (233,196,124), 'impass': (180,135,84), 'road': (248,220,170)},
        'kitchen': {'base': (115,112,109), 'bench': (83,127,142)},
    }
    cells = {}
    for part in mesh['primitives']:
        vertices = list(attribute(part['attributes']['POSITION']))
        colors = list(attribute(part['attributes']['COLOR_0']))
        material = None
        if 'material' in part:
            name = model['materials'][part['material']]['name']
            world, surface, *_ = name.split('-')
            material = palette[world][surface]
        indices = attribute(part['indices'])
        # Each generator emits a pair of triangles per cell. Their winding
        # differs, so take the height of each corner in world coordinates.
        for pair in zip(*[indices]*6):
            corners = {vertices[i]: colors[i] for i, in pair}
            x = min(v[0] for v in corners)
            z = min(v[2] for v in corners)
            col, row = round(x/pitch)+side//2, round(z/pitch)+side//2
            if not (0 <= col < side and 0 <= row < side):
                continue
            h = {(a-x, b-z): y for a, y, b in corners}
            nw, ne, sw, se = h[0, 0], h[pitch, 0], h[0, pitch], h[pitch, pitch]
            # North-west sunlight. Low ridges and ramps should read at 128 px.
            light = max(.48, min(1.3, 1 + (se-nw)/pitch*.67))
            if material:
                light *= .6 + .4*sum(c[1] for c in corners.values())/4
                color = material
            else:
                color = next(iter(corners.values()))[:3]
            if (nw+ne+sw+se)/4 <= water:
                color, light = (53, 139, 174), 1
            if field.width and abs(x+pitch/2)>field.width:
                light *= .26
            cells[col, row] = bytes(min(255, round(channel*light)) for channel in color)
    if len(cells)!=side*side:
        raise ValueError(f'Incomplete playable grid in {scene}')
    return cells,side


def preview(source, output):
    cells,side = relief(source)
    samples = [(2*i+1)*side//400 for i in range(200)]
    image = b''.join(b'\x00'+b''.join(cells[x,y] for x in samples) for y in samples)

    def chunk(kind, payload):
        return struct.pack('>I', len(payload)) + kind + payload + struct.pack('>I', zlib.crc32(kind+payload))

    header = struct.pack('>IIBBBBB', 200, 200, 8, 2, 0, 0, 0)
    output.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) +
                       chunk(b'IDAT', zlib.compress(image)) + chunk(b'IEND', b''))


if __name__ == '__main__':
    preview(Path(sys.argv[1]), Path(sys.argv[2]))
