"""Fit the nine different infantry skeletons to the jeep seats at conversion time."""
import numpy as np

from rig import matrix


def unit(v):
    length = np.linalg.norm(v)
    if length<1.e-8:
        raise ValueError('Degenerate segment in the driver rig')
    return v/length


def align(source, target):
    # Shortest rotation between directions, preserving the bone's length.
    a,b = unit(source),unit(target)
    x,y,z = np.cross(a,b)
    skew = np.array([[0,-z,y],[z,0,-x],[-y,x,0]])
    if 1+a@b<1.e-8:
        raise ValueError('Ambiguous half-turn in the driver rig')
    return np.eye(3)+skew+skew@skew/(1+a@b)


def quaternion(r):
    # Recover 4*q*q.T in DOCB's row-vector WXYZ convention. Use the longest
    # row to avoid dividing by a vanishing scalar near a half-turn.
    trace = np.trace(r)
    q = np.empty((4,4))
    q[0,0] = 1+trace
    q[0,1:] = q[1:,0] = r[1,2]-r[2,1], r[2,0]-r[0,2], r[0,1]-r[1,0]
    q[1:,1:] = r+r.T+np.eye(3)*(1-trace)
    return unit(q[q.diagonal().argmax()])


def driver_pose(model, scale, captain):
    keys = model.clips['default'][1][0].copy()
    world = np.array([matrix(k) for k in keys])
    for i,p in enumerate(model.parents[1:],1):
        world[i] = world[p]@world[i]
    pos = world[:,:3,3]
    pos *= scale

    def joint(name):
        return next(i for i,n in enumerate(model.names) if n.replace('thigh','hip').endswith('_'+name))

    def turn(bone, rotation):
        # All source indices are in parent-first order.
        descendants = {bone}
        for i,p in enumerate(model.parents):
            if p in descendants:
                descendants.add(i)
                pos[i] = pos[bone]+rotation@(pos[i]-pos[bone])
        for i in descendants:
            world[i,:3,:3] = rotation@world[i,:3,:3]

    # Remove the twist from carrying a weapon. Preserve the gaze and line
    # the shoulders up with the seat back even on the offset Scorch rig.
    neck, chest = joint('neck'), joint('chest')
    gaze = world[neck,:3,:3].copy()
    for bone, ends in [('chest','should'), ('pelvis','hip')]:
        across = pos[joint('r_'+ends)]-pos[joint('l_'+ends)]
        turn(joint(bone),align(across,[1,0,0]))
    def shoulders():
        return (pos[joint('r_should')]+pos[joint('l_should')])*.5
    _,y,z = shoulders()-pos[chest]
    turn(chest,align([0,y,z],[0,1,.1]))
    turn(neck,gaze@world[neck,:3,:3].T)
    x,_,z = shoulders()
    pos += [-x,0,.02-z]

    grips = []
    for side,sign in [('l_',-1),('r_',1)]:
        hip,knee,ankle = (joint(side+k) for k in ('hip','knee','ankle'))
        foot = world[ankle,:3,:3].copy()
        turn(hip,align(pos[knee]-pos[hip],[.12*sign,-.19,1]))
        turn(knee,align(pos[ankle]-pos[knee],[0,-1,.18]))
        turn(ankle,foot@world[ankle,:3,:3].T)

        # Place the palm on the rim. Solve the shoulder-elbow-wrist triangle
        # with the elbow pointing down and out. Source space faces +Z.
        a,b,c = (joint(side+k) for k in ('should','elbow','wrist'))
        hand = model.v[model.group==c].mean(0)
        local = (model.inverse[c]@np.r_[hand,1])[:3]*scale
        wheel = np.array([sign*.176,1.412 if captain else 1.302,.401])
        palm = unit(np.array([-.08*sign,.53,1]))*np.linalg.norm(local)
        target = wheel-palm
        upper,fore = np.linalg.norm(pos[b]-pos[a]),np.linalg.norm(pos[c]-pos[b])
        direction = unit(target-pos[a])
        reach = np.linalg.norm(target-pos[a])
        guide = np.array([sign*.4,-1,0])
        down = unit(guide-direction*(direction@guide))
        along = (reach**2+upper**2-fore**2)/(2*reach)
        bend = np.sqrt(max(0.,upper**2-along**2))
        turn(a,align(pos[b]-pos[a],direction*along+down*bend))
        turn(b,align(pos[c]-pos[b],target-pos[b]))
        turn(c,align(world[c,:3,:3]@local,palm))
        grips.append((c,wheel))

    # Encode a held pose with two identical endpoints for the normal GLB
    # importer. The game bakes it into a single static mesh during loading.
    pos /= scale
    keys[0,6:9] = pos[0]
    for i,p in enumerate(model.parents[1:],1):
        relative = np.linalg.inv(world[p])@world[i]
        keys[i,2:6] = quaternion(relative[:3,:3])
        keys[i,6:9] = relative[:3,3]
    model.clips['driver'] = np.array([0.,1.]),np.stack([keys,keys])
    posed = model.posed('driver')*scale
    for wrist,point in grips:
        if np.linalg.norm(posed[model.group==wrist].mean(0)-point)>.01:
            raise ValueError(f'Hand misses the wheel in {model.path}')
    if posed[model.group==joint('cerv'),1].max()+(.68 if captain else .79)>2.69:
        raise ValueError(f'Driver exceeds cabin height in {model.path}')
