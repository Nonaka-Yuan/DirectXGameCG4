using EwanEngine;

namespace Sandbox;

/// <summary>撃つと取れる物の印（Shot が見て、一緒に消す）。点数はまだどこにも足していない</summary>
public sealed class Collectible : Behaviour
{
    public int points = 1;
}
