"""Builds the graybox demo map /Game/Maps/L_Demo (S6). Rerunning rebuilds it: actors tagged StealthGen are replaced.

Run headless with the editor closed:
  UnrealEditor.exe <uproject> -RenderOffScreen -unattended -nosplash -ExecCmds="py Tools/DemoMap/build_l_demo.py" -ABSLOG=<log>
Layout (cm, X forward from the start): alley -> street patrolled by enemy A, low walls (120 cm) along both sides to sneak behind ->
either the gate watched by guard B from inside (lure it out with a bottle), or the container (260 cm, a high mantle) onto the roof,
where a duct hides the north lane from rooftop patrol C, vault the vent, drop down -> EXIT.
Heights follow the level spec in Docs/features/parkour/README.md: vault 50-95 cm and <= 59 cm thick, fence 125-145 cm, mantle <= 275 cm.
"""
import random
import sys
import unreal

MAP = "/Game/Maps/L_Demo"
# `py build_l_demo.py perf 60`: saves a copy of L_Demo with patrols added up to 60 enemies as /Game/Maps/Perf/L_StealthPerf_60
# (the fixed scene for the AI cost measurement in Docs/perf-log). L_Demo itself is left as it is.
PERF = int(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[1] == "perf" else 0
PERF_MAP = "/Game/Maps/Perf/L_StealthPerf_%d" % PERF
# `py build_l_demo.py crates`: only replaces the crates and gas tanks in the saved L_Demo; every other actor is left as it is.
CRATES_ONLY = len(sys.argv) > 1 and sys.argv[1] == "crates"
BASE = "/Game/Maps/L_Basic"
TAG = "StealthGen"
CUBE = "/Engine/BasicShapes/Cube.Cube"
ENEMY = "/Game/Blueprints/Enemy/BP_Enemy.BP_Enemy_C"
GAME_MODE = "/Game/Blueprints/Core/BP_GameMode.BP_GameMode_C"
WALL_H = 450.0
ROOF_H = 260.0
ENEMY_Z = 98.0

# name: (min x, min y, max x, max y, bottom z, height)
BOXES = {
    "Floor": (-700, -1700, 8300, 1700, -100, 100),
    "Bound_N": (-700, 1650, 8300, 1700, 0, WALL_H),
    "Bound_S": (-700, -1700, 8300, -1650, 0, WALL_H),
    "Bound_W": (-700, -1650, -650, 1650, 0, WALL_H),
    "Bound_E": (8250, -1650, 8300, 1650, 0, WALL_H),
    "Alley_N": (-650, 350, 1500, 450, 0, WALL_H),
    "Alley_S": (-650, -450, 1500, -350, 0, WALL_H),
    # Vaulted with the pack clip (ADR-46). Without it the player cannot cross 130 cm: the gap on the north side keeps the way open.
    "Alley_Fence": (780, -350, 820, 150, 0, 130),
    "Car_1": (2075, -950, 2525, -750, 0, 100),
    "Car_2": (2875, 650, 3325, 850, 0, 100),
    "Crates": (3740, -360, 3860, -240, 0, 100),
    # Low walls in front of the side walls: a crouched player behind them is out of the street patrol's sight.
    # 120 cm: the crouched capsule height, and the cover height in Docs parkour metrics (130 sat between the low and high mantle clips).
    "Alley_Cover": (1650, -450, 1750, 450, 0, 120),
    # Unbroken: a gap is where the patrol spots a player sneaking past it.
    "Barrier_S": (1800, -1250, 4700, -1150, 0, 120),
    "Barrier_N": (1800, 1150, 4400, 1250, 0, 120),
    "Wall_Gate_S": (5000, -1650, 5100, -1000, 0, WALL_H),
    "Wall_Gate_N": (5000, -500, 5100, 700, 0, WALL_H),
    "Container": (4400, 850, 5000, 1650, 0, ROOF_H),
    "Building": (5000, 700, 6600, 1650, 0, ROOF_H),
    # The duct splits the roof: the guard walks the south lane, the player sneaks along the north one and vaults the vent.
    # Heights follow the level spec in Docs/features/parkour/decisions.md ADR-10: cover 120 (crouch behind it), vault 75.
    "Roof_Duct": (5200, 1150, 6300, 1250, ROOF_H, 120),
    "Roof_Vent": (5750, 1250, 5800, 1650, ROOF_H, 75),
    "Van": (7800, -1150, 8020, -650, 0, 120),
}
# label, (x, y, z), yaw, patrol points relative to the enemy (its local frame)
ENEMIES = [
    ("Enemy_A_Street", (2600, 0, ENEMY_Z), 0.0, [(-600, 0, 0), (1600, 0, 0)]),
    ("Enemy_B_Gate", (5400, -750, ENEMY_Z), 180.0, [(0, 0, 0)]),
    ("Enemy_C_Roof", (5300, 900, ROOF_H + ENEMY_Z), 0.0, [(0, 0, 0), (1100, 0, 0)]),
]
BOTTLES = [(1200, 150), (2700, -1320), (3400, 1420), (4200, 400)]
# Props to pull and launch: two by the start, one beside each bottle.
CRATES = [(300, 120), (300, -120), (1280, 150), (2780, -1320), (3480, 1420), (4280, 400)]
PROPS = ["/Game/Props/Throwables/%s/DA_ThrowProp_%s" % (n, n) for n in ("Crate", "CrateLarge", "Barrel")]
# Gas tanks explode and set each other off (within 3 m): three round the gate guard, two by the street patrol's path.
GAS_TANKS = [(5550, -950), (5650, -750), (5550, -550), (3200, 280), (3400, 320)]
GAS_TANK = "/Game/Props/Throwables/GasTank/DA_ThrowProp_GasTank"
SPAWNED_PROPS = ("Crate_", "GasTank_")
CRATE_DAMAGE = 60.0
GOAL = (7500, -900, 150)
st = {"phase": "build", "t": 0.0}


def log(m):
    unreal.log_warning("[l_demo] " + str(m))


def tagged(actor, label):
    actor.set_actor_label(label)
    actor.tags = list(actor.tags) + [TAG]
    return actor


def spawn_crates(eas):
    # Heavy wooden props that break into their planks (UARThrowPropData), in turn.
    props = [unreal.load_asset(p) for p in PROPS]
    for i, (x, y) in enumerate(CRATES):
        prop = props[i % len(props)]
        b = prop.get_editor_property("mesh").get_bounding_box()
        # The prop is centred on its root (AARThrowable::SetProp): half its height up stands it on the floor.
        a = eas.spawn_actor_from_class(unreal.ARThrowable, unreal.Vector(x, y, (b.max.z - b.min.z) / 2))
        a.set_prop(prop)
        a.set_editor_property("damage", CRATE_DAMAGE)
        tagged(a, "Crate_%d" % (i + 1))
    tank = unreal.load_asset(GAS_TANK)
    b = tank.get_editor_property("mesh").get_bounding_box()
    for i, (x, y) in enumerate(GAS_TANKS):
        a = eas.spawn_actor_from_class(unreal.ARThrowable, unreal.Vector(x, y, (b.max.z - b.min.z) / 2))
        a.set_prop(tank)
        tagged(a, "GasTank_%d" % (i + 1))


def build_perf():
    import unreal
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    les.load_level(MAP)
    rng = random.Random(7)
    # Street east of where the alley can see, and the courtyard; each walks 600 cm along +X and back.
    areas = [(2600, -1000, 4500, 1000), (5300, -1500, 7400, 500)]

    def clear(x, y):
        return all(not (x0 - 100 <= x <= x1 + 100 and y0 - 100 <= y <= y1 + 100) for x0, y0, x1, y1, z0, h in BOXES.values() if 0 <= z0 < ROOF_H)

    enemy_class = unreal.load_class(None, ENEMY)
    added, tries = 0, 0
    while added < PERF - len(ENEMIES):
        tries += 1
        if tries > 10000:
            raise RuntimeError("no free spot after %d enemies" % added)
        x0, y0, x1, y1 = areas[added % 2]
        x, y = rng.uniform(x0, x1 - 600), rng.uniform(y0, y1)
        if not all(clear(x + d, y) for d in (0, 300, 600)):
            continue
        e = eas.spawn_actor_from_class(enemy_class, unreal.Vector(x, y, ENEMY_Z), unreal.Rotator(0, 0, 0))
        e.set_editor_property("patrol_points", [unreal.Vector(0, 0, 0), unreal.Vector(600, 0, 0)])
        e.set_actor_label("Perf_Enemy_%d" % added)
        added += 1
    log("perf: added %d enemies (%d in all)" % (added, added + len(ENEMIES)))


def build():
    import unreal
    if PERF:
        return build_perf()
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if CRATES_ONLY:
        les.load_level(MAP)
        old = [a for a in eas.get_all_level_actors() if TAG in [str(t) for t in a.tags] and a.get_actor_label().startswith(SPAWNED_PROPS)]
        for a in old:
            eas.destroy_actor(a)
        spawn_crates(eas)
        log("crates only: removed %d, spawned %d" % (len(old), len(CRATES) + len(GAS_TANKS)))
        return
    if unreal.EditorAssetLibrary.does_asset_exist(MAP):
        les.load_level(MAP)
        old = [a for a in eas.get_all_level_actors() if TAG in [str(t) for t in a.tags]]
        for a in old:
            eas.destroy_actor(a)
        log("reopened, removed %d generated actors" % len(old))
    else:
        # A copy of L_Basic keeps its sky and lights; everything else in it is replaced.
        # Opened and saved under the new name at the end (save_map); L_Basic itself is never saved.
        les.load_level(BASE)
        drop = [a for a in eas.get_all_level_actors()
                if isinstance(a, (unreal.StaticMeshActor, unreal.PlayerStart, unreal.Character, unreal.ARThrowable, unreal.NavMeshBoundsVolume))]
        for a in drop:
            eas.destroy_actor(a)
        log("opened %s, removed %d of its actors" % (BASE, len(drop)))

    cube = unreal.load_asset(CUBE)
    for name, (x0, y0, x1, y1, z0, h) in BOXES.items():
        a = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector((x0 + x1) / 2, (y0 + y1) / 2, z0 + h / 2))
        a.static_mesh_component.set_static_mesh(cube)
        a.set_actor_scale3d(unreal.Vector((x1 - x0) / 100.0, (y1 - y0) / 100.0, h / 100.0))
        tagged(a, name)

    enemy_class = unreal.load_class(None, ENEMY)
    for label, (x, y, z), yaw, points in ENEMIES:
        e = eas.spawn_actor_from_class(enemy_class, unreal.Vector(x, y, z), unreal.Rotator(0, 0, yaw))
        e.set_editor_property("patrol_points", [unreal.Vector(*p) for p in points])
        tagged(e, label)
    for i, (x, y) in enumerate(BOTTLES):
        tagged(eas.spawn_actor_from_class(unreal.ARThrowable, unreal.Vector(x, y, 15)), "Bottle_%d" % (i + 1))
    spawn_crates(eas)
    tagged(eas.spawn_actor_from_class(unreal.ARGoalZone, unreal.Vector(*GOAL)), "Goal_Exit")
    tagged(eas.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(0, 0, 100)), "PlayerStart")

    nav = eas.spawn_actor_from_class(unreal.NavMeshBoundsVolume, unreal.Vector(3800, 0, 250))
    nav.set_actor_scale3d(unreal.Vector(46.0, 17.5, 4.0))
    tagged(nav, "NavBounds")

    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    world.get_world_settings().set_editor_property("default_game_mode", unreal.load_class(None, GAME_MODE))
    unreal.SystemLibrary.execute_console_command(world, "RebuildNavigation")
    log("spawned %d boxes, %d enemies, %d bottles, goal, player start, nav bounds" % (len(BOXES), len(ENEMIES), len(BOTTLES)))


def tick(dt):
    import unreal
    st["t"] += dt
    try:
        if st["phase"] == "build":
            # Loading a level ticks Slate inside this call: leave the phase first so the callback does not run the build again.
            st["phase"] = "building"
            build()
            st["phase"], st["t"] = "nav", 0.0
        elif st["phase"] == "nav":
            world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
            # Right after a map load the build is held by AsyncLoadLock and the request is dropped: ask again once the load settled.
            if not st.get("kicked") and st["t"] > 4.0:
                st["kicked"], st["kick_t"] = True, st["t"]
                unreal.SystemLibrary.execute_console_command(world, "RebuildNavigation")
            if st.get("kicked") and st["t"] > st["kick_t"] + 2.0 and (not unreal.NavigationSystemV1.is_navigation_being_built(world) or st["t"] > 90.0):
                st["phase"] = "saving"
                probe = unreal.NavigationSystemV1.project_point_to_navigation(world, unreal.Vector(2600, 0, 0), None, None, unreal.Vector(50, 50, 200))
                roof = unreal.NavigationSystemV1.project_point_to_navigation(world, unreal.Vector(5300, 900, ROOF_H), None, None, unreal.Vector(50, 50, 200))
                log("nav after %.0f s: street on nav=%s, roof on nav=%s" % (st["t"], probe is not None, roof is not None))
                log("SAVED %s" % unreal.EditorLoadingAndSavingUtils.save_map(world, PERF_MAP if PERF else MAP))
                st["phase"] = "quit"
        elif st["phase"] == "quit":
            st["phase"] = "done"
            unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
    except Exception as e:
        log("ERROR %r" % e)
        st["phase"] = "done"
        unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


unreal.register_slate_post_tick_callback(tick)
