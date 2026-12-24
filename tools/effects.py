"""Build a local ordnance/effects atlas from the supplied RTS game data."""
from rts_assets import Mesh, Model, Path, argparse, np


def convert(root, output):
    base = root/'extracted/base.x'
    art, fx = base/'objects/army/art', base/'effects/art'
    mesh = Mesh(team_paint={'rocket','grenade','shell'})
    # Normalize forward to -Z. The bomb's fins make a good rocket tail.
    for name, source, size in (('rocket','bomb1',(.30,.30,1.24)),
                               ('grenade','grenade',(.27,.31,.45)),
                               ('shell','mortar_shell',(.20,.20,.69))):
        model = Model(art/f'army_{source}.god')
        low, high = model.v.min(0), model.v.max(0)
        scale = np.array(size)/(high-low)
        mesh.add(name,model,[0],lambda *v:(np.array(v)-(high+low)*.5)*scale)

    # Normalize horizontal radius to one, preserving the ground plane.
    for name, source, radius in (('dome','geo_explosion_trans',8.),('ring','ringexplosion',5.),
                                 ('fireball','geo_explosion',8.),('spikes','spikyexplosion',8.6)):
        model = Model(fx/f'fx_{source}.god')
        if name=='spikes':
            # The source uses a flat material. Reuse one bright texel for
            # the untextured star, whose UVs all point to the same corner.
            model.textures[0] = fx/'fx_geo_explosion.tga'
        mesh.add(name,model,[0],lambda *v:np.array(v)/radius)

    for name in ('smoke','flame_explosion','lightflare','flamethrower','crater','ring','grenadedebris'):
        face = mesh.parts['shock' if name=='ring' else name][fx/f'fx_{name}.tga']
        for x,y in [(-1,-1),(1,-1),(1,1),(1,1),(-1,1),(-1,-1)]:
            face.append((x,y,0,0,0,1,.5+x*.5,.5-y*.5))
    output.mkdir(parents=True,exist_ok=True)
    mesh.save(output/'ordnance.glb',translucent=True)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path)
    parser.add_argument('output',type=Path)
    args = parser.parse_args()
    convert(args.root,args.output)
