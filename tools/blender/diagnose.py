# Blender のテキストエディタに貼って実行する
# スキニングが効かない原因を特定する。自動で直せるものは直す。
#
# DRY_RUN = True  … 調べるだけ（何も変更しない）
# DRY_RUN = False … .001 サフィックス / 前後空白 / 大文字小文字ズレ を自動修正

import bpy
import re

MESH_NAME = "OO_Frame"   # 結合後のメッシュ名。違うなら書き換える
DRY_RUN = True


def find_mesh():
    ob = bpy.data.objects.get(MESH_NAME)
    if ob and ob.type == "MESH":
        return ob
    ob = bpy.context.object
    if ob and ob.type == "MESH":
        return ob
    meshes = [o for o in bpy.data.objects if o.type == "MESH"]
    return meshes[0] if len(meshes) == 1 else None


def find_armature(mesh):
    if mesh:
        for m in mesh.modifiers:
            if m.type == "ARMATURE" and m.object:
                return m.object
    ob = bpy.data.objects.get("アーマチュア")
    if ob and ob.type == "ARMATURE":
        return ob
    for o in bpy.data.objects:
        if o.type == "ARMATURE":
            return o
    return None


def main():
    mesh = find_mesh()
    if mesh is None:
        print("!! メッシュが見つかりません。MESH_NAME を書き換えるか、対象を選択して実行してください")
        return
    arm = find_armature(mesh)
    if arm is None:
        print("!! アーマチュアが見つかりません")
        return

    print("mesh     :", mesh.name, "(頂点", len(mesh.data.vertices), ")")
    print("armature :", arm.name)
    print()

    bone_names = set(b.name for b in arm.data.bones)
    lower_map = {}
    for n in bone_names:
        lower_map.setdefault(n.lower(), []).append(n)

    problems = []

    # ---------- 1. 親子関係 ----------
    print("--- 1. 親子関係 ---")
    print("  parent      :", mesh.parent.name if mesh.parent else "(なし)")
    print("  parent_type :", mesh.parent_type)
    if mesh.parent_type == "BONE":
        problems.append("メッシュがまだボーンペアレントのまま（Alt+P でクリアが必要）")
    print()

    # ---------- 2. Armature モディファイア ----------
    print("--- 2. Armature モディファイア ---")
    arm_mods = [m for m in mesh.modifiers if m.type == "ARMATURE"]
    if not arm_mods:
        problems.append("Armature モディファイアが無い")
        print("  !! 無し")
    for m in arm_mods:
        print("  name=%s  object=%s" % (m.name, m.object.name if m.object else "(未設定)"))
        print("  頂点グループにバインド : %s   エンベロープ : %s" % (m.use_vertex_groups, m.use_bone_envelopes))
        print("  ビューポート表示 : %s   レンダー : %s" % (m.show_viewport, m.show_render))
        if m.object is None:
            problems.append("モディファイアの Object が未設定")
        if not m.use_vertex_groups:
            problems.append("モディファイアの「頂点グループ」チェックが OFF")
        if not m.show_viewport:
            problems.append("モディファイアのビューポート表示が OFF（動いていないように見えるだけ）")
    print()

    # ---------- 3. 頂点グループ ----------
    print("--- 3. 頂点グループ（割り当て頂点数 / 対応ボーン） ---")
    counts = {}
    unweighted = 0
    for v in mesh.data.vertices:
        live = [g for g in v.groups if g.weight > 0.0]
        if not live:
            unweighted += 1
        for g in live:
            counts[g.group] = counts.get(g.group, 0) + 1

    renames = []
    for vg in mesh.vertex_groups:
        n = counts.get(vg.index, 0)
        if vg.name in bone_names:
            status = "OK"
        else:
            cand = re.sub(r"\.\d+$", "", vg.name).strip()
            hit = None
            if cand in bone_names:
                hit = cand
            elif cand.lower() in lower_map and len(lower_map[cand.lower()]) == 1:
                hit = lower_map[cand.lower()][0]
            if hit:
                status = "ズレ -> '%s' に直せます" % hit
                renames.append((vg, hit))
            else:
                status = "!! 対応ボーン無し"
                problems.append("頂点グループ '%s' に対応するボーンが無い" % vg.name)
        print("  %-22s verts=%-6d %s" % (vg.name, n, status))
        if n == 0:
            problems.append("頂点グループ '%s' に頂点が 1 つも割り当たっていない" % vg.name)
    print()
    print("  どのグループにも属さない頂点 :", unweighted)
    if unweighted:
        problems.append("ウェイト 0 の頂点が %d 個ある（その部分は動かない）" % unweighted)
    print()

    # ---------- 4. ボーン側のデフォーム ----------
    print("--- 4. デフォームが無効なボーン ---")
    off = [b.name for b in arm.data.bones if not b.use_deform]
    used = set(vg.name for vg in mesh.vertex_groups) | set(h for _, h in renames)
    hit_off = [n for n in off if n in used]
    print("  無効:", off if off else "(なし)")
    if hit_off:
        problems.append("使用中のボーンでデフォームが OFF: %s" % ", ".join(hit_off))
    print()

    # ---------- 5. ポーズ位置か ----------
    print("--- 5. アーマチュアの表示モード ---")
    print("  pose_position :", arm.data.pose_position)
    if arm.data.pose_position != "POSE":
        problems.append("アーマチュアが「レスト位置」表示になっている（ポーズが反映されない）")
    print()

    # ---------- まとめ ----------
    print("=" * 60)
    if problems:
        print("見つかった問題:")
        for p in problems:
            print("  *", p)
    else:
        print("設定上の問題は見つかりませんでした")
    print("=" * 60)

    # ---------- 自動修正 ----------
    if renames:
        print()
        if DRY_RUN:
            print("DRY_RUN = True のため名前は変更していません。")
            print("DRY_RUN = False にして再実行すると以下を実行します:")
            for vg, hit in renames:
                print("   '%s' -> '%s'" % (vg.name, hit))
        else:
            existing = set(v.name for v in mesh.vertex_groups)
            for vg, hit in renames:
                if hit in existing and vg.name != hit:
                    print("   スキップ（同名グループが既にある）: '%s' -> '%s'" % (vg.name, hit))
                    continue
                print("   rename '%s' -> '%s'" % (vg.name, hit))
                existing.discard(vg.name)
                vg.name = hit
                existing.add(hit)
            print("完了。ポーズモードで動くか確認してください")


main()
