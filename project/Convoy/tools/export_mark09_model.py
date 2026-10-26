"""
ザコ敵（walker・flyer）の見た目。Mark.09（Mark.09_actions.blend）を、エンジンが読める .glb に書き出す。

使い方（.blend は保存しないので、元のファイルは変わらない）:
    "C:/Program Files/Blender Foundation/Blender 5.2/blender.exe" --background <Mark.09_actions.blend> \
        --python Convoy/tools/export_mark09_model.py -- <書き出し先.glb>

Mark.09 は円盤の頭から脚が2本、前（-Y）へ伸びた形。脚の開き具合で2つのクリップを作る。
どちらも頭（root ボーン）が脚の向きを軸にくるくる回り続ける（1周でループ）。
- Closed: 脚を閉じて槍の形（元の Rush の 20 フレーム目の脚）。flyer が使い、脚の先をプレイヤーへ向ける。
- Open:   脚を開いた形（元の Idle と Shot の 10 フレーム目の脚の間を OPEN_AMOUNT で取る）。walker が使い、脚を下に向けてコマのように回る。

ゲームで脚の向きを回しやすいように、root ボーンの付け根（頭の中心）が原点に来るように全体をずらしてから書き出す。
元のクリップ（Idle / Rush / Shot）は書き出さない。
最後に、脚の先までの長さ（原点から脚の向きへ、モデルの単位）を出力する。enemies.json の aimPivot・scale を決めるのに使う。
"""
import math
import sys

import bpy
from mathutils import Matrix, Quaternion

# 開いた脚の形: 0 で Idle（ほぼ閉じた平行）、1 で Shot の 10 フレーム目（大きく開いた形）
OPEN_AMOUNT = 0.45
# 1周にかけるフレーム（.blend は 24fps）。ゲームでは enemies.json の clipSpeed で速さを変えられる
SPIN_FRAMES = {"Closed": 36, "Open": 12}
LEG_BONES = ["L_arm", "R_arm", "L_hand", "R_hand"]
ALL_BONES = ["root"] + LEG_BONES


def output_path():
    argv = sys.argv
    if "--" in argv and len(argv) > argv.index("--") + 1:
        return argv[argv.index("--") + 1]
    raise SystemExit("usage: blender --background file.blend --python export_mark09_model.py -- out.glb")


def sample_pose(rig, action_name, frame):
    """action の frame での各ボーンの (位置, 回転, 大きさ)。脚の形は回転だけでなく位置・大きさのキーでも作られている"""
    rig.animation_data.action = bpy.data.actions[action_name]
    slots = rig.animation_data.action_suitable_slots
    if slots:
        rig.animation_data.action_slot = slots[0]
    bpy.context.scene.frame_set(frame)
    pose = {}
    for name in ALL_BONES:
        bone = rig.pose.bones[name]
        rotation = bone.rotation_quaternion.copy() if bone.rotation_mode == "QUATERNION" else bone.rotation_euler.to_quaternion()
        pose[name] = (bone.location.copy(), rotation, bone.scale.copy())
    return pose


def blend_pose(a, b, t):
    return {name: (a[name][0].lerp(b[name][0], t), a[name][1].slerp(b[name][1], t), a[name][2].lerp(b[name][2], t)) for name in ALL_BONES}


def make_spin_action(rig, name, pose):
    """脚を pose の形で止め、root を骨の向き（ローカル Y）まわりに1周させるクリップ（root の回転だけ pose を使わない）"""
    action = bpy.data.actions.new(name)
    rig.animation_data.action = action
    frames = SPIN_FRAMES[name]
    for bone in rig.pose.bones:
        bone.rotation_mode = "QUATERNION"
        bone.location = (0.0, 0.0, 0.0)
        bone.scale = (1.0, 1.0, 1.0)
        bone.rotation_quaternion = Quaternion()
    for name_, (location, rotation, scale) in pose.items():
        bone = rig.pose.bones[name_]
        bone.location = location
        bone.rotation_quaternion = rotation
        bone.scale = scale
    root = rig.pose.bones["root"]
    # 90 度ごとにキーを打つ（360 度を2点だけで打つと補間で回らない）
    for step in range(5):
        frame = frames * step / 4
        angle = math.tau * step / 4
        root.rotation_quaternion = Quaternion((0.0, 1.0, 0.0), angle)
        for bone_name in ALL_BONES:
            for path in ("location", "rotation_quaternion", "scale"):
                rig.pose.bones[bone_name].keyframe_insert(path, frame=frame)
    # 回る速さを一定にする
    for fcurve in iter_fcurves(action):
        for key in fcurve.keyframe_points:
            key.interpolation = "LINEAR"
    action.use_fake_user = True
    return action


def iter_fcurves(action):
    if hasattr(action, "fcurves"):
        yield from action.fcurves
        return
    # Blender 4.4 以降のレイヤー付きアクション
    for layer in action.layers:
        for strip in layer.strips:
            for bag in strip.channelbags:
                yield from bag.fcurves


def leg_reach(rig, mesh, action):
    """action の頭の姿勢で、原点から脚の向き（-Y）へ一番遠い頂点までの距離"""
    rig.animation_data.action = action
    slots = rig.animation_data.action_suitable_slots
    if slots:
        rig.animation_data.action_slot = slots[0]
    bpy.context.scene.frame_set(0)
    depsgraph = bpy.context.evaluated_depsgraph_get()
    evaluated = mesh.evaluated_get(depsgraph)
    data = evaluated.to_mesh()
    reach = max(-(mesh.matrix_world @ v.co).y for v in data.vertices)
    width = max(abs((mesh.matrix_world @ v.co).x) for v in data.vertices)
    evaluated.to_mesh_clear()
    return reach, width


def main():
    out = output_path()
    rig = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    meshes = [o for o in bpy.data.objects if o.type == "MESH" and o.parent == rig]
    if rig.animation_data is None:
        rig.animation_data_create()
    # 保留中の NLA は使わない（書き出しは「アクションごと」）
    for track in list(rig.animation_data.nla_tracks):
        rig.animation_data.nla_tracks.remove(track)

    closed = sample_pose(rig, "Rush", 20)
    idle = sample_pose(rig, "Idle", 0)
    spread = sample_pose(rig, "Shot", 10)
    opened = blend_pose(idle, spread, OPEN_AMOUNT)

    # 頭の中心（root の付け根）を原点へ。ボーン（編集モードで）と頂点（メッシュのデータ）を同じだけずらす
    offset = -rig.data.bones["root"].head_local.copy()
    for o in bpy.data.objects:
        o.select_set(False)
    for o in [rig] + meshes:
        o.hide_set(False)
        o.hide_viewport = False
        o.select_set(True)
    for mesh in meshes:
        mesh.data.transform(Matrix.Translation(offset))
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    # つながったボーンは親の先を動かすと子の付け根も動くので、元の位置から行き先を先に全部決めてから入れる
    targets = {bone.name: (bone.head + offset, bone.tail + offset) for bone in rig.data.edit_bones}
    for bone in rig.data.edit_bones:
        bone.head, bone.tail = targets[bone.name]
    bpy.ops.object.mode_set(mode="OBJECT")

    sources = [a for a in bpy.data.actions]
    actions = [make_spin_action(rig, "Closed", closed), make_spin_action(rig, "Open", opened)]
    for action in sources:
        bpy.data.actions.remove(action)

    for action in actions:
        reach, width = leg_reach(rig, meshes[0], action)
        print(f"[export] {action.name}: reach={reach:.3f} halfWidth={width:.3f}")

    rig.animation_data.action = actions[0]
    bpy.context.scene.frame_set(0)
    bpy.ops.export_scene.gltf(
        filepath=out,
        export_format="GLB",
        use_selection=True,
        export_apply=False,
        export_skins=True,
        export_all_influences=False,
        export_def_bones=False,
        export_animations=True,
        export_animation_mode="ACTIONS",
        export_force_sampling=True,
        export_frame_step=1,
        export_anim_slide_to_zero=True,
        export_reset_pose_bones=True,
        export_materials="EXPORT",
        export_image_format="AUTO",
        export_yup=True,
    )
    print("[export] wrote " + out)


main()
