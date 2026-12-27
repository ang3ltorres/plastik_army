"""Build an animated four-piece door with the supplied Army Men RTS crate metal."""
from pathlib import Path
import sys

import numpy as np


class Door:
    # Centre X, width, height and depth in metres, in skin order.
    boxes = ((-5.2,1.6,3.37,1.68), (5.2,1.6,3.37,1.68),
             (-2.2,4.4,2.75,.88), (2.2,4.4,2.75,.88))

    def write_skeleton(self, doc, accessor, scale):
        doc['nodes'][0]['skin'] = 0
        doc['scenes'][0]['nodes'].append(1)
        doc['nodes'].append(dict(name='Frame', children=[2,3,4,5]))
        bind = np.tile(np.eye(4),(4,1,1))
        names = ('Left post','Right post','Left pane','Right pane')
        for i,(x,_,height,_) in enumerate(self.boxes):
            center = [x,height/2,0]
            doc['nodes'].append(dict(name=names[i],translation=center))
            bind[i,3,:3] = -np.array(center)
        doc['skins'] = [dict(skeleton=1,joints=[2,3,4,5],inverseBindMatrices=accessor(bind,'MAT4'))]

        # Each pane slides sideways, then retracts inside its post. Even
        # a freestanding door needs no extra wall or space behind it.
        doc['animations'] = []
        times = accessor(np.linspace(0,.6,13),'SCALAR',dtype='<f4',min=[0],max=[.6])
        t = np.linspace(0,1,13)
        travel = t*t*(3-2*t)
        for name,keys in (('Open',travel),('Close',travel[::-1])):
            samplers, channels = [], []
            for i,sign in enumerate((-1,1)):
                inner = keys*4.56
                outer = np.minimum(4.4+inner,5.92)
                pos = [(sign*x,1.375,0) for x in (inner+outer)/2]
                size = [(x,1,1) for x in (outer-inner)/4.4]
                for path,values in (('translation',pos),('scale',size)):
                    channels.append(dict(sampler=len(samplers),target=dict(node=4+i,path=path)))
                    samplers.append(dict(input=times,output=accessor(values,'VEC3'),interpolation='LINEAR'))
            doc['animations'].append(dict(name=name,channels=channels,samplers=samplers))

    def save(self, mesh, texture, output):
        # Keep a single draw. The rims and hardware come from UVs on the
        # 128x128 crate atlas, so every part needs just twelve triangles.
        batch = mesh.parts['Door'][texture]
        faces = ((4,5,7,6),(1,0,2,3),(5,1,3,7),(0,4,6,2),(2,6,7,3),(0,1,5,4))
        for joint,(x,width,height,depth) in enumerate(self.boxes):
            vertices = np.array([(x+width*(.5 if i&1 else -.5),height if i&2 else 0,
                                  depth*(.5 if i&4 else -.5)) for i in range(8)])
            for face in faces:
                a,b,c,_ = vertices[list(face)]
                normal = np.cross(b-a,c-a)
                normal /= np.linalg.norm(normal)
                left,right = (8,41) if joint<2 else (27,85)
                if normal[1]:
                    left,right = 31,81
                elif normal[0] and joint>=2:
                    left,right = 94,110
                uv = np.array(((left,55),(right,55),(right,3),(left,3)))/128
                for k in (0,1,2,2,3,0):
                    batch.append((*vertices[face[k]],*normal,*uv[k],joint,0,0,0,1,0,0,0))
        mesh.save(output,rig=self)


def export_door(mesh, extracted, output):
    Door().save(mesh,extracted/'base.x/objects/army/art/props/army_crate.tga',output)


if __name__=='__main__':
    from rts_assets import Mesh
    assets = Path(__file__).resolve().parents[1]/'assets'
    extracted = Path(sys.argv[2]) if len(sys.argv)>2 else assets/'ripp/army_men_rts/extracted'
    export_door(Mesh(), extracted, Path(sys.argv[1]) if len(sys.argv)>1 else assets/'models/door.glb')
