# Continue here

Read AGENTS.md and the other docs first. Game branch feat/four-flags uses sibling simplegl on feat/physics-debris. Mute every test. Four Flags is the only mode. Solo and LAN share the mission.

Rebuild and run the seventeen short checks and both modes of tools/check_lan.py in TESTING.md. Try --lan --coop with a pilot disconnecting mid-flight and confirm the gunner can land. Test on two Linux PCs with the same GCC build and assets. Check late entry during heavy combat, disconnect while piloting and delayed input under packet loss. Record the first mismatched tick if a client reports divergence. Measure late-join replay time before considering periodic checkpoints. Repeat idle and attack after balance changes. The scripted attack orders a bulldozer, builds barracks, recruits infantry and orders flag runs. Compare it with a mixed strategy including a jeep escort, aircraft and human-controlled Sarge. Inspect the difference between north/south and east/west raids and when AI teams invest in each factory.

For a manual opening, click HQ then Bulldozer. After delivery use 7 and N to build near (-127,99). Check the ghost, approach and completion. After 7 and B, claim the plot around (-130,60) and use V near (-127,58). Try Supr while zoomed in on each building and check plot ownership. Test what happens if a route changes while a builder is traveling. Profile repeated formation commands on the physical GPU, including a mixed column of vehicles and soldiers at a narrow crossing. Test a packed 64-unit team on real LAN hardware, including orders for the last slot. Watch the spectator controls after HQ loss and test simultaneous attacks on two HQs.

Use turret.glb, guard_tower.glb and pillbox.glb on every peer. Test U, I and O with a selected bulldozer. Try a gunner disconnect and a teammate takeover across two physical LAN hosts. Compare a fast aircraft crossing the AA ring with a hovering target. Check tower fire over a book and pillbox defense against a rush. Assess prices and kill rates before adding automated defense purchases to computer commanders.

If barracks.glb changes, inspect the seven assemblies in BarracksParts and rerun the demolition check. Check the hopper and hose at close zoom.

Keep source and converted assets private. Run tools/rts_assets.py using the private extract to regenerate the thirteen RTS GLBs. The older tools/arsenal.py vehicle output would overwrite newer models. Keep the backups. Review licensing before distribution.

If the HQ model or conversion scale changes, verify HeadquartersPart against the original component bounds. Run the demolition check and inspect both base orientations.

When adding team assets, run the colors check and compare all four teams at command zoom. Ensure textured additions use CreateTeamMesh. Keep environmental props on the normal upload path.

Use matching jeep.glb, updated huey.glb with its gun node and protocol 0x464c470b on LAN peers. Try a moving target near the edge of machine gun range. The chase marker shows the current line of fire without predictive lead. Check the sight under network latency while a separate pilot banks or lands. If the infantry rig or jeep changes, recheck the seated hands, boot clearance and gun depression. The shop test renders boarding and dismounting.

When changing the soldier rig, verify the Head and Grip joints, shoulder openings and unarmed view. Check hand alignment on each weapon. Try the chase camera against corners and the edges of the books with different aspect ratios.
