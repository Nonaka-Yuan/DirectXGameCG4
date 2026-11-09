using EwanEngine;

namespace Sandbox;

/// <summary>
/// 届いたボタンの名前を覚える（台本 ui_parts で、押したボタンから親へ届くかを確かめる）。
/// メニューの親に1本付ければ、中のボタンを全部受けられる。
/// </summary>
public sealed class UIActionProbe : Behaviour
{
    /// <summary>最後に届いた名前</summary>
    public string lastAction = "";
    /// <summary>最後に押したボタンの名前</summary>
    public string lastSource = "";
    /// <summary>届いた回数</summary>
    public int count;

    public override void OnUIAction(string action, Entity source)
    {
        lastAction = action;
        lastSource = source.Name;
        ++count;
    }
}
