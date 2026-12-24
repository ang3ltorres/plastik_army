"""Convert the local RTS infantry, including their weighted bone tracks, to GLB."""
from rts_assets import Mesh, Path, argparse, np
from rig import AnimatedModel
from driver import driver_pose

ACTIONS = ('move','default','idle','idle2','idle3','idle4','fire','prefire','postfire')
ROSTER = ('grunt','grenadier','minesweeper','bazooka','machinegunner','sniper','mortar','sarge','scorch')


def convert(source, output):
    output.mkdir(parents=True,exist_ok=True)
    for name in ROSTER:
        model = AnimatedModel(source/('army_'+name+'.god'),ACTIONS)
        head = np.isin(model.group,[i for i,n in enumerate(model.names) if n.endswith('_cerv')])
        scale = (2.00 if name=='sarge' else 1.80)/model.posed('default')[head,1].max()
        driver_pose(model,scale,name=='sarge')
        model.compact_palette()
        mesh = Mesh(team_paint=True)
        mesh.add('soldier',model,np.unique(model.group),lambda x,y,z:(x,y,z))
        mesh.save(output/('unit_'+name+'.glb'),scale=scale,rig=model,cutouts=True)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path)
    parser.add_argument('output',type=Path)
    args = parser.parse_args()
    convert(args.root/'extracted/base.x/objects/army/art',args.output)
