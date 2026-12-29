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


def extract(archive, output, selected=None):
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
        if selected is not None and path.as_posix() not in selected:
            continue
        if path.suffix.lower() not in ('.god', '.tga', '.bmp', '.cfg', '.fpd', '.blk', '.wav'):
            continue
        dest = output/path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data[start:start+size])


class Model:
    """The selected DOCB files store rigid bind positions and separate corner indices."""
    def __init__(self, path, skinned=False):
        self.path = path
        data = path.read_bytes()
        if data[:4] != b'DOCB':
            raise ValueError(path)
        offset = 146 + struct.unpack_from('<H',data,52)[0]

        # Early yard props predate the extra four-byte header field.
        if struct.unpack_from('<I',data,offset)[0] > 65535:
            offset -= 4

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
        # Some rigid vehicles have extra weights past the last vertex.
        # A blended mesh can start with multiple influences instead.
        offset = data.index(struct.pack('<If',1,1),materials+110)-4
        if skinned:
            count = data.find(struct.pack('<I',len(self.v)),materials+80,offset)
            if count>=0:
                offset = count
        # Material slots can reuse an atlas with different paint flags.
        # Keep untextured helpers in place so face indices never shift.
        packet = data[materials:offset]
        slots = packet.split(b'\x3e\x51\x09\x97')[1:]
        if len(slots) != struct.unpack_from('<I',packet)[0]:
            raise ValueError(f'Unexpected material table in {path.name}')
        self.textures = []
        self.paint = []
        for slot in slots:
            texture = re.search(rb'([\w-]+\.tga)\0',slot,re.I)
            self.textures.append(path.parent/texture[1].decode().lower() if texture else None)
            # The third word following the filename enables team color.
            self.paint.append(struct.unpack_from('<I',slot,texture.end()+8)[0] if texture else 0)
        if skinned:
            self.read_skin(data,offset)
            return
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
        # Glass and the sniper's sight use a BGRA palette unsupported by
        # some TGA readers. Retain the sight's cutout around its red glow.
        w,h = struct.unpack_from('<HH',data,12)
        palette = np.frombuffer(data,dtype=np.uint8,count=1024,offset=18).reshape(256,4)
        pixels = np.frombuffer(data,dtype=np.uint8,count=w*h,offset=1042).reshape(h,w)
        return Image.fromarray(palette[pixels][:,:,[2,1,0,3]])
    return Image.open(path)


class Mesh:
    def __init__(self, team_paint=False):
        self.parts = defaultdict(lambda: defaultdict(list))
        self.team_paint = team_paint

    def painted(self, part):
        # Mixed files can reserve alpha for opacity on unlit effects.
        return self.team_paint if isinstance(self.team_paint, bool) else part in self.team_paint

    def add(self, part, model, groups, transform):
        # Convert +Z forward to GLES -Z and keep the winding consistent.
        painted = self.painted(part)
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
                extra = model.weights[v] if hasattr(model,'weights') else ()
                if painted:
                    extra = (*extra,model.paint[face[0]])
                tri.append((*point,*normal,*model.uv[t],*extra))
            a,b,c = np.array(tri)[:,:3]
            if np.dot(np.cross(b-a,c-a),tri[0][3:6]) < 0:
                tri.reverse()
            self.parts[part][texture].extend(tri)

    def save(self, path, scale=1, cutouts=False, rig=None, translucent=False, blended=(), layout=None, vehicle_parts=False):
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
            dtype = extra.pop('dtype','<u2' if kind=='SCALAR' else '<f4')
            raw = np.asarray(array,dtype=dtype).tobytes()
            doc['accessors'].append(dict(bufferView=view(raw),componentType={'<u2':5123,'u1':5121,'<f4':5126}[dtype],
                                         type=kind,count=len(array),**extra))
            return len(doc['accessors'])-1

        for name, batches in self.parts.items():
            primitives = []
            for texture, corners in batches.items():
                if texture not in materials:
                    png = BytesIO()
                    with load_texture(texture) as image:
                        alpha = cutouts and ('A' in image.getbands() or 'transparency' in image.info)
                        image.convert('RGBA' if alpha or translucent or texture in blended else 'RGB').save(png,'PNG')
                    i = len(materials)
                    materials[texture] = i
                    doc['images'].append(dict(bufferView=view(png.getvalue()),mimeType='image/png'))
                    doc['textures'].append(dict(source=i))
                    doc['materials'].append(dict(name=texture.stem,pbrMetallicRoughness=dict(baseColorTexture=dict(index=i))))
                    if texture in blended:
                        doc['materials'][-1].update(alphaMode='BLEND')
                    elif alpha:
                        doc['materials'][-1].update(alphaMode='MASK',alphaCutoff=0.48)
                rows, indices = np.unique(np.array(corners,dtype='<f4'),axis=0,return_inverse=True)
                if len(rows)>65535:
                    raise ValueError(f'Too many vertices in {name} / {texture.name}')
                xyz = rows[:,:3]*scale
                pos = accessor(xyz,'VEC3',min=xyz.min(0).tolist(),max=xyz.max(0).tolist())
                attrs = dict(POSITION=pos,NORMAL=accessor(rows[:,3:6],'VEC3'),TEXCOORD_0=accessor(rows[:,6:8],'VEC2'))
                if rig and not doc['meshes']:
                    attrs['JOINTS_0'] = accessor(rows[:,8:12],'VEC4',dtype='u1')
                    attrs['WEIGHTS_0'] = accessor(rows[:,12:16],'VEC4')
                if self.painted(name):
                    # One normalized byte per component. Identical masks
                    # share vertices and never split a draw or texture.
                    if not np.isin(rows[:,-1],(0,1)).all():
                        raise ValueError(f'Invalid team paint for {texture.name}')
                    if not np.all(rows[:,-1]):
                        color = np.full((len(rows),4),255,dtype='u1')
                        color[:,3] = rows[:,-1]*255
                        attrs['COLOR_0'] = accessor(color,'VEC4',dtype='u1',normalized=True)
                elif rows.shape[1]==11:
                    attrs['COLOR_0'] = accessor(rows[:,8:],'VEC3')
                primitives.append(dict(attributes=attrs,material=materials[texture],indices=accessor(indices.ravel(),'SCALAR')))
            if not layout:
                doc['nodes'].append(dict(name=name,mesh=len(doc['meshes'])))
            doc['meshes'].append(dict(primitives=primitives))
        if rig:
            rig.write_skeleton(doc,accessor,scale)
        if layout:
            layout(doc)
        if vehicle_parts:
            vehicle_equipment(doc, path.stem)
        doc['buffers'] = [dict(byteLength=len(blob))]
        header = json.dumps(doc,separators=(',',':')).encode()
        header += b' '*(-len(header)%4)
        path.write_bytes(struct.pack('<4s4I',b'glTF',2,28+len(header)+len(blob),len(header),0x4e4f534a)
                         +header+struct.pack('<I4s',len(blob),b'BIN\0')+blob)


def vehicle_equipment(doc, name):
    """Static meshes and editable sockets share one root, separate from the skin."""
    nodes = doc['nodes']
    roots = doc['scenes'][0]['nodes']
    parts = [i for i in roots if nodes[i]['name'] != 'vehicle']
    roots[:] = [i for i in roots if i not in parts] + [len(nodes)]
    nodes.append(dict(name='equipment', children=parts))

    def marker(label, point, half=None):
        parts.append(len(nodes))
        node = dict(name=label, translation=list(point))
        if half:
            node['scale'] = list(half)
        nodes.append(node)

    # In model space +Z points aft. Keep the outlets on the fixed chassis,
    # clear of moving wheels, blades, beds and the turret.
    outlets = {
        'tank': (1.31,1.26,3.98), 'jeep': (.62,.86,1.89),
        'bulldozer': (.74,1.46,2.25), 'dumptruck': (.92,1.53,2.45),
        'medic': (.62,1.28,2.25), 'halftrack': (.90,1.27,3.01),
        'dumdum': (.39,1.36,1.20),
    }
    if name in outlets:
        x,y,z = outlets[name]
        marker('Nitro.L', (-x,y,z))
        marker('Nitro.R', ( x,y,z))
    if name == 'bulldozer':
        marker('Exhaust', (-.17,3.46,-.32))
    elif name == 'dumptruck':
        marker('Intake', (-.05,4.38,-1.8))
    elif name == 'huey':
        marker('GunPivot', (0,.46,-2.94))
    elif name == 'jeep':
        marker('HullTop', (0,2,0))  # Open windscreen above the seat back.
    elif name == 'dumdum':
        marker('HullBottom', (0,0,0))  # Extend the hips to the boots.
    elif name == 'plane':
        # Leave air between wings and tail. The rotating prop uses its swept disk.
        marker('Body.Fuselage', (0,1.523,-.003), (.54,.905,4.655))
        marker('Body.Wing', (0,1.17,-1.32), (4.648,.16,1.2))
        marker('Body.Tail', (0,1.51,3.954), (1.757,.144,.53))
        marker('Rotor', (0,1.52,-4.123), (1.425,1.425,.117))


def vehicle(mesh, path, source, action, bones, *, offset=(0,0,0), units=1, scale=1):
    from rig import AnimatedModel

    # The first three joints are also the three Jolt wrecks. Apply the same
    # local offsets and scale as the existing game mesh to the animated pivots.
    rig = AnimatedModel(source.path,{action})
    rig.palette = np.asarray(bones)
    rig.root = 'vehicle'
    rig.bind[0,6:9] += offset
    rig.bind[:,6:9] *= units
    rig.inverse[:,:3,3] -= rig.inverse[:,:3,:3]@offset
    rig.inverse[:,:3,3] *= units
    _,keys = rig.clips[action]
    keys[:,0,6:9] += offset
    keys[:,:,6:9] *= units

    # Join the painted rigid pieces by material. Tracks keep their own UV
    # scroll, and wheels follow the distance travelled in the simulation.
    joined = Mesh(team_paint=True)
    pieces = ('base','turret','cannon','torso','right','left')
    for i,part in enumerate(pieces[:len(bones)]):
        for texture,corners in mesh.parts.pop(part).items():
            rows = joined.parts['body'][texture]
            rows.extend((*p[:8],i,0,0,0,1,0,0,0,p[8]) for p in corners)
    joined.parts.update(mesh.parts)
    joined.save(path,scale=scale,rig=rig,vehicle_parts=True)


def export_upgrades(art, output):
    # Both upgrades are attachments, authored in the mold's local space.
    # Move the garage mast a little inward to stay inside its footprint.
    mesh = Mesh(team_paint=True)
    mesh.add('barracks',Model(art/'army_barracks_mold_upgrade.god'),[0],
             lambda x,y,z:(x*.5,y*.5,z*.5))
    mesh.add('garage',Model(art/'army_garagemold_upgrade1.god'),[0],
             lambda x,y,z:((x+1.45)*.39,y*.39,(z+2.6)*.39))
    mesh.save(output/'upgrades.glb')


def export_reinforcements(art, output):
    # Separate tire tread and sidewalls share one axle. Omit the baked gunner. The
    # driver's real roster slot and moving gun belong to the simulation.
    half = Model(art/'army_halftrack.god')
    mesh = Mesh(team_paint=True)
    for part, groups in [('base',[1,11,13]),('turret',[2]),('cannon',[5]),
                         ('wheels',[7,8,9,10]),('tracks',[12,14])]:
        lift = .55 if part in ('turret','cannon') else 0
        mesh.add(part,half,groups,lambda x,y,z:(x+.405,y-.01+lift,z))
    vehicle(mesh,output/'halftrack.glb',half,'fire',[1,2,5],offset=(.405,-.01,0),scale=.76)

    # The toy robot's first material is a helper, before its face and fuse
    # textures. Keep the boots independent for walking and wreck physics.
    robot = Model(art/'army_dum_dum.god')
    mesh = Mesh(team_paint=True)
    for part, groups in [('base',[1]),('turret',[7]),('cannon',[8]),('torso',[2,6]),('right',[3]),('left',[4])]:
        mesh.add(part,robot,groups,lambda x,y,z:(x+.045,y,z))
    vehicle(mesh,output/'dumdum.glb',robot,'move',[1,7,8,2,3,4],offset=(.045,0,0),scale=.4)


def export_jeep(jeep, mount, output):
    mesh = Mesh(team_paint=True)
    # Discard the mine launcher and replace the solid windscreen with open rails.
    def place(x,y,z):
        return (.772*(x+.08),.772*(y+.03),.772*(z-.12))
    mesh.add('wheels',jeep,[5,7,10,12],place)
    chassis = np.isin(jeep.group[jeep.faces[:,1]], [13,14])
    jeep.components()
    jeep.faces = jeep.faces[chassis & (jeep.group[jeep.faces[:,1]] != 3)]
    mesh.add('base',jeep,np.unique(jeep.group),place)

    # Half-track group 3 is a seated gunner. Only keep the yoke and gun.
    # Center the yoke over the cargo bed and clear the windshield at full depression.
    for part, group in [('turret',2),('cannon',5)]:
        mesh.add(part,mount,[group],lambda x,y,z:(.77*(x+.4),.77*y+.64,.77*(z+.57)))

    cockpit(mesh,jeep)
    # Fit the 1.8-unit infantry rig. The finished hull spans 3.86 by 2.2.
    # The replacement mount follows the chassis. Steering and aiming are
    # controlled at runtime, independently of the original mine dispenser.
    vehicle(mesh,output/'jeep.glb',jeep,'move',[13,14,2],offset=(.08,.03,-.12),units=.772,scale=.84)


def cockpit(mesh, jeep, medic=False):
    # The cab and controls share the body's existing atlas and draw call.
    fittings = mesh.parts['base'][jeep.textures[0]]
    def rod(start, end, radius, sides=6, dark=False):
        a,b = np.array(start),np.array(end)
        axis = (b-a)/np.linalg.norm(b-a)
        u = np.cross(axis, (0,1,0) if abs(axis[1])<.9 else (1,0,0))
        u /= np.linalg.norm(u)
        v = np.cross(axis,u)
        uv = (17.5/128,107.5/128) if dark else (109.5/128,71.5/128)
        def triangle(p,q,r):
            normal = np.cross(q-p,r-p)
            normal /= np.linalg.norm(normal)
            fittings.extend((*point,*normal,*uv,0 if dark else 1) for point in (p,q,r))
        ring = [radius*(u*np.cos(t)+v*np.sin(t)) for t in np.arange(sides)*(2*np.pi/sides)]
        for p,q in zip(ring,ring[1:]+ring[:1]):
            triangle(a+p,a+q,b+q)
            triangle(a+p,b+q,b+p)
            triangle(a,a+q,a+p)
            triangle(b,b+p,b+q)

    if not medic:
        for x in (-.91,0,.91):
            rod((x,2.06,-.28),(x,3,-.04),.045)
        rod((-.94,3,-.04),(.94,3,-.04),.055)
        rod((-.94,2.13,-.27),(.94,2.13,-.27),.085)
        rod((0,1.65,1.52),(0,1.86,1.52),.61,12,True)
        rod((0,1.85,1.52),(0,2.55,1.52),.22,8)
        rod((0,2.41,1.52),(0,2.61,1.52),.49,12,True)
        for x in (-.45,.45):
            rod((x,1.48,.48),(x,1.93,.48),.32,8,True)

    # Both rigs have the same wheel relative to the driver's seat. Only
    # the open jeep has a final .84 scale applied by the vehicle exporter.
    center = np.array([-.405,2.092,-.131]) if medic else np.array([-.45,2.49,.04])
    scale = .84 if medic else 1
    rod(center+np.array([0,-.47,-.32])*scale,center,.046*scale,4,True)
    wheel = [center+np.array([.21*np.cos(t),.17*np.sin(t),-.15*np.sin(t)])*scale
             for t in np.arange(8)*np.pi/4]
    for a,b in zip(wheel,wheel[1:]+wheel[:1]):
        rod(a,b,.026*scale,3,True)
    rod(wheel[0],wheel[4],.025*scale,4,True)


def fighter(source, output):
    # The supplied Spitfire is a wreck. Each section was rolled and pitched
    # independently. Recover level axes from matching corners of the hull.
    model = Model(source/'resource/art/planewreck/resource_planewreckage.god')
    model.components()
    mesh = Mesh()
    v = model.v

    def frame(right, up):
        x = right/np.linalg.norm(right)
        z = np.cross(x,up)
        z /= np.linalg.norm(z)
        return np.array([x,np.cross(z,x),z])

    def part(group, transform, name='base'):
        def place(x,y,z):
            a,b,c = transform(x,y,z)
            return .34*a, 1.52+.34*b, .34*c
        mesh.add(name,model,[group],place)

    # Keep the spinner centered on the game's propeller axis. The ring
    # behind the cockpit also gives the eight matching points of the tail.
    nose = frame(v[68]-v[67],v[93]-v[67])
    tip = np.array([0.,0.,13.7])
    def fuselage(x,y,z):
        return tip+nose@([x,y,z]-v[1])
    part(0,fuselage)
    tail = frame(v[69]-v[37],v[23]-v[69])
    origin = v[[37,69,23,77]].mean(0)
    seam = fuselage(*v[[21,38,17,35]].mean(0))
    seam[0] = 0
    # The two broken rims have slightly different radii. Weld positions
    # while keeping each face's original normal and UV coordinates.
    fore = [80,3,38,17,41,0,35,21]
    aft = [11,76,69,23,111,14,77,37]
    v[aft] = origin+(np.array([fuselage(*v[i]) for i in fore])-seam)@tail
    part(10,lambda x,y,z: seam+tail@([x,y,z]-origin))

    # Mirror the undamaged wing and horizontal tailplane. The upright
    # fin already belongs to the tail, so discard the bent stabilizer.
    for side in (-1,1):
        part(7,lambda x,y,z: (side*(.65-.80*(x+3.3)-.60*(z-2.4)),y-1.55,-.60*(x+3.3)+.80*(z-2.4)+3.5))
        part(30,lambda x,y,z: (side*(.5*(8-x)+.866*(-10-z)+.3),y-.65,.866*(8-x)+.5*(z+10)-11.5),'cannon')

    # Reuse one intact blade, with three equal radii and 120 degree spacing.
    root = v[[61,123,177,182]].mean(0)
    prop = frame(v[117]-root,v[86]-v[63])
    span = 4.05/np.linalg.norm(v[117]-root)
    for angle in (0,2*np.pi/3,4*np.pi/3):
        def blade(x,y,z):
            u,w,d = prop@([x,y,z]-root)
            u = .14+span*u
            return np.cos(angle)*u-np.sin(angle)*w,np.sin(angle)*u+np.cos(angle)*w,12.38+d
        part(61,blade,'turret')
    mesh.save(output/'plane.glb',vehicle_parts=True)


def export_helicopter(heli, output):
    mesh = Mesh(team_paint=True)
    # The two animated hubs are also the two detachable wreck sections.
    for part, groups in [('base',[1]),('turret',[2]),('cannon',[3])]:
        mesh.add(part,heli,groups,lambda x,y,z:(.91*x,.91*(y-.31),.91*(z-.705)))

    # Reuse one of the two fixed side guns as a chin turret. Center the
    # breech at the local origin and widen the housing to meet the nose.
    heli.group[(heli.group==5) & (heli.v[:,0]<0)] = -1
    mesh.add('gun',heli,[5],lambda x,y,z:(1.9*(x-1.575),1.9*(y-1.755),.91*(z-1.59)))
    vehicle(mesh,output/'huey.glb',heli,'default',[1,2,3],offset=(0,-.31,-.705),units=.91)


def export_defenses(source, output):
    gun = Model(source/'army_aa_gun.god')
    for name, scale, split in [('guard_tower',.48,11.5), ('pillbox',.68,2.25)]:
        model = Model(source/('army_'+name+'.god'))
        mesh = Mesh(team_paint=True)
        # Keep complete triangles on either side of the deck or roof joint.
        faces = model.faces
        high = model.v[faces[:,1:4],1].min(axis=1) >= split
        for part, mask in [('base',~high), ('mount',high)]:
            model.faces = faces[mask]
            mesh.add(part,model,[0],lambda x,y,z: (scale*x,scale*y,scale*z))
        model.faces = faces
        if name=='guard_tower':
            # Clear the railing with the barrel while keeping the shield inside.
            model.v[(model.group==2) & (model.v[:,2]>3),2] = 5.4
            mesh.add('gun',model,[1,2],lambda x,y,z: (scale*x,scale*y,scale*z))
        else:
            # The pillbox only contains an invisible muzzle marker. Fit a
            # single scaled barrel from the twin gun through the firing slot.
            mesh.add('gun',gun,[5],lambda x,y,z: (.42*(x+.48),1.82+.42*(y-4.05),.62*z))
        mesh.save(output/(name+'.glb'))


def deposits(source, output):
    # Four low-poly sizes from the original harvestable resource family.
    mesh = Mesh(team_paint=True)
    for i in range(2,6):
        model = Model(source/'resource/art/blob'/f'resource_blob{i}.god')
        low, high = model.v.min(0), model.v.max(0)
        origin = (low+high)*.5
        origin[1] = 0
        width = max(high[0]-low[0],high[2]-low[2])
        scale = np.array([1/width,.23/high[1],1/width])
        mesh.add(f'blob{i}',model,np.unique(model.group),lambda *p:(np.array(p)-origin)*scale)
    mesh.save(output/'salvage.glb')


def fieldworks(art, output):
    # One sandbag emplacement spans the width of a four-unit building cell.
    for source, name, size in [('props/army_sandbag_wall_straight','wall',(4.12,1.65,1.95)),
                               ('army_mine','mine',(1.24,.33,1.08)),
                               ('army_gluemine','gluemine',(.58,1.66,.82)),
                               ('army_tackmine','tackmine',(1.95,1.14,2.45)),
                               ('army_barbwirepost','wirepost',(2.74,3.95,3.14))]:
        model = Model(art/(source+'.god'))
        low, high = model.v.min(0), model.v.max(0)
        origin = (low+high)*.5
        origin[1] = low[1]
        mesh = Mesh(team_paint=True)
        scale = np.array(size)/(high-low)
        mesh.add('base',model,np.unique(model.group),lambda *p:(np.array(p)-origin)*scale)
        mesh.save(output/(name+'.glb'))
    # Stretch two ribbons of the original wire texture between posts.
    # Tilt the upper one to keep the silhouette from the overhead camera.
    mesh = Mesh()
    strip = mesh.parts['wire'][art.parents[2]/'effects/art/fx_barbwire.tga']
    for y,tilt in ((.80,.08),(1.97,-.37)):
        for i in range(4):
            for u,v in ((0,0),(1,0),(1,1),(0,0),(1,1),(0,1)):
                strip.append(((i+u)/4-.5,y+.64-v*1.28,tilt*(v-.5),0,-tilt,1,u,v))
    mesh.save(output/'wire.glb',cutouts=True)


def tents(art, output):
    from rig import AnimatedModel

    # Door faces local -Z after Mesh.add. Keep the smaller shelter inside
    # one grid cell and the field clinic inside two cells per side.
    for source, name, size in [('army_tent_base', 'clinic', (5.4, 3.6, 6.6)),
                               ('army_tent', 'ammo_tent', (3.2, 2.5, 3.9))]:
        model = Model(art/(source+'.god'))
        low, high = model.v.min(0), model.v.max(0)
        origin = (low+high)*.5
        origin[1] = low[1]
        scale = np.array(size)/(high-low)
        mesh = Mesh()
        mesh.add('canvas',model,np.unique(model.group),lambda *p:(np.array(p)-origin)*scale)
        mesh.save(output/(name+'.glb'))


def convert(source, output):
    from door import export_door
    output.mkdir(parents=True,exist_ok=True)
    def army(name):
        return Model(source/'army/art'/('army_'+name+'.god'))

    from machinery import convert as convert_machinery
    convert_machinery(source/'army/art',output)
    export_defenses(source/'army/art',output)
    export_door(Mesh(),source.parents[1],output/'door.glb')
    tents(source.parents[1]/'worlds/yard.x/art/tent',output)
    fieldworks(source/'army/art',output)
    deposits(source,output)

    tank = army('tank')
    mesh = Mesh(team_paint=True)
    for part, groups in [('base',[1]),('tracks',[2,3]),('turret',[8]),('cannon',[7])]:
        mesh.add(part,tank,groups,lambda x,y,z:(x,y+.19,z))
    vehicle(mesh,output/'tank.glb',tank,'fire',[1,8,7],offset=(0,.19,0))

    export_upgrades(source/'army/art',output)
    export_reinforcements(source/'army/art',output)
    export_jeep(army('minejeep'),army('halftrack'),output)

    # Keep the first-aid cabin and panniers as detachable parts, in the
    # same three-node layout as the rest of the fleet.
    medic = army('medicjeep')
    mesh = Mesh(team_paint=True)
    for part, groups in [('base',[13]),('turret',[15]),('cannon',[14]),('wheels',[5,7,10,12])]:
        mesh.add(part,medic,groups,lambda x,y,z:(.70*(x+.08),.70*(y+.03),.70*(z+.17)))
    cockpit(mesh,medic,medic=True)
    vehicle(mesh,output/'medic.glb',medic,'move',[13,15,14],offset=(.08,.03,.17),units=.70)

    export_helicopter(army('chopper'),output)

    # Keep the bucket and axle independent of the cab. The roof gun
    # belongs to a different loadout, the collector is unarmed.
    truck = army('dumptruck')
    mesh = Mesh(team_paint=True)
    for part, groups in [('base',[3]),('turret',[16]),('cannon',[5]),('wheels',[7,9,12,14])]:
        mesh.add(part,truck,groups,lambda x,y,z:(.83*(x-.1),.83*(y+.17),.83*(z-.1)))
    mesh.add('cargo',army('dumptruck_plastic'),[0],lambda x,y,z:(.83*(x-.1),.83*(y+2.74),.83*(z-.1)))
    vehicle(mesh,output/'dumptruck.glb',truck,'move',[3,16,5],offset=(-.1,.17,-.1),units=.83)

    dozer = army('bulldozer')
    mesh = Mesh(team_paint=True)
    # Hull, blade arms and blade fit the existing three-piece vehicle rig.
    for part,groups in [('base',[1,2,3]),('tracks',[4,5]),('turret',[6]),('cannon',[7])]:
        mesh.add(part,dozer,groups,lambda x,y,z:(.72*x,.72*y,.72*(z-.8)))
    vehicle(mesh,output/'bulldozer.glb',dozer,'move',[1,6,7],offset=(0,0,-.8),units=.72)

    fighter(source,output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path,help='private workspace with the GOG app/ directory')
    parser.add_argument('output',type=Path,nargs='?',help='private staging directory, defaults to <root>/converted')
    parser.add_argument('--extract',action='store_true')
    args = parser.parse_args()
    if args.extract:
        app = args.root/'app'
        for file in app.rglob('*'):
            if file.suffix.lower() in ('.x','.x-e'):
                extract(file,args.root/'extracted'/file.relative_to(app))
    convert(args.root/'extracted/base.x/objects',args.output or args.root/'converted')
