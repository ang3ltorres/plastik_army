"""Bake the ten locally supplied multiplayer maps in a separate staging directory."""
from functools import cache
import struct

from battlefields import by_key
from rts_assets import Mesh, Model, Path, argparse, np, re


missions = by_key


def rim_height(near):
    # A rounded planter. The last flat grid sample sits just under the
    # white trim, then the face descends to the ground over one cell.
    radius = np.hypot(12, max(0, near-40))
    return 5.22*(16-radius)/4


def garden_rim(vertices):
    # Place the outside lip and the foot of the skirt on the same grid
    # samples as the soil. Radial offsets keep the corner seams closed.
    coords = vertices[:,[0,2]]
    delta = coords - np.clip(coords,-40,40)
    radius = np.linalg.norm(delta,axis=1)
    lip = (radius>11) & (radius<13) & (vertices[:,1]>4.5)
    toe = (radius>13) & (radius<15) & (vertices[:,1]<.25)
    moved = lip | toe
    shift = np.where(lip,.36,np.where(radius<14,2.5,1.9))
    coords[moved] += delta[moved]*(shift[moved]/radius[moved])[:,None]
    vertices[:,[0,2]] = coords


# World coordinates have +Z north, eight units per square. Most boards
# are centered on the terrain. Recenter the offset kitchen counter, sand
# frame and garden on their playable area. Y is the local ground datum.
origins = {
    'hill': (8, 10, 0), 'hose': (0, 21.6, 0), 'bench': (-40, 100, 4),
    'dumdums': (0, 10, 0), 'eight': (16, 10, 0), 'romp': (0, -32.2, 0),
    'sandbox': (0, 10, 0), 'sixway': (0, -96.6, 0), 'doubles': (0, -76.5, 0),
    'train': (0, -27, 0),
}
# Dumdum Frenzy has no ordinary deposits. Its neutral supply stacks
# take the place of the original effectively unlimited starting bank.
supplies = {'crates_group': ('plastik',400), 'drum_group': ('energy',300),
            'jerrycans_group': ('energy',200)}


def definitions(path):
    for file in sorted(path.rglob('*.cfg')):
        for block in file.read_text(encoding='latin1').split('CreateObjectType("')[1:]:
            god = re.search(r'GodFile\("([^"]+)"', block)
            if god:
                yield block.split('"')[0].lower(), god[1].lower(), block


def resource_types(base):
    result = dict(supplies, gnome=('prop',0))
    for name, _, block in definitions(base/'base.x/objects/resource/configs'):
        kind = re.search(r'Resource\("(Plastic|Electricity)"',block)
        amount = re.search(r'Capacity\((\d+)\)',block)
        if kind and amount:
            result[name.split('.')[-1]] = ('energy' if kind[1]=='Electricity' else 'plastik',int(amount[1]))
    return result


def terrain_data(data, cells):
    """Skip the variable normal table, texture dictionary and decal transforms."""
    def word(pos):
        return struct.unpack_from('<I',data,pos)[0]

    if data[:4]!=b'DOCB' or word(52)!=17:
        raise ValueError('Unsupported terrain format')
    pos = 68 + word(64)*12
    textures = []
    for _ in range(word(pos)):
        pos += 4
        length = word(pos)
        textures.append(data[pos+4:pos+3+length].decode('ascii').lower())
        pos += length
    pos += 4
    overlays = [struct.unpack_from('<III',data,pos+4+i*16) for i in range(word(pos))]
    pos += 8+16*len(overlays)
    # Only the south and side borders are serialized. Repeat the last
    # vertex row to close the scenery skirt north of the playable area.
    tiles = np.ndarray((cells,cells+1,16),'u1',data,pos)
    if pos+tiles.size>52+word(48) or tiles[:,:,6].max()>=len(textures):
        raise ValueError('Invalid terrain layout')
    return textures, overlays, tiles


class Yard:
    def __init__(self, base, key):
        self.base = base
        self.key = key
        self.field = missions[key]
        self.mission = base/'missions/mp'/(self.field.source+'.x')
        config = (self.mission/'game.cfg').read_text(encoding='latin1')
        world = re.search(r'World\("([^"]+)"',config)[1].lower()
        self.world = base/'worlds'/(world+'.x')
        nx,nz = [int(s) for s in re.findall(r'CellMap[XZ]\((\d+)\)',config)]
        if nx!=nz or config.count('AvailablePlay(1)')!=len(self.field.pads):
            raise ValueError('Unexpected battlefield dimensions or start count')
        self.cells = nx
        dx,ground,dz = origins[key]
        self.origin = np.array([4*nx+2*dx, ground, 4*nx+2*dz])
        self.water = -1.55
        sources = [base/'base.x',self.world]
        configs = [base/'base.x/objects/resource/configs', self.world/'configs']
        if key=='dumdums':
            configs.append(base/'base.x/objects/army/configs')
        self.files = {p.name.lower():p for d in sources for p in sorted(d.rglob('*')) if p.is_file()}
        self.models = {name:path for cfg in configs for name,path,_ in definitions(cfg)}
        self.mesh = Mesh()
        self.toys = {}
        self.sites = []
        self.solid = []
        self.overhead = []

    @cache
    def model(self, kind):
        path = self.files[self.models[kind]]
        if path.stem in ('prop_bronto','prop_trex','prop_weed2_1anim','prop_weed2_2anim'):
            from rig import AnimatedModel
            model = AnimatedModel(path,set())
            del model.weights
        else:
            model = Model(path)
        # Planar shadows are blended decals in the original renderer.
        for i, texture in enumerate(model.textures):
            if not texture or 'shad' in texture.name:
                model.textures[i] = None
            elif not texture.exists():
                model.textures[i] = self.files[texture.name]
        return model

    def objects(self):
        for block in (self.mission/'objects.cfg').read_text(encoding='latin1').split('CreateObject("')[1:]:
            kind = block.split('"')[0].lower()
            # Ruleset-only objects (including the Hill objective fence)
            # and scripted armies are replaced by the Conquest deployment.
            if not (kind.startswith('resource.') or ('.prop.' in kind and not kind.startswith('koth.'))
                    or kind.split('.')[-1] in supplies):
                continue
            rows = re.findall(r'(?:Pos|Right|Up|Front)\((.*?)\)',block)[:4]
            p,r,u,f = [np.fromstring(s,sep=',') for s in rows]
            yield kind, (p-self.origin)*.5, np.array([r,u,f])

    def adjust(self, heights):
        if self.key=='hose':
            # Keep the ford floors shallow enough for infantry.
            heights = np.maximum(heights,self.water-.18)
            heights[np.abs(heights)<.32] = 0
        elif self.key=='hill':
            for j,i in np.ndindex(heights.shape):
                x,z = abs(i*4-256),abs(j*4-248)
                near,far = sorted((x,z))
                if far<=48:
                    heights[j,i] = 5.15 if far==48 else 5+0.32*(heights[j,i]-5)
                if far==52 and 16<near<=48:
                    heights[j,i] = rim_height(near)
                if near<=16 and 52<=far<=64:
                    heights[j,i] = 5.15*(64-far)/12
                if (near<=36 and 100<=far<=164) or abs(heights[j,i])<.32:
                    heights[j,i] = 0
        elif self.key!='bench':
            # Keep the terraces, but bring the ramps into the navigation
            # slope budget. The models stay full size on the new surface.
            heights *= {'romp':.52,'sixway':.52,'doubles':.36,'train':.65}.get(self.key, .8)
            heights[np.abs(heights)<.25] = 0
            # Level the deployment pads. Blend back into the surrounding
            # terrain beyond the HQ, both depot exits and the three grunts.
            z,x = np.indices(heights.shape)
            for px,pz,facing,_ in self.field.pads:
                dx = x*4+self.west-px
                dz = self.north-z*4-pz
                right,front = [(dz,dx),(-dx,dz),(-dz,-dx),(dx,-dz)][facing]
                edge = np.maximum(abs(right+6)-25,abs(front+2)-22)
                base = heights[round((self.north-pz)/4),round((px-self.west)/4)]
                heights += (base-heights)*np.clip(1-edge/18,0,1)
        return heights

    def terrain(self):
        names, overlays, tiles = terrain_data((self.mission/'terrain.blk').read_bytes(),self.cells)
        # Preserve the original common 125-vertex crop on the two garden maps.
        first = 2 if self.key=='hose' else 0
        n = 124 if self.key=='hose' else self.cells
        tiles = np.pad(tiles,((0,1),(0,0),(0,0)),'edge')[first:first+n+1,:n+1]
        self.west, self.north = -self.origin[0]/2, self.origin[2]/2-4*first
        h = tiles[:,:,:4].view('<f4')[:,:,0]
        self.raw = (h-float(self.origin[1]))*.5
        heights = self.adjust(self.raw.copy())
        dz,dx = np.gradient(heights.astype(float),4)
        normals = np.stack((-dx,np.ones_like(dz),dz),axis=-1)
        normals /= np.linalg.norm(normals,axis=2)[:,:,None]
        self.heights = heights = np.round(heights.astype(float), 6)
        textures = [self.world/'terrain'/name for name in names]
        colors = np.clip(tiles[:,:,14:11:-1].astype(float)/132,0.24,1.0)
        for j,i in np.ndindex((n,n)):
            kind = int(tiles[j,i,6])
            rotation = (int(tiles[j,i,5])//4)%4
            corners = []
            for u,v in [(0,0),(1,0),(1,1),(0,1)]:
                a,b = j+v,i+u
                position = (b*4+self.west,heights[a,b],self.north-a*4)
                for _ in range(rotation):
                    u,v = v,1-u
                # Source tiles run right to left. Mirror after rotation so
                # every corner of a path joins its neighbor.
                corners.append((*position,*normals[a,b],1-u,v,*colors[a,b]))
            # Split 152- and 156-square maps before the GLES index limit.
            batch = 'Terrain1' if n>125 and j>=n//2 else 'Terrain'
            triangles = self.mesh.parts[batch][textures[kind]]
            triangles.extend(corners[k] for k in (0,1,3,1,2,3))

    def height(self, x, z, raw=False):
        # Same triangle diagonal used by simplegl::HeightField.
        h = (self.raw if raw else self.heights)[::-1]
        n = len(h)-1
        u, v = (x-self.west)/4, (z-self.north)/4+n
        u,v = max(0,min(n,u)),max(0,min(n,v))
        i,j = min(int(u),n-1),min(int(v),n-1)
        a,b = u-i,v-j
        return ((1-max(a,b))*h[j,i] + max(0,a-b)*h[j,i+1] +
                max(0,b-a)*h[j+1,i] + min(a,b)*h[j+1,i+1])

    def creek(self):
        # Water is a cutout in the static batch. The banks hide the edges,
        # while tires and feet meet the bed via the ordinary height field.
        water = self.mesh.parts['Scenery0'][self.world/'art/engine_water.tga']
        for x in range(-256,240,16):
            for z in range(-48,48,16):
                for u,v in [(0,0),(0,1),(1,0),(1,0),(0,1),(1,1)]:
                    water.append((x+16*u,self.water,z+16*v,0,1,0,u,v))

    def track(self, name, points):
        # A single AABB around an elevated track would fence off the map.
        # Extract only the feet of the piers for ground movement. The deck
        # and carriages still stop projectiles and reserve building space.
        lo, hi = points.min(0), points.max(0)
        feet = np.unique(points[points[:,1]<lo[1]+.05],axis=0)
        while len(feet):
            near = np.linalg.norm(feet-feet[0],axis=1)<4
            center = feet[near].mean(0)
            center[1] += 2.65
            self.solid.append(('pier',center,np.array([1.25,2.65,1.25])))
            feet = feet[~near]
        deck = points[points[:,1]>lo[1]+5]
        if name=='trackraisedcurve':
            # Split the bend along the rail. Consecutive pieces share
            # their seam, leaving the inside of each corner open.
            angle = np.arctan2(np.abs(deck[:,2])-30,np.abs(deck[:,0])-30)
            seams = np.linspace(angle.min(),angle.max(),9)
            for start,end in zip(seams,seams[1:]):
                section = deck[(angle>=start-.06)&(angle<=end+.06)]
                a,b = section.min(0),section.max(0)
                self.overhead.append((name,(a+b)/2,(b-a)/2))
        else:
            a,b = deck.min(0),deck.max(0)
            self.overhead.append((name,(a+b)/2,(b-a)/2))

    def collider(self, name, points):
        lo,hi = points.min(0),points.max(0)
        center,half = (hi+lo)/2,.42*(hi-lo)
        if name.startswith('trackraised'):
            return self.track(name,points)
        if name.startswith('train'):
            self.overhead.append((name,center,(hi-lo)/2))
            return
        if self.key in ('hose','hill'):
            if not name.startswith(('tap','hose_','rock','doghouse','pot','basket','baseball','ball1','skateboard','plant','mushroom')):
                return
        elif name.startswith(('grass','weed','petunia','bush','burnt_grunt','bench_wall','sink-',
                              'wall','cabinet','kitchen_window','diorama','rocket',
                              'sandbox_edge','sandbox_corner','bowlspaghetti')):
            return
        elif name.startswith('tree'):
            # Leave room for troops under the canopy.
            half[0] = half[2] = 1.05
        elif min(half)<.35:
            return
        self.solid.append((name,center,half))

    def scenery_meshes(self):
        if self.key=='hose':
            self.creek()
        if self.key=='bench':
            # The thin lips of the inset sink should stop a player before
            # the fall. The floor below the counter is backdrop only.
            self.solid.append(('sink',np.array([2.,-6.,-20.]), np.array([26.,6.5,54.])))
        batches = {}
        for index,(kind,position,basis) in enumerate(self.objects()):
            model = self.model(kind)
            name = kind.split('.')[-1]
            if kind.startswith('resource.') or name=='gnome' or name in supplies:
                name = name.replace('-','_')
                if name not in self.toys:
                    self.toys[name] = Mesh()
                    self.toys[name].add(name,model,np.unique(model.group),lambda *p: np.array(p)*.5)
                self.sites.append((name,position[0],-position[2],np.arctan2(basis[0,2],basis[0,0])))
                continue
            if kind not in batches:
                template = Mesh()
                def shape(x,y,z):
                    if name=='edge-ramp2' and x>=-.21:
                        return (x*.73,(y-2)*.454+.08,z*.5)
                    if name.startswith('edge-'):
                        return (x*.5,(y-2)*.46+.08,z*.5)
                    return (x*.5,y*.5,z*.5)
                template.add(name,model,np.unique(model.group),shape)
                batches[kind] = {t:np.asarray(c) for t,c in template.parts[name].items()}

            target = self.mesh.parts['Scenery'+str(index%4 if name.startswith('grass') else 0)]
            mirror = np.diag([1,1,-1])
            transform = mirror@basis@mirror
            offset = position@mirror
            if self.key not in ('hill','hose','bench'):
                # Lengthen the uprights under the rails to fit loaded
                # trucks and turreted vehicles. The two stationary trains
                # sit square on their straights, including the tilted loco.
                if name.startswith('track'):
                    offset[1] += 33*.35
                elif name.startswith('train'):
                    sign = np.sign(offset[0])
                    offset[0] = sign*58
                    offset[1] = -33*.65+3.58+2.35
                    transform = np.diag([-sign,1,-sign])
                else:
                    x,_,z = offset
                    offset[1] += self.height(x,z)-self.height(x,z,raw=True)
            pts = []
            for texture,corners in batches[kind].items():
                array = corners.copy()
                array[:,:3] = array[:,:3]@transform+offset
                array[:,3:6] = array[:,3:6]@transform
                if self.key=='hill' and texture.stem in ('prop_edge1','prop_edge2'):
                    garden_rim(array)
                if name.startswith('track'):
                    array[:,1] += 2.35*np.clip((array[:,1]-offset[1]-.45)/2.57,0,1)
                if name.startswith('hose_'):
                    array[:,1] += 3.12*np.clip((array[:,2]+25)/5,0,1)
                target[texture].extend(array)
                pts.append(array[:,:3])
            self.collider(name,np.vstack(pts))

    def layout(self, doc):
        parts = dict(zip(self.mesh.parts, doc['meshes']))
        terrain = parts['Terrain']['primitives']
        if 'Terrain1' in parts:
            terrain.extend(parts['Terrain1']['primitives'])
        scenery = [p for i in reversed(range(4)) if f'Scenery{i}' in parts
                   for p in parts[f'Scenery{i}']['primitives']]
        doc['meshes'] = [dict(primitives=terrain,name='Terrain'),dict(primitives=scenery,name='Scenery')]
        nodes = doc['nodes'] = []
        roots = [0,1,2]
        doc['scenes'] = [dict(name=self.field.title, nodes=roots)]
        nodes.append(dict(name='Terrain', mesh=0))
        nodes.append(dict(name='Scenery', mesh=1))
        def collision_layer(title, boxes):
            markers = []
            nodes.append(dict(name=title,children=markers))
            for i,(name,center,half) in enumerate(boxes,1):
                markers.append(len(nodes))
                nodes.append(dict(name=f'Box {i:03} {name}', translation=center.round(5).tolist(),
                                  scale=half.round(5).tolist()))

        collision_layer('Collision',self.solid)
        if self.overhead:
            roots.append(len(nodes))
            collision_layer('Overhead',self.overhead)
        if self.key=='hose':
            roots.append(len(nodes))
            nodes.append(dict(name='Waterline', translation=[0,self.water,0]))
        roots.append(len(nodes))
        start = len(nodes)+1
        nodes.append(dict(name='Spawns', children=list(range(start,start+len(self.field.pads)))))
        for i,(x,z,_,_) in enumerate(self.field.pads):
            nodes.append(dict(name=f'{i} Home', translation=[x,self.height(x,z),z]))

    def save(self, output):
        output.mkdir(parents=True,exist_ok=True)
        self.terrain()
        self.scenery_meshes()
        self.mesh.save(output/(self.key+'.glb'),cutouts=True,layout=self.layout)
        resources = output/'resources'
        resources.mkdir(exist_ok=True)
        for name, toy in self.toys.items():
            toy.save(resources/(name+'.glb'), cutouts=True)
        self.save_layout(resources)

    def save_layout(self, resources):
        types = {k.replace('-','_'):v for k,v in resource_types(self.base).items()}
        sites = sorted(self.sites, key=lambda site: site[0]=='gnome')
        with (resources/(self.key+'.txt')).open('w') as layout:
            print('# Model X Z yaw kind amount',file=layout)
            for name,x,z,yaw in sites:
                print(name,float(x),float(z),round(float(yaw),5),*types[name],file=layout)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path,help='local workspace containing extracted/')
    parser.add_argument('output',type=Path,help='game asset staging directory')
    parser.add_argument('--map',choices=missions,help='default: rebuild all multiplayer fields')
    args = parser.parse_args()
    for key in ([args.map] if args.map else missions):
        Yard(args.root/'extracted',key).save(args.output)
