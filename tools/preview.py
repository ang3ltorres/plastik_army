"""Bake relief cards for the map picker from the same grid as Yard::field."""
import json
from pathlib import Path
import struct
import sys
import zlib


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

    # Only our playable 100 x 100 tiles. The scenery skirt is asymmetric.
    bounds = [model['accessors'][p['attributes']['POSITION']] for p in mesh['primitives']]
    pitch = (max(a['max'][0] for a in bounds)-min(a['min'][0] for a in bounds))/124
    palette = {'grass': (111, 146, 67), 'road': (201, 162, 92), 'mud': (112, 85, 63)}
    cells = {}
    for part in mesh['primitives']:
        vertices = list(attribute(part['attributes']['POSITION']))
        colors = list(attribute(part['attributes']['COLOR_0']))
        material = None
        if 'material' in part:
            name = model['materials'][part['material']]['name']
            material = palette[name.split('-')[1]]
        indices = attribute(part['indices'])
        # Each generator emits a pair of triangles per cell. Their winding
        # differs, so take the height of each corner in world coordinates.
        for pair in zip(*[indices]*6):
            corners = {vertices[i]: colors[i] for i, in pair}
            x = min(v[0] for v in corners)
            z = min(v[2] for v in corners)
            col, row = round(x/pitch)+50, round(z/pitch)+50
            if not (0 <= col < 100 and 0 <= row < 100):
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
            cells[col, row] = bytes(min(255, round(channel*light)) for channel in color)
    return cells


def preview(source, output):
    cells = relief(source)
    rows = [b'\x00'+b''.join(cells[x, y]*2 for x in range(100)) for y in range(100)]
    image = b''.join(row*2 for row in rows)

    def chunk(kind, payload):
        return struct.pack('>I', len(payload)) + kind + payload + struct.pack('>I', zlib.crc32(kind+payload))

    header = struct.pack('>IIBBBBB', 200, 200, 8, 2, 0, 0, 0)
    output.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) +
                       chunk(b'IDAT', zlib.compress(image)) + chunk(b'IEND', b''))


if __name__ == '__main__':
    preview(Path(sys.argv[1]), Path(sys.argv[2]))
