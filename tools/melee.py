"""Bake short, in-place melee actions for the eleven supplied infantry rigs."""
from dataclasses import dataclass

import numpy as np

from driver import align, quaternion, unit
from rig import matrix


@dataclass(frozen=True)
class Strike:
    # World-space weapon wrist in metres, then pitch, yaw and roll in
    # degrees relative to the authored carry. Source rigs face +Z.
    guard: tuple
    contact: tuple
    both: bool = False
    left: bool = False
    weight: float = 1.
    # Some of the carry poses sit well behind the capsule centre.
    advance: float = .08
    twist: float = -26.


# A stock check, rising shove, off-hand jab, low sweep, shoulder ram,
# overhead chop, reverse check, folded tube, pistol whip and right cross.
SWINGS = {
    'grunt': Strike((.42,1.34,.15,-24,-38,8), (.04,1.30,1.09,9,-107,12), True),
    'auto': Strike((.26,.96,-.03,22,-13,-21), (.12,1.21,.91,4,-22,-12),True,advance=.03),
    'grenadier': Strike((-.31,1.35,.19,-38,7,22), (-.04,1.34,1.15,-61,13,41), left=True,weight=.8),
    'minesweeper': Strike((.47,1.15,-.05,-28,32,-15), (.14,1.15,.70,-40,-54,17),True,advance=0.),
    'bazooka': Strike((.36,1.56,-.06,-12,8,-8), (.22,1.31,.65,13,-17,3),weight=1.25,advance=0.),
    'machinegunner': Strike((.57,1.72,.18,-28,27,-17), (.07,1.18,1.08,19,-31,15),weight=1.3),
    'sniper': Strike((.45,1.14,.08,7,-16,-9), (.08,1.41,1.09,-22,-69,-19),True,weight=1.1),
    'mortar': Strike((.44,1.49,.04,10,31,-12), (.09,1.15,.97,55,-17,16),weight=1.35,advance=0.),
    'scorch': Strike((.40,1.07,-.11,-18,-17,-8), (.11,1.12,.90,5,-44,11),True,weight=1.15,advance=.18,twist=19.),
    'sarge': Strike((.48,1.56,.07,-23,23,25), (-.06,1.42,1.12,-53,-79,40)),
    'unarmed': Strike((.40,1.42,.21,-52,-9,-29), (.02,1.51,1.27,-83,-37,-57),weight=.75),
    'radio': Strike((.38,1.28,.15,-35,-7,-12), (.00,1.25,1.11,-69,-24,-47),weight=.85),
    'paratroop': Strike((.38,.96,.01,11,-38,-14), (.09,1.29,1.15,-9,-128,8),True,advance=.16)
}


# A second path through the guard for repeated blows. Keep two-handed
# grips rigid and explosives in the carrying hand. The empty-handed
# captain can change hands and step into the jab.
RETURNS = {
    'grunt': Strike((.28,.93,.04,24,-17,-20), (.09,1.18,.90,-8,-31,-8),True,advance=.05),
    'auto': Strike((.45,1.43,.11,-24,-40,15), (.03,1.32,1.14,6,-99,16),True,advance=.09),
    'grenadier': Strike((-.48,1.57,.07,-62,-6,24), (-.09,1.20,1.12,-98,39,-8),left=True,weight=.86),
    'minesweeper': Strike((.32,.91,.07,4,7,-18), (.10,1.22,.57,-29,-28,12),True,advance=.01),
    'bazooka': Strike((.41,1.14,.03,13,14,6), (.15,1.27,.59,-1,-29,-10),weight=1.32,advance=.04),
    'machinegunner': Strike((.41,1.02,.15,24,15,-12), (.10,1.21,1.07,-7,-42,24),weight=1.33),
    'sniper': Strike((.37,.86,.09,20,-2,-8), (.14,1.22,.85,9,-30,-14),True,weight=1.12,advance=.045),
    'mortar': Strike((.44,1.07,.06,23,22,-25), (.09,1.29,.97,76,-31,-32),weight=1.22,advance=.11),
    'scorch': Strike((.47,1.38,.10,-16,-15,14), (.18,1.18,.88,14,-76,-16),True,weight=1.23,advance=.17,twist=7.),
    'sarge': Strike((.43,1.13,.12,18,8,-12), (.09,1.38,1.11,-22,-39,28),weight=.86),
    'unarmed': Strike((-.35,1.37,.24,-68,15,19), (-.02,1.46,1.22,-74,29,45),left=True,weight=.76),
    'radio': Strike((.47,1.46,.19,-47,12,30), (.03,1.28,1.18,-92,-56,14),weight=.92),
    'paratroop': Strike((.31,1.25,.14,-20,-29,10), (.09,1.21,1.04,-19,-45,-12),True,advance=.13)
}


def rotation(pitch=0., yaw=0., roll=0.):
    x,y,z = np.radians([pitch,yaw,roll])
    a,b,c = np.cos([x,y,z])
    i,j,k = np.sin([x,y,z])
    return (np.array([[c,-k,0],[k,c,0],[0,0,1]]) @
            np.array([[b,0,j],[0,1,0],[-j,0,b]]) @
            np.array([[1,0,0],[0,a,-i],[0,i,a]]))


def pulse(t, start, peak, finish):
    u = np.clip((t-start)/(peak-start) if t<peak else (finish-t)/(finish-peak),0.,1.)
    return u*u*(3.-2.*u)


class Rig:
    """Pose in world space, then recover the original local joint channels."""
    def __init__(self, model, scale):
        self.scale = scale
        self.names = [n.replace('thigh','hip') for n in model.names]
        self.parents = model.parents
        self.keys = model.clips['default'][1][0]
        self.rest = np.array([matrix(k) for k in self.keys])
        self.branches = []
        for i,p in enumerate(self.parents):
            if i:
                self.rest[i] = self.rest[p] @ self.rest[i]
            branch = [i]
            for j,parent in enumerate(self.parents):
                if parent in branch:
                    branch.append(j)
            self.branches.append(branch)
        self.rest[:,:3,3] *= scale
        self.start = self.rest[:,:3,3]
        self.arms = [self.chain(s,('should','elbow','wrist')) for s in ('r','l')]
        self.legs = [self.chain(s,('hip','knee','ankle')) for s in ('r','l')]
        self.lead = int(self.start[self.legs[1][2],2]>=self.start[self.legs[0][2],2])
        across = self.start[self.arms[0][0]]-self.start[self.arms[1][0]]
        self.yaw = np.degrees(np.arctan2(-across[2],across[0]))

    def joint(self, name):
        return next(i for i,n in enumerate(self.names) if n.endswith('_'+name))

    def chain(self, side, names):
        return tuple(self.joint(side+'_'+name) for name in names)

    def turn(self, joint, rotation):
        branch = self.branches[joint]
        center = self.p[joint]
        self.p[branch] = center+(self.p[branch]-center) @ rotation.T
        self.r[branch] = rotation @ self.r[branch]

    def length(self, chain):
        a,b,c = self.start[list(chain)]
        return np.linalg.norm(b-a)+np.linalg.norm(c-b)

    def place(self, chain, target, guide, weight, orientation):
        # Bend toward the pole while preserving upper and lower bone lengths.
        # Blend out of the original hinge plane to avoid popping on frame one.
        a,b,c = chain
        limb = self.p[b]-self.p[a]
        upper,lower = np.linalg.norm(limb),np.linalg.norm(self.p[c]-self.p[b])
        delta = target-self.p[a]
        axis = unit(delta)
        length = np.clip(np.linalg.norm(delta),abs(upper-lower)+1e-6,upper+lower-1e-7)
        along = (length*length+upper*upper-lower*lower)/(2*length)
        bend = np.sqrt(max(0.,upper*upper-along*along))
        pole = (1-weight)*limb+weight*upper*guide
        hinge = axis*along+bend*unit(pole-axis*(axis@pole))
        self.turn(a,align(limb,hinge))
        self.turn(b,align(self.p[c]-self.p[b],axis*length-hinge))
        self.turn(c,orientation @ self.r[c].T)

    def pose(self, t, swing, returning=False):
        self.p = self.start.copy()
        self.r = self.rest[:,:3,:3].copy()
        side = -1 if swing.left else 1
        mass = swing.weight
        # The back foot loads first, then the hip drives the shoulder and
        # the weapon catches up on tick 18. A heavy kit takes longer to settle.
        load = pulse(t,0,6 if returning else 8,16)
        drive = pulse(t,8,17,36)
        draw = 8 if returning else 10
        wind = pulse(t,0,draw,18)
        hit = pulse(t,draw,18,30+7*mass)
        follow = pulse(t,18,22,31+4*mass)
        settle = pulse(t,27,34,42)
        lift = pulse(t,6,12,17)+.7*pulse(t,25,31,39)
        step = pulse(t,3 if returning else 5,17,41)
        weight = min(1.,wind+hit)
        root = self.joint('root')
        self.p[self.branches[root]] += [side*(.064*load-.054*drive),
                                         -.085*load-(.134+.35*swing.advance)*drive-.025*settle,
                                         -.08*load+(.31+swing.advance)*drive+.041*follow]
        twist = side*((6 if returning else 12)*load-21*drive-4*follow)
        self.turn(root,rotation(yaw=twist))
        turn = (((39 if returning else 54)*side-self.yaw)*wind+(swing.twist*side-self.yaw)*hit-14*side*follow)
        self.turn(self.joint('chest'),rotation(15*drive-8*load,turn-twist,side*(7*load-6*drive)))
        neck = self.joint('neck')
        self.turn(neck,rotation(6*drive,-side*8*wind) @ self.rest[neck,:3,:3] @ self.r[neck].T)
        for i,leg in enumerate(self.legs):
            sign = 1-2*i
            foot = self.start[leg[2]].copy()
            if i==self.lead:
                foot += [.055*sign*step,.09*lift,(.37+swing.advance)*step]
            else:
                foot += [0,.045*drive,(.077+swing.advance*.5)*drive]
            self.place(leg,foot,np.array([sign*.43,0,1]),weight,self.rest[leg[2],:3,:3])

        main = int(swing.left)
        wrist = self.arms[main][2]
        guard,contact = np.array(swing.guard),np.array(swing.contact)
        goal = self.start[wrist]*(1-weight)+guard[:3]*wind+contact[:3]*hit
        trail = 1 if returning else -1
        goal += np.array([.18*trail*side,.085*trail*mass,.05])*follow
        angles = guard[3:]*wind+contact[3:]*hit+[-12*trail*follow,16*trail*side*follow,0]
        grip = rotation(*angles)
        # A two-handed kit is one rigid object. Project the grip into both
        # arms' reach, so the support hand never slides along the barrel.
        offset = grip @ (self.start[self.arms[1][2]]-self.start[wrist])
        if swing.both:
            for _ in range(8):
                for i,arm in enumerate(self.arms):
                    origin = self.p[arm[0]]-i*offset
                    armreach = self.length(arm)*(.99999-.012*weight)
                    if np.linalg.norm(goal-origin)>armreach:
                        goal = origin+armreach*unit(goal-origin)
        for i,arm in enumerate(self.arms):
            sign = 1-2*i
            hand = arm[2]
            if i==main or swing.both:
                target = goal if i==main else goal+offset
                orientation = grip @ self.rest[hand,:3,:3]
            else:
                # Draw the other arm in for balance, retaining the grenade,
                # shell or radio handset on its original hand.
                guard = np.array([.34*sign,1.17,.25-.21*drive])
                target = self.p[hand]*(1-weight)+weight*guard
                orientation = rotation(-18*weight,-13*sign*weight) @ self.rest[hand,:3,:3]
            self.place(arm,target,np.array([sign*(.58+.27*wind),-1,-.1]),weight,orientation)

        keys = self.keys.copy()
        for i,parent in enumerate(self.parents[1:],1):
            keys[i,2:6] = quaternion(self.r[parent].T @ self.r[i])
            keys[i,6:9] = self.r[parent].T @ (self.p[i]-self.p[parent])/self.scale
        return keys


def melee_clips(model, scale, name):
    rig = Rig(model,scale)
    clips = {'melee':name}
    if name=='grunt':
        clips['melee_auto'] = 'auto'
    if name=='sarge':
        clips['melee_unarmed'] = 'unarmed'
    # 30 Hz source clips are interpolated by the renderer. Contact lands
    # exactly on a sample at 0.30 s for every weapon and both M16 modes.
    ticks = np.arange(0,43,2)
    def bake(clip, swing, returning):
        keys = np.array([rig.pose(t,swing,returning) for t in ticks])
        for prev,frame in zip(keys,keys[1:]):
            flip = (prev[:,2:6]*frame[:,2:6]).sum(1)<0
            frame[flip,2:6] *= -1
        model.clips[clip] = ticks/60.,keys

    for clip,style in clips.items():
        bake(clip,SWINGS[style],False)
        bake(clip+'_return',RETURNS[style],True)
