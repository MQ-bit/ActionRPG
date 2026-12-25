import os
import sys
import traceback
from pathlib import Path

import unreal

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
stage = os.environ["GASP_MANNY_STAGE"]
preloaded = []


def tick(_dt):
    global handle
    import unreal as u
    done = True
    try:
        u.unregister_slate_post_tick_callback(handle)
        from migration import DB, Plan, REG, check, collect, write
        from attach import attach
        from mirror import mirror
        from ik import ik
        from refs import refs
        from remap import remap
        from retarget import retarget
        from verify import verify
        from wire import wire

        REG.wait_for_completion()
        check()
        if stage in ("remap", "verify"):
            import phase2_adapter as adapter
        if stage == "collect":
            collect()
        elif stage == "retarget":
            retarget(Plan())
        elif stage == "attach":
            attach(Plan())
        elif stage == "mirror":
            mirror(Plan())
        elif stage == "ik":
            ik(Plan())
        elif stage == "refs":
            refs(Plan())
        elif stage == "remap":
            remap(Plan(), adapter)
        elif stage == "verify":
            plan = Plan()
            if not preloaded:
                # PostLoad can defer a database until Pose Search ticks after its dependencies load.
                write("verified", {})
                for row in plan.rows.values():
                    if row["class"] == DB:
                        check()
                        preloaded.append(u.load_asset(row["new"]))
                if preloaded:
                    handle = u.register_slate_post_tick_callback(tick)
                    done = False
                    return
            verify(plan, adapter.index_ready)
        elif stage in ("wire", "unwire", "read-wire", "read-unwire"):
            wire(Plan(), stage.endswith("unwire"), stage.startswith("read-"))
        else:
            raise ValueError(stage)
        check()
        u.log_warning(f"[Manny] PASS {stage}")
    except Exception:
        u.log_error("[Manny] " + traceback.format_exc())
        u.log_error(f"[Manny] FAIL {stage}")
    finally:
        if done:
            u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")


handle = unreal.register_slate_post_tick_callback(tick)
