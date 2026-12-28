"""Bake the locally supplied multiplayer yards. Keep all output in private assets/."""
from functools import cache

from rts_assets import Mesh, Model, Path, argparse, np, re


# Both missions use 8 source units per cell. Crop only the unplayable
# border of the larger field so both share the same GLES and navigation grid.
missions = {
    'hill': ('4koth', 'King of the Hill', 1435, 124),
    'hose': ('4hose', 'A Hose Too Far', 1355, 128),
}


def resource_types(base):
    # Source files, rather than model names, determine stock and currency.
    result = {}
    for path in (base/'base.x/objects/resource/configs').glob('*/*.cfg'):
        text = path.read_text(encoding='latin1')
        name = re.search(r'CreateObjectType\("resource\.([^"]+)",\s*"Source"',text)
        if not name:
            continue
        kind = re.search(r'Resource\("(Plastic|Electricity)"',text)
        amount = re.search(r'Capacity\((\d+)\)',text)
        if kind and amount:
            result[name[1]] = ('energy' if kind[1]=='Electricity' else 'plastik',int(amount[1]))
    return result


class Yard:
    def __init__(self, base, key):
        self.base = base
        self.world = base/'worlds/yard.x'
        self.key = key
        self.water = -1.55
        name, self.title, self.offset, self.cells = missions[key]
        self.mission = base/'missions/mp'/(name+'.x')
        self.origin = [512,21.6,512] if key=='hose' else [512,10,496]
        self.files = {p.name.lower():p for d in [base/'base.x',self.world]
                      for p in sorted(d.rglob('*')) if p.is_file()}
        self.mesh = Mesh()
        self.toys = {}
        self.sites = []
        self.solid = []

    @cache
    def model(self, kind):
        name = kind.split('.')[-1]
        if kind.startswith('yard.'):
            config = self.world/'configs'/('obj_prop_'+name+'.cfg')
            filename = re.search(r'GodFile\("([^"]+)"',config.read_text()).group(1)
        elif kind.startswith('resource.'):
            item = dict(lamp='gardenlamp',watergun='waterpistol',watchdigital='watch_digital',megarobo='giant_robo')
            filename = 'resource_'+item.get(name,name)+'.god'
        else:
            raise ValueError('Unsupported yard object '+kind)
        path = self.files[filename.lower()]
        if name=='weed2_1':
            # The moving weed has blended joints. Bake its bind pose.
            from rig import AnimatedModel
            model = AnimatedModel(path,set())
            del model.weights
        else:
            model = Model(path)
        # Planar shadows are blended decals in the original renderer.
        for i, texture in enumerate(model.textures):
            if not texture or 'shadow' in texture.name or 'shad' in texture.name:
                model.textures[i] = None
            elif not texture.exists():
                model.textures[i] = self.files[texture.name]
        return model

    def objects(self):
        for block in (self.mission/'objects.cfg').read_text().split('CreateObject("')[1:]:
            kind = block.split('"')[0]
            if not kind.startswith(('yard.prop.','resource.')):
                continue
            rows = re.findall(r'(?:Pos|Right|Up|Front)\((.*?)\)',block)[:4]
            p,r,u,f = [np.fromstring(s,sep=',') for s in rows]
            yield kind, (p-self.origin)*.5, np.array([r,u,f])

    def terrain(self):
        # A yard cell has four 32-bit words. The height and tint belong to
        # its south-west vertex. The tile index and orientation cover the quad.
        data = (self.mission/'terrain.blk').read_bytes()
        width = self.cells+1
        if data[:4] != b'DOCB' or len(data)<self.offset+self.cells*width*16:
            raise ValueError('Unsupported yard heightfield')
        names = re.findall(rb'[A-Za-z_0-9-]+\.tga',data[:self.offset])
        first = (self.cells-124)//2
        tiles = np.ndarray((self.cells,width,16),'u1',data,self.offset)[first:first+125,:125]
        if len(tiles)==124:
            tiles = np.pad(tiles,((0,1),(0,0),(0,0)),'edge')
        h = tiles[:,:,:4].view('<f4')[:,:,0]
        heights = (h-self.origin[1])*.5
        tint = tiles[:,:,14:11:-1].astype(float)
        if self.key=='hose':
            # Keep the ford floors shallow enough for infantry. Raise the
            # bed just below the surface to avoid submerging an FPS camera.
            heights = np.maximum(heights,self.water-.18)
            heights[np.abs(heights)<.32] = 0
        else:
            # Keep the authored berms and summit. Match the four paired wooden
            # ramps with gentler collision slopes that fit the game capsules.
            for j,i in np.ndindex(heights.shape):
                x,z = abs(i*4-256),abs(j*4-248)
                near,far = sorted((x,z))
                if far<=48:
                    heights[j,i] = 5.15 if far==48 else 5+0.32*(heights[j,i]-5)
                if near<=16 and 52<=far<=64:
                    heights[j,i] = 5.15*(64-far)/12
                if (near<=36 and 100<=far<=164) or abs(heights[j,i])<.32:
                    heights[j,i] = 0

        dz,dx = np.gradient(heights.astype(float),4)
        normals = np.stack((-dx,np.ones_like(dz),dz),axis=-1)
        normals /= np.linalg.norm(normals,axis=2)[:,:,None]
        # Keep the original collision precision on the visible vertices.
        self.heights = heights = np.round(heights.astype(float), 6)
        textures = [self.world/'terrain'/n.decode().lower() for n in names]
        # Bring the source's baked light and painted paths into GLES' range.
        colors = np.clip(tint/132,0.24,1.0)
        for j,i in np.ndindex((124,124)):
            kind = int(tiles[j,i,6])
            rotation = (int(tiles[j,i,5])//4)%4
            corners = []
            for u,v in [(0,0),(1,0),(1,1),(0,1)]:
                a,b = j+v,i+u
                position = (b*4-256,heights[a,b],248-a*4)
                for _ in range(rotation):
                    u,v = v,1-u
                corners.append((*position,*normals[a,b],u,v,*colors[a,b]))
            # Same diagonal as simplegl::HeightField (minimum X,Z to maximum).
            triangles = self.mesh.parts['Terrain'][textures[kind]]
            triangles.extend(corners[k] for k in (0,1,3,1,2,3))

    def creek(self):
        # Water is a cutout in the static batch. The banks hide the edges,
        # while tires and feet meet the bed via the ordinary height field.
        water = self.mesh.parts['Scenery0'][self.world/'art/engine_water.tga']
        for x in range(-256,240,16):
            for z in range(-48,48,16):
                for u,v in [(0,0),(0,1),(1,0),(1,0),(0,1),(1,1)]:
                    water.append((x+16*u,self.water,z+16*v,0,1,0,u,v))

    def scenery_meshes(self):
        if self.key=='hose':
            self.creek()
        batches = {}
        for index,(kind,position,basis) in enumerate(self.objects()):
            model = self.model(kind)
            name = kind.split('.')[-1]
            # Gnomes are static props with a fitted multi-box collider.
            # Preserve their transforms without registering a supply.
            if kind.startswith('resource.') or name=='gnome':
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

            # Bound the per-primitive indices used by the GLES loader.
            target = self.mesh.parts['Scenery'+str(index%4 if name.startswith('grass') else 0)]
            mirror = np.diag([1,1,-1])
            transform = mirror@basis@mirror
            pts = []
            for texture,corners in batches[kind].items():
                array = corners.copy()
                array[:,:3] = array[:,:3]@transform+position@mirror
                array[:,3:6] = array[:,3:6]@transform
                if name.startswith('hose_'):
                    # Float the submerged coil on the shallower channel.
                    # Blend along the bank elbow, keeping both seams joined.
                    array[:,1] += 3.12*np.clip((array[:,2]+25)/5,0,1)
                target[texture].extend(array)
                pts.append(array[:,:3])
            # Only substantial props affect routes. Grass, petals and paper
            # stay permeable so they cannot trap a unit or absorb a shot.
            if name.startswith(('tap','hose_','rock','doghouse','pot','basket','baseball','skateboard','ball1','plant','mushroom')):
                pts = np.vstack(pts)
                lo,hi = pts.min(0),pts.max(0)
                half = .42*(hi-lo)
                self.solid.append((name, (hi+lo)/2, half))

    def height(self, x, z):
        # Project starts onto the same two triangles used by HeightField.
        u, v = (x+256)/4, (z+248)/4
        i, j = int(u), int(v)
        a, b = u-i, v-j
        h = self.heights[::-1]
        return ((1-max(a,b))*h[j,i] + max(0,a-b)*h[j,i+1] +
                max(0,b-a)*h[j+1,i] + min(a,b)*h[j+1,i+1])

    def layout(self, doc):
        parts = dict(zip(self.mesh.parts, doc['meshes']))
        # Keep the original cutout draw order across the four index batches.
        scenery = [p for i in reversed(range(4)) for p in parts.pop(f'Scenery{i}')['primitives']]
        parts['Scenery'] = dict(primitives=scenery)
        meshes = doc['meshes'] = []
        for name, part in parts.items():
            meshes.append(dict(part, name=name))
        ids = {m['name']:i for i,m in enumerate(meshes)}
        nodes = doc['nodes'] = []
        roots = [0,1,2]
        doc['scenes'] = [dict(name=self.title, nodes=roots)]
        nodes.append(dict(name='Terrain', mesh=ids['Terrain']))
        nodes.append(dict(name='Scenery', mesh=ids['Scenery']))
        blockers = []
        nodes.append(dict(name='Collision', children=blockers))
        # Empty transforms mark solid boxes without adding visible triangles.
        for i,(name,center,half) in enumerate(self.solid,1):
            blockers.append(len(nodes))
            nodes.append(dict(name=f'Box {i:03} {name}', translation=center.round(5).tolist(),
                              scale=half.round(5).tolist()))

        if self.key=='hose':
            roots.append(len(nodes))
            nodes.append(dict(name='Waterline', translation=[0,self.water,0]))
            # Shift each home inward from its source spawn region to
            # fit both the HQ and depot on the four-meter building grid.
            homes = [(-120,114),(144,-110),(-122,-112),(146,112)]
            roots.append(len(nodes))
            start = len(nodes)+1
            nodes.append(dict(name='Spawns', children=list(range(start,start+4))))
            for i,(x,z) in enumerate(homes):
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
        types = resource_types(self.base)
        types['gnome'] = ('prop', 0)
        sites = sorted(self.sites, key=lambda site: site[0]=='gnome')
        with (resources/(self.key+'.txt')).open('w') as layout:
            print('# Model X Z yaw kind amount',file=layout)
            for name,x,z,yaw in sites:
                print(name,float(x),float(z),round(float(yaw),5),*types[name],file=layout)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path,help='local workspace containing extracted/')
    parser.add_argument('output',type=Path,help='private game asset directory')
    parser.add_argument('--map',choices=missions,help='default: rebuild both maps')
    args = parser.parse_args()
    for key in ([args.map] if args.map else missions):
        Yard(args.root/'extracted',key).save(args.output)
