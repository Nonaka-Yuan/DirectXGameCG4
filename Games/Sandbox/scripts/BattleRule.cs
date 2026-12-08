using EwanEngine;

namespace Sandbox;

/// <summary>
/// 戦闘の決まり（シーンの BattleRule に付ける）。ボスが倒れたらクリア、プレイヤーの体力が 0 ならゲームオーバー。
/// 決まったら文字を見せて少し待ち、戦った秒とボスに与えたダメージを GameState に書いて、結果の名前の出口（clear / dead）を通る。
/// </summary>
/// <remarks>
/// 行き先と暗転はゲームの流れ（resources/game_flow.json の AL4_2_battle の clear / dead の線）が決める。ここには書かない。
/// GameState のキー（outcome・battleSeconds・bossDamage・bossMaxHp）は game_flow.json の values に宣言してある。
/// ゲームオーバーの文字は PlayerHealth が出す（ここは待って移るだけ）。待つのは本当の時間（必殺技のスローの途中でも同じ長さ）。
/// </remarks>
public sealed class BattleRule : Behaviour
{
    /// <summary>ボスの名前（Enemy を持つ）</summary>
    public string boss = "Boss";
    /// <summary>プレイヤーの名前（PlayerHealth を持つ）</summary>
    public string player = "player";
    /// <summary>ボスが倒れたら出す UI（ふだんは隠しておく）。空なら出さない</summary>
    public string clearLabel = "UIClear";
    /// <summary>ボスが倒れてから結果へ移るまでの秒</summary>
    public float clearDelaySeconds = 3.0f;
    /// <summary>体力が 0 になってから結果へ移るまでの秒</summary>
    public float deadDelaySeconds = 2.5f;

    /// <summary>戦った秒（ゲームの時間。決まったら止まる。保存する）</summary>
    [SerializeField] float elapsed;
    /// <summary>結果（"" = 戦っている・"clear"・"dead"。保存する）</summary>
    [SerializeField] string outcome = "";
    /// <summary>結果へ移るまでの残りの秒</summary>
    [SerializeField] float waitLeft;
    /// <summary>出口を通ったか</summary>
    [SerializeField] bool left;

    public override void Update()
    {
        if (outcome.Length == 0)
        {
            elapsed += Time.DeltaTime;
            if (BossEnemy() is Enemy enemy && enemy.IsDead) { Decide("clear", clearDelaySeconds); }
            else if (World.Find(player)?.GetComponent<PlayerHealth>() is PlayerHealth health && health.IsDead) { Decide("dead", deadDelaySeconds); }
            return;
        }
        if (left) { return; }
        waitLeft -= Time.UnscaledDeltaTime;
        if (waitLeft > 0.0f) { return; }

        Enemy? b = BossEnemy();
        GameState.SetString("outcome", outcome);
        GameState.SetFloat("battleSeconds", elapsed);
        GameState.SetInt("bossMaxHp", b?.MaxHp ?? 0);
        GameState.SetInt("bossDamage", b is null ? 0 : b.MaxHp - System.Math.Max(b.hp, 0));
        // 無い出口なら false（問題として出る）。次の更新でもう一度試さないよう、通ったことにしておく
        Scene.Exit(outcome);
        left = true;
    }

    void Decide(string result, float delay)
    {
        outcome = result;
        waitLeft = delay;
        Debug.Log($"[Sandbox] BattleRule: {result} at {elapsed:F2} s");
        if (result == "clear" && clearLabel.Length > 0)
        {
            if (World.Find(clearLabel) is Entity label) { label.ShowUI(); }
            else { Debug.LogError($"[Sandbox] BattleRule: UI \"{clearLabel}\" was not found"); }
        }
    }

    Enemy? BossEnemy() => World.Find(boss)?.GetComponent<Enemy>();
}
