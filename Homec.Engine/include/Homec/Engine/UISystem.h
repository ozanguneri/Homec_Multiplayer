#pragma once
#include <string>

#ifdef HOMEC_ENGINE_EXPORTS
#define HOMEC_ENGINE_API __declspec(dllexport)
#else
#define HOMEC_ENGINE_API __declspec(dllimport)
#endif

struct ID2D1Bitmap;
namespace Homec::Renderer { class DX11Renderer; }

namespace Homec::Engine
{
    class HOMEC_ENGINE_API UISystem
    {
    public:
        void SetRenderer(Homec::Renderer::DX11Renderer* renderer);

        // Basit text
        void DrawTextElement(const std::wstring& text, float x, float y,
                      float fontSize = 16.0f,
                      float r = 1.0f, float g = 1.0f, float b = 1.0f, float a = 1.0f);

        // MSDF varsa gercek genislik, yoksa fontSize bazli tahmini genislik dondurur.
        float MeasureTextWidth(const std::wstring& text, float fontSize) const;

        // FPS sayaci
        void DrawFPS(float deltaTime, float x = 10.0f, float y = 10.0f);

        // Koordinat gosterici (X, Y, Z)
        void DrawCoordinates(float posX, float posY, float posZ,
                             float x = 10.0f, float y = 110.0f);

        // HP / progress bar
        void DrawProgressBar(float x, float y, float width, float height,
                             float fillPercent,
                             float fgR = 0.0f, float fgG = 1.0f, float fgB = 0.0f,
                             float bgR = 0.3f, float bgG = 0.3f, float bgB = 0.3f);

        // Label + progress bar
        void DrawHealthBar(const std::wstring& label,
                           float x, float y, float width, float height,
                           float currentHP, float maxHP);

        // Frame baslat/bitir (renderer'in BeginUI/EndUI'sini sarar)
        void Begin();
        void End();

        void SetCursorBitmap(ID2D1Bitmap* bmp) { m_CursorBitmap = bmp; }

    private:
        void TryInitializeDefaultMSDFFont();

        Homec::Renderer::DX11Renderer* m_Renderer = nullptr;
        ID2D1Bitmap* m_CursorBitmap = nullptr;
        bool m_TriedInitMSDFFont = false;
        bool m_DefaultMSDFFontReady = false;
    };
}
