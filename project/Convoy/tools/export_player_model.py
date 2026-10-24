"""
プレイヤー（Camaro_TF_blockout.blend）を、エンジンが読める .glb に書き出す。

使い方（.blend は保存しないので、元のファイルは変わらない）:
    "C:/Program Files/Blender Foundation/Blender 5.2/blender.exe" --background <Camaro_TF_blockout.blend> \
        --python Convoy/tools/export_player_model.py -- <書き出し先.glb>

なぜ変換が要るか:
- .blend はパーツ（222個）を1本ずつボーンの子にしている（ウェイトでのスキニングではない）。
  エンジンはノードの位置で頂点を動かさないので、そのままだと全パーツが原点に集まる。
  → 静止姿勢で全パーツを1つのメッシュにまとめ、各パーツを元のボーンにウェイト 1.0 で付け直す。
- エンジンはマテリアルの色を読まずテクスチャだけを使う。
  → マテリアルの色を小さな色見本の画像にまとめ、各面の UV をその色のマスの真ん中に向ける。
- 立ち止まっているときの姿勢のクリップが無い。
  → Robot_Idle（Transform_ToRobot の最後の姿勢）と Car_Idle（同じく最初の姿勢）を作って足す。
"""
import math
import sys

import bmesh
import bpy
from mathutils import Matrix

RIG_NAME = "TF_Rig"
# 色見本の1マスの大きさ（ピクセル）。拡大・縮小で隣の色が混ざらないよう、何ピクセルか持たせる
CELL = 8
COLUMNS = 8
# 立ち止まり用のクリップ: (新しい名前, 元のクリップ, 何フレーム目の姿勢か。None なら最後, 部分だけ別の姿勢にする指定)
# 部分の指定は (元のクリップ, フレーム, 根元のボーン, 高さ合わせ)。そのボーンから先だけを、その姿勢で上書きする。
# 高さ合わせは (測るボーン, 基準のクリップ, 回すボーン) で、回すボーンを付け根で上下に向けて、
# 測るボーンの高さを基準のクリップ全体の平均に合わせる（None なら合わせない）
IDLE_CLIPS = [
    # 立ち姿。左腕は走りと同じ「ブラスターを前に構えた」形にする（ロックマンのように、止まっていても撃てる構え）。
    # ただし立ち姿は胴体の姿勢が走りと違い、腕をそのまま付けると走りより高くなる（走りは体が弾み、砲身の高さは約 2.07〜2.33）。
    # 上腕を付け根で下に向けて、砲身の高さを走り全体の平均に合わせる（弾の出る高さも、立ちと走りでそろう）
    ("Robot_Idle", "Transform_ToRobot", None, ("Robot_Run", 1, "shoulder.L", ("blaster_barrel.L", "Robot_Run", "upperarm.L"))),
    ("Car_Idle", "Transform_ToRobot", 1, None),
]


def output_path():
    argv = sys.argv
    if "--" in argv and len(argv) > argv.index("--") + 1:
        return argv[argv.index("--") + 1]
    raise SystemExit("usage: blender --background file.blend --python export_player_model.py -- out.glb")


def material_color(material):
    """マテリアルの色（Principled BSDF の Base Color。無ければビューポートの色）"""
    if material is None:
        return (0.8, 0.8, 0.8, 1.0)
    if material.use_nodes and material.node_tree:
        for node in material.node_tree.nodes:
            if node.type == "BSDF_PRINCIPLED":
                return tuple(node.inputs["Base Color"].default_value)
    return tuple(material.diffuse_color)


def assign_action(rig, action):
    rig.animation_data.action = action
    slots = rig.animation_data.action_suitable_slots
    if slots:
        rig.animation_data.action_slot = slots[0]


def make_idle_clips(rig, scene):
    """元のクリップの1フレームの姿勢を、2フレームだけのクリップにする"""
    for new_name, source_name, frame, override in IDLE_CLIPS:
        source = bpy.data.actions[source_name]
        if frame is None:
            frame = int(source.frame_range[1])
        assign_action(rig, source)
        scene.frame_set(frame)
        pose = {pb.name: pb.matrix_basis.copy() for pb in rig.pose.bones}

        # 部分だけ別のクリップの姿勢で上書きする（根元のボーンから先）
        if override is not None:
            part_action, part_frame, root_bone, height_match = override
            assign_action(rig, bpy.data.actions[part_action])
            scene.frame_set(part_frame)
            stack = [rig.data.bones[root_bone]]
            while stack:
                bone = stack.pop()
                pose[bone.name] = rig.pose.bones[bone.name].matrix_basis.copy()
                stack.extend(bone.children)

            # 指定のボーンの高さを、そのクリップ全体の平均の高さに合わせる。
            # 肩の位置は動かさず（動かすと肩が胴体から浮く）、腕を付け根で下に向けて合わせる
            if height_match is not None:
                measure_bone, reference_action, pivot_bone = height_match
                reference = bpy.data.actions[reference_action]
                assign_action(rig, reference)
                heights = []
                for f in range(int(reference.frame_range[0]), int(reference.frame_range[1]) + 1):
                    scene.frame_set(f)
                    heights.append(rig.pose.bones[measure_bone].head.z)
                target = sum(heights) / len(heights)

                rig.animation_data.action = None
                for pb in rig.pose.bones:
                    pb.matrix_basis = pose[pb.name]
                bpy.context.view_layer.update()
                current = rig.pose.bones[measure_bone].head.z

                # 腕の付け根（pivot_bone の根元）を通る左右の軸（リグの X 軸）まわりに回す。
                # 角度は、測るボーンの高さが目標に合うところを二分探索で探す
                pivot = rig.pose.bones[pivot_bone]
                base = pivot.matrix.copy()
                center = base.translation.copy()

                def height_at(angle):
                    rotate = Matrix.Translation(center) @ Matrix.Rotation(angle, 4, "X") @ Matrix.Translation(-center)
                    pivot.matrix = rotate @ base
                    bpy.context.view_layer.update()
                    return rig.pose.bones[measure_bone].head.z

                # 下に向く回転の向きを確かめる（少し回して高さが下がる側）
                direction = 1.0 if height_at(math.radians(1.0)) < current else -1.0
                low, high = 0.0, math.radians(80.0)
                for _ in range(40):
                    middle = (low + high) * 0.5
                    if height_at(direction * middle) > target:
                        low = middle
                    else:
                        high = middle
                angle = direction * (low + high) * 0.5
                result = height_at(angle)
                pose[pivot_bone] = pivot.matrix_basis.copy()
                print(f"[export] {new_name}: {measure_bone} height {current:.3f} -> {result:.3f} "
                      f"(average of {reference_action}), {pivot_bone} rotated {math.degrees(angle):.1f} deg")

        action = bpy.data.actions.new(new_name)
        action.use_fake_user = True
        rig.animation_data.action = action
        for key_frame in (1, 2):
            for pb in rig.pose.bones:
                pb.matrix_basis = pose[pb.name]
                rotation_path = "rotation_quaternion" if pb.rotation_mode == "QUATERNION" else "rotation_euler"
                pb.keyframe_insert("location", frame=key_frame)
                pb.keyframe_insert(rotation_path, frame=key_frame)
                pb.keyframe_insert("scale", frame=key_frame)
    rig.animation_data.action = None


def build_body(rig, scene):
    """全パーツを静止姿勢で1つのメッシュにまとめ、ボーンにウェイト 1.0 で付ける"""
    rig.data.pose_position = "REST"
    rig.animation_data.action = None
    for pb in rig.pose.bones:
        pb.matrix_basis.identity()
    scene.frame_set(scene.frame_start)
    bpy.context.view_layer.update()
    depsgraph = bpy.context.evaluated_depsgraph_get()

    parts = [o for o in bpy.data.objects if o.type == "MESH" and o.parent == rig and o.parent_type == "BONE"]

    # --- 色見本 ---
    colors = []
    color_index = {}
    for part in parts:
        for slot in part.material_slots:
            key = slot.material.name if slot.material else "__none__"
            if key not in color_index:
                color_index[key] = len(colors)
                colors.append(material_color(slot.material))
    rows = (len(colors) + COLUMNS - 1) // COLUMNS
    width, height = COLUMNS * CELL, max(1, rows) * CELL
    image = bpy.data.images.new("PlayerPalette", width, height, alpha=True)
    pixels = [0.0] * (width * height * 4)
    for index, color in enumerate(colors):
        cx, cy = (index % COLUMNS) * CELL, (index // COLUMNS) * CELL
        for y in range(cy, cy + CELL):
            for x in range(cx, cx + CELL):
                p = (y * width + x) * 4
                pixels[p:p + 4] = [color[0], color[1], color[2], 1.0]
    image.pixels = pixels
    image.pack()

    def palette_uv(index):
        u = ((index % COLUMNS) * CELL + CELL * 0.5) / width
        v = ((index // COLUMNS) * CELL + CELL * 0.5) / height
        return (u, v)

    # --- まとめる（bmesh に順に足していく） ---
    combined = bmesh.new()
    uv_layer = combined.loops.layers.uv.new("UVMap")
    deform = combined.verts.layers.deform.verify()
    bone_groups = []  # 頂点グループの番号 → ボーン名
    group_of_bone = {}
    to_rig = rig.matrix_world.inverted()

    for part in parts:
        evaluated = part.evaluated_get(depsgraph)
        mesh = bpy.data.meshes.new_from_object(evaluated, depsgraph=depsgraph)
        mesh.transform(to_rig @ evaluated.matrix_world)

        bone = part.parent_bone
        if bone not in group_of_bone:
            group_of_bone[bone] = len(bone_groups)
            bone_groups.append(bone)
        group = group_of_bone[bone]

        slot_colors = []
        for slot in part.material_slots:
            slot_colors.append(color_index[slot.material.name if slot.material else "__none__"])

        part_bm = bmesh.new()
        part_bm.from_mesh(mesh)
        vert_map = {}
        for v in part_bm.verts:
            nv = combined.verts.new(v.co)
            nv[deform][group] = 1.0
            vert_map[v.index] = nv
        combined.verts.ensure_lookup_table()
        for f in part_bm.faces:
            try:
                nf = combined.faces.new([vert_map[v.index] for v in f.verts])
            except ValueError:
                continue  # 同じ頂点で2枚重なった面は飛ばす
            nf.smooth = f.smooth
            index = slot_colors[f.material_index] if f.material_index < len(slot_colors) else 0
            uv = palette_uv(index)
            for loop in nf.loops:
                loop[uv_layer].uv = uv
        part_bm.free()
        bpy.data.meshes.remove(mesh)

    body_mesh = bpy.data.meshes.new("PlayerBody")
    combined.to_mesh(body_mesh)
    combined.free()

    body = bpy.data.objects.new("PlayerBody", body_mesh)
    scene.collection.objects.link(body)
    for bone in bone_groups:
        body.vertex_groups.new(name=bone)
    body.parent = rig
    modifier = body.modifiers.new("Armature", "ARMATURE")
    modifier.object = rig

    # --- 色見本を貼ったマテリアル1つ ---
    material = bpy.data.materials.new("PlayerPalette")
    material.use_nodes = True
    nodes = material.node_tree.nodes
    bsdf = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
    tex = nodes.new("ShaderNodeTexImage")
    tex.image = image
    tex.interpolation = "Closest"
    material.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    body_mesh.materials.append(material)

    rig.data.pose_position = "POSE"
    print(f"[export] parts={len(parts)} verts={len(body_mesh.vertices)} faces={len(body_mesh.polygons)} colors={len(colors)} bones={len(bone_groups)}")
    return body


def main():
    out = output_path()
    scene = bpy.context.scene
    rig = bpy.data.objects[RIG_NAME]
    if rig.animation_data is None:
        rig.animation_data_create()

    make_idle_clips(rig, scene)
    body = build_body(rig, scene)

    # 書き出すのはリグとまとめた体だけ（元のパーツ・車の原型・カメラなどは出さない）。
    # リグは .blend で非表示（目のアイコンが消えている）になっていて、そのままだと選べず書き出されない
    rig.hide_set(False)
    body.hide_set(False)
    for o in bpy.data.objects:
        o.select_set(False)
    rig.select_set(True)
    body.select_set(True)
    bpy.context.view_layer.objects.active = rig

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
