"""Select short local sound effects and English order responses for the demo."""
from tempfile import TemporaryDirectory
import shutil
import wave

from rts_assets import Path, argparse, extract, np

FX = ('dumptruck_collect','unload_plastic','barracks_finish','tank_death','mine-construct','mine_spotted',
      'largebuilding_death','smallbuilding_death')
GUNS = ('tank_fire','bazooka_fire','mortar_fire','mortar_exp','chopper_fire',
        'machinegun_fire','sarge_fire','sniper_fire','flame_fire','dumdum_explosion')
VOICES = ('grunt_move-0','grunt_move-1','grunt_attack-0','grunt_attack-1',
          'sarge_move-0','sarge_attack-1','scorch_move-0','scorch_attack-0','dumptruck_move-1','bulldozer_move-0','tank_move-1',
          'bulldozer_attacked-0','dumptruck_attacked-0')


def melee_sounds(source, output):
    """Cut the toy impacts offline. Each final clip plays through a single voice."""
    rate = 22050

    def read(name):
        with wave.open(str(source/(name+'.wav'))) as wav:
            if (wav.getframerate(),wav.getnchannels(),wav.getsampwidth())!=(rate,1,2):
                raise ValueError(f'Unexpected sample format in {name}')
            return np.frombuffer(wav.readframes(wav.getnframes()),'<i2')/32768.

    def write(name, length, peak, *layers):
        t = np.arange(round(rate*length))/rate
        audio = np.zeros_like(t)
        for clip,speed,gain,delay in layers:
            audio += gain*np.interp((t-delay)*speed*rate,np.arange(len(clip)),clip,left=0,right=0)
        audio -= audio.mean()
        audio *= np.minimum(t/.001,1)*np.minimum((length-t)/.060,1)**2
        audio = np.tanh(audio)
        audio *= peak/np.max(abs(audio))
        with wave.open(str(output/f'rts_melee_{name}.wav'),'wb') as wav:
            wav.setparams((1,2,rate,0,'NONE',''))
            wav.writeframes(np.rint(audio*32767).astype('<i2').tobytes())

    slide,smack,thump,click = map(read,('stat_slide','stat_smack','start_thump','menu_tock'))
    # Accelerate the slide so the air peaks just before contact. Keep
    # body hits low and give repeated barricade hits two dry, harder edges.
    write('swing',.195,.45,(slide,2.68,.9,0.))
    write('thud',.235,.90,(thump,1.15,.85,0.),(smack,.91,.60,.005))
    write('clack',.210,.94,(smack,1.36,1.,0.),(click,1.4,1.8,.002),(thump,1.42,.4,.008))
    write('knock',.226,.94,(smack,1.14,.9,0.),(click,.87,1.6,.008),(thump,1.19,.5,.003))


def convert(root, output):
    normal = {f'sound/army/fx/{name}.wav':name for name in FX}
    normal.update({f'sound/army/weapon/{name}.wav':name for name in GUNS})
    voices = {f'sounds/army/{name.split("_")[0]}/army.unit.{name}.wav':name for name in VOICES}
    voices['sounds/messages/narr_baseunderattack.wav'] = 'baseunderattack'
    output.mkdir(parents=True,exist_ok=True)
    # The private archive and its extracted source tree stay read-only.
    with TemporaryDirectory() as temporary:
        for archive, files in [('base.x',normal),('base.x-e',voices)]:
            folder = Path(temporary)/archive
            selected = set(files)
            if archive=='base.x':
                selected.update(f'sound/interface/{name}.wav' for name in
                                ('stat_slide','stat_smack','start_thump','menu_tock'))
            extract(root/'app'/archive,folder,selected)
            if archive=='base.x':
                melee_sounds(folder/'sound/interface',output)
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
