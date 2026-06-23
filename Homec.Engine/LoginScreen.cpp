#include "Homec/Engine/LoginScreen.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/AudioSystem.h"
#include "Homec/Engine/Input.h"
#include "Homec/Engine/HttpClient.h"
#include "Homec/Renderer/DX11Renderer.h"

#include <Windows.h>
#include <filesystem>
#include <vector>
#include <cmath>
#include <cstdlib>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mfobjects.h>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

using namespace Homec::Engine;

LoginScreen::LoginScreen() {}

LoginScreen::~LoginScreen()
{
	Shutdown();
}

bool LoginScreen::Initialize(Homec::Renderer::DX11Renderer* renderer, UISystem* ui,
	int viewportW, int viewportH, const std::string& apiBaseUrl)
{
	m_Renderer = renderer;
	m_UI = ui;
	m_ViewportW = viewportW;
	m_ViewportH = viewportH;
	m_ApiBaseUrl = apiBaseUrl;
	m_LoggedIn = false;
	m_Username.clear();
	m_Password.clear();
	m_ServerIP.clear();
	m_ActiveField = LoginField::Username;
	m_Timer = 0.0f;
	m_ErrorMessage.clear();
	m_ErrorTimer = 0.0f;

	LoadBackgroundVideo();
	if (!m_VideoActive)
		LoadBackgroundImage();
	LoadBackgroundMusic();

	OutputDebugStringA("[LoginScreen] Initialize tamamlandi.\n");
	return true;
}

void LoginScreen::Shutdown()
{
	StopMusic();

	if (m_VideoReader)
	{
		m_VideoReader->Release();
		m_VideoReader = nullptr;
	}
	m_VideoActive = false;

	if (m_Renderer)
		m_Renderer->ClearLoadingBackground();
	m_BgLoaded = false;
}

void LoginScreen::LoadBackgroundVideo()
{
	if (!m_Renderer) return;

	std::filesystem::path loginDir =
		std::filesystem::path(m_Renderer->GetAssetsPath()) / L"login";

	std::vector<std::wstring> videoFiles;
	if (std::filesystem::exists(loginDir))
	{
		for (auto& entry : std::filesystem::directory_iterator(loginDir))
		{
			if (entry.is_regular_file())
			{
				auto ext = entry.path().extension().wstring();
				for (auto& c : ext) c = towlower(c);
				if (ext == L".mp4" || ext == L".wmv" || ext == L".avi")
					videoFiles.push_back(entry.path().wstring());
			}
		}
	}

	if (videoFiles.empty())
	{
		OutputDebugStringA("[LoginScreen] login/ klasorunde video bulunamadi.\n");
		return;
	}

	int idx = rand() % static_cast<int>(videoFiles.size());
	const std::wstring& videoPath = videoFiles[idx];

	// MF SourceReader olustur
	IMFAttributes* attrs = nullptr;
	MFCreateAttributes(&attrs, 1);
	if (attrs)
		attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);

	HRESULT hr = MFCreateSourceReaderFromURL(videoPath.c_str(), attrs, &m_VideoReader);
	if (attrs) attrs->Release();

	if (FAILED(hr) || !m_VideoReader)
	{
		OutputDebugStringA("[LoginScreen] Video SourceReader olusturulamadi!\n");
		return;
	}

	// Ses akisini devre disi birak (ayri muzik caliyor)
	m_VideoReader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
	m_VideoReader->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

	// Cikis formatini RGB32 (BGRA) olarak ayarla
	IMFMediaType* outputType = nullptr;
	MFCreateMediaType(&outputType);
	if (outputType)
	{
		outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		outputType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
		hr = m_VideoReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, outputType);
		outputType->Release();

		if (FAILED(hr))
		{
			OutputDebugStringA("[LoginScreen] Video output type ayarlanamadi!\n");
			m_VideoReader->Release();
			m_VideoReader = nullptr;
			return;
		}
	}

	// Video boyutlarini ve FPS'i al
	IMFMediaType* currentType = nullptr;
	hr = m_VideoReader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &currentType);
	if (SUCCEEDED(hr) && currentType)
	{
		UINT32 w = 0, h = 0;
		MFGetAttributeSize(currentType, MF_MT_FRAME_SIZE, &w, &h);
		m_VideoWidth = w;
		m_VideoHeight = h;

		// Stride: negatif = bottom-up, pozitif = top-down
		UINT32 strideAbs = 0;
		hr = currentType->GetUINT32(MF_MT_DEFAULT_STRIDE, &strideAbs);
		if (FAILED(hr))
		{
			// MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING ile top-down cikmali
			m_VideoStride = (LONG)(w * 4);
		}
		else
		{
			m_VideoStride = (LONG)strideAbs;
		}

		UINT32 num = 0, den = 0;
		MFGetAttributeRatio(currentType, MF_MT_FRAME_RATE, &num, &den);
		if (num > 0 && den > 0)
			m_VideoFPS = (float)num / (float)den;
		else
			m_VideoFPS = 30.0f;

		currentType->Release();
	}

	m_VideoActive = true;
	m_VideoFrameAccum = 0.0f;

	// Ilk frame'i hemen decode et
	DecodeNextVideoFrame();

	OutputDebugStringA(("[LoginScreen] Video yuklendi: " +
		std::to_string(m_VideoWidth) + "x" + std::to_string(m_VideoHeight) +
		" stride=" + std::to_string(m_VideoStride) +
		" @ " + std::to_string((int)m_VideoFPS) + "fps\n").c_str());
}

void LoginScreen::DecodeNextVideoFrame()
{
	if (!m_VideoReader || !m_Renderer || m_VideoWidth == 0 || m_VideoHeight == 0) return;

	DWORD streamIdx = 0, flags = 0;
	LONGLONG timestamp = 0;
	IMFSample* sample = nullptr;

	HRESULT hr = m_VideoReader->ReadSample(
		MF_SOURCE_READER_FIRST_VIDEO_STREAM,
		0, &streamIdx, &flags, &timestamp, &sample);

	if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
	{
		// Video bitti — basa sar (loop)
		PROPVARIANT var;
		PropVariantInit(&var);
		var.vt = VT_I8;
		var.hVal.QuadPart = 0;
		m_VideoReader->SetCurrentPosition(GUID_NULL, var);
		PropVariantClear(&var);

		// Tekrar oku
		hr = m_VideoReader->ReadSample(
			MF_SOURCE_READER_FIRST_VIDEO_STREAM,
			0, &streamIdx, &flags, &timestamp, &sample);
	}

	if (FAILED(hr) || !sample) return;

	IMFMediaBuffer* mediaBuffer = nullptr;
	hr = sample->ConvertToContiguousBuffer(&mediaBuffer);
	if (FAILED(hr) || !mediaBuffer) { sample->Release(); return; }

	// IMF2DBuffer ile gercek pitch degerini al
	IMF2DBuffer* buffer2D = nullptr;
	hr = mediaBuffer->QueryInterface(__uuidof(IMF2DBuffer), (void**)&buffer2D);

	UINT dstStride = m_VideoWidth * 4;
	std::vector<BYTE> output(dstStride * m_VideoHeight);

	if (SUCCEEDED(hr) && buffer2D)
	{
		BYTE* scanline0 = nullptr;
		LONG pitch = 0;
		hr = buffer2D->Lock2D(&scanline0, &pitch);
		if (SUCCEEDED(hr) && scanline0)
		{
			LONG absPitch = (pitch < 0) ? -pitch : pitch;
			bool bottomUp = (pitch < 0);

			for (UINT row = 0; row < m_VideoHeight; row++)
			{
				UINT srcRow = bottomUp ? (m_VideoHeight - 1 - row) : row;
				const BYTE* src = scanline0 + srcRow * absPitch;
				BYTE* dst = output.data() + row * dstStride;
				memcpy(dst, src, dstStride);
			}

			buffer2D->Unlock2D();

			m_Renderer->UpdateLoadingBackgroundFromMemory(
				output.data(), m_VideoWidth, m_VideoHeight, dstStride);
			m_BgLoaded = true;
		}
		buffer2D->Release();
	}
	else
	{
		// IMF2DBuffer desteklenmiyorsa fallback: MFCalculateImageSize ile stride hesapla
		BYTE* srcPixels = nullptr;
		DWORD maxLen = 0, curLen = 0;
		hr = mediaBuffer->Lock(&srcPixels, &maxLen, &curLen);
		if (SUCCEEDED(hr) && srcPixels)
		{
			// Gercek stride'i buffer boyutundan hesapla
			UINT actualStride = curLen / m_VideoHeight;
			if (actualStride < dstStride)
				actualStride = dstStride;

			bool bottomUp = (m_VideoStride < 0);

			for (UINT row = 0; row < m_VideoHeight; row++)
			{
				UINT srcRow = bottomUp ? (m_VideoHeight - 1 - row) : row;
				const BYTE* src = srcPixels + srcRow * actualStride;
				BYTE* dst = output.data() + row * dstStride;
				memcpy(dst, src, dstStride);
			}

			mediaBuffer->Unlock();

			m_Renderer->UpdateLoadingBackgroundFromMemory(
				output.data(), m_VideoWidth, m_VideoHeight, dstStride);
			m_BgLoaded = true;
		}
	}

	mediaBuffer->Release();
	sample->Release();
}

void LoginScreen::LoadBackgroundImage()
{
	if (!m_Renderer) return;

	std::filesystem::path loginDir =
		std::filesystem::path(m_Renderer->GetAssetsPath()) / L"login";

	std::vector<std::wstring> imgFiles;
	if (std::filesystem::exists(loginDir))
	{
		for (auto& entry : std::filesystem::directory_iterator(loginDir))
		{
			if (entry.is_regular_file())
			{
				auto ext = entry.path().extension().wstring();
				// kucuk harfe cevir
				for (auto& c : ext) c = towlower(c);
				if (ext == L".png" || ext == L".jpg" || ext == L".jpeg")
					imgFiles.push_back(entry.path().wstring());
			}
		}
	}

	if (!imgFiles.empty())
	{
		int idx = rand() % static_cast<int>(imgFiles.size());
		m_Renderer->LoadLoadingBackground(imgFiles[idx]);
		m_BgLoaded = true;
		OutputDebugStringA("[LoginScreen] Arka plan resmi yuklendi.\n");
	}
	else
	{
		OutputDebugStringA("[LoginScreen] login/ klasorunde resim bulunamadi.\n");
	}
}

void LoginScreen::LoadBackgroundMusic()
{
	if (!m_Renderer) return;

	std::filesystem::path loginDir =
		std::filesystem::path(m_Renderer->GetAssetsPath()) / L"login";

	std::vector<std::wstring> musicFiles;
	if (std::filesystem::exists(loginDir))
	{
		for (auto& entry : std::filesystem::directory_iterator(loginDir))
		{
			if (entry.is_regular_file())
			{
				auto ext = entry.path().extension().wstring();
				for (auto& c : ext) c = towlower(c);
				if (ext == L".wav" || ext == L".mp3" || ext == L".wma")
					musicFiles.push_back(entry.path().wstring());
			}
		}
	}

	if (!musicFiles.empty())
	{
		int idx = rand() % static_cast<int>(musicFiles.size());
		std::string soundName = "login_bgm";
		if (AudioSystem::LoadSound(soundName, musicFiles[idx]))
		{
			auto* clip = AudioSystem::GetClip(soundName);
			if (clip)
			{
				m_MusicVoice = AudioSystem::CreateSourceVoice(clip->Format);
				if (m_MusicVoice)
				{
					XAUDIO2_BUFFER buffer = {};
					buffer.AudioBytes = static_cast<UINT32>(clip->Data.size());
					buffer.pAudioData = clip->Data.data();
					buffer.Flags = XAUDIO2_END_OF_STREAM;
					buffer.LoopCount = XAUDIO2_LOOP_INFINITE;

					m_MusicVoice->SubmitSourceBuffer(&buffer);
					m_MusicVoice->SetVolume(0.4f);
					m_MusicVoice->Start();
					m_MusicPlaying = true;
					OutputDebugStringA("[LoginScreen] Muzik baslatildi.\n");
				}
			}
		}
	}
	else
	{
		OutputDebugStringA("[LoginScreen] login/ klasorunde muzik dosyasi bulunamadi.\n");
	}
}

void LoginScreen::StopMusic()
{
	if (m_MusicVoice)
	{
		m_MusicVoice->Stop();
		m_MusicVoice->FlushSourceBuffers();
		m_MusicVoice->DestroyVoice();
		m_MusicVoice = nullptr;
	}
	m_MusicPlaying = false;
}

void LoginScreen::Update(float deltaTime)
{
	m_Timer += deltaTime;

	// Video arka plan: frame decode zamanlamasi
	if (m_VideoActive && m_VideoReader)
	{
		m_VideoFrameAccum += deltaTime;
		float frameInterval = 1.0f / m_VideoFPS;
		while (m_VideoFrameAccum >= frameInterval)
		{
			DecodeNextVideoFrame();
			m_VideoFrameAccum -= frameInterval;
		}
	}
	else
	{
		// Statik resim animasyonu: yavas zoom ve pan
		m_BgZoom = 1.0f + 0.05f * sinf(m_Timer * 0.15f);
		m_BgPanX = 15.0f * sinf(m_Timer * 0.1f);
	}

	// Hata mesaji zamanlayici
	if (m_ErrorTimer > 0.0f)
		m_ErrorTimer -= deltaTime;

	// Login buton ve field hover/click kontrolu
	Input::UpdateMouseDelta(Input::OwnerWindow);
	int mx = Input::MouseScreenX;
	int my = Input::MouseScreenY;

	// Koordinatlar DrawLoginPanel ile eslesmeli
	float panelW = 420.0f;
	float panelH = 460.0f;
	float panelX = (float)m_ViewportW * 0.5f - panelW * 0.5f;
	float panelY = (float)m_ViewportH * 0.5f - panelH * 0.5f - 30.0f;

	float fieldX = panelX + 35.0f;
	float fieldW = panelW - 70.0f;
	float fieldH = 38.0f;
	float usernameY = panelY + 110.0f;
	float passwordY = panelY + 190.0f;
	float serverIPY = panelY + 270.0f;

	float btnX = panelX + 60.0f;
	float btnY = panelY + 355.0f;
	float btnW = panelW - 120.0f;
	float btnH = 45.0f;

	m_LoginButtonHovered = (mx >= (int)btnX && mx < (int)(btnX + btnW) &&
		my >= (int)btnY && my < (int)(btnY + btnH));

	// Sol tik: field focus degistir veya login butonu
	if (Input::MouseLButtonJustPressed)
	{
		if (mx >= (int)fieldX && mx < (int)(fieldX + fieldW) &&
			my >= (int)usernameY && my < (int)(usernameY + fieldH))
		{
			m_ActiveField = LoginField::Username;
		}
		else if (mx >= (int)fieldX && mx < (int)(fieldX + fieldW) &&
			my >= (int)passwordY && my < (int)(passwordY + fieldH))
		{
			m_ActiveField = LoginField::Password;
		}
		else if (mx >= (int)fieldX && mx < (int)(fieldX + fieldW) &&
			my >= (int)serverIPY && my < (int)(serverIPY + fieldH))
		{
			m_ActiveField = LoginField::ServerIP;
		}
		else if (m_LoginButtonHovered)
		{
			AttemptLogin();
		}
	}

	// Ctrl+V: Pano'dan yapistir
	if (Input::CtrlVJustPressed)
	{
		if (OpenClipboard(nullptr))
		{
			HANDLE hData = GetClipboardData(CF_UNICODETEXT);
			if (hData)
			{
				wchar_t* pText = static_cast<wchar_t*>(GlobalLock(hData));
				if (pText)
				{
					std::wstring& field = (m_ActiveField == LoginField::Username) ? m_Username
										: (m_ActiveField == LoginField::Password) ? m_Password
										: m_ServerIP;
					size_t maxLen = (m_ActiveField == LoginField::Username) ? 32
								 : (m_ActiveField == LoginField::Password) ? 64 : 45;
					for (wchar_t c : std::wstring(pText))
					{
						if (field.length() >= maxLen) break;
						if (c >= 32) field += c;
					}
					GlobalUnlock(hData);
				}
			}
			CloseClipboard();
		}
	}

	// Ctrl+C: Aktif alani kopyala (sifre kopyalanamaz)
	if (Input::CtrlCJustPressed && m_ActiveField != LoginField::Password)
	{
		const std::wstring& copyText = (m_ActiveField == LoginField::Username) ? m_Username : m_ServerIP;
		if (!copyText.empty())
		{
		size_t byteLen = (copyText.size() + 1) * sizeof(wchar_t);
		HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, byteLen);
		if (hMem)
		{
			wchar_t* pMem = static_cast<wchar_t*>(GlobalLock(hMem));
			if (pMem)
			{
				wmemcpy(pMem, copyText.c_str(), copyText.size() + 1);
				GlobalUnlock(hMem);
				if (OpenClipboard(nullptr))
				{
					EmptyClipboard();
					SetClipboardData(CF_UNICODETEXT, hMem);
					CloseClipboard();
				}
			}
		}
		}
	}
}

void LoginScreen::Draw()
{
	if (!m_Renderer || !m_UI) return;

	m_Renderer->BeginFrame(0.02f, 0.02f, 0.05f);
	m_UI->Begin();

	DrawBackground();
	DrawLoginPanel();

	// Alt bilgi
	float W = (float)m_ViewportW;
	float H = (float)m_ViewportH;
	m_UI->DrawTextElement(L"Homec Engine v1.0",
		14.0f, H - 24.0f, 12.0f, 0.38f, 0.38f, 0.42f, 0.7f);
	m_UI->DrawTextElement(L"\xA9 2025 Homec Studio",
		W - 200.0f, H - 24.0f, 12.0f, 0.38f, 0.38f, 0.42f, 0.7f);

	m_UI->End();
	m_Renderer->EndFrame();
}

void LoginScreen::DrawBackground()
{
	float W = (float)m_ViewportW;
	float H = (float)m_ViewportH;

	if (m_BgLoaded && m_Renderer->HasLoadingBackground())
	{
		if (m_VideoActive)
		{
			// Video arka plan: tam ekran, animasyon yok
			m_Renderer->DrawLoadingBackground(0.0f, 0.0f, W, H, 1.0f);
		}
		else
		{
			// Statik resim: animasyonlu zoom + pan
			float extraW = W * (m_BgZoom - 1.0f);
			float extraH = H * (m_BgZoom - 1.0f);
			float bgX = -extraW * 0.5f + m_BgPanX;
			float bgY = -extraH * 0.5f;
			float bgW = W + extraW;
			float bgH = H + extraH;
			m_Renderer->DrawLoadingBackground(bgX, bgY, bgW, bgH, 1.0f);
		}

		// Koyu overlay
		m_Renderer->DrawFilledRectUI(0.0f, 0.0f, W, H, 0.0f, 0.0f, 0.0f, 0.5f);
	}
	else
	{
		// Resim yoksa gradient simulasyonu
		m_Renderer->DrawFilledRectUI(0.0f, 0.0f, W, H, 0.03f, 0.03f, 0.08f, 1.0f);
	}

	// Dekoratif parcacik efekti (basit yuzen noktalar)
	for (int i = 0; i < 8; i++)
	{
		float px = W * (0.1f + 0.1f * i) + 30.0f * sinf(m_Timer * 0.3f + i * 1.2f);
		float py = H * 0.3f + 80.0f * cosf(m_Timer * 0.2f + i * 0.9f);
		float alpha = 0.15f + 0.1f * sinf(m_Timer * 0.5f + i);
		m_Renderer->DrawFilledRectUI(px, py, 3.0f, 3.0f, 0.8f, 0.7f, 0.3f, alpha);
	}
}

void LoginScreen::DrawLoginPanel()
{
	float W = (float)m_ViewportW;
	float H = (float)m_ViewportH;

	// Panel boyutlari
	float panelW = 420.0f;
	float panelH = 460.0f;
	float panelX = (W - panelW) * 0.5f;
	float panelY = (H - panelH) * 0.5f - 30.0f;

	// Panel arka plan (yarim saydam koyu)
	m_Renderer->DrawFilledRectUI(panelX, panelY, panelW, panelH,
		0.04f, 0.04f, 0.08f, 0.88f);

	// Panel cerceve
	m_Renderer->DrawRectUI(panelX, panelY, panelW, panelH,
		0.6f, 0.45f, 0.1f, 0.8f);

	// Ic cerceve
	m_Renderer->DrawRectUI(panelX + 4.0f, panelY + 4.0f, panelW - 8.0f, panelH - 8.0f,
		0.35f, 0.25f, 0.05f, 0.4f);

	// Baslik: "HOMEC"
	float titleX = W * 0.5f - 110.0f;
	float titleY = panelY + 20.0f;

	// Golge
	m_UI->DrawTextElement(L"HOMEC", titleX + 3.0f, titleY + 3.0f, 56.0f,
		0.0f, 0.0f, 0.0f, 0.6f);
	// Altin yazi
	m_UI->DrawTextElement(L"HOMEC", titleX, titleY, 56.0f,
		0.95f, 0.78f, 0.18f, 1.0f);

	// Alt baslik
	m_UI->DrawTextElement(L"ONLINE", W * 0.5f - 38.0f, titleY + 56.0f, 18.0f,
		0.65f, 0.68f, 0.82f, 0.85f);

	// Dekoratif cizgi (baslik alti)
	float lineY = titleY + 82.0f;
	float cx = W * 0.5f;
	m_Renderer->DrawLineUI(panelX + 30.0f, lineY, cx - 20.0f, lineY,
		0.6f, 0.45f, 0.1f, 0.6f, 1.5f);
	m_Renderer->DrawLineUI(cx + 20.0f, lineY, panelX + panelW - 30.0f, lineY,
		0.6f, 0.45f, 0.1f, 0.6f, 1.5f);
	// Elmas
	m_Renderer->DrawLineUI(cx - 6.0f, lineY, cx, lineY - 5.0f, 0.85f, 0.65f, 0.15f, 0.8f, 1.5f);
	m_Renderer->DrawLineUI(cx, lineY - 5.0f, cx + 6.0f, lineY, 0.85f, 0.65f, 0.15f, 0.8f, 1.5f);
	m_Renderer->DrawLineUI(cx + 6.0f, lineY, cx, lineY + 5.0f, 0.85f, 0.65f, 0.15f, 0.8f, 1.5f);
	m_Renderer->DrawLineUI(cx, lineY + 5.0f, cx - 6.0f, lineY, 0.85f, 0.65f, 0.15f, 0.8f, 1.5f);

	// Text field'lar
	float fieldX = panelX + 35.0f;
	float fieldW = panelW - 70.0f;
	float fieldH = 38.0f;

	float usernameY = panelY + 110.0f;
	float passwordY = panelY + 190.0f;
	float serverIPY = panelY + 270.0f;

	DrawTextField(L"Kullanici Adi", m_Username,
		fieldX, usernameY, fieldW, fieldH,
		m_ActiveField == LoginField::Username, false);

	DrawTextField(L"Sifre", m_Password,
		fieldX, passwordY, fieldW, fieldH,
		m_ActiveField == LoginField::Password, true);

	DrawTextField(L"Sunucu IP (bos = localhost)", m_ServerIP,
		fieldX, serverIPY, fieldW, fieldH,
		m_ActiveField == LoginField::ServerIP, false,
		L"127.0.0.1");

	// Login butonu
	float btnX = panelX + 60.0f;
	float btnY = panelY + 355.0f;
	float btnW = panelW - 120.0f;
	float btnH = 45.0f;

	DrawButton(L"GIRIS YAP", btnX, btnY, btnW, btnH, m_LoginButtonHovered);

	// Tab ipucu
	m_UI->DrawTextElement(L"[TAB] Alan degistir  |  [ENTER] Giris",
		panelX + 50.0f, panelY + panelH - 30.0f, 12.0f,
		0.5f, 0.5f, 0.6f, 0.7f);

	// Hata mesaji
	if (m_ErrorTimer > 0.0f && !m_ErrorMessage.empty())
	{
		float errAlpha = (std::min)(m_ErrorTimer, 1.0f);
		m_UI->DrawTextElement(m_ErrorMessage,
			panelX + 35.0f, panelY + 330.0f, 14.0f,
			1.0f, 0.35f, 0.35f, errAlpha);
	}
}

void LoginScreen::DrawTextField(const std::wstring& label, const std::wstring& text,
	float x, float y, float w, float h,
	bool focused, bool isPassword, const std::wstring& placeholder)
{
	// Label
	m_UI->DrawTextElement(label, x, y - 18.0f, 13.0f,
		0.65f, 0.65f, 0.72f, 0.9f);

	// Arka plan
	if (focused)
	{
		m_Renderer->DrawFilledRectUI(x, y, w, h, 0.08f, 0.08f, 0.14f, 0.95f);
		m_Renderer->DrawRectUI(x, y, w, h, 0.85f, 0.65f, 0.15f, 0.9f);
	}
	else
	{
		m_Renderer->DrawFilledRectUI(x, y, w, h, 0.06f, 0.06f, 0.1f, 0.85f);
		m_Renderer->DrawRectUI(x, y, w, h, 0.3f, 0.3f, 0.35f, 0.6f);
	}

	// Icerik
	std::wstring displayText;
	if (isPassword)
		displayText = std::wstring(text.length(), L'\x2022');
	else
		displayText = text;

	// Yanip sonen cursor
	if (focused)
	{
		bool cursorVisible = (int)(m_Timer * 2.0f) % 2 == 0;
		if (cursorVisible)
			displayText += L"|";
	}

	if (!displayText.empty())
	{
		m_UI->DrawTextElement(displayText, x + 10.0f, y + 9.0f, 16.0f,
			0.9f, 0.9f, 0.95f, 1.0f);
	}
	else if (!focused)
	{
		// Placeholder
		std::wstring ph = placeholder.empty()
			? (isPassword ? L"Sifrenizi giriniz..." : L"Kullanici adinizi giriniz...")
			: placeholder;
		m_UI->DrawTextElement(ph, x + 10.0f, y + 9.0f, 14.0f,
			0.4f, 0.4f, 0.45f, 0.6f);
	}
}

void LoginScreen::DrawButton(const std::wstring& text, float x, float y, float w, float h,
	bool hovered)
{
	if (hovered)
	{
		// Hover parlak altin
		m_Renderer->DrawFilledRectUI(x, y, w, h, 0.75f, 0.55f, 0.1f, 0.95f);
		m_Renderer->DrawRectUI(x, y, w, h, 0.95f, 0.78f, 0.2f, 1.0f);
		m_UI->DrawTextElement(text, x + w * 0.5f - 55.0f, y + 12.0f, 20.0f,
			1.0f, 1.0f, 1.0f, 1.0f);
	}
	else
	{
		// Normal altin
		m_Renderer->DrawFilledRectUI(x, y, w, h, 0.55f, 0.38f, 0.06f, 0.9f);
		m_Renderer->DrawRectUI(x, y, w, h, 0.8f, 0.6f, 0.12f, 0.85f);
		m_UI->DrawTextElement(text, x + w * 0.5f - 55.0f, y + 12.0f, 20.0f,
			0.95f, 0.9f, 0.75f, 1.0f);
	}
}

void LoginScreen::OnChar(wchar_t ch)
{
	if (m_LoggedIn) return;

	if (m_ActiveField == LoginField::Username)
	{
		if (m_Username.length() < 32)
			m_Username += ch;
	}
	else if (m_ActiveField == LoginField::Password)
	{
		if (m_Password.length() < 64)
			m_Password += ch;
	}
	else if (m_ActiveField == LoginField::ServerIP)
	{
		if (m_ServerIP.length() < 45)
			m_ServerIP += ch;
	}
}

void LoginScreen::OnBackspace()
{
	if (m_LoggedIn) return;

	if (m_ActiveField == LoginField::Username)
	{
		if (!m_Username.empty())
			m_Username.pop_back();
	}
	else if (m_ActiveField == LoginField::Password)
	{
		if (!m_Password.empty())
			m_Password.pop_back();
	}
	else if (m_ActiveField == LoginField::ServerIP)
	{
		if (!m_ServerIP.empty())
			m_ServerIP.pop_back();
	}
}

void LoginScreen::OnEnter()
{
	if (!m_LoggedIn)
		AttemptLogin();
}

void LoginScreen::OnTab()
{
	if (m_ActiveField == LoginField::Username)
		m_ActiveField = LoginField::Password;
	else if (m_ActiveField == LoginField::Password)
		m_ActiveField = LoginField::ServerIP;
	else
		m_ActiveField = LoginField::Username;
}

void LoginScreen::OnEsc()
{
	// Login ekraninda ESC tusuna ozel bir islem yok
}

void LoginScreen::AttemptLogin()
{
	if (m_Username.empty())
	{
		m_ErrorMessage = L"Kullanici adi bos olamaz!";
		m_ErrorTimer = 3.0f;
		m_ActiveField = LoginField::Username;
		return;
	}

	if (m_Password.empty())
	{
		m_ErrorMessage = L"Sifre bos olamaz!";
		m_ErrorTimer = 3.0f;
		m_ActiveField = LoginField::Password;
		return;
	}

	// wstring -> string donusumu
	std::string username(m_Username.begin(), m_Username.end());
	std::string password(m_Password.begin(), m_Password.end());

	// Kullanici IP girdiyse API base URL'i override et
	if (!m_ServerIP.empty())
	{
		std::string ip(m_ServerIP.begin(), m_ServerIP.end());
		m_ApiBaseUrl = "http://" + ip + ":5000";
	}

	// API Server'a HTTP POST ile login
	HttpClient http;
	http.SetBaseUrl(m_ApiBaseUrl);

	std::string jsonBody = "{\"username\":\"" + username + "\",\"password\":\"" + password + "\"}";
	auto response = http.Post("/api/auth/login", jsonBody);

	if (!response.Success)
	{
		// Basit JSON'dan hata mesaji cikar
		std::string errMsg = "Sunucuya baglanilamadi!";
		auto errPos = response.Body.find("\"error\":\"");
		if (errPos != std::string::npos)
		{
			errPos += 9;
			auto endPos = response.Body.find("\"", errPos);
			if (endPos != std::string::npos)
				errMsg = response.Body.substr(errPos, endPos - errPos);
		}

		m_ErrorMessage.assign(errMsg.begin(), errMsg.end());
		m_ErrorTimer = 4.0f;
		OutputDebugStringA(("[LoginScreen] Login basarisiz: " + errMsg + "\n").c_str());
		return;
	}

	// Basit JSON parse: token, accountId, characterId
	auto extractStr = [&](const std::string& json, const std::string& key) -> std::string
	{
		std::string search = "\"" + key + "\":\"";
		auto pos = json.find(search);
		if (pos == std::string::npos) return "";
		pos += search.size();
		auto end = json.find("\"", pos);
		if (end == std::string::npos) return "";
		return json.substr(pos, end - pos);
	};

	auto extractInt = [&](const std::string& json, const std::string& key) -> int
	{
		std::string search = "\"" + key + "\":";
		auto pos = json.find(search);
		if (pos == std::string::npos) return 0;
		pos += search.size();
		std::string num;
		while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9')
			num += json[pos++];
		return num.empty() ? 0 : std::stoi(num);
	};

	m_JWTToken = extractStr(response.Body, "token");
	m_AccountId = extractInt(response.Body, "accountId");
	m_CharacterId = extractInt(response.Body, "characterId");

	if (m_JWTToken.empty())
	{
		m_ErrorMessage = L"Sunucudan token alinamadi!";
		m_ErrorTimer = 4.0f;
		return;
	}

	OutputDebugStringA(("[LoginScreen] Login basarili! AccountId=" +
		std::to_string(m_AccountId) + " CharId=" +
		std::to_string(m_CharacterId) + "\n").c_str());

	StopMusic();
	if (m_VideoReader)
	{
		m_VideoReader->Release();
		m_VideoReader = nullptr;
	}
	m_VideoActive = false;
	if (m_Renderer)
		m_Renderer->ClearLoadingBackground();
	m_BgLoaded = false;
	m_LoggedIn = true;
}
