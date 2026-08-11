# Blender のテキストエディタに貼って実行する
# 16 個のボーンペアレント済みメッシュを、1 つのスキンメッシュに変換する
#   1) 親子関係をクリア（見た目維持）
#   2) 各パーツに「担当ボーン名」の頂点グループを weight 1.0 で作成
#   3) 1 つのオブジェクトに結合
#   4) アーマチュア変形で親子付け

import bpy

# メッシュのオブジェクト名 -> 担当ボーン名（OO_Frame_TPose_test.gltf の階層から抽出）
PAIRS = [
    ("head", "head"),
    ("L_shoulder", "shoulder_left"),
    ("L_upperArm", "upperArm_left"),
    ("L_arm", "arm_left"),
    ("L_hand", "hands_left"),
    ("R_shoulder", "shoulder_right"),
    ("R_upperArm", "upperArm_right"),
    ("_R_arm", "arm_right"),
    ("R_hand", "hands_right"),
    ("body", "body"),
    ("waist", "waist"),
    ("L_ham", "ham_left"),
    ("L_curf", "calf_left"),
    ("L_foot", "clutch_left"),
    ("R_ham", "ham_right"),
    ("R_curf", "calf_right"),
    ("R_foot", "clutch_right"),
]

ACTIVE_NAME = "body"      # 結合時にアクティブにするオブジェクト
MERGED_NAME = "OO_Frame"  # 結合後の名前


def find_armature():
    ob = bpy.data.objects.get("アーマチュア")
    if ob and ob.type == "ARMATURE":
        return ob
    for o in bpy.data.objects:
        if o.type == "ARMATURE":
            return o
    return None


def main():
    arm = find_armature()
    if arm is None:
        print("!! アーマチュアが見つかりません")
        return

    if bpy.context.object and bpy.context.object.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")

    # --- 事前チェック：名前が 1 つでも違ったら何もせず中断 ---
    targets, missing = [], []
    for obj_name, bone_name in PAIRS:
        ob = bpy.data.objects.get(obj_name)
        if ob is None or ob.type != "MESH":
            missing.append("object: " + obj_name)
        elif bone_name not in arm.data.bones:
            missing.append("bone  : " + bone_name)
        else:
            targets.append((ob, bone_name))

    if missing:
        print("=== 見つからないものがあります。中断しました ===")
        for m in missing:
            print("  ", m)
        print("PAIRS の名前を実際のものに直してから再実行してください")
        return

    # デフォームが無効なボーンがあるとウェイトが書き出されない
    for _, bone_name in targets:
        b = arm.data.bones[bone_name]
        if not b.use_deform:
            b.use_deform = True
            print("  デフォームを有効化:", bone_name)

    # --- 1) 親子関係をクリア（トランスフォーム維持） ---
    bpy.ops.object.select_all(action="DESELECT")
    for ob, _ in targets:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = targets[0][0]
    bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")

    # --- 2) 頂点グループを作って全頂点に weight 1.0 ---
    for ob, bone_name in targets:
        ob.vertex_groups.clear()
        vg = ob.vertex_groups.new(name=bone_name)
        vg.add(list(range(len(ob.data.vertices))), 1.0, "REPLACE")
        print("  %-12s -> %s  (%d verts)" % (ob.name, bone_name, len(ob.data.vertices)))

    # --- 3) 1 つに結合 ---
    bpy.ops.object.select_all(action="DESELECT")
    for ob, _ in targets:
        ob.select_set(True)
    active = bpy.data.objects.get(ACTIVE_NAME) or targets[0][0]
    bpy.context.view_layer.objects.active = active
    bpy.ops.object.join()

    merged = bpy.context.view_layer.objects.active
    merged.name = MERGED_NAME

    # --- 4) アーマチュア変形で親子付け ---
    for m in [m for m in merged.modifiers if m.type == "ARMATURE"]:
        merged.modifiers.remove(m)
    mod = merged.modifiers.new(name="Armature", type="ARMATURE")
    mod.object = arm
    merged.parent = arm
    merged.matrix_parent_inverse = arm.matrix_world.inverted()

    print("=== 完了 ===")
    print("  オブジェクト :", merged.name)
    print("  頂点数       :", len(merged.data.vertices))
    print("  頂点グループ :", len(merged.vertex_groups))
    print("  マテリアル   :", len(merged.data.materials))


main()
