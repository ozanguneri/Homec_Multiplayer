#pragma once

#include <unordered_map>
#include <DirectXMath.h>
#include <Homec/Engine/RenderDistanceSettings.h>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

namespace Homec::Engine
{
	class Scene;
	class Entity;

	// Per-entity gorunurluk durumu. Manager her frame guncel tutar.
	struct VisibilityState
	{
		float Alpha       = 0.0f;   // [0..1] mevcut fade
		float TargetAlpha = 0.0f;   // 0 veya 1 (fade hedefi)
		float LastDistSq  = 0.0f;   // debug / siralama icin
		int   CurrentLOD  = 0;      // stub; ileride mesh array indeksi
		bool  ShouldDraw  = false;  // alpha > 0 ise true
	};

	// Global, kamera-merkezli gorunurluk + fade yoneticisi.
	//
	// Kullanim:
	//   - HomecEngine bir tane tutar.
	//   - Her frame Update(camPos, dt, scene) cagrilir; manager scene'deki tum
	//     entity'leri tarar, her birinin RenderComponent::GetCategory'sine
	//     bakar, mesafeye gore Alpha / ShouldDraw / CurrentLOD hesaplar.
	//   - Render pass'i her entity'den once Get(entity) ile sorgular:
	//       * !ShouldDraw -> draw skip
	//       * Alpha < 1   -> renderer.SetEntityFadeAlpha(alpha)
	//       * draw sonrasi renderer.ClearEntityFadeAlpha()
	//
	// Bu birinci asama: gercek asset unload/refcount yok (settings'teki
	// UnloadExtraDistance sadece "draw skip + alpha 0 reset"); LOD stub.
	class HOMEC_ENGINE_API DistanceVisibilityManager
	{
	public:
		DistanceVisibilityManager() = default;

		void SetSettings(const RenderDistanceSettings& s)
		{
			m_Settings = s;
			m_HasTargetSnapshot = false;
		}
		const RenderDistanceSettings& GetSettings() const { return m_Settings; }
		RenderDistanceSettings& MutableSettings() { return m_Settings; }

		// Sistem etkin mi (kapali iken Get() always-visible doner).
		void SetEnabled(bool e)
		{
			if (m_Enabled != e)
			{
				m_TargetUpdateAccum = 0.0f;
				m_HasTargetSnapshot = false;
			}
			m_Enabled = e;
		}
		bool IsEnabled() const { return m_Enabled; }

		// Scene'deki tum entity'leri tarar; her birinin RenderComponent
		// category'sine ve mesafesine gore Alpha / ShouldDraw / LOD hesapla.
		// camPos: kamera dunya pozisyonu (Y bilesenin uzerinde XZ mesafesi
		// alinir, Scene::RenderScene'deki view-distance culling ile birebir).
		void Update(const DirectX::XMFLOAT3& camPos, float deltaTime, Scene* scene);

		// Render pass icin sorgu API. Entity bilinmiyorsa fully visible doner.
		const VisibilityState& Get(const Entity* entity) const;

		// Yardimci kisayollar (manager kapali iken sirasiyla 1 / true / 0 doner).
		float GetAlpha(const Entity* entity) const   { return Get(entity).Alpha; }
		bool  ShouldDraw(const Entity* entity) const { return !m_Enabled || Get(entity).ShouldDraw; }
		int   GetLOD(const Entity* entity) const     { return Get(entity).CurrentLOD; }

		// Entity bir scene'den kaldirildiginda manager'i temizle.
		void OnEntityRemoved(const Entity* entity);
		void Clear()
		{
			m_States.clear();
			m_TargetUpdateAccum = 0.0f;
			m_HasTargetSnapshot = false;
		}

	private:
		RenderDistanceSettings m_Settings{};
		bool m_Enabled = true;
		float m_TargetUpdateAccum = 0.0f;
		bool m_HasTargetSnapshot = false;

		// Pointer key kullaniyoruz; Scene entity ownership'i koruyor, manager
		// sadece state cache'i tutuyor. Entity silindiginde OnEntityRemoved
		// cagrilmali (Scene::RemoveEntity).
		std::unordered_map<const Entity*, VisibilityState> m_States;

		static const VisibilityState s_Default; // always-visible fallback
	};
}
