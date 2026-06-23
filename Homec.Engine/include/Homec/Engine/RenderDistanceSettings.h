#pragma once

namespace Homec::Engine
{
	// Bir RenderComponent'in hangi mesafe kategorisinde degerlendirilecegini
	// belirler. DistanceVisibilityManager bu enum'a bakip RenderDistanceSettings
	// icindeki ilgili mesafeyi secer.
	enum class RenderCategory
	{
		Generic = 0,
		Terrain,
		Building,
		Tree,
		Bush,
		Rock,
		Npc,
		Citizen,
		Player,
		SmallProp,
		Grass,
	};

	// Global mesafe + fade ayarlari. HomecEngine bir tane tutar, runtime'da
	// SettingsMenu / Console uzerinden degistirebilir. Tum mesafeler dunya
	// birimi (m) olarak yorumlanir; XZ-plane mesafesi kullanilir (Scene'deki
	// mevcut culling ile ayni mantik).
	struct RenderDistanceSettings
	{
		float TerrainDistance      = 300.0f;
		float BuildingDistance     = 200;
		float TreeDistance         = 300.0f;
		float BushDistance         = 300.0f;  // calilar agaclardan daha yakin kaybolur
		float RockDistance         = 300.0f;
		float NpcDistance          = 250.0f;
		float CitizenDistance      = 160.0f;
		float PlayerDistance       = 300.0f;
		float SmallPropDistance    = 300.0f;
		float GrassDistance        = 300.0f;

		// Genel fade band genisligi: kategori mesafesinin son FadeRange metresi
		// alpha lerp ile gosterilir (1 -> 0). Erken gorulen "pop-in" engellenir.
		float FadeRange            = 50.0f;

		// Kategori mesafesinin disinda kalan extra zonelar:
		//   PreloadExtraDistance: bu zonda asset arka planda hazir (ileride
		//     gercek streaming/yukleme sistemi devreye girince kullanilir;
		//     simdilik state korunur ama draw skip).
		//   UnloadExtraDistance:  bu zonda fade alpha 0 reset, draw kesin skip.
		float PreloadExtraDistance = 150.0f;
		float UnloadExtraDistance  = 200.0f;

		// Alpha hedefe yaklasirken kullanilan lerp hizi (alpha/sn).
		float FadeInSpeed          = 1.5f;
		float FadeOutSpeed         = 1.8f;

		// Kategoriye gore mesafeyi getir (manager bunu cagirir).
		float DistanceFor(RenderCategory cat) const
		{
			switch (cat)
			{
			case RenderCategory::Terrain:   return TerrainDistance;
			case RenderCategory::Building:  return BuildingDistance;
			case RenderCategory::Tree:      return TreeDistance;
			case RenderCategory::Bush:      return BushDistance;
			case RenderCategory::Rock:      return RockDistance;
			case RenderCategory::Npc:       return NpcDistance;
			case RenderCategory::Citizen:   return CitizenDistance;
			case RenderCategory::Player:    return PlayerDistance;
			case RenderCategory::SmallProp: return SmallPropDistance;
			case RenderCategory::Grass:     return GrassDistance;
			case RenderCategory::Generic:
			default:                        return TreeDistance; // makul default
			}
		}
	};
}
