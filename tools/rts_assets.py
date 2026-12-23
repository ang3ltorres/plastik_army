"""Local conversion of the supplied Army Men RTS archives. Never ship game data."""
from collections import defaultdict
from io import BytesIO
from pathlib import Path
import argparse
import json
import re
import struct

import numpy as np
from PIL import Image


def extract(archive, output):
    data = archive.read_bytes()
    magic, version, folders, table, count, index = struct.unpack_from('<4s5I', data)
    if magic != b'NORK' or version != 1:
        raise ValueError(archive)

    def name(at):
        end = at+1+data[at]
        return data[at+1:end].decode('cp1252').replace('\\', '/'), end

    paths = ['']
    for _ in range(folders):
        folder, table = name(table)
        paths.append(folder)
    for _ in range(count):
        folder, = struct.unpack_from('<I', data, index)
        filename, index = name(index+4)
        start, size = struct.unpack_from('<II', data, index)
        index += 8
        path = Path(paths[folder])/filename
        if path.is_absolute() or '..' in path.parts or start+size > len(data):
            raise ValueError(path)
        if path.suffix.lower() not in ('.god', '.tga', '.bmp', '.cfg', '.fpd'):
            continue
        dest = output/path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data[start:start+size])


class Model:
    """The selected DOCB files store rigid bind positions and separate corner indices."""
    def __init__(self, path):
        data = path.read_bytes()
        if data[:4] != b'DOCB':
            raise ValueError(path)
        offset = 146 + struct.unpack_from('<H',data,52)[0]

        def table(fmt):
            nonlocal offset
            count, = struct.unpack_from('<I',data,offset)
            offset += 4
            end = offset + count*struct.calcsize('<'+fmt)
            result = np.array(list(struct.iter_unpack('<'+fmt,data[offset:end])))
            offset = end
            return result

        self.v = table('3f')
        self.n = table('3f')
        self.uv = table('2f')
        table('4B')
        self.faces = table('10H')
        materials = offset
        offset = data.index(struct.pack('<If',1,1),materials+110)-4
        names = re.findall(rb'[\w-]+\.tga', data[materials:offset], re.I)
        self.textures = [path.parent/n.decode().lower() for n in names]
        if len(names) != data[materials]:
            # HQ's untextured helpers follow the pistons. Slot 3 is its landing ramp.
            helper = len(names) if path.name=='army_hq_1.god' else 3
            self.textures.insert(helper, None)
        weights = table('IfH')
        if len(weights)<len(self.v) or not np.all(weights[:,0]==1):
            raise ValueError('expected rigid groups')
        self.group = weights[:,2].astype(int)
        print(path.name, len(self.v), 'vertices', len(self.faces), 'faces')

    def components(self):
        # The wreck uses one bone for every piece. Separate by shared vertices.
        parts = []
        for face in self.faces:
            points = set(face[1:4])
            for other in parts[:]:
                if points & other:
                    points.update(other)
                    parts.remove(other)
            parts.append(points)
        for points in parts:
            self.group[list(points)] = min(points)


def load_texture(path):
    data = path.read_bytes()
    if data[2] == 1 and data[7] == 32:
        # The cockpit glass uses a BGRA palette unsupported by some TGA readers.
        w,h = struct.unpack_from('<HH',data,12)
        palette = np.frombuffer(data,dtype=np.uint8,count=1024,offset=18).reshape(256,4)
        pixels = np.frombuffer(data,dtype=np.uint8,count=w*h,offset=1042).reshape(h,w)
        return Image.fromarray(palette[pixels][:,:,2::-1])
    return Image.open(path)


class Mesh:
    def __init__(self):
        self.parts = defaultdict(lambda: defaultdict(list))

    def add(self, part, model, groups, transform):
        # Convert +Z forward to GLES -Z and keep the winding consistent.
        for face in model.faces:
            if model.group[face[1]] not in groups:
                continue
            texture = model.textures[face[0]]
            if not texture:
                continue
            tri = []
            for v,n,t in zip(face[1:4],face[4:7],face[7:10]):
                point = np.array(transform(*model.v[v]))
                normal = np.array(transform(*(model.v[v]+model.n[n])))-point
                point[2] *= -1
                normal[2] *= -1
                normal /= max(np.linalg.norm(normal),1.e-8)
                tri.append((*point,*normal,*model.uv[t]))
            a,b,c = np.array(tri)[:,:3]
            if np.dot(np.cross(b-a,c-a),tri[0][3:6]) < 0:
                tri.reverse()
            self.parts[part][texture].extend(tri)

    def save(self, path):
        blob = bytearray()
        doc = dict(asset={'version':'2.0'}, scene=0, scenes=[dict(nodes=list(range(len(self.parts))))],
                   nodes=[], meshes=[], accessors=[], bufferViews=[], images=[], materials=[], textures=[])
        materials = {}

        def view(raw):
            doc['bufferViews'].append(dict(buffer=0,byteOffset=len(blob),byteLength=len(raw)))
            blob.extend(raw)
            blob.extend(bytes(-len(blob)%4))
            return len(doc['bufferViews'])-1

        def accessor(array, kind, **extra):
            idx = kind=='SCALAR'
            raw = np.asarray(array,dtype='<u2' if idx else '<f4').tobytes()
            doc['accessors'].append(dict(bufferView=view(raw),componentType=5123 if idx else 5126,
                                         type=kind,count=len(array),**extra))
            return len(doc['accessors'])-1

        for name, batches in self.parts.items():
            primitives = []
            for texture, corners in batches.items():
                if texture not in materials:
                    png = BytesIO()
                    with load_texture(texture) as image:
                        image.convert('RGB').save(png,'PNG')
                    i = len(materials)
                    materials[texture] = i
                    doc['images'].append(dict(bufferView=view(png.getvalue()),mimeType='image/png'))
                    doc['textures'].append(dict(source=i))
                    doc['materials'].append(dict(name=texture.stem,pbrMetallicRoughness=dict(baseColorTexture=dict(index=i))))
                rows, indices = np.unique(np.array(corners,dtype='<f4'),axis=0,return_inverse=True)
                xyz = rows[:,:3]
                pos = accessor(xyz,'VEC3',min=xyz.min(0).tolist(),max=xyz.max(0).tolist())
                attrs = dict(POSITION=pos,NORMAL=accessor(rows[:,3:6],'VEC3'),TEXCOORD_0=accessor(rows[:,6:],'VEC2'))
                primitives.append(dict(attributes=attrs,material=materials[texture],indices=accessor(indices.ravel(),'SCALAR')))
            doc['nodes'].append(dict(name=name,mesh=len(doc['meshes'])))
            doc['meshes'].append(dict(primitives=primitives))
        doc['buffers'] = [dict(byteLength=len(blob))]
        header = json.dumps(doc,separators=(',',':')).encode()
        header += b' '*(-len(header)%4)
        path.write_bytes(struct.pack('<4s4I',b'glTF',2,28+len(header)+len(blob),len(header),0x4e4f534a)
                         +header+struct.pack('<I4s',len(blob),b'BIN\0')+blob)


def fighter(source, output):
    # Restore the Spitfire about the fuselage seam. The crushed starboard
    # wing and missing stabilizer are mirrored from the intact port side.
    model = Model(source/'resource/art/planewreck/resource_planewreckage.god')
    model.components()
    mesh = Mesh()

    def part(group, transform, name='base'):
        def place(x,y,z):
            a,b,c = transform(x,y,z)
            return .34*a, 1.52+.34*b, .34*(c-1.5)
        mesh.add(name,model,[group],place)

    part(0,lambda x,y,z: (.885*(x+1.1)-.466*(z-1),y-1.95,.466*(x+1.1)+.885*(z-1)))
    part(10,lambda x,y,z: (.55*(x+.9)+.835*(z+5),y-1.35,-.835*(x+.9)+.55*(z+5)+.45))
    for side in (-1,1):
        part(7,lambda x,y,z: (side*(.65-.80*(x+3.3)-.60*(z-2.4)),y-1.55,-.60*(x+3.3)+.80*(z-2.4)+5))
        part(30,lambda x,y,z: (side*(.5*(8-x)+.866*(-10-z)),y-.45,.866*(8-x)+.5*(z+10)-10))
    part(27,lambda x,y,z: ((x-8.5)*.56+(z+9.3)*.83-.57*(y-.5),y-.5,(8.5-x)*.83+(z+9.3)*.56-10.4),'cannon')
    for angle in (0,2*np.pi/3,4*np.pi/3):
        def blade(x,y,z):
            u,v = 4.9-x+.35*(z-12.7),y-2.1+.45*(4.9-x)
            return np.cos(angle)*u-np.sin(angle)*v,np.sin(angle)*u+np.cos(angle)*v,13+.85*(z-12.7)-.34*(4.9-x)
        part(61,blade,'turret')
    mesh.save(output/'plane.glb')


def convert(source, output):
    output.mkdir(parents=True,exist_ok=True)
    def army(name):
        return Model(source/'army/art'/('army_'+name+'.god'))

    # Fit the melting tank and its pipework to the generator's existing collider.
    depot = army('resource_depot')
    low, high = depot.v.min(0), depot.v.max(0)
    origin = (low+high)*.5
    origin[1] = low[1]
    scale = min(np.array([4,4.5,4])/(high-low))
    mesh = Mesh()
    mesh.add('base',depot,np.unique(depot.group),lambda *p:(np.array(p)-origin)*scale)
    mesh.save(output/'generator.glb')

    tank = army('tank')
    mesh = Mesh()
    for part, groups in [('base',[1,2,3]),('turret',[8]),('cannon',[7])]:
        mesh.add(part,tank,groups,lambda x,y,z:(x,y+.19,z))
    mesh.save(output/'tank.glb')

    jeep = army('minejeep')
    mount = army('halftrack')
    mesh = Mesh()
    mesh.add('base',jeep,[5,7,10,12,13,14],lambda x,y,z: (.772*(x+.08),.772*(y+.03),.772*(z-.12)))
    for part, groups in [('turret',[2,3]),('cannon',[5])]:
        mesh.add(part,mount,groups,lambda x,y,z:(.77*(x+.4),.77*(y-.32),.77*(z+1.6)))
    mesh.save(output/'jeep.glb')

    heli = army('chopper')
    mesh = Mesh()
    for part, groups in [('base',[1,5]),('turret',[2]),('cannon',[3])]:
        mesh.add(part,heli,groups,lambda x,y,z:(.91*x,.91*(y-.31),.91*(z-.705)))
    mesh.save(output/'huey.glb')

    mesh = Mesh()
    mesh.add('base',army('barracks_mold'),range(17),lambda x,y,z:(x*.5,y*.5,z*.5))
    mesh.save(output/'barracks.glb')
    mesh = Mesh()
    mesh.add('base',army('hq_1'),[0],lambda x,y,z:(x*.345,y*.345,z*.345))
    mesh.save(output/'hq.glb')

    dozer = army('bulldozer')
    mesh = Mesh()
    # Hull, blade arms and blade fit the existing three-piece vehicle rig.
    for part,groups in [('base',[1,2,3,4,5]),('turret',[6]),('cannon',[7])]:
        mesh.add(part,dozer,groups,lambda x,y,z:(.72*x,.72*y,.72*(z-.8)))
    mesh.save(output/'bulldozer.glb')

    garage = army('garagemold')
    mesh = Mesh()
    mesh.add('base',garage,[2,3,4],lambda x,y,z:(x*.39,y*.39,z*.39))
    mesh.save(output/'garage.glb')

    # The original helicopter uses the upgraded garage. For a separate
    # airfield, retain the mold platform and fit the HQ control tower.
    mesh = Mesh()
    mesh.add('base',garage,[2],lambda x,y,z:(x*.39,y*.04,z*.39))
    mesh.add('base',army('hq_3'),[0,1],lambda x,y,z:(x*.34,y*.34,z*.34))
    mesh.save(output/'airfield.glb')
    fighter(source,output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path,help='private workspace with the GOG app/ directory')
    parser.add_argument('--extract',action='store_true')
    args = parser.parse_args()
    if args.extract:
        app = args.root/'app'
        for file in app.rglob('*'):
            if file.suffix.lower() in ('.x','.x-e'):
                extract(file,args.root/'extracted'/file.relative_to(app))
    convert(args.root/'extracted/base.x/objects',args.root/'converted')
