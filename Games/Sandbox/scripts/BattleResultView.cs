using EwanEngine;

namespace Sandbox;

/// <summary>
/// 戦闘の結果を出す（結果のシーンの文字に付ける）。GameState の outcome（clear / dead）で見出しと色を替え、
/// 戦った秒（battleSeconds）とボスに与えたダメージ（bossDamage / bossMaxHp）を下の文字に書く。
/// </summary>
public sealed class BattleResultView : Behaviour
{
    /// <summary>戦った秒を出す Label の名前</summary>
    public string timeLabel = "ResultTime";
    /// <summary>ボスに与えたダメージを出す Label の名前</summary>
    public string damageLabel = "ResultDamage";
    /// <summary>クリアの見出しの色</summary>
    public System.Numerics.Vector4 clearColor = new(1.0f, 0.85f, 0.3f, 1.0f);
    /// <summary>ゲームオーバーの見出しの色</summary>
    public System.Numerics.Vector4 deadColor = new(1.0f, 0.35f, 0.3f, 1.0f);
    /// <summary>クリア・ゲームオーバーの BGM（resources/sounds/）。空なら変えない</summary>
    public string clearMusic = "bgm_clear";
    public string deadMusic = "bgm_gameover";
    /// <summary>BGM をつなぐ秒</summary>
    public float musicFadeSeconds = 1.0f;

    public override void Start()
    {
        string outcome = GameState.GetString("outcome");
        Entity.SetText(outcome switch
        {
            "clear" => "CLEAR",
            "dead" => "GAME OVER",
            _ => "RESULT",
        });
        string music = outcome == "dead" ? deadMusic : clearMusic;
        if (music.Length > 0) { Music.Play(music, musicFadeSeconds); }
        System.Numerics.Vector4 c = outcome == "dead" ? deadColor : clearColor;
        Entity.SetComponentJson("Label", FormattableString.Invariant($"{{\"color\":[{c.X},{c.Y},{c.Z},{c.W}]}}"));

        float seconds = GameState.GetFloat("battleSeconds");
        int minutes = (int)(seconds / 60.0f);
        if (World.Find(timeLabel) is Entity time)
        {
            time.SetText(FormattableString.Invariant($"タイム  {minutes}:{seconds - minutes * 60.0f:00.0}"));
        }
        if (World.Find(damageLabel) is Entity damage)
        {
            damage.SetText($"ボスに与えたダメージ  {GameState.GetInt("bossDamage")} / {GameState.GetInt("bossMaxHp")}");
        }
    }
}
