"""Convert the local RTS infantry, including their weighted bone tracks, to GLB."""
from rts_assets import Mesh, Model, Path, argparse, np, re, struct

ROSTER = ('grunt','grenadier','minesweeper','bazooka','machinegunner','sniper','mortar','sarge','scorch')


def matrix(key):
    # DOCB uses WXYZ quaternions and row vectors.
    w,x,y,z = key[2:6]
    out = np.eye(4)
    out[:3,:3] = [[1-2*y*y-2*z*z,2*(x*y+z*w),2*(x*z-y*w)],
                  [2*(x*y-z*w),1-2*x*x-2*z*z,2*(y*z+x*w)],
                  [2*(x*z+y*w),2*(y*z-x*w),1-2*x*x-2*y*y]]
    out[:3,3] = key[6:9]
    return out


class Infantry(Model):
    def read_skin(self, data, offset):
        def unpack(fmt):
            nonlocal offset
            value = struct.unpack_from('<'+fmt,data,offset)
            offset += struct.calcsize('<'+fmt)
            return value[0] if len(value)==1 else value

        def floats(count, width):
            nonlocal offset
            array = np.frombuffer(data,'<f4',width*count,offset).reshape(count,width)
            offset += 4*width*count
            return array.astype(float)

        self.weights = np.zeros((unpack('I'),8))
        for row in self.weights:
            count = unpack('I')
            if not 1<=count<=4:
                raise ValueError('Unsupported bone count')
            for j,(w,bone) in enumerate(sorted([unpack('fH') for _ in range(count)],reverse=True)):
                row[j],row[4+j] = bone,w
            row[4:] /= row[4:].sum()
        self.group = self.weights[:,0].astype(int)
        floats(unpack('I'),4)  # face planes
        self.inverse = floats(unpack('I'),16).reshape(-1,4,4).transpose(0,2,1)
        self.bind = floats(unpack('I'),12)
        # Recover parents using the authored local rest transforms. Bone indices
        # are in preorder, but a rig can add sockets, fingers and weapon pivots.
        world = np.linalg.inv(self.inverse)
        self.parents = [-1]
        for i,key in enumerate(self.bind[1:],1):
            diff = np.linalg.norm(self.inverse[:i]@world[i]-matrix(key),axis=(1,2))
            self.parents.append(int(np.argmin(diff)))
        self.clips = {}
        for _ in range(unpack('I')):
            n = unpack('H')
            name = unpack(str(n)+'s').rstrip(b'\0').decode()
            flags,frames,_,fps,*rest = unpack('I12f')
            pose = floats(unpack('I'),12)
            tracks = []
            for _ in range(unpack('I')):
                bone,span,count = unpack('IfI')
                tracks.append((bone,floats(count,12)))
            if name in ('move','default','idle','fire','prefire','postfire','sir','wave'):
                self.clips[name] = self.sample(pose,tracks,frames,fps)
        self.names = ['']*len(self.bind)
        for m in re.finditer(rb'([A-Za-z0-9_.-]{2,})\x00',data[offset:]):
            at = offset+m.end()
            if at+4>len(data):
                continue
            joint, = struct.unpack_from('<I',data,at)
            length, = struct.unpack_from('<H',data,offset+m.start()-2)
            if joint<len(self.bind) and length==len(m[0]):
                self.names[joint] = m[1].decode()
        if not all(self.names):
            raise ValueError('Missing joint label')

    def sample(self, pose, tracks, frames, fps):
        # Resample sparse tracks offline. Matching the engine's uniform time
        # grid makes sampling a pose O(joints) with no key searches in-game.
        times = np.linspace(0,frames,max(2,round(frames)+1))
        keys = np.tile(pose,(len(times),1,1))
        for joint,track in tracks:
            for flag,channels in [(1,range(6,9)),(2,range(2,6))]:
                valid = (track.astype('<f4')[:,1].view('<u4') & flag)!=0
                data = track[valid].copy()
                if not len(data):
                    continue
                if flag==2:
                    for j in range(1,len(data)):
                        if data[j,2:6]@data[j-1,2:6]<0:
                            data[j,2:6] *= -1
                for c in channels:
                    keys[:,joint,c] = np.interp(times,data[:,0],data[:,c])
        rotations = keys[:,:,2:6]
        rotations /= np.linalg.norm(rotations,axis=2)[:,:,None]
        return times/fps, keys

    def posed(self, clip, frame=0):
        world = np.array([matrix(k) for k in self.clips[clip][1][frame]])
        for i,p in enumerate(self.parents[1:],1):
            world[i] = world[p]@world[i]
        skin = world@self.inverse
        matrices = (skin[self.weights[:,:4].astype(int)]*self.weights[:,4:,None,None]).sum(1)
        return (matrices@np.c_[self.v,np.ones(len(self.v))][:,:,None])[:,:3,0]

    def write_skeleton(self, doc, accessor, scale):
        doc['nodes'][0]['skin'] = 0
        doc['scenes'][0]['nodes'].append(1)
        for i,name in enumerate(self.names):
            children = [j+1 for j,p in enumerate(self.parents) if p==i]
            joint = dict(name=name,translation=(self.bind[i,6:9]*[scale,scale,-scale]).tolist(),
                         rotation=(self.bind[i,[3,4,5,2]]*[1,1,-1,1]).tolist())
            if children:
                joint['children'] = children
            doc['nodes'].append(joint)
        convert = np.diag([scale,scale,-scale,1])
        inv = convert@self.inverse@np.linalg.inv(convert)
        ibm = accessor(inv.transpose(0,2,1),'MAT4')
        doc['skins'] = [dict(joints=list(range(1,len(inv)+1)),inverseBindMatrices=ibm,skeleton=1)]
        doc['animations'] = []
        for name,(times,keys) in self.clips.items():
            samplers,channels = [],[]
            time = accessor(times,'SCALAR',dtype='<f4',min=[0.],max=[float(times[-1])])
            for joint in range(len(self.bind)):
                pos = keys[:,joint,6:9]*[scale,scale,-scale]
                rot = keys[:,joint,[3,4,5,2]]*[1,1,-1,1]
                for path,values,kind in [('translation',pos,'VEC3'),('rotation',rot,'VEC4')]:
                    bind = doc['nodes'][joint+1][path]
                    if np.abs(values-bind).max()<.00001:
                        continue
                    channels.append(dict(sampler=len(samplers),target=dict(node=joint+1,path=path)))
                    samplers.append(dict(input=time,output=accessor(values,kind)))
            doc['animations'].append(dict(name=name,samplers=samplers,channels=channels))


def convert(source, output):
    output.mkdir(parents=True,exist_ok=True)
    for name in ROSTER:
        model = Infantry(source/('army_'+name+'.god'),skinned=True)
        mesh = Mesh(team_paint=True)
        mesh.add('soldier',model,np.unique(model.group),lambda x,y,z:(x,y,z))
        head = np.isin(model.group,[i for i,n in enumerate(model.names) if n.endswith('_cerv')])
        scale = (2.00 if name=='sarge' else 1.80)/model.posed('default')[head,1].max()
        mesh.save(output/('unit_'+name+'.glb'),scale=scale,rig=model,cutouts=True)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path)
    parser.add_argument('output',type=Path)
    args = parser.parse_args()
    convert(args.root/'extracted/base.x/objects/army/art',args.output)
