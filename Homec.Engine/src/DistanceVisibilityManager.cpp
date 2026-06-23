#include <Homec/Engine/DistanceVisibilityManager.h>
#include <Homec/Engine/Scene.h>
#include <Homec/Engine/Entity.h>
#include <Homec/Engine/RenderComponent.h>
#include <Homec/Engine/TransformComponent.h>

#include <algorithm>

using namespace Homec::Engine;

const VisibilityState DistanceVisibilityManager::s_Default = []
{
	VisibilityState v;
	v.Alpha = 1.0f;
	v.TargetAlpha = 1.0f;
	v.ShouldDraw = true;
	v.CurrentLOD = 0;
	return v;
}();

void DistanceVisibilityManager::Update(const DirectX::XMFLOAT3& camPos, float deltaTime, Scene* scene)
{
	if (!m_Enabled || !scene) return;
	if (deltaTime < 0.0f) deltaTime = 0.0f;
	if (deltaTime > 0.25f) deltaTime = 0.25f; // bir donma sonrasi alpha sicramasini engelle

	constexpr float kTargetUpdateInterval = 0.10f;
	m_TargetUpdateAccum += deltaTime;
	const bool refreshTargets = !m_HasTargetSnapshot || m_TargetUpdateAccum >= kTargetUpdateInterval;

	if (refreshTargets)
	{
		m_TargetUpdateAccum = 0.0f;
		m_HasTargetSnapshot = true;

		const auto& entities = scene->GetEntities();
		for (Entity* entity : entities)
		{
			if (!entity) continue;
			auto* rc = entity->GetComponent<RenderComponent>();
			if (!rc) continue;
			// Terrain'i fade etme (cok genis, tek mesh; hep gorunur kalsin).
			if (rc->GetTerrain()) continue;

			auto* tf = entity->GetComponent<TransformComponent>();
			if (!tf) continue;

			const RenderCategory cat = rc->GetCategory();
			const float catDist  = m_Settings.DistanceFor(cat);
			const float fadeIn   = (m_Settings.FadeRange > 0.0f) ? m_Settings.FadeRange : 1.0f;
			const float preload  = catDist + m_Settings.PreloadExtraDistance;
			const float unload   = catDist + m_Settings.UnloadExtraDistance;

			// XZ-plane mesafesi. Buyuk modellerde pivot/merkez degil, bounding
			// sphere'in kameraya en yakin kenari esas alinir.
			const DirectX::XMFLOAT3 visCenter = rc->GetVisibilityCenterWorld(*tf);
			const float visRadiusXZ = rc->GetVisibilityRadiusXZ(*tf);
			const float ddx = visCenter.x - camPos.x;
			const float ddz = visCenter.z - camPos.z;
			const float centerDistSq = ddx * ddx + ddz * ddz;
			const float centerDist   = sqrtf(centerDistSq);
			const float dist         = (std::max)(0.0f, centerDist - visRadiusXZ);
			const float distSq       = dist * dist;

			VisibilityState& st = m_States[entity];
			st.LastDistSq = distSq;

			// Hedef alpha:
			//   dist <= catDist - fadeIn       -> 1.0  (tamamen gorunur)
			//   catDist - fadeIn < d <= catDist -> lerp 1 -> baslangic_band  (fade-out girisi)
			//   catDist < d <= preload          -> lerp band -> 0
			//   d > preload                     -> 0  (preload bolgesinde de cizilmez)
			// Sade ve oku-kolay: catDist'in 'fadeIn' metre oncesinden 0'a do.
			float target;
			if (dist <= catDist - fadeIn)
				target = 1.0f;
			else if (dist >= catDist)
				target = 0.0f;
			else
				target = (catDist - dist) / fadeIn; // [0..1]
			// Preload/unload zonelarinda zaten target 0; ekstra clamp:
			if (dist > preload) target = 0.0f;

			st.TargetAlpha = std::clamp(target, 0.0f, 1.0f);

			// Unload zonu: alpha kesin 0, draw skip (ileride asset unload buraya bagli).
			if (dist > unload)
			{
				st.Alpha = 0.0f;
				st.TargetAlpha = 0.0f;
			}

			// LOD stub: ileride model->GetLODs() varsa burada esik tablosuna gore
			// index hesaplanir. Simdilik tek mesh -> her zaman 0.
			st.CurrentLOD = 0;
		}
	}

	for (auto& statePair : m_States)
	{
		VisibilityState& st = statePair.second;
		const float speed = (st.TargetAlpha > st.Alpha) ? m_Settings.FadeInSpeed
														: m_Settings.FadeOutSpeed;
		const float step = speed * deltaTime;
		if (st.Alpha < st.TargetAlpha) st.Alpha = (std::min)(st.Alpha + step, st.TargetAlpha);
		else                            st.Alpha = (std::max)(st.Alpha - step, st.TargetAlpha);

		st.ShouldDraw = (st.Alpha > 0.001f);
	}
}

const VisibilityState& DistanceVisibilityManager::Get(const Entity* entity) const
{
	if (!m_Enabled) return s_Default;
	auto it = m_States.find(entity);
	if (it == m_States.end()) return s_Default;
	return it->second;
}

void DistanceVisibilityManager::OnEntityRemoved(const Entity* entity)
{
	m_States.erase(entity);
}
