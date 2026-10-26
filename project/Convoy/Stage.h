#pragma once
#include "EwanEngine.h"
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/// <summary>
/// ステージ1つ分のデータと、それとの当たり判定。
/// </summary>
/// <remarks>
/// ブロックは 1 マス kTileSize の格子で持つ。マス (x, y) はワールドの
/// [x * kTileSize, (x + 1) * kTileSize) × [y * kTileSize, (y + 1) * kTileSize) を占める（y = 0 が一番下の段）。
/// 敵は格子に縛らず、種類名と足元の位置のリストで持つ（種類ごとの性能は敵側のデータで持つ）。
/// 保存は JSON。エディタ（StageEditor）とゲームが同じ Stage を見るので、置いたものはその場で遊べる。
/// </remarks>
class Stage {
public:
	/// <summary>1マスの大きさ（ワールド単位）</summary>
	static constexpr float kTileSize = 2.0f;

	enum class Tile : uint8_t {
		kEmpty = 0,
		kBlock = 1,
	};

	/// <summary>敵を1体置く場所。position は足元の中心</summary>
	struct EnemySpawn {
		std::string type;
		MyMath::Vector2 position;
	};

	/// <summary>MoveAndCollide でどの向きにぶつかったか</summary>
	struct CollisionResult {
		bool hitLeft = false;
		bool hitRight = false;
		/// <summary>下にぶつかった＝着地している</summary>
		bool hitFloor = false;
		/// <summary>上にぶつかった＝頭を打った</summary>
		bool hitCeiling = false;
	};

	void Initialize();

	/// <summary>空のステージを作り直す。足場として一番下の段だけ埋める</summary>
	void CreateEmpty(int width, int height);

	/// <summary>JSON から読む。失敗したら false で、中身は変えない</summary>
	bool Load(const std::string& path);
	/// <summary>JSON に書く。フォルダが無ければ作る</summary>
	bool Save(const std::string& path) const;

	/// <summary>大きさを変える。元の中身は左下を揃えて残す</summary>
	void Resize(int width, int height);

	/// <summary>ブロックの見た目を、今の中身に合わせて作り直す（中身を変えたら呼ぶ。SetTile は自動で呼ぶ）</summary>
	void RebuildBlocks();

	void Draw(const EwanEngine::Camera& camera);

	// --- マス ---

	int GetWidth() const { return width_; }
	int GetHeight() const { return height_; }

	/// <summary>範囲外は、左右は壁（kBlock）、上下は空（kEmpty）として返す。左右からは出られず、下には落ちられる</summary>
	Tile GetTile(int x, int y) const;
	/// <summary>範囲外は何もしない</summary>
	void SetTile(int x, int y, Tile tile);

	bool IsSolid(int x, int y) const { return GetTile(x, y) == Tile::kBlock; }
	/// <summary>ワールド座標の点がブロックの中か</summary>
	bool IsSolidAt(const MyMath::Vector3& position) const;

	static int ToTile(float world) { return static_cast<int>(std::floor(world / kTileSize)); }
	/// <summary>マスの下端の中央（足元を置く位置）</summary>
	static MyMath::Vector2 TileFootPosition(int x, int y) { return { (x + 0.5f) * kTileSize, y * kTileSize }; }

	/// <summary>ステージ全体のワールドでの幅・高さ</summary>
	float GetWorldWidth() const { return width_ * kTileSize; }
	float GetWorldHeight() const { return height_ * kTileSize; }

	// --- 当たり判定 ---

	/// <summary>
	/// 中心 center・半分の大きさ halfSize の四角を velocity だけ動かし、ブロックに当たったら手前で止める。
	/// X と Y を別々に動かす（角に引っかからないように）。当たった軸の velocity は 0 になる。
	/// </summary>
	/// <remarks>1フレームの移動量は 1 マスより小さい前提（それ以上だとすり抜けうる）</remarks>
	CollisionResult MoveAndCollide(MyMath::Vector2& center, const MyMath::Vector2& halfSize, MyMath::Vector2& velocity) const;

	/// <summary>四角がどこかのブロックと重なっているか（変形できるかの確認などに使う）</summary>
	bool Overlaps(const MyMath::Vector2& center, const MyMath::Vector2& halfSize) const;

	// --- 配置 ---

	std::vector<EnemySpawn>& GetEnemySpawns() { return enemySpawns_; }
	const std::vector<EnemySpawn>& GetEnemySpawns() const { return enemySpawns_; }

	/// <summary>プレイヤーの開始位置（足元の中心）</summary>
	const MyMath::Vector2& GetPlayerStart() const { return playerStart_; }
	void SetPlayerStart(const MyMath::Vector2& position) { playerStart_ = position; }

	/// <summary>
	/// 右端に着いたときに移るステージのファイル。空なら移らない（右端はただの壁）。
	/// ボス部屋への移動などに使う
	/// </summary>
	const std::string& GetNextStage() const { return nextStage_; }
	void SetNextStage(const std::string& path) { nextStage_ = path; }

	/// <summary>空（キューブマップの DDS）。ファイルに無ければ夜の街（kDefaultSkybox）</summary>
	const std::string& GetSkyboxPath() const { return skyboxPath_; }
	void SetSkyboxPath(const std::string& path) { skyboxPath_ = path; }

	/// <summary>ステージのファイルで空を決めていないときの空</summary>
	static constexpr const char* kDefaultSkybox = "resources/skybox/night_city.dds";

	/// <summary>四角（中心・半分の大きさ）の右端が、ステージの右端に着いているか</summary>
	bool IsAtRightEnd(const MyMath::Vector2& center, const MyMath::Vector2& halfSize) const;

private:
	/// <summary>四角が重なっているマスの範囲（両端を含む）</summary>
	struct TileRange {
		int minX, maxX, minY, maxY;
	};
	static TileRange RangeOf(const MyMath::Vector2& center, const MyMath::Vector2& halfSize);

	int width_ = 0;
	int height_ = 0;
	/// <summary>マスの中身。tiles_[y * width_ + x]</summary>
	std::vector<Tile> tiles_;

	std::vector<EnemySpawn> enemySpawns_;
	MyMath::Vector2 playerStart_ = { 3.0f, 2.0f };
	std::string nextStage_;
	std::string skyboxPath_ = kDefaultSkybox;

	std::unique_ptr<EwanEngine::Model> blockModel_;
	/// <summary>
	/// ブロック1つにつき1つ。定数バッファを持つのでコピーできず、ポインタで持つ。
	/// エディタで置くたびに作り直すと重いので、減っても捨てずに取っておき、先頭 blockCount_ 個だけ使う
	/// </summary>
	std::vector<std::unique_ptr<EwanEngine::WorldTransform>> blockTransforms_;
	/// <summary>そのブロックの上が空いているか（足場。上の縁が光る絵で描く）。blockTransforms_ と同じ並び</summary>
	std::vector<bool> blockIsSurface_;
	size_t blockCount_ = 0;
	/// <summary>足場のブロックの絵（上の縁にシアンの光る線）。ふつうのブロックはモデルの絵（block.dds）</summary>
	uint32_t surfaceTexture_ = 0;
};
