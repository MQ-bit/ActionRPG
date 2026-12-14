# Points the GASP player Blueprint's traversal component at the player's traversal chooser table (make_player_traversal_chooser.py
# makes it from the plugin's). A property value only. Run headless with the editor closed; it saves the Blueprint and quits.
import unreal as u

BP = "/Game/Blueprints/Character/BP_PlayerCharacter_GASP"
CHOOSER = "/Game/Blueprints/Character/CHT_Traversal_Player"
PROP = "traversal_animations_chooser_table"


def log(m):
    u.log("[trv-set] " + m)


try:
    bp = u.load_asset(BP)
    chooser = u.load_asset(CHOOSER)
    if not bp or not chooser:
        log("not changed: blueprint %s, chooser %s" % (bp, chooser))
    else:
        comp = u.get_default_object(bp.generated_class()).get_editor_property("traversal_component")
        before = comp.get_editor_property(PROP)
        if before == chooser:
            log("already set: %s" % before.get_path_name())
        else:
            comp.set_editor_property(PROP, chooser)
            saved = u.EditorAssetLibrary.save_asset(BP, only_if_is_dirty=False)
            log("was %s, now %s, saved %s" % (before, comp.get_editor_property(PROP).get_path_name(), saved))
except Exception as ex:
    log("error %r" % (ex,))
u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
