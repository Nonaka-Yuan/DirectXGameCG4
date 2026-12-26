# C++ スクリプト（ゲームごとの DLL・境目は関数の表2枚・動かしたまま入れ替え）

2026-12-25 にユーザーと決めた。ゲーム固有の振る舞いを書く言葉を、C# から C++ に替える。
C# を消すまでの間は `docs/design/scripting.md`（C#）と両方が生きている。どこまで進んだかは下の「進める順番」。

## 何が変わるか
| | C# | C++ |
|---|---|---|
| ソース | `Games/<名前>/scripts/*.cs` | `Games/<名前>/scripts/*.h` と `*.cpp` |
| ビルド | `dotnet build` | MSBuild（`<名前>.Scripts.vcxproj`） |
| エンジンとのつなぎ | `ScriptInterop.h` の表2枚 | 同じ表2枚 |
| 書き方 | `Behaviour` を継ぐ・public なフィールド | `Behaviour` を継ぐ・`EW_FIELD` |
| 要る物（直す PC） | .NET 10 SDK | Visual Studio の C++ |
| 要る物（遊ぶ PC） | .NET（同梱 約 77 MB） | 無し |

シーンの JSON・プレハブ・Inspector・自動テストの台本は変わらない。どれも部品の名前と JSON の値しか見ていないため。

## 形
```
Games/Sandbox/scripts/*.cpp, *.h, Sandbox.Scripts.vcxproj
   ↓ ゲームを開くとき・書き換えたときに、エンジンが MSBuild で作る（CppScripts）
exe の隣の game_scripts/Sandbox/cpp/
   build/                    ← MSBuild が書く所（obj・pdb・できたての DLL）
   Sandbox.Scripts.dll       ← 通った物だけを写す
   loaded/…_<番号>.dll       ← 読むのはこの写し
   ↓↑ NativeApi（スクリプト → エンジン）と ManagedApi（エンジン → スクリプト）
EwanEditor.exe（ScriptHost）
```

| 物 | 役目 |
|---|---|
| `Scripting/Cpp/EwanScript.h` | スクリプトが読むただ1つのヘッダ。API とマクロ |
| `Scripting/Cpp/ScriptModule.cpp` | DLL の入口。表を渡し合う・スクリプトを作る / 壊す / 回す・例外を受ける。どのゲームの DLL にも入る |
| `Scripting/Cpp/EwanScript.props` | ゲームの vcxproj が読むビルドの設定 |
| `Scripting/CppScripts` | エンジン側。ビルド・見張り・DLL を読む / 捨てる |
| `Scripting/ScriptHost` | C# と C++ をまとめ、部品を登録表に載せる・入れ替えの順番を守る |

## 決めたことと、なぜ
### 1. エンジンのクラスを見せず、表2枚の境目を残す
- エンジンは静的ライブラリで、C ランタイムも静的（`/MT`）。DLL に直接リンクすると、`GetInstance()` の実体も `new` のメモリの管理も exe と DLL で別々に2つできる。片方で作った `std::string` をもう片方で壊すと落ちる。
- 境目を渡るのは数・ポインタ・それだけの struct と、UTF-8 の文字列（受け取る側が箱を用意する）。だからビルドの設定がエンジンと食い違っても壊れない（`EwanScript.props` は `Common.props` を読まない）。
- 表の大きさを読むときに比べ、違う版でビルドした DLL は断る（`EwanScriptInitialize`）。
- `ManagedApi` という名前は C# の頃の物。C# を消すときに改名する。

### 2. 保存する値は `EW_FIELD` で書く
- C++ には「クラスのメンバを調べる」仕組みが無い。宣言と別の所に一覧を書く形だと、一覧に足し忘れた値が黙って保存されなくなる。宣言そのものをマクロにすれば、書いた値は必ず載る。
- 中身は普通のメンバ変数と、DLL を読んだときに1回だけ表へ足す `static inline` の変数。表は書いた順で、JSON と Inspector のキーはメンバの名前。
- エンジンの部品で「static の初期化で自動登録」を避けているのは、静的ライブラリだと使われない .obj が捨てられるため。DLL には .obj を直接リンクするので、ここでは起きない。

### 3. 入れ替えは「写す → 壊す → 差し替える → 作り直す」
1. シーンを JSON に写し、World を空にする（`OnBeforeScriptReload`）
2. DLL の中のスクリプトを全部壊す（`UnloadGame`）
3. DLL を捨てて（`FreeLibrary`）、新しい写しを読む
4. JSON からシーンを作り直す（`OnAfterScriptReload`）

- **順番を変えない。** DLL を先に捨てると、消えたコードのデストラクタを呼んで落ちる。
- 残るのは保存される値（`EW_FIELD`）だけ。C# と同じ決まり。
- 部品は作ったときの組の番号（`generation`）を覚える。捨て残した部品があっても、新しい DLL の同じ番号の物を触らない。
- 読むのは写し。元を読むと、読んでいる間は上書きできずビルドが失敗する。
- pdb はビルドごとに別の名前。Visual Studio をつないでいると前の pdb を掴まれ、同じ名前だとリンクが失敗する。
- MSBuild には `build/` へ書かせ、通った物だけを写す。リンクに失敗すると、リンカは前の DLL を消すため（2026-12-25 に確かめた）。

### 4. 間違いで止まるのは、その部品だけ
- DLL の入口で例外を全部受け、`Debug::LogError` で報告して、その部品の動きだけを止める（値は残る）。
- null を触った（CPU の例外）も、`_set_se_translator` と `/EHa` で C++ の例外に替えて受ける。
- **受けられない物がある**: 配列の外への書き込み・消えた物へのポインタ（たまたま読める場所だと、別の物を壊して後で落ちる）・スタックあふれ・無限ループ。C# より落ちやすくなるのは、決めたときに分かっている代わりの損。
- Debug の `vector` の `[]` の範囲外は、Visual C++ の確認の窓が出て止まる。範囲が怪しい所は `at()` を使うと、例外になって部品だけが止まる。

### 5. 作り直すかは、ソースの名前と時刻を全部比べて決める
- `sources.txt` に、通ったときのソースの名前と時刻を書いておき、同じならビルドしない。いちばん新しい時刻だけを見ると、消した・古い版へ戻したのを見落とす。
- エンジン側の `Scripting/Cpp/`・`ScriptInterop.h`・`MyMath` も見る（DLL に入るため）。

## スクリプトを書くときの決まり
- **ポインタをフィールドに持たない。** `GetComponent<T>()` の答えは、その更新の中だけで使う。持ち続けるのは `Entity`（番号）で、使う前に `IsAlive()`。
- 見つからなければ空の `Entity`。`if (Entity e = GetWorld().Find("Boss")) { ... }`。空のまま使っても何も起きない。
- いつも `.h` と `.cpp` の2つに分ける。`EW_REGISTER_SCRIPT` は `.cpp` に書く。
- クラスの名前が JSON のキー。名前空間は付けない（DLL がゲームごとに別なので、ほかのゲームとぶつからない）。
- 計算の型はエンジンの `MyMath`。足りない計算はスクリプトに書かず `MyMath.h` に足す。
- **スレッドを作らない。** 動いたまま DLL を捨てると落ちる。
- スクリプトのクラスをさらに継がない。基底クラスに書いた `EW_FIELD` は保存されない（表はクラスごと）。共通の口が要るときは、値を持たないインターフェースを一緒に継ぐ（`class Enemy : public Behaviour, public IHitPoints`）。

## 使い心地（エディタ）
- 「+ 部品を足す」→「新しいスクリプト...」で `.h` と `.cpp` を作って開き、ビルドが通ったら自動で付く。
- コンパイルエラーは前のコードのまま動き続け、Scripts パネルに最初の1つを大きく出す。押すと Visual Studio でその行が開く。ビルドを待つ Inspector にも「失敗」と出す。
- ビルドを始める前にシーンの控えを書き出す。エディタが落ちた後は、次に開いたとき「控えから戻しますか？」と聞く。

## 進める順番
| 番 | 中身 | 手順書 |
|---|---|---|
| 1 | C++ の DLL を C# と並べて読む。基本の API（Entity・World・Time・入力・当たり・UI のボタン）。`FollowX` を移す | `docs/impl/cpp_script_1_dll.md`（2026-12-26 に入れた） |
| 2 | 残りの API（音・シーン・GameState・カメラ・エフェクト・物理・体・UI・アニメーション）と、上の「使い心地」 | まだ |
| 3 | Sandbox の残り 52 ファイルを移す。単独の物が先。互いに `GetComponent` で呼び合う組（`Enemy`・`PlayerHealth`・`Shot` など）は一度に | まだ |
| 4 | C# と .NET を消す。配布・CI・新しいゲームのひな形・手引き | まだ |

- **C# と C++ の間では `GetComponent` できない**（部品の番号が組ごとに別で、相手のクラスを知らない）。呼び合う組を一度に移すのはこのため。
- 同じ名前の部品が両方にあれば C++ が勝つ。移したら `.cs` は消す。

## 今は作らないと決めた物
- `ScriptSystem` の C++ 版（Sandbox で使っていない）
- `EW_FIELD` の範囲・説明・enum・配列（要るようになったら別のマクロで足す。書いた物は直さなくて済む）
