# Continue here

Read AGENTS.md and the other docs first. Game branch feat/four-flags uses sibling simplegl on feat/physics-debris. Mute every test. Four Flags is separate from skirmish and LAN.

Rebuild and run the eight short checks in TESTING.md. Repeat idle and attack after balance changes. The scripted attack orders a bulldozer, builds barracks, recruits infantry and orders flag runs. Compare it with a mixed strategy including a jeep escort, aircraft and human-controlled Sarge. Inspect the difference between north/south and east/west raids and when AI teams invest in each factory.

For a manual opening, click HQ then Bulldozer. After delivery use 7 and N to build near (-127,99). Check the ghost, approach and completion. After 7 and B, claim the plot around (-130,60) and use V near (-127,58). Try Supr while zoomed in on each building and check plot ownership. Test what happens if a route changes while a builder is traveling. Consider explicit notifications for an inaccessible job or the loss of all construction capability. Losing HQ and all working bulldozers currently cuts off rebuilding.

Keep source and converted assets private. Run tools/rts_assets.py using the private extract to regenerate the nine RTS GLBs. The older tools/arsenal.py vehicle output would overwrite newer models. Keep the backups. Review licensing before distribution.
