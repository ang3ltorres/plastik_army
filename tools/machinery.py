"""Keep the local RTS machinery in one skinned draw per material, including debris."""
import numpy as np

from rig import AnimatedModel, write_skin
from rts_assets import Mesh


class Machine:
    """Rigid joints double as breakaway parts. A slash attaches detail to a part."""
    def __init__(self, names, origin=(0,0,0)):
        self.mesh = Mesh(team_paint=True)
        self.origin = np.array(origin)
        self.names = names.split()
        self.drives = {}
        self.used = set()

    def drive(self, model, **bones):
        for joint, bone in bones.items():
            self.drives[self.names.index(joint)] = (model,model.names.index(bone))

    def add(self, model, parts, *, shells=False, overrides=None, stretch=1):
        # The exported static base often contains several disconnected objects
        # on one joint. Shell numbers are their lowest vertex in the local GOD.
        groups = model.group.copy()
        if shells:
            model.components()
        slots = np.full(len(groups),-1)
        for name, ids in parts.items():
            slots[np.isin(model.group,ids)] = self.names.index(name)
        for bone, name in (overrides or {}).items():
            slots[groups==bone] = self.names.index(name)
        # Keep all three corners, including triangles crossing the flag joints.
        if np.any(np.ptp((slots[model.faces[:,1:4]]>=0).astype(int),axis=1)):
            raise ValueError('A part selection cuts through a triangle')
        model.group = slots
        model.weights = np.zeros((len(slots),8))
        model.weights[:,0], model.weights[:,4] = slots,1
        self.used.update(slots[slots>=0])
        # The HQ ramp contains two collapsed faces with no valid normals.
        # Leave them out so the useful corners stay indexed and smoothly lit.
        faces = model.faces
        a,b,c = model.v[faces[:,1:4]].transpose(1,0,2)
        model.faces = faces[np.linalg.norm(np.cross(b-a,c-a),axis=1)>1.e-8]
        self.mesh.add('base',model,range(len(self.names)),lambda *p: np.array(p)*stretch-self.origin)
        model.faces = faces
        model.group = groups

    def write_skeleton(self, doc, accessor, scale):
        count = len(self.names)
        names = self.names.copy()
        parents = [-1]+[0]*(count-1)
        # Include intermediate pivots in the node hierarchy only. The shader
        # palette needs no slots for helpers that carry no geometry.
        drives = self.drives.copy()
        joints = {source:i for i,source in drives.items()}
        def connect(i):
            model, bone = drives[i]
            p = model.parents[bone]
            if p<=0:
                return
            if (model,p) not in joints:
                helper = len(names)
                joints[model,p] = helper
                drives[helper] = model,p
                names.append(model.names[p])
                parents.append(0)
                connect(helper)
            parents[i] = joints[model,p]
        for i in self.drives:
            connect(i)

        bind = np.zeros((len(names),12))
        bind[:,2] = 1
        bind[0,6:9] = -self.origin
        inverse = np.tile(np.eye(4),(count,1,1))
        clips = {}
        for i,(model,bone) in drives.items():
            bind[i] = model.bind[bone]
            if i<count:
                inverse[i] = model.inverse[bone]
            for name in model.clips:
                clips[name] = None
        inverse[:,:3,3] += inverse[:,:3,:3]@self.origin

        for name in clips:
            tracks = [(i,model.clips[name][0],model.clips[name][1][:,bone])
                      for i,(model,bone) in drives.items() if name in model.clips]
            # Combine independent loops at the fastest track rate.
            rate = max((len(t)-1)/t[-1] for _,t,_ in tracks)
            spans = [round(t[-1]*rate) for _,t,_ in tracks]
            frames = int(np.lcm.reduce(spans))
            times = np.arange(frames+1)/rate
            keys = np.tile(bind,(frames+1,1,1))
            for (i,t,track),span in zip(tracks,spans):
                if span==frames and len(track)==len(times):
                    keys[:,i] = track
                    continue
                phase = (np.arange(frames+1)%span)/rate
                for c in range(2,9):
                    keys[:,i,c] = np.interp(phase,t,track[:,c])
                rot = keys[:,i,2:6]
                rot /= np.linalg.norm(rot,axis=1)[:,None]
            clips[name] = times,keys
        write_skin(doc,accessor,scale,names,parents,bind,inverse,clips)

    def save(self, path, scale, blended=()):
        if self.used!=set(range(len(self.names))):
            raise ValueError(f'Missing part in {path}')
        self.mesh.save(path,scale=scale,rig=self,blended=blended)


def headquarters(art, output):
    hq = AnimatedModel(art/'army_hq_1.god')
    pump = AnimatedModel(art/'army_hq_2.god')
    dish = AnimatedModel(art/'army_hq_3.god')
    # The three GODs share a local frame. Keep separate complete rigs so an
    # unpurchased attachment has neither animated joints nor wreck bodies.
    flag = {i:f'Mast/Flag{i-8}' for i in range(9,13)}
    for level, filename in enumerate(('hq.glb','hq2.glb','hq3.glb'),1):
        parts = 'Platform Can Mast Panel Pump'
        if level==3:
            parts += ' Tower Dish'
        rig = Machine(parts+' '+' '.join(flag.values())+
                      (' Pump/Beam Pump/Front Pump/Back' if level>=2 else ''))
        rig.add(hq,{'Platform':[91], 'Can':[0,9,150,176], 'Mast':[140,158],
                    'Panel':[180], 'Pump':[188]},shells=True,overrides=flag)
        rig.drive(hq,Mast='Bone01',**{name:hq.names[i] for i,name in flag.items()})
        if level>=2:
            # The low perimeter rails stay with the platform on breakup.
            rig.add(pump,{'Platform':[0,43,78], 'Pump':[28], 'Pump/Beam':[110],
                          'Pump/Front':[122], 'Pump/Back':[134]},shells=True)
            rig.drive(pump,**{'Pump/Beam':'Line03','Pump/Front':'NGon10','Pump/Back':'NGon12'})
        if level==3:
            rig.add(dish,{'Tower':[0,6],'Dish':[26,42]},shells=True)
            rig.drive(dish,Dish='RADAR_DISH')
        rig.save(output/filename,.345,blended=[art/'army_hq_door_shadow.tga'])


def factories(art, output):
    mold = AnimatedModel(art/'army_barracks_mold.god')
    rig = Machine('Platform Press Hopper LeftMold Hose TallStack ShortStack RightMold Reservoir')
    rig.add(mold,{'Platform':[0], 'Press':[41,83,107,164], 'Hopper':[119], 'LeftMold':[182,194],
                  'Hose':[266], 'TallStack':[29], 'ShortStack':[95], 'RightMold':[224,236],
                  'Reservoir':[178]},shells=True)
    rig.drive(mold,LeftMold='right_claw02',RightMold='left_claw02',Reservoir='plastic_dump')
    rig.save(output/'barracks.glb',.5)

    garage = AnimatedModel(art/'army_garagemold.god')
    # The airfield borrows only the low deck. Its rotating radar and mast
    # are the third HQ attachment, already in the correct local space.
    tower = AnimatedModel(art/'army_hq_3.god')
    # Keep five physical sections. Changing their count changes the random
    # impulses of subsequent casualties and the locations of their salvage.
    rig = Machine('Platform Tower Dish Bearing Feed')
    rig.add(garage,{'Platform':[2]},stretch=np.array([.39,.04,.39])/.34)
    parts = {'Tower':[6],'Dish':[26],'Bearing':[0],'Feed':[42]}
    rig.add(tower,parts,shells=True)
    rig.drive(tower,Dish='RADAR_DISH',Feed='RADAR_DISH')
    rig.save(output/'airfield.glb',.34)

    # Stand the same radar on the ground without the airfield deck. Use
    # the static foot as the origin so the dish keeps its authored pivot.
    tower.components()
    mast = tower.v[tower.group==6]
    center = (mast.min(0)+mast.max(0))*.5
    center[1] = mast[:,1].min()
    rig = Machine('Tower Dish Bearing Feed',center)
    rig.add(tower,parts,shells=True)
    rig.drive(tower,Dish='RADAR_DISH',Feed='RADAR_DISH')
    rig.save(output/'radar.glb',.39)

    # Fit the original stroke, overshoot and bounce to our taller vehicles.
    # Extend both guides to stay inside the pillars at full lift.
    x,y,_ = garage.v.T*.39
    garage.v[(garage.group==3) & (np.abs(x)>3) & (y<2),1] = .60/.39
    rest = garage.bind[3,7]
    stroke = garage.clips['postprocess1'][1][-1,3,7]-rest
    for _,keys in garage.clips.values():
        keys[:,3,7] = rest+(keys[:,3,7]-rest)*3.7/(stroke*.39)
    rig = Machine('Platform Pillars Press Press/Melt')
    rig.add(garage,{'Platform':[34], 'Pillars':[0,2,14,60,74], 'Press':[92,98,110,134], 'Press/Melt':[232]},
            shells=True)
    rig.drive(garage,Press='garage_press',**{'Press/Melt':'melted_plastic'})
    rig.save(output/'garage.glb',.39)


def depot(art, output):
    model = AnimatedModel(art/'army_resource_depot.god')
    low, high = model.v.min(0),model.v.max(0)
    origin = (low+high)*.5
    origin[1] = low[1]
    scale = 12/(high[0]-low[0])
    # The truck's tilted full load reaches 5.05 m above the deck foundation.
    # Shorten the metal bell beneath the pipe, retaining the 1.55 m stroke.
    bell = (model.group==1) & (model.v[:,1]*scale<9)
    model.v[bell,1] = 7.05/scale+.62*(model.v[bell,1]-model.v[bell,1].min())
    rig = Machine('Platform Motor Nozzle Blender Melt Tube LeftPost RightPost',origin)
    rig.add(model,{'Platform':[76], 'Motor':[44,52], 'Nozzle':[134,146], 'Blender':[164,208,276],
                   'Melt':[256], 'Tube':[327], 'LeftPost':[0,12,115], 'RightPost':[22,34,96]},shells=True)
    rig.drive(model,Nozzle='VACUM',Blender='BLENDER',Melt='BLENDER_Plastic_melt')
    rig.save(output/'generator.glb',scale,blended=[art/'army_res_depot_glass.tga'])


def antiaircraft(art, output):
    gun = AnimatedModel(art/'army_aa_gun.god')
    # Discard the baked operator. Let the cradle pitch with both barrels.
    gun.v[gun.group==1,1] *= 1.35
    rig = Machine('Platform Stand Left Right Stand/Chamber',(.025,0,0))
    rig.add(gun,{'Platform':[1],'Stand':[2],'Stand/Chamber':[4],'Left':[5],'Right':[7]})
    rig.drive(gun,Left='Gun_Left',Right='Gun_Right',**{'Stand/Chamber':'Gun_Chamber'})
    rig.save(output/'turret.glb',.7)


def convert(art, output):
    output.mkdir(parents=True,exist_ok=True)
    headquarters(art,output)
    factories(art,output)
    depot(art,output)
    antiaircraft(art,output)
