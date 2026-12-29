"""Build the two independently positioned parts of the team beacon."""
from math import cos, sin, tau
from pathlib import Path
from range import Scene


def arrow():
    # Tip at the origin. The trim and facets multiply the selected team color.
    outer = [(0, 0), (3.6, 4), (1.65, 4), (1.65, 8), (-1.65, 8), (-1.65, 4), (-3.6, 4)]
    inner = [(0, .6), (2.66, 3.6), (1.25, 3.6), (1.25, 7.6),
             (-1.25, 7.6), (-1.25, 3.6), (-2.66, 3.6)]
    front = (0, 0, 1)
    for i in range(7):
        j = (i + 1) % 7
        rim = outer[i], outer[j], inner[j], inner[i]
        yield [(x, y, 0) for x, y in rim], front, (27, 27, 27)
    for sign, shade in [(1, 199), (-1, 255)]:
        for face in [[(0, .6), (2.66, 3.6), (1.25, 3.6), (0, 2.55)],
                     [(0, 2.55), (1.25, 3.6), (1.25, 7.6), (0, 7.6)]]:
            if sign < 0:
                face.reverse()
            yield [(sign*x, y, 0) for x, y in face], front, (shade,)*3


def ring():
    # Split the bands into short arcs so the runtime can drape them over hills.
    for i in range(48):
        a, b = i*tau/48, (i+1)*tau/48
        for r, s, shade in [(4.2, 4.36, 35), (4.36, 4.84, 255), (4.84, 5, 35)]:
            yield [(d*cos(t), 0, d*sin(t)) for t, d in [(a,r), (b,r), (b,s), (a,s)]], (0,1,0), (shade,)*3
        if i % 12 in (0, 11):
            yield [(d*cos(t), 0, d*sin(t)) for t, d in [(a,3.2), (b,3.2), (b,4.2), (a,4.2)]], (0,1,0), (255,)*3


if __name__ == '__main__':
    scene = Scene()
    parts = [scene.node(name, mesh=scene.mesh(name, faces)) for name, faces in
             [('Arrow', arrow()), ('Ring', ring())]]
    scene.write(Path(__file__).resolve().parents[1]/'assets/models/marker.glb', parts)
