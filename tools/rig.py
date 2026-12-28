"""Read the local DOCB skeletons and share one uniformly sampled glTF writer."""
import re
import struct

import numpy as np

from rts_assets import Model


def matrix(key):
    # DOCB uses WXYZ quaternions and row vectors.
    w,x,y,z = key[2:6]
    out = np.eye(4)
    out[:3,:3] = [[1-2*y*y-2*z*z,2*(x*y+z*w),2*(x*z-y*w)],
                  [2*(x*y-z*w),1-2*x*x-2*z*z,2*(y*z+x*w)],
                  [2*(x*z+y*w),2*(y*z-x*w),1-2*x*x-2*y*y]]
    out[:3,3] = key[6:9]
    return out


class AnimatedModel(Model):
    def __init__(self, path, clips=None):
        self.selected = clips
        self.palette = None
        self.root = None
        super().__init__(path, skinned=True)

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
        if len(self.weights)<len(self.v):
            raise ValueError('Missing vertex influences')
        self.weights = self.weights[:len(self.v)]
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
            if self.selected is None or name in self.selected:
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
        # Factory process tracks have no FPS. Their clock is production progress.
        return times/(fps or frames), keys

    def posed(self, clip, frame=0):
        world = np.array([matrix(k) for k in self.clips[clip][1][frame]])
        for i,p in enumerate(self.parents[1:],1):
            world[i] = world[p]@world[i]
        skin = world@self.inverse
        if self.palette is not None:
            skin = skin[self.palette]
        matrices = (skin[self.weights[:,:4].astype(int)]*self.weights[:,4:,None,None]).sum(1)
        return (matrices@np.c_[self.v,np.ones(len(self.v))][:,:,None])[:,:3,0]

    def write_skeleton(self, doc, accessor, scale):
        write_skin(doc, accessor, scale, self.names, self.parents, self.bind, self.inverse, self.clips,
                   self.palette, self.root)

    def compact_palette(self):
        # Keep helper nodes in the animation hierarchy, but only allocate
        # per-frame matrices for joints that influence the visible mesh.
        if self.palette is not None:
            return
        indices = self.weights[:,:4]
        active = self.weights[:,4:]>0
        self.palette = np.unique(indices[active]).astype(int)
        indices[active] = np.searchsorted(self.palette,indices[active])
        indices[~active] = 0


def write_skin(doc, accessor, scale, names, parents, bind, inverse, clips, joints=None, root=None):
    doc['nodes'][0]['skin'] = 0
    scene = doc['scenes'][0]['nodes']
    if root:
        # Keep the skinned mesh and all its joints in one selectable subtree.
        # Other root meshes (wheels, tracks, payload) stay independent.
        scene[0] = len(doc['nodes'])
        doc['nodes'].append(dict(name=root,children=[0,len(doc['nodes'])+1]))
    else:
        scene.append(len(doc['nodes']))
    first = len(doc['nodes'])
    for i,name in enumerate(names):
        children = [j+first for j,p in enumerate(parents) if p==i]
        joint = dict(name=name,translation=(bind[i,6:9]*[scale,scale,-scale]).tolist(),
                     rotation=(bind[i,[3,4,5,2]]*[1,1,-1,1]).tolist())
        if children:
            joint['children'] = children
        doc['nodes'].append(joint)
    convert = np.diag([scale,scale,-scale,1])
    if joints is None:
        joints = np.arange(len(inverse))
    inv = convert@inverse[joints]@np.linalg.inv(convert)
    ibm = accessor(inv.transpose(0,2,1),'MAT4')
    doc['skins'] = [dict(joints=(joints+first).tolist(),inverseBindMatrices=ibm,skeleton=first)]
    doc['animations'] = []
    for name,(times,keys) in clips.items():
        samplers,channels = [],[]
        time = accessor(times,'SCALAR',dtype='<f4',min=[0.],max=[float(times[-1])])
        for joint in range(len(bind)):
            pos = keys[:,joint,6:9]*[scale,scale,-scale]
            rot = keys[:,joint,[3,4,5,2]]*[1,1,-1,1]
            for path,values,kind in [('translation',pos,'VEC3'),('rotation',rot,'VEC4')]:
                rest = doc['nodes'][joint+first][path]
                if np.abs(values-rest).max()<.00001:
                    continue
                channels.append(dict(sampler=len(samplers),target=dict(node=joint+first,path=path)))
                samplers.append(dict(input=time,output=accessor(values,kind)))
        # A held rest pose can exactly equal the bind pose on every joint
        # (the paratrooper). Keep one translation so glTF retains the clip.
        if not channels and name=='default':
            rest = np.tile(doc['nodes'][first]['translation'], (len(times),1))
            channels.append(dict(sampler=0,target=dict(node=first,path='translation')))
            samplers.append(dict(input=time,output=accessor(rest,'VEC3')))
        if channels:
            doc['animations'].append(dict(name=name,samplers=samplers,channels=channels))
