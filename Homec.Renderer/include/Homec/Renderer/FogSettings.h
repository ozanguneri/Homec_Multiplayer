#pragma once
#include <DirectXMath.h>

namespace Homec::Renderer
{
	// Global distance fog ayarlari. DX11Renderer bir tane tutar; runtime'da
	// SettingsMenu / Console / Scene degistirebilir. Scene::SetFog* API'si
	// hala calisir, ancak DX11Renderer::SetFogSettings cagrisi son sozdur
	// (renderer settings Scene'inkini override eder). Sis hesabi:
	//
	//   eyeDist  = length(cameraPos - worldPos)
	//   factor   = saturate( (eyeDist - FogStart) / (FogEnd - FogStart) )
	//   factor  *= FogDensity                            (lineer agirlik)
	//   color    = lerp(litColor, FogColor, saturate(factor))
	//
	// Enabled=false veya FogEnd <= FogStart -> sis devre disi (pixel shader
	// dallanma yapmadan factor 0 ile clamp eder).
	struct FogSettings
	{
		bool  Enabled    = true;

		float FogStart   = 300.0f;
		float FogEnd     = 1200.0f;

		DirectX::XMFLOAT3 FogColor = { 0.62f, 0.68f, 0.72f };
		float FogDensity = 1.0f;
	};
}
