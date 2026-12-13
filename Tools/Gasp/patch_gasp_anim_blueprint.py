"""Patches the GASP plugin's anim blueprint so the project's montages work on it (headless editor).

ABP_GASP_Character lacks two things our montages need:
- an Inertialization node after its montage slots: a montage that blends by inertialization logs "No Inertialization node found" and
  starts with a pop;
- the UpperBody slot of the throw montage: without it the montage plays but moves nothing. The slot and its layered blend are copied
  from ABP_Unarmed, settings included.
Plugins/GASP is not in the repository, so run this again after the plugin content is replaced. Parts already in place are left alone.

Run with the editor closed:
  UnrealEditor.exe <uproject> /Game/Maps/L_Test -RenderOffScreen -unattended -nosplash -ExecCmds="py <this file>" -ABSLOG=<log>
The log line "GASP_PATCH result ..." tells what happened.
"""
import unreal

ASSET = "/GASP/GASP/Blueprints/ABP_GASP_Character"
REFERENCE = "/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed"
state = {"ticks": 0, "handle": None}


def patch():
    blueprint = unreal.load_asset(ASSET)
    reference = unreal.load_asset(REFERENCE)
    if blueprint is None or reference is None:
        unreal.log("GASP_PATCH result could-not-run: %s or %s not found" % (ASSET, REFERENCE))
        return
    slot = unreal.ARAnimAssetLibrary.add_layered_slot(blueprint, reference, "UpperBody")
    inertialization = unreal.ARAnimAssetLibrary.add_output_inertialization(blueprint)
    saved = slot and inertialization and unreal.EditorAssetLibrary.save_asset(ASSET, True)
    unreal.log("GASP_PATCH result upper-body slot %s, inertialization %s, saved %s" % (slot, inertialization, saved))


def tick(_delta):
    import unreal
    state["ticks"] += 1
    if state["ticks"] < 30:
        return
    unreal.unregister_slate_post_tick_callback(state["handle"])
    try:
        patch()
    except Exception as error:
        unreal.log("GASP_PATCH result could-not-run: %r" % error)
    unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


state["handle"] = unreal.register_slate_post_tick_callback(tick)
