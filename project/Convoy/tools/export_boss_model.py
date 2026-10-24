"""
ボス（glaze_actions.blend の Glaze）を、エンジンが読める .glb に書き出す。

使い方（.blend は保存しないので、元のファイルは変わらない）:
    "C:/Program Files/Blender Foundation/Blender 5.2/blender.exe" --background <glaze_actions.blend> \
        --python Convoy/tools/export_boss_model.py -- <書き出し先.glb>

このモデルは元からウェイトでスキニングしてあるので、そのまま書き出せる（プレイヤーのような変換は要らない）。
- 銃（Rifle）は .blend で非表示になっている。非表示のものは書き出されないので、ここで表示に戻す。
  ゲームでは剣（Saber）と銃をサブメッシュの名前で出し分ける。
- アクションは全部クリップとして入れる（Idle / Run / MainShot / MeleeN1 など）。
"""
import sys

import bpy


def output_path():
    argv = sys.argv
    if "--" in argv and len(argv) > argv.index("--") + 1:
        return argv[argv.index("--") + 1]
    raise SystemExit("usage: blender --background file.blend --python export_boss_model.py -- out.glb")


def main():
    out = output_path()
    rig = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    meshes = [o for o in bpy.data.objects if o.type == "MESH" and o.parent == rig]

    for o in bpy.data.objects:
        o.select_set(False)
    for o in [rig] + meshes:
        o.hide_set(False)
        o.hide_viewport = False
        o.select_set(True)
    bpy.context.view_layer.objects.active = rig
    print(f"[export] rig={rig.name} meshes={[o.name for o in meshes]} actions={len(bpy.data.actions)}")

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
