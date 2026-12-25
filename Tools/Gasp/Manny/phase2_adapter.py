import unreal


def replace_entries(db, source, assets):
    return unreal.ARAnimAssetLibrary.replace_pose_search_animation_assets(db, source, assets)


def build_index(db):
    return unreal.ARAnimAssetLibrary.build_pose_search_index(db)


def index_ready(db):
    return unreal.ARAnimAssetLibrary.is_pose_search_index_ready(db)
