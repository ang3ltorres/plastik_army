"""Select short local sound effects and English order responses for the demo."""
from rts_assets import Path, argparse, extract
import shutil

FX = ('dumptruck_collect','unload_plastic','barracks_finish','tank_death','mine-construct','mine_spotted',
      'largebuilding_death','smallbuilding_death')
GUNS = ('tank_fire','bazooka_fire','mortar_fire','mortar_exp','chopper_fire',
        'machinegun_fire','sarge_fire','sniper_fire','flame_fire','dumdum_explosion')
VOICES = ('grunt_move-0','grunt_move-1','grunt_attack-0','grunt_attack-1',
          'sarge_move-0','sarge_attack-1','scorch_move-0','scorch_attack-0','dumptruck_move-1','bulldozer_move-0','tank_move-1',
          'bulldozer_attacked-0','dumptruck_attacked-0')


def convert(root, output):
    normal = {f'sound/army/fx/{name}.wav':name for name in FX}
    normal.update({f'sound/army/weapon/{name}.wav':name for name in GUNS})
    normal['sound/interface/goal.wav'] = 'gates'
    voices = {f'sounds/army/{name.split("_")[0]}/army.unit.{name}.wav':name for name in VOICES}
    voices['sounds/messages/narr_baseunderattack.wav'] = 'baseunderattack'
    output.mkdir(parents=True,exist_ok=True)
    for archive, files in [('base.x',normal),('base.x-e',voices)]:
        folder = root/'extracted'/archive
        extract(root/'app'/archive,folder,files)
        for source,name in files.items():
            dst = output/f'rts_{name}.wav'
            shutil.copyfile(folder/source,dst)
            print(dst.name, dst.stat().st_size)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path)
    parser.add_argument('output',type=Path)
    args = parser.parse_args()
    convert(args.root,args.output)
