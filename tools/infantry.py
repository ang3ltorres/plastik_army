"""Convert the local RTS infantry, including their weighted bone tracks, to GLB."""
from rts_assets import Mesh, Model, Path, argparse, np
from rig import AnimatedModel
from driver import driver_pose
from melee import melee_clips

ACTIONS = ('move','default','idle','idle2','idle3','idle4','fire','prefire','postfire')
ROSTER = ('grunt','grenadier','minesweeper','bazooka','machinegunner','sniper','mortar','sarge','scorch','radio','paratroop')
# These gestures stay in place. Campaign jumps and wounded falls move the
# character away from its collision body and have no equivalent here.
REPLIES = {'grunt': ('attention','sir'), 'sarge': ('wave','bark'), 'scorch': ('whatwegonna','game'),
           'radio': ('preprocess',)}


def convert(source, output):
    output.mkdir(parents=True,exist_ok=True)
    for name in ROSTER:
        replies = REPLIES.get(name,())
        model = AnimatedModel(source/('army_'+name+'.god'),ACTIONS+replies)
        if name in ('radio','paratroop'):
            # The two reinforcement rigs number only a few limb markers.
            # Canonical names let the seat fitter and ragdoll use both.
            model.names = [joint.removesuffix('01') for joint in model.names]
        for index,clip in enumerate(replies):
            model.clips[f'select{index}_{clip}'] = model.clips.pop(clip)
        head = np.isin(model.group,[i for i,n in enumerate(model.names) if n.endswith('_cerv')])
        scale = (2.00 if name=='sarge' else 1.80)/model.posed('default')[head,1].max()
        driver_pose(model,scale,name=='sarge')
        melee_clips(model,scale,name)
        model.compact_palette()
        mesh = Mesh(team_paint=True)
        mesh.add('soldier',model,np.unique(model.group),lambda x,y,z:(x,y,z))
        mesh.save(output/('unit_'+name+'.glb'),scale=scale,rig=model,cutouts=True)


    # Keep the full authored descent. Ground troops switch to their
    # lighter fighting rig once the canopy has dropped away.
    drop = AnimatedModel(source/'army_paratrooper.god',('land',))
    drop.compact_palette()
    chute = Mesh(team_paint=True)
    chute.add('landing',drop,np.unique(drop.group),lambda x,y,z:(x,y,z))
    chute.save(output/'parachute.glb',scale=.37,rig=drop,cutouts=True)

    # Put the lens, not the center of the handle, on the strike axis.
    art = Mesh()
    glass = Model(source/'prop_magglass_interface.god')
    art.add('lens',glass,[0],lambda x,y,z:(x,y,z+4))
    art.add('bomb',Model(source/'army_bomb1.god'),[0],lambda x,y,z:(.32*x,.32*y,.32*z))
    art.save(output/'air_support.glb',blended=[source/'prop_magglass_glass.tga'])


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path)
    parser.add_argument('output',type=Path)
    args = parser.parse_args()
    convert(args.root/'extracted/base.x/objects/army/art',args.output)
