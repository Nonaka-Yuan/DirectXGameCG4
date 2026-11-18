#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <typeindex>
#include <vector>

#include "IComponent.h"
#include "ISystem.h"

namespace EwanEngine {

	/// <summary>コンポーネントの種類の番号。0 は「無し」。同じ名前にはいつも同じ番号が付きます（プロセスの間ずっと）</summary>
	using ComponentTypeId = uint32_t;
	inline constexpr ComponentTypeId kInvalidComponentType = 0;

	//=============================================================================
	// 部品の表（ComponentRegistry）
	//=============================================================================


	/// <summary>
	/// コンポーネントの「名前 ⇔ 番号 ⇔ 作り方」の表。**データ駆動の要**です。
	/// </summary>
	/// <remarks>
	/// シーンの JSON に `"Transform": {...}` と書いてあれば、ここで "Transform" を引いて
	/// 型を知らないまま作り、`Load` に中身を渡します。保存はその逆で、番号から名前を引きます。
	///
	/// **エンティティは部品を C++ の型ではなく、この番号で見分けます。** C# の部品は C++ から見ると
	/// 全部同じ型（ManagedComponent）なので、型で見分けると1つのエンティティに1つしか付けられないためです。
	///
	/// **新しいコンポーネントを作ったら `Register` を1回呼ぶだけ**で、JSON にもインスペクタにも出ます。
	/// 呼ぶ場所はエンジンの `RegisterBuiltinEcs`（エンジンの分）か、ゲームの初期化（ゲーム固有の分）。
	/// 「static 変数の初期化で自動登録」はしません。静的ライブラリだと、どこからも参照されない .obj は
	/// リンカに捨てられ、登録ごと消えるためです。
	/// </remarks>
	class ComponentRegistry {
	public:
		struct Info {
			std::string name;
			ComponentTypeId id = kInvalidComponentType;
			/// <summary>C++ の型。C# の部品には無い</summary>
			std::optional<std::type_index> type;
			std::function<std::unique_ptr<IComponent>()> create;
			/// <summary>この部品を動かすのに要るシステムの名前（`SceneSystems` が見る）</summary>
			std::vector<std::string> requiredSystems;
		};

		// --- 登録する・外す ---
		/// <param name="requiredSystems">この部品を動かすのに要るシステム。エディタで付けるとシーンの "systems" に自動で足される</param>
		template <class T>
		static void Register(const std::string& name, std::vector<std::string> requiredSystems = {}) {
			Add(name, typeid(T), [] { return std::make_unique<T>(); }, std::move(requiredSystems));
		}

		/// <summary>作り方を直接渡す版。C# の部品（C++ に型が無い）はこちらで登録します</summary>
		static void RegisterFactory(const std::string& name, std::function<std::unique_ptr<IComponent>()> create, std::vector<std::string> requiredSystems = {}) {
			Add(name, std::nullopt, std::move(create), std::move(requiredSystems));
		}

		/// <summary>外します（番号は覚えたまま。同じ名前をまた登録すると同じ番号に戻る）</summary>
		static void Unregister(const std::string& name);

		// --- 引く ---
		/// <summary>無ければ nullptr</summary>
		static const Info* FindByName(const std::string& name);
		static const Info* FindById(ComponentTypeId id);

		/// <summary>C++ の型の番号。登録していなければ 0</summary>
		template <class T>
		static ComponentTypeId IdOf() {
			// 毎回表を探さないよう覚えておく。ただし 0（まだ登録前）は覚えない
			static ComponentTypeId cached = kInvalidComponentType;
			if (cached == kInvalidComponentType) { cached = FindIdByType(typeid(T)); }
			return cached;
		}

		/// <summary>登録した順。インスペクタの「足す」の候補</summary>
		static const std::vector<Info>& GetAll();

	private:
		static void Add(const std::string& name, std::optional<std::type_index> type, std::function<std::unique_ptr<IComponent>()> create, std::vector<std::string> requiredSystems);
		static ComponentTypeId FindIdByType(std::type_index type);
	};

	//=============================================================================
	// システムの表（SystemRegistry）
	//=============================================================================


	/// <summary>
	/// システムの「名前 → 作り方」の表。シーンの JSON の `"systems": ["Transform", ...]` をここで引きます。
	/// </summary>
	class SystemRegistry {
	public:
		struct Info {
			std::string name;
			std::function<std::unique_ptr<ISystem>()> create;
		};

		template <class T>
		static void Register(const std::string& name) {
			Add(Info{ name, [] { return std::make_unique<T>(); } });
		}

		/// <summary>作り方を直接渡す版。C# のシステム（型が C++ に無い）はこちらで登録します</summary>
		static void RegisterFactory(const std::string& name, std::function<std::unique_ptr<ISystem>()> create) {
			Add(Info{ name, std::move(create) });
		}

		/// <summary>外します。ゲームの C# を捨てるとき、その名前を残さないように</summary>
		static void Unregister(const std::string& name);

		static const Info* FindByName(const std::string& name);

	private:
		static void Add(Info info);
	};

	//=============================================================================
	// エンジンの部品とシステムの登録
	//=============================================================================


	/// <summary>
	/// エンジンが持っているコンポーネントとシステムを全部登録します。何回呼んでも1回ぶんです。
	/// </summary>
	void RegisterBuiltinEcs();
}
