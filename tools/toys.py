"""Small, reusable vertex-colored models for the resource library."""
from math import cos, sin, tau
from pathlib import Path
import sys

from range import Scene, panel


def block(x, y, z, w, h, d, color):
    yield panel(x, z, w, d, y+h, color)
    corners = [(x,z), (x+w,z), (x+w,z+d), (x,z+d)]
    for i, (nx,nz) in enumerate(((0,-1), (1,0), (0,1), (-1,0))):
        a,b = corners[i]
        c,e = corners[(i+1)%4]
        yield [(a,y,b), (a,y+h,b), (c,y+h,e), (c,y,e)], (nx,0,nz), color


def brick():
    yield from block(-4, 0, -2, 8, 2, 4, (236, 143, 29))
    for x in (-3, -1, 1, 3):
        for z in (-1, 1):
            yield from block(x-.6, 2, z-.6, 1.2, .55, 1.2, (255, 194, 48))


white = (253, 245, 209)
ink = (33, 40, 65)
red = (237, 54, 62)
blue = (42, 142, 236)
yellow = (255, 196, 40)
mint = (62, 228, 197)


def drum(x, y, z, radius, height, color):
    # Twelve sides and a cap built from six pairs of triangles.
    def vertex(i, h):
        angle = i*tau/12
        return x+radius*cos(angle), y+h, z+radius*sin(angle)

    for i in range(12):
        mid = (i+.5)*tau/12
        yield [vertex(i,0), vertex(i,height), vertex(i+1,height), vertex(i+1,0)], (cos(mid),0,sin(mid)), color
    for i in range(0,12,2):
        yield [(x,y+height,z), vertex(i+2,height), vertex(i+1,height), vertex(i,height)], (0,1,0), color


def robot():
    yield from block(-2.1, 1.2, -1.5, 4.2, 3.1, 3, blue)
    yield from block(-2.3, 4.3, -1.6, 4.6, 2.6, 3.2, yellow)
    yield from block(-1.9, 4.9, 1.6, 3.8, 1.5, .15, ink)
    yield from block(-1.2, 2.3, 1.5, 2.4, 1.1, .1, white)
    for side in (-1, 1):
        yield from block(1.2*side-.85, 0, -1.4, 1.7, 1.2, 3.3, ink)
        yield from block(2.85*side-.7, 1.9, -1, 1.4, 2.2, 2, red)
        yield from block(side-.38, 5.3, 1.75, .76, .76, .12, mint)
    yield from drum(0, 6.9, 0, .18, .8, ink)
    yield from drum(0, 7.7, 0, .52, .7, red)


def racer():
    yield from block(-4, .65, -1.8, 8, 1.45, 3.6, blue)
    yield from block(-2.1, 2.1, -1.55, 3.6, 1.2, 3.1, ink)
    yield from block(-2.2, 3.3, -1.65, 3.8, .24, 3.3, blue)
    for x,y,width in ((-4,2.1,1.9), (-2.2,3.54,3.8), (1.5,2.1,2.5)):
        yield panel(x, -.47, width, .94, y+.02, white)
    for side in (-1, 1):
        yield from block(4, 1.32, side*1.14-.4, .12, .55, .8, yellow)
        # Rotate wheels about the X axis to face outwards.
        def rotate(p):
            return p[0], -side*p[2], side*p[1]
        for x in (-2.5, 2.5):
            for z,r,d,color in ((1.6,1,.65,ink), (2.25,.54,.08,white)):
                for quad,n,c in drum(x,z,-side,r,d,color):
                    yield list(map(rotate,quad)), rotate(n), c


def die():
    yield from block(-2.5, 0, -2.5, 5, 5, 5, red)
    for x,z in ((0,0), (-1.4,-1.4), (-1.4,1.4), (1.4,-1.4), (1.4,1.4)):
        yield from drum(x, 5, z, .48, .05, white)
    # Opposite faces add to seven. A single quad per side pip is enough.
    corners = [(-1,-1), (-1,1), (1,-1), (1,1)]
    for (nx,nz), pips in [((0,1), [(0,0)]), ((0,-1), corners+[(-1,0),(1,0)]),
                          ((1,0), [(-1,-1),(0,0),(1,1)]), ((-1,0), corners)]:
        for u,v in pips:
            quad = []
            for dx,dy in ((-1,-1),(1,-1),(1,1),(-1,1)):
                x = 1.35*u+.45*dx
                quad.append((2.52*nx+x*nz, 2.5+1.35*v+.45*dy, 2.52*nz-x*nx))
            yield quad, (nx,0,nz), white


def tokens():
    for i, color in enumerate((blue, red, mint, yellow)):
        x = .36 if i % 2 else -.36
        yield from drum(x, i, 0, 3, .82, color)
        yield from drum(x, i+.82, 0, 2.58, .18, white)
    yield from drum(.36, 4, 0, 2.12, .08, red)
    yield panel(.06, -1.23, .6, 2.46, 4.1, white)
    yield panel(-.32, -.9, .4, .5, 4.1, white)


def handheld():
    yield from block(-3, 0, -4, 6, 1.3, 8, (145, 89, 230))
    yield from block(-2.55, 1.3, -3.6, 5.1, .22, 4, ink)
    yield panel(-2.08, -3.17, 4.16, 3.12, 1.54, mint)
    yield from block(-1.9, 1.3, 1, .66, .35, 2.34, ink)
    for x in (-2.72,-1.24):
        yield from block(x, 1.3, 1.84, .82, .35, .66, ink)
    yield from drum(.96, 1.3, 2.55, .57, .4, yellow)
    yield from drum(2.12, 1.3, 1.64, .57, .4, red)


if __name__ == '__main__':
    directory = Path(sys.argv[1])
    directory.mkdir(parents=True, exist_ok=True)
    for toy in (brick, robot, racer, die, tokens, handheld):
        scene = Scene()
        name = toy.__name__
        scene.write(directory/(name+'.glb'), [scene.node(name, mesh=scene.mesh(name, toy()))])
