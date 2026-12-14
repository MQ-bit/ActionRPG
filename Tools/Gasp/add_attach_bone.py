# Adds the "attach" bone (a child of the root, at the root) to the player's mesh and skeleton. GASP's traversal montages warp to it
# and its pose search schema samples it (Docs/features/parkour/decisions.md, ADR-16). Safe to run again: it does nothing when the
# bone is there. Back up both assets first: their folder is not in git.
import unreal as u

MESH = "/Game/Survival_Character/Meshes/SK_Survival_Character"
BONE = "attach"


def log(m):
    u.log("[attach] " + m)


try:
    mesh = u.load_asset(MESH)
    mod = u.SkeletonModifier()
    if not mod.set_skeletal_mesh(mesh):
        log("the skeleton modifier refused the mesh")
    elif BONE in [str(n) for n in mod.get_all_bone_names()]:
        log("already there, nothing changed")
    else:
        added = mod.add_bone(BONE, "root", u.Transform())
        committed = added and mod.commit_skeleton_to_skeletal_mesh()
        saved = committed and u.EditorAssetLibrary.save_loaded_asset(mesh, False) and \
            u.EditorAssetLibrary.save_loaded_asset(mesh.get_editor_property("skeleton"), False)
        log("added %s committed %s saved %s" % (added, committed, saved))
except Exception as ex:
    log("error %r" % (ex,))
u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
