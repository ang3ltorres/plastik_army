"""Build local prototype GLBs. Never package the source disc or generated meshes."""
import json
import math
from pathlib import Path
import struct
import sys
import zlib

source, output = map(Path, sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)


def weapon_texture(name):
    """Unpack the PS1 single-page 4-bit indexed texture into an embedded PNG."""
    data = (source / (name + ".TEX")).read_bytes()
    if struct.unpack_from("<4s3I", data) != (b"3HEX", 1, 64, 64):
        raise ValueError(name)
    palette = struct.unpack_from("<16H", data, 24 + 2048 + 4)
    rows = bytearray()
    for y in range(64):
        rows.append(0)
        for x in range(64):
            packed = data[24 + y*32 + x//2]
            pixel = palette[(packed >> (4*(x%2))) & 15]
            rows.extend(((pixel >> shift) & 31)*255//31 for shift in (0,5,10))

    def chunk(tag, payload):
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", zlib.crc32(tag+payload))

    header = struct.pack(">2I5B", 64, 64, 8, 2, 0, 0, 0)
    return (bytes.fromhex("89504e470d0a1a0a") + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def mdl(name, scale, offset=(0, 0, 0), start=0, end=10000, uvs=None):
    """Decode the fixed vertex table and four cached polygon registers in PS1 3MDL."""
    data = (source / (name + ".MDL")).read_bytes()
    magic, _, count, _, _, size = struct.unpack_from("<4s5I", data)
    if magic != b"3MDL" or size != len(data):
        raise ValueError(name)
    stream = 24 + count * 8
    vertices = [(x*scale+offset[0], -y*scale+offset[1], -z*scale+offset[2])
                for x, y, z in struct.iter_unpack("<hhhxx", data[24:stream])]
    slots = [0]*4
    coords = [(0,0)]*4
    faces = []
    quad = False
    for op, a, b, c in struct.iter_unpack("4B", data[stream:]):
        if op == 0x68:
            break
        slot = (op >> 2) & 3
        # A packed pair closes the three-register triangle at slots 2 and 0.
        if not quad and 0x4c <= op < 0x50:
            slot = 2
        if 0x20 <= op < 0x30:
            coords[slot] = ((a+.5)/64, (b+.5)/64)
        if op == 0x5c:
            quad = bool(c & 16)
        if 0x30 <= op < 0x50:
            slots[slot] = a + (b & 15)*256
        if 0x40 <= op < 0x50:
            slots[(slot+1) % (4 if quad else 3)] = b//16 + 16*c
        if not op & 3:
            continue
        ids = slots[:4 if quad else 3]
        if min(ids) < start or max(ids) >= end:
            continue
        for tri in ([0,1,2],[0,2,3]) if quad else ([0,1,2],):
            faces.append([vertices[ids[i]] for i in tri])
            if uvs is not None:
                uvs.append([coords[i] for i in tri])
    return faces


def box(x,y,z,w,h,d):
    v = [(x+i*w/2,y+j*h/2,z+k*d/2) for i in (-1,1) for j in (-1,1) for k in (-1,1)]
    faces = []
    for a,b,c,e in [(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)]:
        faces.extend([[v[a],v[b],v[c]],[v[a],v[c],v[e]]])
    return faces


def save(name, texture=None, uvs=None, **parts):
    blob = bytearray()
    doc = dict(asset={"version":"2.0"}, scene=0, scenes=[dict(nodes=list(range(len(parts))))],
               nodes=[], meshes=[], accessors=[], bufferViews=[])

    def store(data, kind, **kw):
        i = len(doc["accessors"])
        size = {"SCALAR":1, "VEC2":2, "VEC3":3}[kind]
        raw = struct.pack("<"+("I" if size==1 else "f")*len(data),*data)
        doc["bufferViews"].append(dict(buffer=0,byteOffset=len(blob),byteLength=len(raw)))
        doc["accessors"].append(dict(bufferView=i,componentType=5125 if size==1 else 5126,
                                     type=kind,count=len(data)//size,**kw))
        blob.extend(raw)
        return i

    for key, faces in parts.items():
        positions, normals, coords = [], [], []
        for index, (a,b,c) in enumerate(faces):
            u,v = [[x-y for x,y in zip(p,a)] for p in (b,c)]
            n = [u[i-2]*v[i-1]-u[i-1]*v[i-2] for i in range(3)]
            length = math.hypot(*n)
            if length < 1e-9:
                continue
            positions.extend([*a,*b,*c])
            if texture:
                for uv in uvs[index]:
                    coords.extend(uv)
            normals.extend([x/length for x in n]*3)
        low,high = [[func(positions[i::3]) for i in range(3)] for func in (min,max)]
        pos = store(positions,"VEC3",min=low,max=high)
        normal = store(normals,"VEC3")
        idx = store(range(len(positions)//3),"SCALAR")
        doc["nodes"].append(dict(name=key,mesh=len(doc["meshes"])))
        doc["meshes"].append(dict(primitives=[dict(attributes=dict(POSITION=pos,NORMAL=normal),indices=idx)]))
        if texture:
            primitive = doc["meshes"][-1]["primitives"][0]
            primitive["attributes"]["TEXCOORD_0"] = store(coords,"VEC2")
            primitive["material"] = 0
            doc["materials"] = [dict(pbrMetallicRoughness=dict(baseColorTexture=dict(index=0)))]
            doc["images"] = [dict(bufferView=len(doc["bufferViews"]),mimeType="image/png")]
            doc["textures"] = [dict(source=0)]
            doc["bufferViews"].append(dict(buffer=0,byteOffset=len(blob),byteLength=len(texture)))
            blob.extend(texture)
            blob.extend(bytes(-len(blob)%4))
    doc["buffers"] = [dict(byteLength=len(blob))]
    header = json.dumps(doc).encode()
    header += b' '*(-len(header)%4)
    (output/(name+".glb")).write_bytes(struct.pack("<4s4I",b"glTF",2,28+len(header)+len(blob),len(header),0x4e4f534a)
                                       +header+struct.pack("<I4s",len(blob),b"BIN\0")+blob)


for filename, model, scale in [('rifle','MW_M160',.0045),('bazooka','MW_BAZ0',.0047),
                               ('frag','GRENADE',.00046),('flame','MW_FLM0',.0032),
                               ('mortar','MW_MRT0',.0032),('m60','MW_MGN0',.0037)]:
    texture = weapon_texture(model) if filename in ("rifle","bazooka","m60") else None
    uvs = []
    faces = mdl(model,scale,uvs=uvs)
    center = [(max(c)+min(c))/2 for c in zip(*(v for tri in faces for v in tri))]
    save(filename, texture, uvs, weapon=[[tuple(x-y for x,y in zip(p,center)) for p in tri] for tri in faces])

# The Huey has separate fuselage, main rotor and tail rotor vertex runs.
save("huey",base=mdl("MV_HUYG",.005,(0,1.55,0),0,94)+mdl("MV_HUYG",.005,(0,1.55,0),130),
     turret=mdl("MV_HUYG",.005,(0,1.55,0),94,130),cannon=box(0,1,-2.7,.25,.25,2))

jeep = box(0,.82,0,2.5,.78,4.6)+box(0,1.36,-1.5,2.48,.36,1.55)+box(0,1.63,.3,.35,1.1,.35)
for side in (-1,1):
    jeep += box(side*1.1,1.65,-.75,.12,1,.12)
    for z in (-1.4,1.4):
        jeep += box(side*1.25,.55,z,.6,1.1,1.1)
jeep += box(0,2.1,-.75,2.3,.12,.12)
save("jeep",base=jeep,turret=box(0,2.26,.3,.9,.36,1),cannon=mdl("MW_MGN0",.008,(0,1.95,-.25)))

# Original toy fighter with a tailplane, canopy, wing guns and propeller.
plane = box(0,.8,0,1.5,1.3,8)+box(0,.85,-.75,11,.28,2.25)+box(0,1,3.4,4,.21,1)
plane += box(0,1.62,3.5,.22,1.8,1)+box(0,1.52,-.6,1.1,.76,2.2)
for side in (-1,1):
    plane += box(side*2.1,.84,-1.8,.34,.35,2.4)
save("plane",base=plane,turret=box(0,.8,-4.18,4,.2,.16)+box(0,.8,-4.18,.2,4,.16),
     cannon=box(0,.8,-4.3,.38,.38,.7))
