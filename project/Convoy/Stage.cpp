#include "Stage.h"
#include "externals/nlohmann/json.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>四角の端がマスの境目ちょうどにあるとき、隣のマスに入っていると数えないための幅</summary>
	constexpr float kEdgeEpsilon = 0.001f;

	/// <summary>JSON の tiles で使う文字</summary>
	constexpr char kEmptyChar = '.';
	constexpr char kBlockChar = '#';
}

void Stage::Initialize() {
	// 絵は Convoy/tools/generate_environment.js で作る（鋼の板。色は絵が持つのでモデルの色は白のまま）
	blockModel_ = Model::CreateFromOBJ("block");
	surfaceTexture_ = TextureManager::GetInstance()->Load("resources/block/block_top.dds");
	CreateEmpty(64, 12);
}

void Stage::CreateEmpty(int width, int height) {
	width_ = width;
	height_ = height;
	tiles_.assign(static_cast<size_t>(width_) * height_, Tile::kEmpty);
	for (int x = 0; x < width_; ++x) {
		tiles_[x] = Tile::kBlock;
	}
	enemySpawns_.clear();
	playerStart_ = TileFootPosition(2, 1);
	nextStage_.clear();
	skyboxPath_ = kDefaultSkybox;
	RebuildBlocks();
}

void Stage::Resize(int width, int height) {
	if (width <= 0 || height <= 0) {
		return;
	}
	std::vector<Tile> resized(static_cast<size_t>(width) * height, Tile::kEmpty);
	for (int y = 0; y < (std::min)(height, height_); ++y) {
		for (int x = 0; x < (std::min)(width, width_); ++x) {
			resized[static_cast<size_t>(y) * width + x] = tiles_[static_cast<size_t>(y) * width_ + x];
		}
	}
	width_ = width;
	height_ = height;
	tiles_ = std::move(resized);
	RebuildBlocks();
}

bool Stage::Load(const std::string& path) {
	std::ifstream file(path);
	if (!file.is_open()) {
		return false;
	}
	nlohmann::json json;
	try {
		file >> json;
		const int width = json.at("width").get<int>();
		const int height = json.at("height").get<int>();
		const auto& rows = json.at("tiles");
		if (width <= 0 || height <= 0 || static_cast<int>(rows.size()) != height) {
			return false;
		}

		// 行は上の段から並んでいる（ファイルを開いたときに見た目どおりになるように）
		std::vector<Tile> tiles(static_cast<size_t>(width) * height, Tile::kEmpty);
		for (int row = 0; row < height; ++row) {
			const std::string line = rows[row].get<std::string>();
			const int y = height - 1 - row;
			for (int x = 0; x < width && x < static_cast<int>(line.size()); ++x) {
				if (line[x] == kBlockChar) {
					tiles[static_cast<size_t>(y) * width + x] = Tile::kBlock;
				}
			}
		}

		std::vector<EnemySpawn> enemies;
		if (json.contains("enemies")) {
			for (const auto& enemy : json["enemies"]) {
				enemies.push_back({ enemy.at("type").get<std::string>(), { enemy.at("x").get<float>(), enemy.at("y").get<float>() } });
			}
		}

		Vector2 playerStart = TileFootPosition(2, 1);
		if (json.contains("playerStart")) {
			playerStart = { json["playerStart"].at("x").get<float>(), json["playerStart"].at("y").get<float>() };
		}

		std::string nextStage;
		if (json.contains("next")) {
			nextStage = json["next"].get<std::string>();
		}

		std::string skybox = kDefaultSkybox;
		if (json.contains("skybox")) {
			skybox = json["skybox"].get<std::string>();
		}

		// 全部読めてから入れ替える（途中で失敗したら元のまま）
		width_ = width;
		height_ = height;
		tiles_ = std::move(tiles);
		enemySpawns_ = std::move(enemies);
		playerStart_ = playerStart;
		nextStage_ = std::move(nextStage);
		skyboxPath_ = std::move(skybox);
	} catch (const nlohmann::json::exception&) {
		return false;
	}
	RebuildBlocks();
	return true;
}

bool Stage::Save(const std::string& path) const {
	nlohmann::json json;
	json["width"] = width_;
	json["height"] = height_;

	nlohmann::json rows = nlohmann::json::array();
	for (int y = height_ - 1; y >= 0; --y) {
		std::string line(width_, kEmptyChar);
		for (int x = 0; x < width_; ++x) {
			if (GetTile(x, y) == Tile::kBlock) {
				line[x] = kBlockChar;
			}
		}
		rows.push_back(line);
	}
	json["tiles"] = rows;

	json["playerStart"] = { { "x", playerStart_.x }, { "y", playerStart_.y } };

	nlohmann::json enemies = nlohmann::json::array();
	for (const EnemySpawn& enemy : enemySpawns_) {
		enemies.push_back({ { "type", enemy.type }, { "x", enemy.position.x }, { "y", enemy.position.y } });
	}
	json["enemies"] = enemies;
	if (!nextStage_.empty()) {
		json["next"] = nextStage_;
	}
	if (skyboxPath_ != kDefaultSkybox) {
		json["skybox"] = skyboxPath_;
	}

	const std::filesystem::path filePath(path);
	if (filePath.has_parent_path()) {
		std::error_code error;
		std::filesystem::create_directories(filePath.parent_path(), error);
	}
	std::ofstream file(path);
	if (!file.is_open()) {
		return false;
	}
	file << json.dump(2) << "\n";
	return true;
}

void Stage::RebuildBlocks() {
	blockCount_ = 0;
	for (int y = 0; y < height_; ++y) {
		for (int x = 0; x < width_; ++x) {
			if (GetTile(x, y) != Tile::kBlock) {
				continue;
			}
			if (blockCount_ == blockTransforms_.size()) {
				auto transform = std::make_unique<WorldTransform>();
				transform->Initialize();
				blockTransforms_.push_back(std::move(transform));
			}
			if (blockIsSurface_.size() <= blockCount_) {
				blockIsSurface_.resize(blockCount_ + 1);
			}
			// 上が空いていれば足場（上の段がステージの外でも空いている扱い）
			blockIsSurface_[blockCount_] = GetTile(x, y + 1) != Tile::kBlock;
			WorldTransform& transform = *blockTransforms_[blockCount_];
			// 箱のモデルは -1〜+1 なので、スケール = マスの半分の大きさ
			const float half = kTileSize * 0.5f;
			transform.scale_ = { half, half, half };
			transform.translation_ = { (x + 0.5f) * kTileSize, (y + 0.5f) * kTileSize, 0.0f };
			transform.UpdateMatrix();
			transform.TransferMatrix();
			++blockCount_;
		}
	}
}

void Stage::Draw(const Camera& camera) {
	Model::PreDraw();
	for (size_t i = 0; i < blockCount_; ++i) {
		if (blockIsSurface_[i]) {
			blockModel_->Draw(*blockTransforms_[i], camera, surfaceTexture_);
		} else {
			blockModel_->Draw(*blockTransforms_[i], camera);
		}
	}
	Model::PostDraw();
}

Stage::Tile Stage::GetTile(int x, int y) const {
	if (x < 0 || x >= width_) {
		return Tile::kBlock;
	}
	if (y < 0 || y >= height_) {
		return Tile::kEmpty;
	}
	return tiles_[static_cast<size_t>(y) * width_ + x];
}

void Stage::SetTile(int x, int y, Tile tile) {
	if (x < 0 || x >= width_ || y < 0 || y >= height_) {
		return;
	}
	Tile& current = tiles_[static_cast<size_t>(y) * width_ + x];
	if (current == tile) {
		return;
	}
	current = tile;
	RebuildBlocks();
}

bool Stage::IsAtRightEnd(const Vector2& center, const Vector2& halfSize) const {
	// 右の外は壁なので、押し付けると右端ちょうどで止まる。少し手前から着いたとみなす
	return center.x + halfSize.x >= GetWorldWidth() - kEdgeEpsilon * 10.0f;
}

bool Stage::IsSolidAt(const Vector3& position) const {
	return IsSolid(ToTile(position.x), ToTile(position.y));
}

Stage::TileRange Stage::RangeOf(const Vector2& center, const Vector2& halfSize) {
	// 両側とも少し内側で取る。ブロックにぴったり接しているだけのとき（床の上に立っている・壁に付いている）は
	// 重なりに数えない。押し戻した位置は浮動小数の誤差で境目をわずかに越えることがあり、
	// 片側だけだと、足場の上で足元の段が「横の壁」や「重なり」に数えられてしまう
	return {
		ToTile(center.x - halfSize.x + kEdgeEpsilon),
		ToTile(center.x + halfSize.x - kEdgeEpsilon),
		ToTile(center.y - halfSize.y + kEdgeEpsilon),
		ToTile(center.y + halfSize.y - kEdgeEpsilon),
	};
}

bool Stage::Overlaps(const Vector2& center, const Vector2& halfSize) const {
	const TileRange range = RangeOf(center, halfSize);
	for (int y = range.minY; y <= range.maxY; ++y) {
		for (int x = range.minX; x <= range.maxX; ++x) {
			if (IsSolid(x, y)) {
				return true;
			}
		}
	}
	return false;
}

Stage::CollisionResult Stage::MoveAndCollide(Vector2& center, const Vector2& halfSize, Vector2& velocity) const {
	CollisionResult result;

	// --- X ---
	// 進む側の端の列だけ調べる。反対側に元から重なっているブロックで押し戻されないように
	center.x += velocity.x;
	if (velocity.x != 0.0f) {
		const TileRange range = RangeOf(center, halfSize);
		const int column = (velocity.x > 0.0f) ? range.maxX : range.minX;
		for (int y = range.minY; y <= range.maxY; ++y) {
			if (!IsSolid(column, y)) {
				continue;
			}
			if (velocity.x > 0.0f) {
				center.x = column * kTileSize - halfSize.x;
				result.hitRight = true;
			} else {
				center.x = (column + 1) * kTileSize + halfSize.x;
				result.hitLeft = true;
			}
			velocity.x = 0.0f;
			break;
		}
	}

	// --- Y ---（X で位置を直してから調べる）
	center.y += velocity.y;
	if (velocity.y != 0.0f) {
		const TileRange range = RangeOf(center, halfSize);
		const int row = (velocity.y > 0.0f) ? range.maxY : range.minY;
		for (int x = range.minX; x <= range.maxX; ++x) {
			if (!IsSolid(x, row)) {
				continue;
			}
			if (velocity.y > 0.0f) {
				center.y = row * kTileSize - halfSize.y;
				result.hitCeiling = true;
			} else {
				center.y = (row + 1) * kTileSize + halfSize.y;
				result.hitFloor = true;
			}
			velocity.y = 0.0f;
			break;
		}
	}

	return result;
}
