"""Makes the local GASP copy's anim blueprint use UARGaspAnimInstance (headless editor, commandlet).

/Game/GASP_Manny is not in the repository, so run this again whenever that copy is rebuilt:
  UnrealEditor-Cmd.exe <uproject> -run=pythonscript -script=<this file> -unattended -nullrhi -nosplash -ABSLOG=<log>
It reparents ABP_GASP_Character to UARGaspAnimInstance and points two bindings at its functions: the motion matching blend time
(GetMatchingBlendTimeWithLanding) and the offset root rotation mode (GetOffsetRootRotationModeWithAimLock), and binds the offset
root node's hidden MaxRotationError to GetOffsetRootMaxRotationError. Safe to run twice.
The log line "AR_GASP result ..." tells what happened.
"""
import unreal

ASSET = "/Game/GASP_Manny/GASP/Blueprints/ABP_GASP_Character"

blueprint = unreal.load_asset(ASSET)
if blueprint is None:
    unreal.log("AR_GASP result could-not-run: %s not found" % ASSET)
else:
    unreal.BlueprintEditorLibrary.reparent_blueprint(blueprint, unreal.ARGaspAnimInstance.static_class())
    rebound = sum(unreal.ARAnimAssetLibrary.rebind_property_access(blueprint, old, new) for old, new in (
        ("GetMatchingBlendTime", "GetMatchingBlendTimeWithLanding"),
        ("GetOffsetRootRotationMode", "GetOffsetRootRotationModeWithAimLock")))
    rebound += unreal.ARAnimAssetLibrary.bind_node_property_to_function(
        blueprint, "GetOffsetRootRotationModeWithAimLock", "MaxRotationError", "GetOffsetRootMaxRotationError")
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    saved = unreal.EditorAssetLibrary.save_asset(ASSET, False)
    instance = unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(blueprint))
    unreal.log("AR_GASP result is ARGaspAnimInstance %s, bindings rebound %d, saved %s" % (
        isinstance(instance, unreal.ARGaspAnimInstance), rebound, saved))

