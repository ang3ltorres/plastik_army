"""Bake the locally supplied 4koth.x mission. Keep all output in private assets/."""
from functools import cache

from rts_assets import Mesh, Model, Path, argparse, np, re


class Yard:
    def __init__(self, base):
        self.base = base
        self.world = base/'worlds/yard.x'
        self.mission = base/'missions/mp/4koth.x'
        self.files = {p.name.lower():p for d in [base/'base.x',base/'mods/ruleset/koth.x',self.world]
                      for p in sorted(d.rglob('*')) if p.is_file()}
        self.surface = Mesh()
        self.scenery = Mesh()
        self.gates = Mesh()
        self.resources = Mesh()
        self.sites = []
        self.solid = []

    @cache
    def model(self, kind):
        name = kind.split('.')[-1]
        if kind.startswith('yard.'):
            config = self.world/'configs'/('obj_prop_'+name+'.cfg')
            filename = re.search(r'GodFile\("([^"]+)"',config.read_text()).group(1)
        elif kind.startswith('resource.'):
            item = dict(watergun='waterpistol',watchdigital='watch_digital',megarobo='giant_robo')
            filename = 'resource_'+item.get(name,name)+'.god'
        else:
            filename = 'prop_'+name.replace('blocko','bloko')+'.god'
        model = Model(self.files[filename.lower()])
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
            if not kind.startswith(('yard.prop.','resource.','koth.prop.')):
                continue
            rows = re.findall(r'(?:Pos|Right|Up|Front)\((.*?)\)',block)[:4]
            p,r,u,f = [np.fromstring(s,sep=',') for s in rows]
            yield kind, (p-[512,10,496])*.5, np.array([r,u,f])

    def terrain(self):
        # A yard cell has four 32-bit words. The height and tint belong to
        # its south-west vertex. The tile index and orientation cover the quad.
        data = (self.mission/'terrain.blk').read_bytes()
        if data[:4] != b'DOCB' or len(data)<1435+124*125*16:
            raise ValueError('Unsupported yard heightfield')
        names = re.findall(rb'[A-Za-z_0-9-]+\.tga',data[:1435])
        tiles = np.ndarray((124,125,16),'u1',data,1435)
        h = np.ndarray((124,125),'<f4',data,1435,strides=(2000,16))
        self.heights = heights = np.pad((h-10)*.5,((0,1),(0,0)),'edge')
        tint = np.pad(tiles[:,:,14:11:-1].astype(float),((0,1),(0,0),(0,0)),'edge')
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
            triangles = self.surface.parts['yard'][textures[kind]]
            triangles.extend(corners[k] for k in (0,1,3,1,2,3))

    def scenery_meshes(self):
        batches = {}
        for index,(kind,position,basis) in enumerate(self.objects()):
            model = self.model(kind)
            name = kind.split('.')[-1]
            # The four garden gnomes are removable PLASTIK. Never bake
            # them into either the scenery batch or its permanent blockers.
            if kind.startswith('resource.') or name=='gnome':
                if name not in self.resources.parts:
                    self.resources.add(name,model,np.unique(model.group),lambda *p: np.array(p)*.5)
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

            if kind.startswith('koth.'):
                target = self.gates.parts['fence']
            else:
                # Bound the per-primitive indices used by the GLES loader.
                target = self.scenery.parts['yard'+str(index%4 if name.startswith('grass') else 0)]
            mirror = np.diag([1,1,-1])
            transform = mirror@basis@mirror
            pts = []
            for texture,corners in batches[kind].items():
                array = corners.copy()
                array[:,:3] = array[:,:3]@transform+position@mirror
                array[:,3:6] = array[:,3:6]@transform
                target[texture].extend(array)
                pts.append(array[:,:3])
            # Only substantial props affect routes. Grass, petals and paper
            # stay permeable so they cannot trap a unit or absorb a shot.
            if name.startswith(('rock','doghouse','pot','basket','baseball','skateboard','ball1','plant','mushroom')):
                pts = np.vstack(pts)
                lo,hi = pts.min(0),pts.max(0)
                half = .42*(hi-lo)
                self.solid.append((*((hi+lo)/2), *half))

    def save(self, output):
        output.mkdir(parents=True,exist_ok=True)
        self.terrain()
        self.scenery_meshes()
        for tag,mesh in [('ground',self.surface),('scenery',self.scenery),('gates',self.gates),('salvage',self.resources)]:
            mesh.save(output/('hill_'+tag+'.glb'),cutouts=True)
        with (output/'hill.yard').open('w') as file:
            print('YARD2 125 125 -256 -248 4',file=file)
            np.savetxt(file,self.heights[::-1],fmt='%.6f')
            print(len(self.solid),file=file)
            for row in self.solid:
                print(*(round(float(n),5) for n in row),file=file)
            print(len(self.sites),file=file)
            # Keep the existing harvest order IDs stable.
            for name,*row in sorted(self.sites,key=lambda s:s[0]=='gnome'):
                print(name,*(round(float(n),5) for n in row),file=file)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path,help='local workspace containing extracted/')
    parser.add_argument('output',type=Path,help='private game asset directory')
    args = parser.parse_args()
    Yard(args.root/'extracted').save(args.output)
