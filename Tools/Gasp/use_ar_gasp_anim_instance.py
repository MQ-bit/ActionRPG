"""Makes the local GASP copy's anim blueprint use UARGaspAnimInstance's landing blend time (headless editor, commandlet).

/Game/GASP_Manny is not in the repository, so run this again whenever that copy is rebuilt:
  UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script=<this file> -unattended -nullrhi -nosplash -ABSLOG=<log>
It reparents ABP_GASP_Character to UARGaspAnimInstance and points the motion matching blend time binding at
GetMatchingBlendTimeWithLanding. Safe to run twice. The log line "LANDING_BLEND result ..." tells what happened.
"""
import unreal

ASSET = "/Game/GASP_Manny/GASP/Blueprints/ABP_GASP_Character"

blueprint = unreal.load_asset(ASSET)
if blueprint is None:
    unreal.log("LANDING_BLEND result could-not-run: %s not found" % ASSET)
else:
    unreal.BlueprintEditorLibrary.reparent_blueprint(blueprint, unreal.ARGaspAnimInstance.static_class())
    rebound = unreal.ARAnimAssetLibrary.rebind_property_access(blueprint, "GetMatchingBlendTime", "GetMatchingBlendTimeWithLanding")
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    saved = unreal.EditorAssetLibrary.save_asset(ASSET, False)
    instance = unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(blueprint))
    unreal.log("LANDING_BLEND result is ARGaspAnimInstance %s, bindings rebound %d, saved %s" % (
        isinstance(instance, unreal.ARGaspAnimInstance), rebound, saved))

