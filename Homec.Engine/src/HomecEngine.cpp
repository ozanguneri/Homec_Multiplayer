#include "Homec/Engine/HomecEngine.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/CameraComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/ColliderComponent.h"
#include "Homec/Engine/RigidbodyComponent.h"
#include "Homec/Engine/Input.h"
#include "Homec/Engine/AudioSystem.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/MapManager.h"
#include "Homec/Engine/GameConsole.h"
#include "Homec/Engine/CharacterAnimatorComponent.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/LoginScreen.h"
#include "Homec/Engine/ServerSelectScreen.h"
#include "Homec/Engine/CharacterSelectScreen.h"
#include "Homec/Engine/CharSelectScene.h"
#include "Homec/Engine/CharacterCreationScreen.h"
#include "Homec/Engine/CharacterData.h"
#include "Homec/Engine/HttpClient.h"
#include "Homec/Engine/NetworkClient.h"
#include "Homec/Engine/RemotePlayerManager.h"
#include "Homec/Engine/PlayerController.h"
#include "Homec/Engine/GameDataManager.h"
#include "Homec/Engine/DisconnectDialog.h"
#include "Homec/Engine/PauseMenu.h"
#include "Homec/Engine/SettingsMenu.h"
#include "Homec/Engine/SettingsManager.h"
#include "Homec/Engine/GameUIManager.h"
#include "Homec/Engine/GameUILayoutRuntime.h"
#include "Homec/Engine/MonsterSystem.h"
#include "Homec/Engine/MonsterSpawner.h"
#include "Homec/Engine/CombatLog.h"
#include "Homec/Engine/GroundDecalSystem.h"
#include "Homec/Engine/SkillSystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/Terrain.h"

#include <DirectXMath.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

using namespace Homec::Engine;
using namespace DirectX;

static HWND g_hwnd = nullptr;

HomecEngine::HomecEngine()
	: m_Renderer(nullptr),
	m_Scene(nullptr)
{
}

HomecEngine::~HomecEngine()
{
	Shutdown();
}

bool HomecEngine::Initialize(HWND hwnd, int width, int height, bool offlineMode)
{
	g_hwnd = hwnd;
	Input::OwnerWindow = hwnd;
	Input::RenderWidth  = width;
	Input::RenderHeight = height;
	Input::WindowWidth  = width;
	Input::WindowHeight = height;
	m_OfflineMode = offlineMode;

	// config.json'dan API adresini oku (exe yaninda olmali)
	try
	{
		std::ifstream cfgFile("config.json");
		if (cfgFile.is_open())
		{
			auto j = nlohmann::json::parse(cfgFile);
			if (j.contains("api_base_url") && j["api_base_url"].is_string())
				m_ApiBaseUrl = j["api_base_url"].get<std::string>();
		}
	}
	catch (...) {}

	OutputDebugStringA(("[HomecEngine] API URL: " + m_ApiBaseUrl + "\n").c_str());

	m_Renderer = new Renderer::DX11Renderer();
	if (!m_Renderer->Initialize(hwnd, width, height))
		return false;

	m_Scene = new Scene();
	m_Scene->SetViewportSize(width, height);
	m_ViewportW = width;
	m_ViewportH = height;

	if (offlineMode) // offlineMode is typically true for AdminPanel/Editor
		m_Scene->SetAllowCameraEdit(true);

	// Initialize in-game selection circles (monster = red, player = blue)
	m_MonsterSelCircle.SetRenderer(m_Renderer);
	m_MonsterSelCircle.SetViewport(width, height);
	m_MonsterSelCircle.SetSettings(SelectionPresets::Monster());

	m_PlayerSelCircle.SetRenderer(m_Renderer);
	m_PlayerSelCircle.SetViewport(width, height);
	m_PlayerSelCircle.SetSettings(SelectionPresets::Player());

	AudioSystem::Initialize();

	m_UI = new UISystem();
	m_UI->SetRenderer(m_Renderer);

	// Load custom in-game cursor (tum app state'lerde kullanilacak)
	std::wstring cursorPath = m_Renderer->GetAssetsPath() + L"/UI/Cursor/cursor.png";
	m_CursorBitmap = m_Renderer->LoadBitmapUI(cursorPath);
	if (m_CursorBitmap)
	{
		m_UI->SetCursorBitmap(m_CursorBitmap);
		OutputDebugStringA("[HomecEngine] Cursor bitmap LOADED OK\n");
	}
	else
	{
		std::string dbg = "[HomecEngine] Cursor bitmap FAILED to load: ";
		dbg += std::string(cursorPath.begin(), cursorPath.end()) + "\n";
		OutputDebugStringA(dbg.c_str());
	}

	if (m_OfflineMode)
	{
		m_LocalPlayerName = L"Admin";
		m_AppState = AppState::Game;
		Input::LoginScreenActive = false;
		StartGame();
		OutputDebugStringA("[HomecEngine] Offline mod baslatildi.\n");
	}
	else
	{
		m_LoginScreen = new LoginScreen();
		m_LoginScreen->Initialize(m_Renderer, m_UI, width, height, m_ApiBaseUrl);
		m_AppState = AppState::Login;
		Input::LoginScreenActive = true;
		OutputDebugStringA("[HomecEngine] Login ekrani baslatildi.\n");
	}

	return true;
}

void HomecEngine::Update(float deltaTime)
{
	if (!m_Renderer)
		return;

	if (m_AppState == AppState::Login)
	{
		UpdateLogin(deltaTime);
		return;
	}

	if (m_AppState == AppState::ServerSelect)
	{
		UpdateServerSelect(deltaTime);
		return;
	}

	if (m_AppState == AppState::CharacterSelect)
	{
		UpdateCharacterSelect(deltaTime);
		return;
	}

	if (m_AppState == AppState::CharacterCreation)
	{
		UpdateCharacterCreation(deltaTime);
		return;
	}

	if (!m_Scene)
		return;

	if ((m_MapManager && m_MapManager->IsLoading()) || m_Loading.IsActive())
	{
		if (!m_LoadingBgReady)
		{
			std::filesystem::path loadingDir =
				std::filesystem::path(m_Renderer->GetAssetsPath()) / L"loading";

			std::vector<std::wstring> pngFiles;
			if (std::filesystem::exists(loadingDir))
			{
				for (auto& entry : std::filesystem::directory_iterator(loadingDir))
				{
					if (entry.is_regular_file())
					{
						auto ext = entry.path().extension().wstring();
						if (ext == L".png" || ext == L".PNG")
							pngFiles.push_back(entry.path().wstring());
					}
				}
			}
			if (!pngFiles.empty())
			{
				int idx = rand() % static_cast<int>(pngFiles.size());
				m_Renderer->LoadLoadingBackground(pngFiles[idx]);
			}
			m_LoadingBgReady = true;
		}

		// --- Hybrid loading screen ------------------------------------
		// LoadingManager owns the smooth/min-duration/ease-out UX. We just
		// feed it the authoritative real progress from MapManager and let
		// it decide when the background stage machine is allowed to step.
		if (!m_Loading.IsActive())
			m_Loading.Begin();

		m_Loading.SetRealProgress(m_MapManager->GetLoadProgress());
		m_Loading.SetStatus(m_MapManager->GetLoadStatus());

		bool loadDone = !m_MapManager->IsLoading();
		if (!loadDone && m_Loading.ShouldAdvanceReal())
		{
			loadDone = m_MapManager->UpdateLoadMap();
			m_Loading.SetRealProgress(m_MapManager->GetLoadProgress());
			m_Loading.SetStatus(m_MapManager->GetLoadStatus());
		}

		m_Loading.Tick(deltaTime);

		float progress         = m_Loading.GetDisplayProgress();
		std::string statusText = m_Loading.GetStatus();

		m_Renderer->BeginFrame(0.02f, 0.03f, 0.06f);
		m_UI->Begin();
		DrawLoadingScreen(progress, statusText, deltaTime);
		m_UI->End();
		m_Renderer->EndFrame();

		if (loadDone && m_Loading.IsFinished())
		{
			m_Loading.End();
			m_Renderer->ClearLoadingBackground();
			m_LoadingBgReady = false;
			m_LoadingDisplayed = 0.0f;
			m_LoadingTimer     = 0.0f;

			if (!m_MapManager->WasLastLoadSuccessful())
					{
						OutputDebugStringA("[HomecEngine] MapManager basarisiz, fallback LoadDefaultScene\n");
						m_Scene->LoadDefaultScene(m_Renderer->GetDevice(), m_Renderer->GetContext());
					}
					else
					{
						if (m_OfflineMode)
							CollectLoadedVegetation();

						// Eski monsterleri temizle ve yeni haritanin monsterlerini yukle
						if (m_MonsterSystem)
						{
							delete m_MonsterSystem;
							m_MonsterSystem = new MonsterSystem();
							m_MonsterSystem->SetRendererAndScene(m_Renderer, m_Scene);
							LoadMonsters();
							// CombatSystem'deki monster pointer'ini guncelle
							if (m_CombatSystem)
								m_CombatSystem->SetMonsterSystem(m_MonsterSystem);
						}

						// Load decals for this map
						if (m_DecalSystem)
						{
							LoadDecals();
						}

						// CombatSystem: Player entity artik mevcut, InitPlayer cagir
						if (m_CombatSystem)
						{
							Entity* playerEnt = m_Scene ? m_Scene->FindEntityByName("Player") : nullptr;
							if (playerEnt)
							{
								auto* rc = playerEnt->GetComponent<RenderComponent>();
								Homec::Renderer::Model* playerModel = rc ? rc->GetModel() : nullptr;
								CharacterClass cls = (m_GameData && m_GameData->IsLoaded())
									? m_GameData->GetClass() : CharacterClass::Hunter;
								m_CombatSystem->InitPlayer(playerEnt, playerModel, cls);
								OutputDebugStringA("[HomecEngine] CombatSystem InitPlayer basarili.\n");
							}
							else
							{
								OutputDebugStringA("[HomecEngine] UYARI: Player entity bulunamadi, CombatSystem bos!\n");
							}
						}
						}
		}

		return;
	}

	Input::UpdateMouseDelta(g_hwnd);

	// Network: gelen paketleri isle (disconnect marker'i (0xFFFF) da ele almak icin her zaman drain et)
	if (m_Network)
		m_Network->PollPackets();

	if (m_DisconnectDialog)
	{
		m_DisconnectDialog->Update();
		if (m_DisconnectDialog->IsConfirmed())
			m_PendingQuit = true;
	}

	// --- Pause / Settings menu input (ESC + mouse) ---
	bool menuOpen = false;
	{
		bool pauseVisible    = m_PauseMenu && m_PauseMenu->IsVisible();
		bool settingsVisible = m_SettingsMenu && m_SettingsMenu->IsVisible();
		menuOpen = pauseVisible || settingsVisible;

		// Use render-scaled mouse coordinates (Input::UpdateMouseDelta already scales)
		float menuMouseX = static_cast<float>(Input::MouseScreenX);
		float menuMouseY = static_cast<float>(Input::MouseScreenY);
		bool  menuLDown  = false;
		if (g_hwnd && GetForegroundWindow() == g_hwnd)
			menuLDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;

		// ESC key logic for menus
		if (Input::EscJustPressed)
		{
			bool consoleOpen = (m_Console && m_Console->IsOpen());
			bool disconnectShown = (m_DisconnectDialog && m_DisconnectDialog->IsVisible());

			if (settingsVisible)
			{
				m_SettingsMenu->Hide();
				m_PauseMenu->Show();
			}
			else if (pauseVisible)
			{
				m_PauseMenu->Hide();
			}
			else if (!consoleOpen && !disconnectShown)
			{
				if (m_PauseMenu) m_PauseMenu->Show();
			}
		}

		// F5 — JSON layout dosyalarini yeniden yukle (calisirken degistirmek icin)
		if (Input::F5JustPressed)
		{
			if (m_PauseMenu)    m_PauseMenu->ReloadLayout();
			if (m_SettingsMenu) m_SettingsMenu->ReloadLayout();
			if (m_GameUILayoutRuntime) m_GameUILayoutRuntime->ReloadLayout();
		}

		// Update menus
		if (m_SettingsMenu && m_SettingsMenu->IsVisible())
			m_SettingsMenu->Update(menuMouseX, menuMouseY, menuLDown);
		else if (m_PauseMenu && m_PauseMenu->IsVisible())
			m_PauseMenu->Update(menuMouseX, menuMouseY, menuLDown);
	}

	// Game UI panels (Inventory / Stats) – toggle only when no menu overlay is open
	if (m_GameUIManager && !menuOpen)
		m_GameUIManager->HandleInput();
	if (m_GameUILayoutRuntime)
		m_GameUILayoutRuntime->HandleInput();

	// --- Monster System Update ---
	if (m_MonsterSystem)
		m_MonsterSystem->Update(deltaTime);

	// --- R Key Attack (skill-based combat) ---
	if (m_CombatSystem && !menuOpen && !(m_Console && m_Console->IsOpen()))
	{
		bool rDown = Input::IsKeyDown('R');
		if (rDown && !m_RKeyWasDown)
		{
			m_CombatSystem->SetSelectedTarget(m_SelectedMonsterIdx);
			m_CombatSystem->HandleRKey();
		}
		m_RKeyWasDown = rDown;
		m_CombatSystem->Update(deltaTime);
	}

	// Remote oyunculari interpole et
	if (m_RemotePlayers)
		m_RemotePlayers->Update(deltaTime);
	SyncRemotePlayerEntities();

	// Lokal oyuncu hareketini sunucuya gonder (50ms arayla = 20 tick/sn)
	m_MoveSendTimer += deltaTime;
	bool disconnected = (m_DisconnectDialog && m_DisconnectDialog->IsVisible());
	bool paused = menuOpen || disconnected;
	if (m_Network && m_Network->IsConnected() && m_Scene && m_MoveSendTimer >= 0.05f && !paused)
	{
		Entity* localPlayer = m_Scene->FindEntityByName("Player");
		if (localPlayer)
		{
			auto* tf = localPlayer->GetComponent<TransformComponent>();
			if (tf)
			{
				float px = tf->Position.x;
				float py = tf->Position.y;
				float pz = tf->Position.z;
				float dx = sinf(XMConvertToRadians(tf->Rotation.y));
				float dz = cosf(XMConvertToRadians(tf->Rotation.y));

				float distX = px - m_LastSentX;
				float distY = py - m_LastSentY;
				float distZ = pz - m_LastSentZ;
				float dist = sqrtf(distX * distX + distY * distY + distZ * distZ);

				if (dist > 0.05f)
				{
					float speed = dist / m_MoveSendTimer;
					m_Network->SendMove(px, py, pz, dx, dz, speed);
					m_LastSentX = px;
					m_LastSentY = py;
					m_LastSentZ = pz;
					m_MoveSendTimer = 0.0f;
				}
			}
		}
	}

	// Ping - her 3 saniyede bir sunucuya gonder
	if (m_Network && m_Network->IsConnected())
	{
		m_PingSendTimer += deltaTime;
		if (m_PingSendTimer >= 3.0f)
		{
			m_Network->SendPing();
			m_PingSendTimer = 0.0f;
		}
	}

	if (m_Console)
	{
		m_Console->UpdateTimer(deltaTime);

		if (Input::EnterJustPressed && !menuOpen)
		{
			if (m_Console->IsOpen())
			{
				std::wstring cmd;
				if (m_Console->Submit(cmd))
					ProcessCommand(cmd);
				m_Console->Close();

				// Komut map degisimi baslatmissa, bu frame'in geri kalanini atla
				// yoksa scene->Clear() sonrasi dangling pointer'lara erisilir.
				if (m_MapManager && m_MapManager->IsLoading())
				{
					Input::ClearFrameKeys();
					m_Renderer->BeginFrame(0.02f, 0.03f, 0.06f);
					m_Renderer->EndFrame();
					return;
				}
			}
			else
			{
				m_Console->Open();
			}
		}

		if (Input::EscJustPressed && m_Console->IsOpen() && !menuOpen)
			m_Console->Close();

		if (m_Console->IsOpen())
		{
			for (int i = 0; i < Input::CharBufferCount; i++)
				m_Console->OnChar(Input::CharBuffer[i]);

			if (Input::BackspaceJustPressed)
				m_Console->OnBackspace();
		}
	}

	// --- J tuþu: CharSelect slot editor overlay (offline mod) ---
	if (m_OfflineMode)
	{
		bool jDown = Input::IsKeyDown('J');
		if (jDown && !m_JKeyWasDown && !(m_Console && m_Console->IsOpen()))
		{
			m_SlotEditorOpen = !m_SlotEditorOpen;
			if (m_SlotEditorOpen && m_SlotEntries.empty())
				LoadCharSlots();
		}
		m_JKeyWasDown = jDown;
	}

	// Preview model animasyonlarini guncelle (her frame)
	if (m_OfflineMode)
	{
		for (auto& sp : m_SlotPreviews)
		{
			if (sp.model)
				sp.model->UpdateAnimation(deltaTime, m_Renderer->GetContext());
		}
	}

	Input::ClearFrameKeys();

	m_Renderer->BeginFrame(0.1f, 0.1f, 0.3f);

	if (auto* cam = m_Scene->GetMainCamera())
		cam->Update(deltaTime);

	XMMATRIX view = XMMatrixIdentity();
	XMMATRIX proj = XMMatrixIdentity();

	if (auto* cam = m_Scene->GetMainCamera())
	{
		view = cam->GetView();
		proj = cam->GetProjection();
	}

	HandleTargetSelection();
	UpdateVegetationEditor(deltaTime);
	UpdateMonsterEditor(deltaTime);
	UpdateDecalEditor(deltaTime);

	// Update in-game selection circles (position + intensity)
	{
		// Monster selection circle
		if (m_SelectedMonsterIdx >= 0 && m_MonsterSystem &&
			m_SelectedMonsterIdx < m_MonsterSystem->GetCount() &&
			m_MonsterSystem->IsAlive(m_SelectedMonsterIdx))
		{
			m_MonsterSelCircle.SetWorldPosition(m_MonsterSystem->GetPosition(m_SelectedMonsterIdx));
			m_MonsterSelCircle.SetIntensity(1.0f);
		}
		else
		{
			m_MonsterSelCircle.SetIntensity(0.0f);
		}
		m_MonsterSelCircle.Update(deltaTime);

		// Remote player selection circle
		if (m_SelectedEntityId != 0 && m_RemotePlayers)
		{
			auto snapshot = m_RemotePlayers->GetSnapshot();
			auto it = snapshot.find(m_SelectedEntityId);
			if (it != snapshot.end())
			{
				m_PlayerSelCircle.SetWorldPosition({ it->second.PosX, it->second.PosY, it->second.PosZ });
				m_PlayerSelCircle.SetIntensity(1.0f);
			}
			else
			{
				m_PlayerSelCircle.SetIntensity(0.0f);
			}
		}
		else
		{
			m_PlayerSelCircle.SetIntensity(0.0f);
		}
		m_PlayerSelCircle.Update(deltaTime);
	}

	m_Scene->SetConsoleBlocking((m_Console && m_Console->IsOpen()) || m_GrassPlaceMode || m_MonsterPlaceMode || m_DecalPlaceMode || m_SlotEditorOpen || paused);
	m_Scene->SetEditorBlocking(m_EditorOpen || m_MonsterEditorOpen || m_SlotEditorOpen || paused);
	m_Scene->Update(deltaTime);

	m_Scene->Draw(*m_Renderer, view, proj);

	DrawGhostPreview(view, proj);

	if (m_DecalSystem)
	{
		const Homec::Renderer::Terrain* terrain = nullptr;
		DirectX::XMFLOAT3 terrainOff = { 0.0f, 0.0f, 0.0f };
		Entity* terrainEnt = m_Scene->FindEntityByName("Terrain");
		auto* terrainRC = terrainEnt ? terrainEnt->GetComponent<RenderComponent>() : nullptr;
		if (terrainRC) terrain = terrainRC->GetTerrain();
		if (terrainEnt)
		{
			auto* terrainT = terrainEnt->GetComponent<TransformComponent>();
			if (terrainT)
				terrainOff = { terrainT->Position.x, terrainT->Position.y, terrainT->Position.z };
		}
		m_DecalSystem->Render(view, proj, terrain, terrainOff);
	}

	m_UI->Begin();
	m_UI->DrawFPS(deltaTime);

	// HP bar — use real data from GameDataManager if loaded, otherwise fallback
	if (m_GameData && m_GameData->IsLoaded())
	{
		float hp    = static_cast<float>(m_GameData->GetCurrentHP());
		float maxHp = static_cast<float>(m_GameData->GetTotalHP());
		float mp    = static_cast<float>(m_GameData->GetCurrentMP());
		float maxMp = static_cast<float>(m_GameData->GetTotalMP());
		m_UI->DrawHealthBar(L"HP", 10.0f, 40.0f, 200.0f, 20.0f, hp, maxHp);
		m_UI->DrawHealthBar(L"MP", 10.0f, 65.0f, 200.0f, 20.0f, mp, maxMp);

		// Level + class
		std::wstring lvLabel = L"Lv." + std::to_wstring(m_GameData->GetLevel()) +
			L" " + CharacterClassName(m_GameData->GetClass());
		m_UI->DrawTextElement(lvLabel, 10.0f, 20.0f, 16.0f, 1.0f, 1.0f, 1.0f);

		// ATK / DEF
		std::wstring statLabel = L"ATK:" + std::to_wstring(m_GameData->GetAttack()) +
			L"  DEF:" + std::to_wstring(m_GameData->GetDefense());
		m_UI->DrawTextElement(statLabel, 10.0f, 90.0f, 14.0f, 0.9f, 0.9f, 0.9f);
	}
	else
	{
		m_UI->DrawHealthBar(L"HP", 10.0f, 40.0f, 200.0f, 20.0f, 75.0f, 100.0f);
	}

	if (m_MapManager)
	{
		std::string mapName = m_MapManager->GetCurrentMapName();
		if (mapName.empty()) mapName = "(fallback)";
		std::wstring mapLabel = L"Map: " + std::wstring(mapName.begin(), mapName.end());
		m_UI->DrawTextElement(mapLabel, 10.0f, 112.0f, 20.0f, 1.0f, 0.8f, 0.0f);
	}

	if (!m_ActiveChannelName.empty())
	{
		const float lx = (float)m_ViewportW - 280.0f;
		const float ly = 8.0f;
		m_Renderer->DrawFilledRectUI(lx, ly, 265.0f, 28.0f, 0.0f, 0.0f, 0.0f, 0.65f);
		m_Renderer->DrawRectUI     (lx, ly, 265.0f, 28.0f, 0.2f, 0.6f, 1.0f, 0.8f);
		std::wstring lbl = m_ActiveServerName + L"  /  " + m_ActiveChannelName;
		m_UI->DrawTextElement(lbl, lx + 8.0f, ly + 5.0f, 16.0f, 0.3f, 0.9f, 1.0f);

		// Ping satirý — channel kutusunun hemen altýnda
		const float py = ly + 28.0f;
		m_Renderer->DrawFilledRectUI(lx, py, 265.0f, 22.0f, 0.0f, 0.0f, 0.0f, 0.55f);
		m_Renderer->DrawRectUI     (lx, py, 265.0f, 22.0f, 0.2f, 0.6f, 1.0f, 0.5f);

		std::wstring pingLbl;
		float pr = 0.4f, pg = 1.0f, pb = 0.4f; // yesil (iyi)
		if (m_PingMs < 0)
		{
			pingLbl = L"Ping: --";
			pr = 0.6f; pg = 0.6f; pb = 0.6f;
		}
		else
		{
			pingLbl = L"Ping: " + std::to_wstring(m_PingMs) + L" ms";
			if (m_PingMs >= 150) { pr = 1.0f; pg = 0.3f; pb = 0.3f; }      // kirmizi (kotu)
			else if (m_PingMs >= 80) { pr = 1.0f; pg = 0.85f; pb = 0.2f; } // sari (orta)
		}
		m_UI->DrawTextElement(pingLbl, lx + 8.0f, py + 4.0f, 13.0f, pr, pg, pb);
	}

	if (m_OfflineMode)
	{
		if (auto* cam = m_Scene->GetMainCamera())
		{
			if (auto* tr = cam->GetOwner()->GetComponent<TransformComponent>())
				m_UI->DrawCoordinates(tr->Position.x, tr->Position.y, tr->Position.z, (float)m_ViewportW - 330.0f, 110.0f);
		}
	}

	DrawVegetationEditorUI();
	DrawMonsterEditorUI();
	DrawDecalEditorUI();
	DrawSlotEditorUI();
	if (m_OfflineMode)
	{
		// Kamera kureleri (C0/C1/C2) ve slot preview senkronu sadece CharSelect
		// haritasinda gorunmeli; diger haritalarda admin panelde cizilmesin.
		const std::string currentMapName =
			m_MapManager ? m_MapManager->GetCurrentMapName() : std::string();
		if (currentMapName == "CharSelect")
		{
			SyncSlotPreviewTransforms();
			DrawCameraSpheres();
		}
	}
	DrawNameplatesAndSelection();

	// --- Monster HP bars (world-to-screen, all monsters) ---
	if (m_MonsterSystem && m_MonsterSystem->GetCount() > 0)
	{
		auto* cam = m_Scene->GetMainCamera();
		if (cam)
		{
			XMMATRIX vpMat = cam->GetView() * cam->GetProjection();
			for (int mi = 0; mi < m_MonsterSystem->GetCount(); mi++)
			{
				if (!m_MonsterSystem->IsAlive(mi) || !m_MonsterSystem->GetEntity(mi)) continue;
				auto mpos = m_MonsterSystem->GetPosition(mi);
				float mh = m_MonsterSystem->GetHeight(mi);
				XMVECTOR wp = XMVectorSet(mpos.x, mpos.y + mh + 0.5f, mpos.z, 1.0f);
				XMVECTOR clip = XMVector4Transform(wp, vpMat);
				float cw = XMVectorGetW(clip);
				if (cw > 0.01f)
				{
					float ndx = XMVectorGetX(clip) / cw;
					float ndy = XMVectorGetY(clip) / cw;
					if (ndx > -1.1f && ndx < 1.1f && ndy > -1.1f && ndy < 1.1f)
					{
						float sx = (ndx * 0.5f + 0.5f) * (float)m_ViewportW;
						float sy = (-ndy * 0.5f + 0.5f) * (float)m_ViewportH;
						float barW = 100.0f;
						float barH = 10.0f;
						float barX = sx - barW * 0.5f;
						float barY = sy - 24.0f;

						// Name label
						std::wstring mname(m_MonsterSystem->GetSpawnData(mi).ModelDir.begin(),
							m_MonsterSystem->GetSpawnData(mi).ModelDir.end());
						m_Renderer->DrawFilledRectUI(barX - 5.0f, barY - 20.0f, barW + 10.0f, 18.0f,
							0.0f, 0.0f, 0.0f, 0.5f);
						m_UI->DrawTextElement(mname, barX, barY - 18.0f, 13.0f, 1.0f, 0.3f, 0.3f);

						// HP bar background
						m_Renderer->DrawFilledRectUI(barX, barY, barW, barH, 0.3f, 0.0f, 0.0f, 0.7f);
						// HP bar fill
						float fillPct = (float)m_MonsterSystem->GetHP(mi) / (float)m_MonsterSystem->GetMaxHP(mi);
						m_Renderer->DrawFilledRectUI(barX, barY, barW * fillPct, barH, 1.0f, 0.1f, 0.1f, 0.9f);
						m_Renderer->DrawRectUI(barX, barY, barW, barH, 0.8f, 0.2f, 0.2f, 0.8f);
					}
				}
			}
		}
	}

	// --- Combat Log ---
	if (m_CombatLog)
	{
		m_CombatLog->Update(Input::ScrollDelta);
		m_CombatLog->Draw();
	}

	if (m_Console && m_Console->IsOpen())
	{
		m_Renderer->DrawFilledRectUI(0.0f, 860.0f, 1600.0f, 40.0f, 0.0f, 0.0f, 0.0f, 0.75f);
		m_Renderer->DrawRectUI(0.0f, 860.0f, 1600.0f, 40.0f, 0.3f, 0.8f, 0.3f, 0.8f);

		std::wstring displayText = L"> " + m_Console->GetText() + L"_";
		m_UI->DrawTextElement(displayText, 12.0f, 865.0f, 20.0f, 0.3f, 1.0f, 0.3f);
	}

	if (m_Console && m_Console->GetResultTimer() > 0.0f)
	{
		float alpha = (std::min)(m_Console->GetResultTimer(), 1.0f);
		if (m_Console->IsResultError())
			m_UI->DrawTextElement(m_Console->GetResultText(), 12.0f, 830.0f, 18.0f, 1.0f, 0.3f, 0.3f, alpha);
		else
			m_UI->DrawTextElement(m_Console->GetResultText(), 12.0f, 830.0f, 18.0f, 0.3f, 1.0f, 0.6f, alpha);
	}

	// Game UI panels (Inventory, Stats)
	if (m_GameUILayoutRuntime)
	{
		if (m_Scene)
		{
			if (m_MapManager)
				m_GameUILayoutRuntime->SetMinimapMap(m_MapManager->GetCurrentMapName(), m_MapManager->GetMapDirPath());

			Entity* minimapEntity = m_Scene->FindEntityByName("Player");
			if (!minimapEntity && m_Scene->GetMainCamera())
				minimapEntity = m_Scene->GetMainCamera()->GetOwner();
			if (minimapEntity)
			{
				auto* minimapTransform = minimapEntity->GetComponent<TransformComponent>();
				if (minimapTransform)
					m_GameUILayoutRuntime->SetMinimapPlayerWorld(minimapTransform->Position, minimapTransform->Rotation.y);
			}
		}
		m_GameUILayoutRuntime->Draw();
	}

	if (m_GameUIManager)
	{
		float uiMouseX = static_cast<float>(Input::MouseScreenX);
		float uiMouseY = static_cast<float>(Input::MouseScreenY);
		bool  uiLDown  = false;
		if (g_hwnd && GetForegroundWindow() == g_hwnd)
			uiLDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
		m_GameUIManager->Update(uiMouseX, uiMouseY, uiLDown);
		m_GameUIManager->Draw();
	}

	// Pause menu / Settings menu overlay
	const bool layoutOptionsVisible = m_GameUILayoutRuntime && m_GameUILayoutRuntime->IsScreenVisible("options");
	if (!layoutOptionsVisible && m_PauseMenu && m_PauseMenu->IsVisible())
		m_PauseMenu->Draw();
	if (!layoutOptionsVisible && m_SettingsMenu && m_SettingsMenu->IsVisible())
		m_SettingsMenu->Draw();

	if (m_DisconnectDialog)
		m_DisconnectDialog->Draw();

	m_UI->End();

	m_Renderer->EndFrame();

	if (m_PendingQuit)
		PostQuitMessage(0);
}

bool HomecEngine::ChangeMap(const std::string& mapName)
{
	if (!m_MapManager || !m_Scene || !m_Renderer)
		return false;

	// scene->Clear() tum entity'leri siler; sahneye ait tum cached pointer'lari temizle
	// yoksa ayni frame veya sonraki frame'de dangling pointer'lara erisim olur (0xFFFFFFFF crash).
	m_RemoteEntities.clear();

	// Vegetation placements: entity'ler scene tarafindan silindi, sadece pointer'lari temizle
	m_VegetationPlacements.clear();
	m_SelectedVegIndex = -1;

	// Slot previews: entity'ler scene tarafindan silinecek, model ayri sahiplik
	for (auto& sp : m_SlotPreviews)
	{
		sp.entity = nullptr;  // scene->Clear() zaten sildi
		delete sp.model;
		sp.model = nullptr;
	}
	m_SlotPreviews.clear();

	// Editor / selection state sifirla
	m_SelectedMonsterIdx = -1;
	m_SelectedEntityId   = 0;
	m_EditorOpen         = false;
	m_GrassPlaceMode     = false;
	m_MonsterEditorOpen  = false;
	m_MonsterPlaceMode   = false;
	m_DecalPlaceMode     = false;
	m_SlotEditorOpen     = false;

	return m_MapManager->BeginLoadMap(mapName, m_Scene,
		m_Renderer->GetDevice(), m_Renderer->GetContext());
}

// ==================== Login Screen ====================

void HomecEngine::UpdateLogin(float deltaTime)
{
	if (!m_LoginScreen) return;

	if (Input::TabJustPressed)
		m_LoginScreen->OnTab();

	if (Input::EnterJustPressed)
		m_LoginScreen->OnEnter();

	if (Input::BackspaceJustPressed)
		m_LoginScreen->OnBackspace();

	if (Input::EscJustPressed)
		m_LoginScreen->OnEsc();

	for (int i = 0; i < Input::CharBufferCount; i++)
		m_LoginScreen->OnChar(Input::CharBuffer[i]);

	m_LoginScreen->Update(deltaTime);
	m_LoginScreen->Draw();

	Input::ClearFrameKeys();

	if (m_LoginScreen->IsLoggedIn())
	{
		m_JwtToken        = m_LoginScreen->GetJWTToken();
		m_LocalPlayerName = m_LoginScreen->GetUsername();

		// Kullanici ozel IP girdiyse API ve GameServer host'unu override et
		const std::wstring& customIP = m_LoginScreen->GetServerIP();
		if (!customIP.empty())
		{
			std::string ip(customIP.begin(), customIP.end());
			m_CustomServerIP = ip;
			m_ApiBaseUrl     = "http://" + ip + ":5000";
			m_GameServerHost = ip;
		}

		m_LoginScreen->Shutdown();
		delete m_LoginScreen;
		m_LoginScreen = nullptr;

		Input::LoginScreenActive = false;

		m_ServerSelectScreen = new ServerSelectScreen();
		m_ServerSelectScreen->Initialize(m_Renderer, m_UI,
			m_ViewportW, m_ViewportH, m_JwtToken, m_ApiBaseUrl);
		m_AppState = AppState::ServerSelect;
	}
}

// ==================== Server Select Screen ====================

void HomecEngine::UpdateServerSelect(float deltaTime)
{
	if (!m_ServerSelectScreen) return;

	m_ServerSelectScreen->Update(deltaTime);
	m_ServerSelectScreen->Draw();

	Input::ClearFrameKeys();

	if (m_ServerSelectScreen->IsChannelSelected())
	{
		// Kullanici ozel IP girdiyse DB'den gelen adresi ezme, ozel IP'yi koru
		if (m_CustomServerIP.empty())
			m_GameServerHost = m_ServerSelectScreen->GetSelectedIpAddress();
		m_GameServerPort    = m_ServerSelectScreen->GetSelectedPort();
		m_ActiveServerName  = m_ServerSelectScreen->GetSelectedServerName();
		m_ActiveChannelName = m_ServerSelectScreen->GetSelectedChannelName();
		m_ActiveServerId    = m_ServerSelectScreen->GetSelectedServerId();
		m_ActiveChannelId   = m_ServerSelectScreen->GetSelectedChannelId();

		delete m_ServerSelectScreen;
		m_ServerSelectScreen = nullptr;

		// Transition to character select (not directly to game)
		m_CharacterSelectScreen = new CharacterSelectScreen();
		m_CharacterSelectScreen->Initialize(m_Renderer, m_UI,
			m_ViewportW, m_ViewportH,
			m_ActiveServerId, m_ActiveChannelId,
			m_JwtToken, m_ApiBaseUrl);
		m_AppState = AppState::CharacterSelect;
	}
}

// ==================== Character Select Screen ====================

void HomecEngine::UpdateCharacterSelect(float deltaTime)
{
	if (!m_CharacterSelectScreen) return;

	// H key: CharSelect admin panel toggle
	bool hDown = Input::IsKeyDown('H');
	if (hDown && !m_CharSelectHKeyWasDown)
	{
		m_CharSelectAdminOpen = !m_CharSelectAdminOpen;
		auto* champScene = m_CharacterSelectScreen->GetCharSelectScene();
		if (champScene)
			champScene->SetAdminMode(m_CharSelectAdminOpen);
	}
	m_CharSelectHKeyWasDown = hDown;

	for (int i = 0; i < Input::CharBufferCount; i++)
		m_CharacterSelectScreen->OnChar(Input::CharBuffer[i]);

	if (Input::BackspaceJustPressed)
		m_CharacterSelectScreen->OnBackspace();

	m_CharacterSelectScreen->Update(deltaTime);
	m_CharacterSelectScreen->Draw();

	Input::ClearFrameKeys();

	auto action = m_CharacterSelectScreen->GetAction();

	if (action == CharSelectAction::StartGame)
	{
		// Call the select endpoint to get a game-session JWT with characterId
		auto selectedChar = m_CharacterSelectScreen->GetSelectedCharacter();

		// Save character nickname for nameplate display
		m_LocalPlayerName = selectedChar.name;

		HttpClient selectHttp;
		selectHttp.SetBaseUrl(m_ApiBaseUrl);
		std::string selectUrl = "/api/character/select/" + std::to_string(selectedChar.characterId);
		auto resp = selectHttp.Post(selectUrl, "{}", m_JwtToken);
		if (resp.Success && resp.StatusCode == 200)
		{
			try
			{
				auto j = nlohmann::json::parse(resp.Body);
				if (j.contains("token") && j["token"].is_string())
					m_JwtToken = j["token"].get<std::string>();
			}
			catch (...) {}
		}

		delete m_CharacterSelectScreen;
		m_CharacterSelectScreen = nullptr;

		StartGame();
	}
	else if (action == CharSelectAction::CreateNew)
	{
		// Open character creation scene
		m_CharacterCreationScreen = new CharacterCreationScreen();
		m_CharacterCreationScreen->Initialize(m_Renderer, m_UI,
			m_ViewportW, m_ViewportH,
			m_ActiveServerId,
			m_JwtToken, m_ApiBaseUrl);

		// CharSelectScene'i karakter olusturma ekranina aktar (CameraSpot[1], yeni karakter slotu)
		if (m_CharacterSelectScreen && m_CharacterSelectScreen->GetCharSelectScene())
		{
			int nextSlot = m_CharacterSelectScreen->GetCharacterCount();
			m_CharacterCreationScreen->SetCharSelectScene(m_CharacterSelectScreen->GetCharSelectScene(), 1, nextSlot);
		}

		m_AppState = AppState::CharacterCreation;
	}
}

// ==================== Character Creation Screen ====================

void HomecEngine::UpdateCharacterCreation(float deltaTime)
{
	if (!m_CharacterCreationScreen) return;

	for (int i = 0; i < Input::CharBufferCount; i++)
		m_CharacterCreationScreen->OnChar(Input::CharBuffer[i]);

	if (Input::BackspaceJustPressed)
		m_CharacterCreationScreen->OnBackspace();

	if (Input::EnterJustPressed)
		m_CharacterCreationScreen->OnEnter();

	m_CharacterCreationScreen->Update(deltaTime);
	m_CharacterCreationScreen->Draw();

	Input::ClearFrameKeys();

	auto result = m_CharacterCreationScreen->GetResult();

	if (result == CreationResult::Confirmed)
	{
		// Add the newly created character to the select screen's list
		CharacterInfo newChar = m_CharacterCreationScreen->GetCreatedCharacter();

		m_CharacterCreationScreen->Shutdown();
		delete m_CharacterCreationScreen;
		m_CharacterCreationScreen = nullptr;

		// Return to character select and add the new character
		if (m_CharacterSelectScreen)
		{
			m_CharacterSelectScreen->AddCharacter(newChar);

			// Kamerayi genel bakis pozisyonuna geri dondur
			auto* champScene = m_CharacterSelectScreen->GetCharSelectScene();
			if (champScene && champScene->GetCameraSpotCount() > 0)
				champScene->FocusOnCameraSpot(0);
		}
		m_AppState = AppState::CharacterSelect;
	}
	else if (result == CreationResult::Cancelled)
	{
		m_CharacterCreationScreen->Shutdown();
		delete m_CharacterCreationScreen;
		m_CharacterCreationScreen = nullptr;

		// Kamerayi genel bakis pozisyonuna geri dondur
		if (m_CharacterSelectScreen)
		{
			auto* champScene = m_CharacterSelectScreen->GetCharSelectScene();
			if (champScene && champScene->GetCameraSpotCount() > 0)
				champScene->FocusOnCameraSpot(0);
		}

		m_AppState = AppState::CharacterSelect;
	}
}

void HomecEngine::StartGame()
{
	OutputDebugStringA("[HomecEngine] Oyun baslatiliyor...\n");

	// m_JwtToken ve m_LocalPlayerName UpdateLogin() tarafindan set edildi.
	// Offline modda her ikisi de bos/varsayilan kalir.

	m_AppState = AppState::Game;

	if (!m_OfflineMode)
	{
	// Remote oyuncu yoneticisi
	m_RemotePlayers = new RemotePlayerManager();

	// Local player game data manager
	m_GameData = new GameDataManager();

	// Game Server'a TCP baglantisi kur
	m_Network = new NetworkClient();
	m_Network->SetOnConnect([](bool success) {
		if (success) OutputDebugStringA("[Network] Game Server baglandi!\n");
		else         OutputDebugStringA("[Network] Game Server baglanamadi!\n");
	});
	m_Network->SetOnDisconnect([]() {
		OutputDebugStringA("[Network] Baglanti kesildi!\n");
	});

	// Gelen sunucu paketlerini isle
	RemotePlayerManager* rp = m_RemotePlayers;
	GameDataManager* gd = m_GameData;
	m_Network->SetOnPacket([rp, gd, this](const ServerPacket& pkt)
	{
		switch (pkt.Opcode)
		{
		case 0x0100: // SMSG_AUTH_RESULT
		{
			if (pkt.Payload.size() >= 5)
			{
				uint8_t ok = pkt.Payload[0];
				uint32_t pid = 0;
				std::memcpy(&pid, pkt.Payload.data() + 1, 4);
				if (ok) OutputDebugStringA(("[Network] Auth OK pid=" + std::to_string(pid) + "\n").c_str());
				else    OutputDebugStringA("[Network] Auth FAIL\n");
			}
			break;
		}
		case 0x0111: // SMSG_PLAYER_SPAWN
		{
			if (!rp || pkt.Payload.size() < 22) break;
			RemotePlayerData d;
			size_t o = 0;
			std::memcpy(&d.EntityId,  pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&d.PosX,      pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&d.PosY,      pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&d.PosZ,      pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&d.Level,     pkt.Payload.data()+o, 2); o+=2;
			std::memcpy(&d.CurrentHP, pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&d.MaxHP,     pkt.Payload.data()+o, 4); o+=4;
			if (o+2 <= pkt.Payload.size()) {
				uint16_t nl=0; std::memcpy(&nl, pkt.Payload.data()+o, 2); o+=2;
				if (o+nl <= pkt.Payload.size())
					d.Name.assign((const char*)(pkt.Payload.data()+o), nl);
			}
			rp->Spawn(d);
			OutputDebugStringA(("[Network] Spawn: "+d.Name+" id="+std::to_string(d.EntityId)+"\n").c_str());
			break;
		}
		case 0x0112: // SMSG_PLAYER_DESPAWN
		{
			if (!rp || pkt.Payload.size() < 4) break;
			uint32_t eid=0; std::memcpy(&eid, pkt.Payload.data(), 4);
			rp->Despawn(eid);
			break;
		}
		case 0x0110: // SMSG_MOVE_UPDATE
		{
			if (!rp || pkt.Payload.size() < 28) break;
			uint32_t eid=0; float px,py,pz,dx,dz,spd; size_t o=0;
			std::memcpy(&eid, pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&px,  pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&py,  pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&pz,  pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&dx,  pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&dz,  pkt.Payload.data()+o, 4); o+=4;
			std::memcpy(&spd, pkt.Payload.data()+o, 4);
			rp->UpdateMove(eid, px,py,pz, dx,dz, spd);
			break;
		}
		case 0x0103: // SMSG_FORCE_LOGOUT
		{
			std::wstring msg = L"Hesabiniz baska bir konumdan giris yapildi.";
			if (pkt.Payload.size() >= 3)
			{
				uint16_t nl = 0;
				std::memcpy(&nl, pkt.Payload.data() + 1, 2);
				if (nl > 0 && static_cast<size_t>(3 + nl) <= pkt.Payload.size())
				{
					std::string s(reinterpret_cast<const char*>(pkt.Payload.data() + 3), nl);
					msg = std::wstring(s.begin(), s.end());
				}
			}
			if (m_DisconnectDialog) m_DisconnectDialog->Show(msg);
			break;
		}
		case 0x0104: // SMSG_DISCONNECT_NOTIFY
		{
			std::wstring msg = L"Sunucu baglantinizi sonlandirdi.";
			if (pkt.Payload.size() >= 3)
			{
				uint16_t nl = 0;
				std::memcpy(&nl, pkt.Payload.data() + 1, 2);
				if (nl > 0 && static_cast<size_t>(3 + nl) <= pkt.Payload.size())
				{
					std::string s(reinterpret_cast<const char*>(pkt.Payload.data() + 3), nl);
					msg = std::wstring(s.begin(), s.end());
				}
			}
			if (m_DisconnectDialog) m_DisconnectDialog->Show(msg);
			break;
		}
		case 0xFFFF: // dahili disconnect marker (RecvThread tarafindan itiliyor)
		{
			if (m_DisconnectDialog)
				m_DisconnectDialog->Show(L"Sunucu baglantisi kesildi.");
			break;
		}
		case 0x0150: // SMSG_INITIAL_DATA
		{
			if (gd && !pkt.Payload.empty())
				gd->ParseInitialData(pkt.Payload.data(), pkt.Payload.size());
			break;
		}
		case 0x0151: // SMSG_STAT_UPDATE
		{
			if (gd && !pkt.Payload.empty())
				gd->ParseStatUpdate(pkt.Payload.data(), pkt.Payload.size());
			break;
		}
		case 0x0152: // SMSG_COMBAT_UPDATE
		{
			if (gd && !pkt.Payload.empty())
				gd->ParseCombatUpdate(pkt.Payload.data(), pkt.Payload.size());
			break;
		}
		case 0x0101: // SMSG_PONG
		{
			if (pkt.Payload.size() >= 4)
			{
				uint32_t clientTime = 0;
				std::memcpy(&clientTime, pkt.Payload.data(), 4);
				auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::steady_clock::now().time_since_epoch()).count();
				int rtt = static_cast<int>(static_cast<uint32_t>(nowMs) - clientTime);
				m_PingMs = (rtt >= 0) ? rtt : 0;
			}
			break;
		}
		default: break;
		}
	});

	if (m_Network->Connect(m_GameServerHost, m_GameServerPort))
	{
		if (!m_JwtToken.empty())
			m_Network->SendAuthToken(m_JwtToken);
	}
	} // !m_OfflineMode

	m_MapManager = new MapManager();
	m_Console = new GameConsole();

	if (!m_OfflineMode)
	{
		m_DisconnectDialog = new DisconnectDialog();
		m_DisconnectDialog->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);
	}

	// Pause menu & settings menu
	m_PauseMenu = new PauseMenu();
	m_PauseMenu->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);

	m_SettingsMenu = new SettingsMenu();
	m_SettingsMenu->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);

	// SettingsManager
	m_SettingsManager = new SettingsManager();
	m_SettingsManager->SetRenderer(m_Renderer);
	m_SettingsManager->SetHwnd(g_hwnd);
	m_SettingsManager->SetScene(m_Scene);
	m_SettingsManager->LoadSettings(m_SettingsManager->GetDefaultConfigPath());
	m_SettingsManager->ApplySettings();
	m_SettingsMenu->SetSettingsManager(m_SettingsManager);

	// Wire up pause menu callbacks
	m_PauseMenu->SetOnOptions([this]() {
		m_PauseMenu->Hide();
		m_SettingsMenu->Show();
	});
	m_PauseMenu->SetOnDisconnect([this]() {
		m_PauseMenu->Hide();
		m_PendingQuit = true;
	});
	m_PauseMenu->SetOnBackToGame([this]() {
		// Hide is already called inside the button callback
	});

	// Wire up settings menu back button
	m_SettingsMenu->SetOnBack([this]() {
		m_PauseMenu->Show();
	});

	// Game UI panels (Inventory, Stats)
	m_GameUIManager = new GameUIManager();
	m_GameUIManager->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);
	if (m_GameData)
		m_GameUIManager->SetGameData(m_GameData);
	if (m_Network)
		m_GameUIManager->SetNetwork(m_Network);

	m_GameUILayoutRuntime = new GameUILayoutRuntime();
	m_GameUILayoutRuntime->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);

	// Combat log
	m_CombatLog = new CombatLog();
	m_CombatLog->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);

	OutputDebugStringA("[HomecEngine] MapManager ile HomeTown yukleniyor...\n");
	if (!m_MapManager->BeginLoadMap("HomeTown", m_Scene,
		m_Renderer->GetDevice(), m_Renderer->GetContext()))
	{
		OutputDebugStringA("[HomecEngine] MapManager basarisiz, fallback LoadDefaultScene\n");
		m_Scene->LoadDefaultScene(m_Renderer->GetDevice(), m_Renderer->GetContext());
	}

	// Monster system - JSON'dan yukle
	m_MonsterSystem = new MonsterSystem();
	m_MonsterSystem->SetRendererAndScene(m_Renderer, m_Scene);
	LoadMonsters();
	if (m_MonsterSystem->GetCount() > 0)
	{
		// HP = player attack * 2 (2 vurusluk)
		if (m_GameData && m_GameData->IsLoaded() && m_GameData->GetAttack() > 0)
			m_MonsterSystem->SetAllMaxHP(m_GameData->GetAttack() * 2);
	}

	// Combat system (skill animations)
	m_CombatSystem = new CombatSystem();
	m_CombatSystem->SetRendererAndScene(m_Renderer, m_Scene);
	m_CombatSystem->SetMonsterSystem(m_MonsterSystem);
	m_CombatSystem->SetCombatLog(m_CombatLog);
	m_CombatSystem->SetGameData(m_GameData);
	{
		std::wstring wAssets = m_Renderer->GetAssetsPath();
		std::string assetsStr(wAssets.begin(), wAssets.end());
		m_CombatSystem->SetAssetsPath(assetsStr);
	}
	// InitPlayer, harita yukleme tamamlaninca Update() icindeki loadDone blogunda cagrilir
	// (BeginLoadMap asenkron calistigi icin Player entity burada henuz mevcut degil)

	// Ground decal system
	m_DecalSystem = new GroundDecalSystem();
	m_DecalSystem->Initialize(m_Renderer->GetDevice(), m_Renderer->GetContext());
	{
		// Use std::filesystem to convert the wide assets path to a narrow UTF-8
		// string. The previous byte-cast (wstring -> string) silently dropped
		// any non-ASCII char which could break the Textures/Ground enumeration
		// on machines with localized user-profile paths.
		std::wstring wAssets = m_Renderer->GetAssetsPath();
		std::string assetsStr = std::filesystem::path(wAssets).string();
		m_DecalSystem->ScanAndLoadTextures(assetsStr, m_Renderer->GetDevice());
	}

	// Offline modda: charSlots.json yukle ve hunter preview modellerini ana sahneye ekle
	if (m_OfflineMode)
	{
		if (LoadCharSlots())
			SpawnSlotPreviewsInScene();
	}
}

void HomecEngine::Shutdown()
{
	ClearSlotPreviews();

	if (m_PreviewModel)
	{
		delete m_PreviewModel;
		m_PreviewModel = nullptr;
	}

	if (m_DecalSystem)
	{
		m_DecalSystem->Shutdown();
		delete m_DecalSystem;
		m_DecalSystem = nullptr;
	}

	if (m_CursorBitmap)
	{
		m_CursorBitmap->Release();
		m_CursorBitmap = nullptr;
	}

	if (m_DisconnectDialog)
	{
		delete m_DisconnectDialog;
		m_DisconnectDialog = nullptr;
	}

	if (m_SettingsManager)
	{
		m_SettingsManager->SaveSettings(m_SettingsManager->GetDefaultConfigPath());
		delete m_SettingsManager;
		m_SettingsManager = nullptr;
	}

	if (m_SettingsMenu)
	{
		delete m_SettingsMenu;
		m_SettingsMenu = nullptr;
	}

	if (m_PauseMenu)
	{
		delete m_PauseMenu;
		m_PauseMenu = nullptr;
	}

	if (m_GameUIManager)
	{
		delete m_GameUIManager;
		m_GameUIManager = nullptr;
	}

	if (m_GameUILayoutRuntime)
	{
		delete m_GameUILayoutRuntime;
		m_GameUILayoutRuntime = nullptr;
	}

	if (m_CombatSystem)
	{
		delete m_CombatSystem;
		m_CombatSystem = nullptr;
	}

	if (m_MonsterSystem)
	{
		delete m_MonsterSystem;
		m_MonsterSystem = nullptr;
	}

	if (m_CombatLog)
	{
		delete m_CombatLog;
		m_CombatLog = nullptr;
	}

	AudioSystem::Shutdown();

	if (m_Network)
	{
		m_Network->Disconnect();
		delete m_Network;
		m_Network = nullptr;
	}

	for (auto& [eid, entity] : m_RemoteEntities)
		delete entity;
	m_RemoteEntities.clear();

	for (auto& [vp, entity] : m_VegetationPlacements)
		delete entity;
	m_VegetationPlacements.clear();

	if (m_RemotePlayers)
	{
		delete m_RemotePlayers;
		m_RemotePlayers = nullptr;
	}

	if (m_GameData)
	{
		delete m_GameData;
		m_GameData = nullptr;
	}

	if (m_LoginScreen)
	{
		m_LoginScreen->Shutdown();
		delete m_LoginScreen;
		m_LoginScreen = nullptr;
	}

	if (m_ServerSelectScreen)
	{
		delete m_ServerSelectScreen;
		m_ServerSelectScreen = nullptr;
	}

	if (m_CharacterSelectScreen)
	{
		m_CharacterSelectScreen->Shutdown();
		delete m_CharacterSelectScreen;
		m_CharacterSelectScreen = nullptr;
	}

	if (m_CharacterCreationScreen)
	{
		m_CharacterCreationScreen->Shutdown();
		delete m_CharacterCreationScreen;
		m_CharacterCreationScreen = nullptr;
	}

	if (m_Console)
	{
		delete m_Console;
		m_Console = nullptr;
	}

	if (m_MapManager)
	{
		delete m_MapManager;
		m_MapManager = nullptr;
	}

	if (m_UI)
	{
		delete m_UI;
		m_UI = nullptr;
	}

	if (m_Scene)
	{
		delete m_Scene;
		m_Scene = nullptr;
	}

	if (m_Renderer)
	{
		m_Renderer->Shutdown();
		delete m_Renderer;
		m_Renderer = nullptr;
	}
}

static std::string ToLower(const std::wstring& ws)
{
	std::string s(ws.begin(), ws.end());
	std::transform(s.begin(), s.end(), s.begin(),
		[](unsigned char c) { return (char)std::tolower(c); });
	return s;
}

void HomecEngine::ProcessCommand(const std::wstring& command)
{
	if (!m_Scene || !m_Console) return;

	std::string cmd = ToLower(command);

	std::vector<std::string> tokens;
	{
		std::string token;
		for (char c : cmd)
		{
			if (c == ' ')
			{
				if (!token.empty()) { tokens.push_back(token); token.clear(); }
			}
			else
				token += c;
		}
		if (!token.empty()) tokens.push_back(token);
	}

	if (tokens.empty())
		return;

	// ==================== /weather ====================
	if (tokens[0] == "/weather" && tokens.size() >= 2)
	{
		const std::string& preset = tokens[1];

		if (preset == "sunny" || preset == "clear")
		{
			m_Scene->SetSkyZenithColor({ 0.12f, 0.35f, 0.85f });
			m_Scene->SetSkyHorizonColor({ 0.55f, 0.72f, 0.92f });
			m_Scene->SetSunColor({ 1.0f, 0.97f, 0.88f }, 1.8f);
			m_Scene->SetSunSize(0.05f);
			m_Scene->SetCloudDensity(0.1f);
			m_Scene->SetCloudSpeed(0.01f);
			m_Scene->SetCloudColor({ 1.0f, 1.0f, 1.0f });
			m_Scene->SetAmbientColor({ 0.22f, 0.22f, 0.28f });
			m_Scene->SetDirLightColor({ 1.0f, 0.97f, 0.88f });
			m_Console->SetResult(L"Weather: Sunny");
		}
		else if (preset == "cloudy")
		{
			m_Scene->SetSkyZenithColor({ 0.35f, 0.38f, 0.45f });
			m_Scene->SetSkyHorizonColor({ 0.55f, 0.58f, 0.62f });
			m_Scene->SetSunColor({ 0.8f, 0.78f, 0.7f }, 0.6f);
			m_Scene->SetSunSize(0.08f);
			m_Scene->SetCloudDensity(0.75f);
			m_Scene->SetCloudSpeed(0.03f);
			m_Scene->SetCloudScale(2.5f);
			m_Scene->SetCloudColor({ 0.85f, 0.85f, 0.88f });
			m_Scene->SetAmbientColor({ 0.25f, 0.25f, 0.28f });
			m_Scene->SetDirLightColor({ 0.7f, 0.7f, 0.72f });
			m_Console->SetResult(L"Weather: Cloudy");
		}
		else if (preset == "night")
		{
			m_Scene->SetSkyZenithColor({ 0.01f, 0.01f, 0.06f });
			m_Scene->SetSkyHorizonColor({ 0.03f, 0.05f, 0.12f });
			m_Scene->SetSunColor({ 0.7f, 0.75f, 0.9f }, 0.4f);
			m_Scene->SetSunSize(0.02f);
			m_Scene->SetCloudDensity(0.15f);
			m_Scene->SetCloudSpeed(0.005f);
			m_Scene->SetCloudColor({ 0.08f, 0.08f, 0.12f });
			m_Scene->SetAmbientColor({ 0.04f, 0.04f, 0.08f });
			m_Scene->SetDirLightDir({ 0.3f, -0.5f, -0.7f });
			m_Scene->SetDirLightColor({ 0.15f, 0.18f, 0.3f });
			m_Console->SetResult(L"Weather: Night");
		}
		else if (preset == "sunset")
		{
			m_Scene->SetSkyZenithColor({ 0.08f, 0.12f, 0.35f });
			m_Scene->SetSkyHorizonColor({ 0.85f, 0.45f, 0.15f });
			m_Scene->SetSunColor({ 1.0f, 0.6f, 0.2f }, 2.0f);
			m_Scene->SetSunSize(0.07f);
			m_Scene->SetCloudDensity(0.35f);
			m_Scene->SetCloudSpeed(0.015f);
			m_Scene->SetCloudColor({ 1.0f, 0.65f, 0.35f });
			m_Scene->SetAmbientColor({ 0.18f, 0.12f, 0.1f });
			m_Scene->SetDirLightDir({ -0.8f, -0.3f, 0.2f });
			m_Scene->SetDirLightColor({ 1.0f, 0.55f, 0.25f });
			m_Console->SetResult(L"Weather: Sunset");
		}
		else if (preset == "rainy")
		{
			m_Scene->SetSkyZenithColor({ 0.18f, 0.2f, 0.25f });
			m_Scene->SetSkyHorizonColor({ 0.3f, 0.32f, 0.35f });
			m_Scene->SetSunColor({ 0.5f, 0.5f, 0.5f }, 0.2f);
			m_Scene->SetSunSize(0.0f);
			m_Scene->SetCloudDensity(0.9f);
			m_Scene->SetCloudSpeed(0.05f);
			m_Scene->SetCloudScale(2.0f);
			m_Scene->SetCloudColor({ 0.4f, 0.42f, 0.45f });
			m_Scene->SetAmbientColor({ 0.15f, 0.15f, 0.18f });
			m_Scene->SetDirLightColor({ 0.4f, 0.42f, 0.45f });
			m_Console->SetResult(L"Weather: Rainy");
		}
		else if (preset == "foggy")
		{
			m_Scene->SetSkyZenithColor({ 0.6f, 0.62f, 0.65f });
			m_Scene->SetSkyHorizonColor({ 0.75f, 0.77f, 0.8f });
			m_Scene->SetSunColor({ 0.9f, 0.88f, 0.8f }, 0.3f);
			m_Scene->SetSunSize(0.1f);
			m_Scene->SetCloudDensity(0.85f);
			m_Scene->SetCloudSpeed(0.008f);
			m_Scene->SetCloudScale(1.5f);
			m_Scene->SetCloudColor({ 0.8f, 0.82f, 0.85f });
			m_Scene->SetAmbientColor({ 0.3f, 0.3f, 0.32f });
			m_Scene->SetDirLightColor({ 0.6f, 0.6f, 0.62f });
			m_Console->SetResult(L"Weather: Foggy");
		}
		else
		{
			m_Console->SetResult(L"Unknown preset: sunny, cloudy, night, sunset, rainy, foggy", true);
		}
		return;
	}

	// ==================== /charSwap ====================
	if (tokens[0] == "/charswap" && tokens.size() >= 2)
	{
		const std::string& charName = tokens[1];

		Entity* player = m_Scene->FindEntityByName("Player");
		if (!player)
		{
			m_Console->SetResult(L"Player entity bulunamadi!", true);
			return;
		}

		auto* animator = player->GetComponent<CharacterAnimatorComponent>();
		if (!animator)
		{
			m_Console->SetResult(L"CharacterAnimator bulunamadi!", true);
			return;
		}

		std::string assetsPath = m_MapManager->GetAssetsPath();
		if (assetsPath.empty())
		{
			m_Console->SetResult(L"Assets path bulunamadi!", true);
			return;
		}

		std::string basePath = assetsPath + "/Models/" + charName + "/" + charName + ".fbx";
		std::string idlePath = assetsPath + "/Models/" + charName + "/idle.fbx";
		std::string runPath  = assetsPath + "/Models/" + charName + "/run.fbx";

		auto* device = m_Renderer->GetDevice();

		auto* newModel = new Homec::Renderer::Model();
		if (!newModel->LoadFromFile(basePath, device))
		{
			delete newModel;
			std::wstring msg = L"Model yuklenemedi: " + std::wstring(charName.begin(), charName.end());
			m_Console->SetResult(msg, true);
			return;
		}

		newModel->LoadAnimFromFile(idlePath, "idle");
		newModel->LoadAnimFromFile(runPath,  "run");
		newModel->SetActiveClip("idle");

		animator->SwapModel(newModel, "idle", "run");

		std::wstring msg = L"Character: " + std::wstring(charName.begin(), charName.end());
		m_Console->SetResult(msg);
		return;
	}

	// ==================== /map ====================
	if (tokens[0] == "/map" && tokens.size() >= 2)
	{
		// Orijinal wstring'den buyuk/kucuk harf korunarak map adini al
		std::string mapName;
		{
			size_t sp = command.find(L' ');
			if (sp != std::wstring::npos)
			{
				std::wstring raw = command.substr(sp + 1);
				// Bas ve son bosluklari kaldir
				while (!raw.empty() && raw.front() == L' ') raw.erase(raw.begin());
				while (!raw.empty() && raw.back()  == L' ') raw.pop_back();
				mapName = std::string(raw.begin(), raw.end());
			}
			if (mapName.empty())
				mapName = tokens[1]; // fallback
		}

		if (ChangeMap(mapName))
		{
			std::wstring msg = L"Map: " + std::wstring(mapName.begin(), mapName.end());
			m_Console->SetResult(msg);
		}
		else
		{
			std::wstring msg = L"Map yuklenemedi: " + std::wstring(mapName.begin(), mapName.end());
			m_Console->SetResult(msg, true);
		}
		return;
	}

	// ==================== /gamemode ====================
	// /gamemode 0 = normal play (gravity on)
	// /gamemode 1 = admin/dev fly (no gravity, WASD+Space+Ctrl, no terrain clamp)
	// /gamemode 2 = top-down admin (fly + camera locked straight down, screen-relative WASD)
	if (tokens[0] == "/gamemode" && tokens.size() >= 2)
	{
		int mode = std::atoi(tokens[1].c_str());
		m_AdminMode = (mode == 1 || mode == 2);
		bool topDown = (mode == 2);
		if (m_Scene)
		{
			if (Entity* pe = m_Scene->FindEntityByName("Player"))
			{
				if (auto* pc = pe->GetComponent<PlayerController>())
				{
					pc->FlyMode = m_AdminMode;
					pc->TopDownMode = topDown;
					if (m_AdminMode) pc->Velocity = { 0, 0, 0 };
				}
			}
		}
		if (mode == 2)
			m_Console->SetResult(L"Gamemode 2: top-down admin (WASD pan, scroll/Space/Ctrl altitude)");
		else
			m_Console->SetResult(m_AdminMode
				? L"Gamemode 1: admin/fly (WASD + Space/Ctrl, no gravity)"
				: L"Gamemode 0: normal");
		return;
	}

	// ==================== /paint ====================
	// /paint                       -> toggle paint mode
	// /paint <layer>               -> enable and pick layer 0..3
	// /paint <layer> <radius>      -> also set radius
	// /paint <layer> <radius> <shape>  -> shape: 0=circle 1=square 2=diamond 3=ellipse 4=trapezoid
	if (tokens[0] == "/paint")
	{
		if (!m_AdminMode)
		{
			m_Console->SetResult(L"Paint requires /gamemode 1 first.", true);
			return;
		}
		if (tokens.size() >= 2) {
			int layer = std::atoi(tokens[1].c_str());
			if (layer < 0) layer = 0; if (layer > 3) layer = 3;
			m_PaintLayer = layer;
			m_PaintModeActive = true;
		} else {
			m_PaintModeActive = !m_PaintModeActive;
		}
		if (tokens.size() >= 3) {
			int r = std::atoi(tokens[2].c_str());
			if (r < 1) r = 1; if (r > 256) r = 256;
			m_PaintRadius = r;
		}
		if (tokens.size() >= 4) {
			int s = std::atoi(tokens[3].c_str());
			if (s < 0) s = 0; if (s > 4) s = 4;
			m_PaintShape = s;
		}
		if (m_PaintModeActive) {
			std::wstring msg = L"Paint ON  layer=" + std::to_wstring(m_PaintLayer)
				+ L"  radius=" + std::to_wstring(m_PaintRadius)
				+ L"  shape=" + std::to_wstring(m_PaintShape)
				+ L"  (hold LMB to paint, /paint to stop)";
			m_Console->SetResult(msg);
		} else {
			m_Console->SetResult(L"Paint OFF.");
		}
		return;
	}

	// ==================== /help ====================
	if (tokens[0] == "/help")
	{
		m_Console->SetResult(L"Commands: /weather, /charSwap, /map, /gamemode 0|1|2, /paint [layer] [radius] [shape]  (gamemode 2 = top-down; H Decal tab + LMB drag = spray pattern)");
		return;
	}

	m_Console->SetResult(L"Unknown command. Type /help", true);
}

// ==================== Vegetation Editor ====================

void HomecEngine::CollectLoadedVegetation()
{
	if (!m_Scene || !m_MapManager) return;

	m_VegetationPlacements.clear();

	std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty()) return;

	auto vegFile = std::filesystem::path(mapDir) / "vegetation.json";
	if (!std::filesystem::exists(vegFile)) return;

	std::ifstream ifs(vegFile);
	if (!ifs.is_open()) return;

	try
	{
		nlohmann::json vegData;
		ifs >> vegData;
		ifs.close();

		if (!vegData.contains("placements")) return;

		auto& placements = vegData["placements"];
		for (int i = 0; i < (int)placements.size(); i++)
		{
			auto& p = placements[i];

			std::string entityName = "Veg_loaded_" + std::to_string(i);
			Entity* ent = m_Scene->FindEntityByName(entityName);
			if (!ent) continue;

			VegetationPlacement vp{};
			vp.ModelFile = p.value("model", "");

			std::string typeStr = p.value("type", "grass");
			if      (typeStr == "bush")       vp.Type = VegetationType::Bush;
			else if (typeStr == "tree")       vp.Type = VegetationType::Tree;
			else if (typeStr == "rock")       vp.Type = VegetationType::Rock;
			else if (typeStr == "decoration") vp.Type = VegetationType::Decoration;
			else                              vp.Type = VegetationType::Grass;

			if (p.contains("position"))
			{
				auto& pos = p["position"];
				vp.Position = { pos[0].get<float>(), pos[1].get<float>(), pos[2].get<float>() };
			}
			vp.Rotation = p.value("rotation", 0.0f);
			vp.Scale    = p.value("scale", 1.0f);

			m_VegetationPlacements.push_back({ vp, ent });
		}

		OutputDebugStringA(("[HomecEngine] CollectLoadedVegetation: " +
			std::to_string(m_VegetationPlacements.size()) + " nesne indexlendi.\n").c_str());
	}
	catch (...) {}
}

void HomecEngine::ScanDecorationFiles()
{
	m_DecorationFiles.clear();
	if (!m_Renderer) return;

	std::wstring wObjDir = m_Renderer->GetAssetsPath() + L"/Objects/decorations/";
	std::string scanDir(wObjDir.begin(), wObjDir.end());

	if (!std::filesystem::exists(scanDir)) return;

	for (auto& entry : std::filesystem::directory_iterator(scanDir))
	{
		if (!entry.is_regular_file()) continue;
		auto ext = entry.path().extension().string();
		if (ext != ".fbx" && ext != ".FBX" && ext != ".obj" && ext != ".OBJ") continue;
		m_DecorationFiles.push_back(entry.path().stem().string());
	}

	std::sort(m_DecorationFiles.begin(), m_DecorationFiles.end());

	// Mevcut scale'leri koru, yeni dosyalar için default 0.20f ekle
	m_DecorationScales.resize(m_DecorationFiles.size(), 0.20f);

	if (m_DecorationSubIndex >= (int)m_DecorationFiles.size())
		m_DecorationSubIndex = 0;

	OutputDebugStringA(("[VegEditor] Decorations tarama: " + std::to_string(m_DecorationFiles.size()) + " dosya bulundu.\n").c_str());
}

static VegetationType FolderToVegType(const std::string& folderName)
{
	if (folderName == "grasses") return VegetationType::Grass;
	if (folderName == "bushes")  return VegetationType::Bush;
	if (folderName == "trees")   return VegetationType::Tree;
	if (folderName == "rocks")   return VegetationType::Rock;
	return VegetationType::Decoration;
}

void HomecEngine::ScanObjectFolders()
{
	m_ObjectCatalog.clear();
	m_ActiveCatalogIdx = -1;
	m_ActiveFileIdx = -1;
	m_CatalogScrollY = 0.0f;
	if (!m_Renderer) return;

	std::wstring wObjDir = m_Renderer->GetAssetsPath() + L"/Objects/";
	std::string objDir(wObjDir.begin(), wObjDir.end());

	if (!std::filesystem::exists(objDir)) return;

	for (auto& dirEntry : std::filesystem::directory_iterator(objDir))
	{
		if (!dirEntry.is_directory()) continue;

		ObjectFolder folder;
		folder.Name = dirEntry.path().filename().string();

		for (auto& fileEntry : std::filesystem::recursive_directory_iterator(dirEntry.path()))
		{
			if (!fileEntry.is_regular_file()) continue;
			auto ext = fileEntry.path().extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
			if (ext != ".fbx" && ext != ".obj") continue;

			ObjectFileInfo info;
			info.Stem = fileEntry.path().stem().string();
			info.RelPath = std::filesystem::relative(fileEntry.path(),
				std::filesystem::path(objDir)).string();
			std::replace(info.RelPath.begin(), info.RelPath.end(), '\\', '/');
			info.Scale = 0.02f;
			folder.Files.push_back(info);
		}

		std::sort(folder.Files.begin(), folder.Files.end(),
			[](const ObjectFileInfo& a, const ObjectFileInfo& b) { return a.Stem < b.Stem; });

		if (!folder.Files.empty())
			m_ObjectCatalog.push_back(std::move(folder));
	}

	std::sort(m_ObjectCatalog.begin(), m_ObjectCatalog.end(),
		[](const ObjectFolder& a, const ObjectFolder& b) { return a.Name < b.Name; });

	LoadObjectScales();

	OutputDebugStringA(("[VegEditor] ScanObjectFolders: " +
		std::to_string(m_ObjectCatalog.size()) + " kategori bulundu.\n").c_str());
}

void HomecEngine::LoadObjectScales()
{
	if (!m_Renderer) return;

	std::wstring wObjDir = m_Renderer->GetAssetsPath() + L"/Objects/";
	std::string scalesFile(wObjDir.begin(), wObjDir.end());
	scalesFile += "objectScales.json";

	std::ifstream ifs(scalesFile);
	if (!ifs.is_open()) return;

	try
	{
		nlohmann::json j;
		ifs >> j;
		ifs.close();

		for (auto& folder : m_ObjectCatalog)
		{
			for (auto& file : folder.Files)
			{
				if (j.contains(file.RelPath))
					file.Scale = j[file.RelPath].get<float>();
			}
		}
		OutputDebugStringA("[VegEditor] objectScales.json yuklendi.\n");
	}
	catch (...) {}
}

void HomecEngine::SaveObjectScales()
{
	if (!m_Renderer) return;

	std::wstring wObjDir = m_Renderer->GetAssetsPath() + L"/Objects/";
	std::string scalesFile(wObjDir.begin(), wObjDir.end());
	scalesFile += "objectScales.json";

	nlohmann::json j;
	for (auto& folder : m_ObjectCatalog)
	{
		for (auto& file : folder.Files)
			j[file.RelPath] = file.Scale;
	}

	std::ofstream ofs(scalesFile);
	if (ofs.is_open())
	{
		ofs << j.dump(2);
		ofs.close();
			OutputDebugStringA("[VegEditor] objectScales.json kaydedildi.\n");
			}
		}

		void HomecEngine::LoadPreviewModel()
		{
			std::string newPath;
			if (m_GrassPlaceMode &&
				m_ActiveCatalogIdx >= 0 && m_ActiveCatalogIdx < (int)m_ObjectCatalog.size() &&
				m_ActiveFileIdx >= 0 && m_ActiveFileIdx < (int)m_ObjectCatalog[m_ActiveCatalogIdx].Files.size())
			{
				newPath = m_ObjectCatalog[m_ActiveCatalogIdx].Files[m_ActiveFileIdx].RelPath;
			}
			if (newPath == m_PreviewModelPath && m_PreviewModel) return;
			if (m_PreviewModel) { delete m_PreviewModel; m_PreviewModel = nullptr; m_PreviewModelPath.clear(); }
			if (newPath.empty()) return;

			std::wstring wObjDir = m_Renderer->GetAssetsPath() + L"/Objects/";
			std::string objDir(wObjDir.begin(), wObjDir.end());

			auto* model = new Homec::Renderer::Model();
			if (model->LoadFromFile(objDir + newPath, m_Renderer->GetDevice(), true))
			{
				m_PreviewModel = model;
				m_PreviewModelPath = newPath;
			}
			else
			{
				delete model;
			}
		}

		void HomecEngine::DrawGhostPreview(const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& proj)
		{
			if (!m_PreviewModel || !m_PreviewHitValid || !m_GrassPlaceMode || !m_Renderer) return;

			float placeScale = 0.02f;
			if (m_ActiveCatalogIdx >= 0 && m_ActiveCatalogIdx < (int)m_ObjectCatalog.size() &&
				m_ActiveFileIdx >= 0 && m_ActiveFileIdx < (int)m_ObjectCatalog[m_ActiveCatalogIdx].Files.size())
				placeScale = m_ObjectCatalog[m_ActiveCatalogIdx].Files[m_ActiveFileIdx].Scale;

			XMMATRIX world = XMMatrixScaling(placeScale, placeScale, placeScale) *
				XMMatrixRotationY(m_PlaceRotation * (XM_PI / 180.0f)) *
				XMMatrixTranslation(m_PreviewHitPos.x, m_PreviewHitPos.y, m_PreviewHitPos.z);

			m_Renderer->SetGhostMode(0.45f);
			m_Renderer->DrawModel(*m_PreviewModel, world, view, proj, nullptr, true);
			m_Renderer->ClearGhostMode();
		}

		void HomecEngine::UpdateVegetationEditor(float deltaTime)
{
	if (!m_OfflineMode || !m_Scene) return;

	bool consoleOpen = m_Console && m_Console->IsOpen();

	// --- H tuþu: editörü aç/kapat ---
	bool hDown = Input::IsKeyDown('H');
	if (hDown && !m_HKeyWasDown && !consoleOpen)
	{
		m_EditorOpen = !m_EditorOpen;
		if (m_EditorOpen)
		{
			m_VegetationSnapshotSize = (int)m_VegetationPlacements.size();
				ScanObjectFolders();
				// Safety re-scan: if Ground patterns were not picked up at
				// StartGame (e.g. cwd changed), retry now so the H Decal tab
				// has a populated dropdown.
				if (m_DecalSystem && m_DecalSystem->GetTextureCount() == 0 && m_Renderer)
				{
					std::wstring wAssets = m_Renderer->GetAssetsPath();
					std::string assetsStr = std::filesystem::path(wAssets).string();
					m_DecalSystem->ScanAndLoadTextures(assetsStr, m_Renderer->GetDevice());
				}
		}
		else
		{
			m_GrassPlaceMode = false;
			m_DeleteConfirmPending = false;
			if (m_PreviewModel) { delete m_PreviewModel; m_PreviewModel = nullptr; m_PreviewModelPath.clear(); }
			// Seçim editör kapandýðýnda da korunur
		}
	}
	m_HKeyWasDown = hDown;

	// --- TAB tuþu: editör tablari arasi geçiþ ---
	if (m_EditorOpen && Input::TabJustPressed && !consoleOpen)
	{
		if (m_EditorTab == 0)
		{
			m_EditorTab = 1;
			m_GrassPlaceMode = false;
		}
		else
		{
			m_EditorTab = 0;
			m_DecalPlaceMode = false;
			m_SelectedDecalIdx = -1;
		}
	}

	// --- Tuþ takibi (her zaman güncellenir) ---
	bool key1Down = Input::IsKeyDown('1');
	bool key1Just = key1Down && !m_Key1WasDown;
	m_Key1WasDown = key1Down;

	bool key2Down = Input::IsKeyDown('2');
	bool key2Just = key2Down && !m_Key2WasDown;
	m_Key2WasDown = key2Down;

	bool delDown = Input::IsKeyDown(VK_DELETE);
	bool delJust = delDown && !m_DelKeyWasDown;
	m_DelKeyWasDown = delDown;

	bool lDown = Input::IsKeyDown(VK_LBUTTON);
	bool lJust = lDown && !m_LClickWasDown;
	bool rDown = Input::IsKeyDown(VK_RBUTTON);

	// --- Onay diyaloðu (editör kapalýyken de çalýþýr) ---
	if (m_DeleteConfirmPending && !consoleOpen)
	{
		if (key2Just) // 2 = Hayýr / Ýptal
		{
			m_DeleteConfirmPending = false;
		}
		else if (key1Just) // 1 = Evet / Sil
		{
			if (m_SelectedVegIndex >= 0 && m_SelectedVegIndex < (int)m_VegetationPlacements.size())
			{
				m_Scene->RemoveEntity(m_VegetationPlacements[m_SelectedVegIndex].second);
				m_VegetationPlacements.erase(m_VegetationPlacements.begin() + m_SelectedVegIndex);
				m_SelectedVegIndex = -1;
				SaveVegetation();
			}
			m_DeleteConfirmPending = false;
		}
		m_LClickWasDown = lDown;
		return;
	}

	// --- Delete tuþu: onay diyaloðunu aç (editör kapalýyken de çalýþýr) ---
	if (delJust && m_SelectedVegIndex >= 0 && !consoleOpen)
	{
		m_DeleteConfirmPending = true;
		m_LClickWasDown = lDown;
		return;
	}

	// --- Sol týk: nesne seçimi (editör kapalýyken de çalýþýr, sadece seçim modunda) ---
	if (lJust && !consoleOpen && !m_GrassPlaceMode && m_ViewportW > 0 && m_Scene->GetMainCamera())
	{
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;

		if (mx < 1370) // panel dýþýnda, viewport alanýnda
		{
			auto* cam = m_Scene->GetMainCamera();
			XMMATRIX vp = cam->GetView() * cam->GetProjection();

			float closestPixels = 28.0f;
			int   closestIdx    = -1;

			for (int i = 0; i < (int)m_VegetationPlacements.size(); i++)
			{
				auto& placement = m_VegetationPlacements[i].first;
				XMVECTOR clip = XMVector4Transform(
					XMVectorSet(placement.Position.x, placement.Position.y, placement.Position.z, 1.0f), vp);
				float w = XMVectorGetW(clip);
				if (w <= 0.0f) continue;

				float sx = (XMVectorGetX(clip) / w + 1.0f) * 0.5f * (float)m_ViewportW;
				float sy = (1.0f - XMVectorGetY(clip) / w) * 0.5f * (float)m_ViewportH;

				float dx = sx - (float)mx;
				float dy = sy - (float)my;
				float dist = sqrtf(dx * dx + dy * dy);
				if (dist < closestPixels) { closestPixels = dist; closestIdx = i; }
			}

			m_SelectedVegIndex = closestIdx;
			if (closestIdx >= 0)
				OutputDebugStringA(("[VegEditor] Secildi: " + m_VegetationPlacements[closestIdx].first.ModelFile + "\n").c_str());
		}
	}

	// --- Editör kapalýysa geri kalan her þeyi atla ---
	if (!m_EditorOpen)
	{
		m_LClickWasDown = lDown;
		return;
	}

	// Scroll: panel üzerinde ise kaydýrma, viewport üzerinde ise scale ayarla
	if (Input::ScrollDelta != 0)
	{
		int smx = Input::MouseScreenX;
		if (m_EditorOpen && smx >= 1370)
		{
			m_CatalogScrollY -= (Input::ScrollDelta / 120.0f) * 30.0f;
			if (m_CatalogScrollY < 0.0f) m_CatalogScrollY = 0.0f;
			Input::ScrollDelta = 0;
		}
		else if (m_GrassPlaceMode &&
			m_ActiveCatalogIdx >= 0 && m_ActiveCatalogIdx < (int)m_ObjectCatalog.size() &&
			m_ActiveFileIdx >= 0 && m_ActiveFileIdx < (int)m_ObjectCatalog[m_ActiveCatalogIdx].Files.size())
		{
			auto& scale = m_ObjectCatalog[m_ActiveCatalogIdx].Files[m_ActiveFileIdx].Scale;
			scale += (Input::ScrollDelta / 120.0f) * 0.001f;
			if (scale < 0.001f) scale = 0.001f;
			if (scale > 10.0f)  scale = 10.0f;
			Input::ScrollDelta = 0;
			SaveObjectScales();
		}
	}

	// --- Q/E tuslari: koyma modunda rotasyon ayarla ---
	if (m_GrassPlaceMode && !consoleOpen)
	{
		if (Input::IsKeyDown('Q')) m_PlaceRotation -= deltaTime * 120.0f;
		if (Input::IsKeyDown('E')) m_PlaceRotation += deltaTime * 120.0f;
		if (m_PlaceRotation < 0.0f) m_PlaceRotation += 360.0f;
		if (m_PlaceRotation >= 360.0f) m_PlaceRotation -= 360.0f;
	}

	// --- Koyma modu: terrain ön izleme (her frame) ---
	m_PreviewHitValid = false;
	if ((m_GrassPlaceMode || (m_AdminMode && m_PaintModeActive)) && !consoleOpen && m_ViewportW > 0 && m_Scene->GetMainCamera())
	{
		int pmx = Input::MouseScreenX;
		int pmy = Input::MouseScreenY;
		if (pmx < 1380)
		{
			auto* pcam = m_Scene->GetMainCamera();
			XMMATRIX pInvVP = XMMatrixInverse(nullptr, pcam->GetView() * pcam->GetProjection());
			float pNdcX =  (2.0f * pmx / (float)m_ViewportW) - 1.0f;
			float pNdcY = -(2.0f * pmy / (float)m_ViewportH) + 1.0f;
			XMVECTOR pRayNear = XMVector3TransformCoord(XMVectorSet(pNdcX, pNdcY, 0.0f, 1.0f), pInvVP);
			XMVECTOR pRayFar  = XMVector3TransformCoord(XMVectorSet(pNdcX, pNdcY, 1.0f, 1.0f), pInvVP);
			XMVECTOR pRayDir  = XMVector3Normalize(pRayFar - pRayNear);
			XMFLOAT3 pRo, pRd;
			XMStoreFloat3(&pRo, pRayNear);
			XMStoreFloat3(&pRd, pRayDir);
			Entity* pTerEnt = m_Scene->FindEntityByName("Terrain");
			auto* pTerRC    = pTerEnt ? pTerEnt->GetComponent<RenderComponent>() : nullptr;
			auto* pTerObj   = pTerRC  ? pTerRC->GetTerrain() : nullptr;
			if (pTerObj)
			{
				auto* pTerT = pTerEnt->GetComponent<TransformComponent>();
				float oX = pTerT ? pTerT->Position.x : 0.0f;
				float oY = pTerT ? pTerT->Position.y : 0.0f;
				float oZ = pTerT ? pTerT->Position.z : 0.0f;
				const int   pS   = 128;
				const float pD   = 400.0f;
				const float pStp = pD / pS;
				for (int pi = 0; pi < pS; pi++)
				{
					float t  = pStp * pi;
					float wx = pRo.x + pRd.x * t;
					float wy = pRo.y + pRd.y * t;
					float wz = pRo.z + pRd.z * t;
					float ty = pTerObj->GetHeightAtWorld(wx - oX, wz - oZ) + oY;
					if (wy <= ty)
					{
						m_PreviewHitValid = true;
						m_PreviewHitPos   = { wx, ty, wz };
						break;
					}
				}
			}
		}
	}

	// --- Admin paint: push a splat stroke while LMB is held and cursor is on terrain ---
	if (m_AdminMode && m_PaintModeActive && m_PreviewHitValid && !consoleOpen
		&& Input::MouseScreenX < 1380
		&& (GetAsyncKeyState(VK_LBUTTON) & 0x8000))
	{
		Entity* paintTerEnt = m_Scene->FindEntityByName("Terrain");
		auto* paintTerRC   = paintTerEnt ? paintTerEnt->GetComponent<RenderComponent>() : nullptr;
		auto* paintTerObj  = paintTerRC  ? paintTerRC->GetTerrain() : nullptr;
		if (paintTerObj && m_Renderer)
		{
			auto* paintTerT = paintTerEnt->GetComponent<TransformComponent>();
			float oX = paintTerT ? paintTerT->Position.x : 0.0f;
			float oZ = paintTerT ? paintTerT->Position.z : 0.0f;
			float ws = paintTerObj->GetWorldScale();
			int W = paintTerObj->GetWidth();
			int H = paintTerObj->GetHeight();
			int px = (int)std::round((m_PreviewHitPos.x - oX) / ws + (W - 1) * 0.5f);
			int py = (int)std::round((m_PreviewHitPos.z - oZ) / ws + (H - 1) * 0.5f);
			paintTerObj->EnsureSplat(m_Renderer->GetDevice());
			paintTerObj->PaintSplat(px, py, m_PaintRadius, m_PaintLayer,
				(Homec::Renderer::Terrain::BrushShape)m_PaintShape,
				m_PaintStrength, m_PaintSpray, m_PaintSeed++);
			paintTerObj->UploadSplatDirty(m_Renderer->GetContext());
		}
	}

	if (lJust && !consoleOpen)
	{
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;

		if (mx >= 1380 && mx <= 1580)
		{
			if (my >= 10 && my < 46)
			{
				float tabMid = 1370.0f + 3.0f + (225.0f - 3.0f) / 2.0f;
				if ((float)mx < tabMid)
				{
					if (m_EditorTab != 0) { m_EditorTab = 0; m_DecalPlaceMode = false; m_SelectedDecalIdx = -1; }
				}
				else
				{
					if (m_EditorTab != 1) { m_EditorTab = 1; m_GrassPlaceMode = false; }
				}
			}
			else if (m_EditorTab == 0)
				{
				// Dynamic catalog click handling
				float cy = 65.0f - m_CatalogScrollY;
				bool clickHandled = false;

				for (int ci = 0; ci < (int)m_ObjectCatalog.size() && !clickHandled; ci++)
				{
					auto& cat = m_ObjectCatalog[ci];
					float catBtnY = cy;

					if (my >= (int)catBtnY && my < (int)(catBtnY + 30))
					{
						if (cat.Expanded && m_GrassPlaceMode && m_ActiveCatalogIdx == ci)
						{
							m_GrassPlaceMode = false;
							cat.Expanded = false;
						}
						else
						{
							for (auto& c : m_ObjectCatalog) c.Expanded = false;
							cat.Expanded = true;
							m_ActiveCatalogIdx = ci;
						}
						clickHandled = true;
					}
					cy += 35.0f;

					if (cat.Expanded)
					{
						for (int fi = 0; fi < (int)cat.Files.size() && !clickHandled; fi++)
						{
							float fileRowY = cy;
							if (my >= (int)fileRowY && my < (int)(fileRowY + 21))
							{
								if (mx >= 1555 && mx <= 1575)
								{
									cat.Files[fi].Scale += 0.001f;
									if (cat.Files[fi].Scale > 10.0f) cat.Files[fi].Scale = 10.0f;
									m_DecScaleHoldBtn = 1;
									m_CatScaleHoldCat = ci;
									m_CatScaleHoldFile = fi;
									m_DecScaleHoldTime = 0.0f;
								}
								else if (mx >= 1480 && mx <= 1500)
								{
									cat.Files[fi].Scale -= 0.001f;
									if (cat.Files[fi].Scale < 0.001f) cat.Files[fi].Scale = 0.001f;
									m_DecScaleHoldBtn = -1;
									m_CatScaleHoldCat = ci;
									m_CatScaleHoldFile = fi;
									m_DecScaleHoldTime = 0.0f;
								}
								else
								{
									m_ActiveCatalogIdx = ci;
									m_ActiveFileIdx = fi;
									cat.SelectedFile = fi;
									m_VegType = FolderToVegType(cat.Name);
									m_GrassPlaceMode = true;
									LoadPreviewModel();
								}
								clickHandled = true;
							}
							cy += 23.0f;
						}
					}
				}

				if (!clickHandled)
				{
					cy += 10.0f;
					float saveY = cy;
					float debugColliderY = saveY + 35.0f;

					if (my >= (int)saveY && my < (int)(saveY + 30))
					{
						SaveVegetation();
						SaveObjectScales();
					}
					else if (my >= (int)debugColliderY && my < (int)(debugColliderY + 30))
					{
						if (m_Scene) m_Scene->ToggleDebugColliders();
					}
				}
				}
		}
		else if (m_GrassPlaceMode && !rDown && m_ViewportW > 0 && m_Scene->GetMainCamera())
		{
			auto* cam = m_Scene->GetMainCamera();
			XMMATRIX invVP = XMMatrixInverse(nullptr,
				cam->GetView() * cam->GetProjection());

			float ndcX =  (2.0f * mx / (float)m_ViewportW) - 1.0f;
			float ndcY = -(2.0f * my / (float)m_ViewportH) + 1.0f;

			XMVECTOR rayNear = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invVP);
			XMVECTOR rayFar  = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invVP);
			XMVECTOR rayDir  = XMVector3Normalize(rayFar - rayNear);

			XMFLOAT3 ro, rd;
			XMStoreFloat3(&ro, rayNear);
			XMStoreFloat3(&rd, rayDir);

			Entity* terrainEntity = m_Scene->FindEntityByName("Terrain");
			auto* terrainRC = terrainEntity ? terrainEntity->GetComponent<RenderComponent>() : nullptr;
			auto* terrain   = terrainRC ? terrainRC->GetTerrain() : nullptr;

			if (terrain)
			{
				auto* terrainT = terrainEntity->GetComponent<TransformComponent>();
				float offX = terrainT ? terrainT->Position.x : 0.0f;
				float offY = terrainT ? terrainT->Position.y : 0.0f;
				float offZ = terrainT ? terrainT->Position.z : 0.0f;

				const int steps = 256;
				const float maxDist = 400.0f;
				const float step = maxDist / steps;

				for (int i = 0; i < steps; i++)
				{
					float t  = step * i;
					float wx = ro.x + rd.x * t;
					float wy = ro.y + rd.y * t;
					float wz = ro.z + rd.z * t;

					float ty = terrain->GetHeightAtWorld(wx - offX, wz - offZ) + offY;
					if (wy <= ty)
					{
						XMFLOAT3 hitPos = { wx, ty, wz };

						std::wstring wObjDir = m_Renderer->GetAssetsPath() + L"/Objects/";
						std::string objDir = std::string(wObjDir.begin(), wObjDir.end());
						std::string modelRelPath;
						std::string modelFullPath;

						// Dynamic catalog: use selected file
						if (m_ActiveCatalogIdx >= 0 && m_ActiveCatalogIdx < (int)m_ObjectCatalog.size() &&
							m_ActiveFileIdx >= 0 && m_ActiveFileIdx < (int)m_ObjectCatalog[m_ActiveCatalogIdx].Files.size())
						{
							auto& catEntry = m_ObjectCatalog[m_ActiveCatalogIdx].Files[m_ActiveFileIdx];
							modelRelPath = catEntry.RelPath;
							modelFullPath = objDir + modelRelPath;
						}
						else
						{
							break;
						}

						auto* model = new Homec::Renderer::Model();
						if (model->LoadFromFile(modelFullPath, m_Renderer->GetDevice(), true))
						{
							float rotation = m_PlaceRotation;
							std::string entName = "Veg_" + std::to_string(m_VegetationPlacements.size());
							auto* entity = new Entity(entName, "Vegetation");

							// Per-file scale from catalog
							float placeScale = (m_ActiveCatalogIdx >= 0 && m_ActiveCatalogIdx < (int)m_ObjectCatalog.size() &&
								m_ActiveFileIdx >= 0 && m_ActiveFileIdx < (int)m_ObjectCatalog[m_ActiveCatalogIdx].Files.size())
								? m_ObjectCatalog[m_ActiveCatalogIdx].Files[m_ActiveFileIdx].Scale
								: 0.02f;

							auto* tf = entity->AddComponent<TransformComponent>();
							tf->Position = hitPos;
							tf->Rotation.y = rotation * (XM_PI / 180.0f);
							tf->Scale = { placeScale, placeScale, placeScale };

							auto* rc = entity->AddComponent<RenderComponent>();
							rc->SetModel(model);
							rc->SetNoCull(true);

							// Sadece FBX icindeki UCX_/col_ prefixli collider meshlerini kullan
							if (m_VegType != VegetationType::Grass && model->HasColliderNodes())
							{
								auto* col = entity->AddComponent<ColliderComponent>();

								for (const auto& cn : model->GetColliderNodes())
								{
									XMFLOAT3 scaledHalf = {
										cn.HalfExtents.x * placeScale,
										cn.HalfExtents.y * placeScale,
										cn.HalfExtents.z * placeScale
									};
									XMFLOAT3 scaledOffset = {
										cn.Offset.x * placeScale,
										cn.Offset.y * placeScale,
										cn.Offset.z * placeScale
									};

									if (scaledHalf.x < 0.001f || scaledHalf.y < 0.001f || scaledHalf.z < 0.001f)
										continue;

									auto& sub = col->AddBox(scaledHalf, scaledOffset,
										cn.IsWalkable, cn.BlocksMovement);

									if (cn.IsTrigger)
										sub.LayerMask = CollisionLayer::Trigger;
								}

								if (!col->SubColliders.empty())
								{
									auto* rb = entity->AddComponent<RigidbodyComponent>();
									rb->IsStatic   = true;
									rb->UseGravity = false;
								}
							}

							m_Scene->AddEntity(entity);

							VegetationPlacement vp;
							vp.Type = m_VegType;
							vp.Position = hitPos;
							vp.Rotation = rotation;
							vp.Scale = placeScale;
							vp.ModelFile = modelRelPath;
							m_VegetationPlacements.push_back({ vp, entity });

							std::string typeStr;
							if      (m_VegType == VegetationType::Grass)       typeStr = "Grass";
							else if (m_VegType == VegetationType::Bush)        typeStr = "Bush";
							else if (m_VegType == VegetationType::Tree)        typeStr = "Tree";
							else if (m_VegType == VegetationType::Rock)        typeStr = "Rock";
							else                                               typeStr = "Decoration";
							OutputDebugStringA(("[VegEditor] " + typeStr + ": " + modelRelPath +
								" at (" + std::to_string((int)wx) + ", " + std::to_string((int)wz) + ")\n").c_str());
						}
						else
						{
							delete model;
							OutputDebugStringA(("[VegEditor] Model yuklenemedi: " + modelFullPath + "\n").c_str());
						}
						break;
					}
				}
			}
		}
	}

	// --- Catalog scale: basýlý tut › parabolik hýzlanma ---
	if (lDown && m_DecScaleHoldBtn != 0 &&
		m_CatScaleHoldCat >= 0 && m_CatScaleHoldCat < (int)m_ObjectCatalog.size() &&
		m_CatScaleHoldFile >= 0 && m_CatScaleHoldFile < (int)m_ObjectCatalog[m_CatScaleHoldCat].Files.size())
	{
		m_DecScaleHoldTime += deltaTime;
		const float base  = 0.05f;
		const float ivme  = 3.0f;
		float rate = base * (1.0f + m_DecScaleHoldTime * m_DecScaleHoldTime * ivme);
		float delta = rate * deltaTime * (float)m_DecScaleHoldBtn;
		auto& sc = m_ObjectCatalog[m_CatScaleHoldCat].Files[m_CatScaleHoldFile].Scale;
		sc += delta;
		if (sc < 0.001f) sc = 0.001f;
		if (sc > 10.0f)  sc = 10.0f;
	}
	else if (!lDown)
	{
		if (m_DecScaleHoldBtn != 0) SaveObjectScales();
		m_DecScaleHoldBtn  = 0;
		m_CatScaleHoldCat  = -1;
		m_CatScaleHoldFile = -1;
		m_DecScaleHoldTime = 0.0f;
	}

	m_LClickWasDown = lDown;
}

void HomecEngine::DrawVegetationEditorUI()
{
	if (!m_Renderer) return;

	// =========================================================
	// Her zaman görünür: seçili nesne göstergesi + onay diyaloðu
	// (editör H ile kapalý olsa bile)
	// =========================================================

	auto* cam = m_Scene ? m_Scene->GetMainCamera() : nullptr;
	if (cam && m_ViewportW > 0 && m_ViewportH > 0)
	{
		XMMATRIX vpMat = cam->GetView() * cam->GetProjection();

		for (int i = 0; i < (int)m_VegetationPlacements.size(); i++)
		{
			auto& placement = m_VegetationPlacements[i].first;
			XMVECTOR clip = XMVector4Transform(
				XMVectorSet(placement.Position.x, placement.Position.y, placement.Position.z, 1.0f), vpMat);
			float w = XMVectorGetW(clip);
			if (w <= 0.0f) continue;

			float sx = (XMVectorGetX(clip) / w + 1.0f) * 0.5f * (float)m_ViewportW;
			float sy = (1.0f - XMVectorGetY(clip) / w) * 0.5f * (float)m_ViewportH;

			if (sx < 4.0f || sx > m_ViewportW - 4.0f || sy < 4.0f || sy > m_ViewportH - 4.0f) continue;

			bool isSel = (i == m_SelectedVegIndex);

			if (isSel)
			{
				// --- Sarý elips (nesnenin altýnda) ---
				const float ERX = 26.0f, ERY = 10.0f;
				for (float ey = -ERY; ey <= ERY; ey += 1.0f)
				{
					float nrm  = ey / ERY;
					float outerX = sqrtf((std::max)(0.0f, 1.0f - nrm * nrm)) * ERX;
					float nrm2   = (ERY > 3.0f) ? (ey / (ERY - 3.0f)) : 2.0f;
					float innerX = (fabsf(nrm2) <= 1.0f)
						? sqrtf((std::max)(0.0f, 1.0f - nrm2 * nrm2)) * (ERX - 5.0f) : 0.0f;
					float edgeW = outerX - innerX;
					if (edgeW > 0.0f)
					{
						m_Renderer->DrawFilledRectUI(sx - outerX,  sy + ey, edgeW, 1.0f, 1.0f, 0.95f, 0.0f, 0.9f);
						m_Renderer->DrawFilledRectUI(sx + innerX,  sy + ey, edgeW, 1.0f, 1.0f, 0.95f, 0.0f, 0.9f);
					}
				}

				// --- Ýsim + koordinat etiketi (nesnenin üstünde) ---
				std::string raw = placement.ModelFile;
				auto sl  = raw.rfind('/');  if (sl  != std::string::npos) raw = raw.substr(sl  + 1);
				auto dot = raw.rfind('.'); if (dot != std::string::npos) raw = raw.substr(0, dot);
				std::wstring name(raw.begin(), raw.end());
				std::wstring coords =
					L"(" + std::to_wstring((int)placement.Position.x) +
					L", " + std::to_wstring((int)placement.Position.y) +
					L", " + std::to_wstring((int)placement.Position.z) + L")";
				std::wstring label = name + L"  " + coords;

				float labelW = (float)label.size() * 7.4f;
				float lx = sx - labelW * 0.5f;
				float ly = sy - ERY - 22.0f;
				m_Renderer->DrawFilledRectUI(lx - 4.0f, ly - 2.0f, labelW + 8.0f, 18.0f, 0.0f, 0.0f, 0.0f, 0.72f);
				m_UI->DrawTextElement(label, lx, ly, 13.0f, 1.0f, 0.95f, 0.2f);
			}
			else if (!m_GrassPlaceMode)
			{
				// Küçük sarý nokta — seçim modundaki tüm nesneler
				m_Renderer->DrawFilledRectUI(sx - 3.0f, sy - 3.0f, 6.0f, 6.0f, 1.0f, 1.0f, 0.2f, 0.72f);
			}
		}
	}

	// --- Onay diyaloðu (her zaman görünür) ---
	if (m_DeleteConfirmPending)
	{
		const float dw = 420.0f, dh = 110.0f;
		const float dx = (1600.0f - dw) * 0.5f;
		const float dy = (900.0f  - dh) * 0.5f;

		m_Renderer->DrawFilledRectUI(dx, dy, dw, dh, 0.05f, 0.05f, 0.08f, 0.95f);
		m_Renderer->DrawRectUI     (dx, dy, dw, dh, 1.0f,  0.3f,  0.2f,  1.0f);

		m_UI->DrawTextElement(L"Nesne silinecek. Emin misiniz?",
			dx + 20.0f, dy + 18.0f, 18.0f, 1.0f, 0.9f, 0.8f);
		m_UI->DrawTextElement(L"[1]  Evet  -  Sil ve Kaydet",
			dx + 30.0f, dy + 50.0f, 16.0f, 0.3f, 1.0f, 0.5f);
		m_UI->DrawTextElement(L"[2]  Hayir  -  Iptal",
			dx + 30.0f, dy + 74.0f, 16.0f, 1.0f, 0.5f, 0.5f);
	}

	// --- Seçili nesne: orta-üst HUD (seçim modunda) ---
	if (!m_GrassPlaceMode && m_SelectedVegIndex >= 0 && m_SelectedVegIndex < (int)m_VegetationPlacements.size())
	{
		auto& selVP = m_VegetationPlacements[m_SelectedVegIndex].first;
		std::string sn = selVP.ModelFile;
		auto sl2 = sn.rfind('/');  if (sl2 != std::string::npos) sn = sn.substr(sl2 + 1);
		auto sdot = sn.rfind('.'); if (sdot != std::string::npos) sn = sn.substr(0, sdot);
		std::wstring selName(sn.begin(), sn.end());
		std::wstring selPos =
			L"(" + std::to_wstring((int)selVP.Position.x) +
			L", " + std::to_wstring((int)selVP.Position.y) +
			L", " + std::to_wstring((int)selVP.Position.z) + L")";
		const float hudW = 400.0f, hudH = 32.0f;
		const float hudX = (1600.0f - hudW) * 0.5f, hudY = 8.0f;
		m_Renderer->DrawFilledRectUI(hudX, hudY, hudW, hudH, 0.04f, 0.05f, 0.08f, 0.92f);
		m_Renderer->DrawRectUI      (hudX, hudY, hudW, hudH, 0.35f, 0.28f, 0.08f, 0.70f);
		m_Renderer->DrawFilledRectUI(hudX, hudY, hudW, 1.5f,  1.0f,  0.82f, 0.2f,  0.90f);
		std::wstring selLine = L"\x25CF  " + selName + L"   " + selPos + L"   [Del]=Sil";
		m_UI->DrawTextElement(selLine, hudX + 12.0f, hudY + 9.0f, 12.5f, 1.0f, 0.88f, 0.25f);
	}

	// --- Koyma modu: crosshair + ön izleme HUD ---
	if (m_GrassPlaceMode && m_PreviewHitValid && cam && m_ViewportW > 0)
	{
		XMMATRIX vpPrev = cam->GetView() * cam->GetProjection();
		XMVECTOR clipP = XMVector4Transform(
			XMVectorSet(m_PreviewHitPos.x, m_PreviewHitPos.y, m_PreviewHitPos.z, 1.0f), vpPrev);
		float wP = XMVectorGetW(clipP);
		if (wP > 0.0f)
		{
			float csx = (XMVectorGetX(clipP) / wP + 1.0f) * 0.5f * (float)m_ViewportW;
			float csy = (1.0f - XMVectorGetY(clipP) / wP) * 0.5f * (float)m_ViewportH;
			if (csx >= 4.0f && csx <= m_ViewportW - 4.0f && csy >= 4.0f && csy <= m_ViewportH - 4.0f)
			{
				const float R = 20.0f, GL = 9.0f;
				m_Renderer->DrawFilledRectUI(csx - R,     csy - 0.75f, R - GL, 1.5f, 0.15f, 0.95f, 0.8f, 0.9f);
				m_Renderer->DrawFilledRectUI(csx + GL,    csy - 0.75f, R - GL, 1.5f, 0.15f, 0.95f, 0.8f, 0.9f);
				m_Renderer->DrawFilledRectUI(csx - 0.75f, csy - R,     1.5f, R - GL, 0.15f, 0.95f, 0.8f, 0.9f);
				m_Renderer->DrawFilledRectUI(csx - 0.75f, csy + GL,    1.5f, R - GL, 0.15f, 0.95f, 0.8f, 0.9f);
				m_Renderer->DrawFilledRectUI(csx - 2.0f,  csy - 2.0f,  4.0f, 4.0f,   0.15f, 0.95f, 0.8f, 1.0f);
			}
		}
		std::string pvName = "?";
		float pvScale = 0.02f;
		if (m_ActiveCatalogIdx >= 0 && m_ActiveCatalogIdx < (int)m_ObjectCatalog.size() &&
			m_ActiveFileIdx >= 0 && m_ActiveFileIdx < (int)m_ObjectCatalog[m_ActiveCatalogIdx].Files.size())
		{
			auto& catFile = m_ObjectCatalog[m_ActiveCatalogIdx].Files[m_ActiveFileIdx];
			pvName = catFile.Stem;
			pvScale = catFile.Scale;
		}
		std::wstring pvNameW(pvName.begin(), pvName.end());
		std::wstring pvScStr = std::to_wstring(pvScale).substr(0, 5);
		std::wstring pvPos =
			L"(" + std::to_wstring((int)m_PreviewHitPos.x) +
			L", " + std::to_wstring((int)m_PreviewHitPos.z) + L")";
		const float phW = 520.0f, phH = 34.0f;
		const float phX = (1600.0f - phW) * 0.5f, phY = 8.0f;
		m_Renderer->DrawFilledRectUI(phX, phY, phW, phH, 0.03f, 0.07f, 0.08f, 0.93f);
		m_Renderer->DrawRectUI      (phX, phY, phW, phH, 0.10f, 0.55f, 0.50f, 0.70f);
		m_Renderer->DrawFilledRectUI(phX, phY, phW, 1.5f, 0.15f, 0.95f, 0.80f, 0.85f);
		std::wstring pvRotStr = std::to_wstring((int)m_PlaceRotation) + L"\x00B0";
		std::wstring pvInfo = L"\x25A3  " + pvNameW + L"   olcek:" + pvScStr + L"   yon:" + pvRotStr + L"   " + pvPos + L"   [Sol tik=koy | Q/E=dondur]";
		m_UI->DrawTextElement(pvInfo, phX + 10.0f, phY + 10.0f, 12.0f, 0.2f, 1.0f, 0.88f);
	}

	// =========================================================
	// Editör paneli — sadece H ile açýkken
	// =========================================================
	if (!m_EditorOpen) return;
	if (m_EditorTab != 0) return; // Decal tab is drawn separately

	// Compute dynamic content height for catalog
	float contentH = 65.0f; // start offset
	for (auto& cat : m_ObjectCatalog)
	{
		contentH += 35.0f;
		if (cat.Expanded) contentH += (float)cat.Files.size() * 23.0f;
	}
	contentH += 10.0f + 35.0f + 35.0f + 30.0f; // save + colliders + hints
	float panelH = contentH + 10.0f;
	if (panelH > (float)m_ViewportH - 20.0f) panelH = (float)m_ViewportH - 20.0f;

	// Count per type
	int totalPlaced = (int)m_VegetationPlacements.size();

	const float PX = 1370.0f, PY = 10.0f, PW = 225.0f;
	m_Renderer->DrawFilledRectUI(PX, PY, PW, panelH, 0.05f, 0.06f, 0.09f, 0.93f);
	m_Renderer->DrawRectUI      (PX, PY, PW, panelH, 0.14f, 0.17f, 0.26f, 0.75f);
	m_Renderer->DrawFilledRectUI(PX, PY, 3.0f, panelH, 0.28f, 0.82f, 0.75f, 1.0f);
	m_Renderer->DrawFilledRectUI(PX + 3.0f, PY, PW - 3.0f, 36.0f, 0.07f, 0.09f, 0.14f, 0.98f);
	m_Renderer->DrawFilledRectUI(PX + 3.0f, PY + 35.0f, PW - 3.0f, 1.0f, 0.2f, 0.25f, 0.38f, 0.9f);

	// Tab buttons
	{
		float tabW = (PW - 3.0f) / 2.0f;
		float t0X = PX + 3.0f;
		float t1X = t0X + tabW;
		if (m_EditorTab == 0)
			m_Renderer->DrawFilledRectUI(t0X, PY + 2.0f, tabW, 32.0f, 0.18f, 0.22f, 0.32f, 1.0f);
		else
			m_Renderer->DrawFilledRectUI(t0X, PY + 2.0f, tabW, 32.0f, 0.07f, 0.09f, 0.14f, 0.6f);
		m_UI->DrawTextElement(L"OBJECTS", t0X + 14.0f, PY + 11.0f, 11.5f, 0.5f, 0.88f, m_EditorTab == 0 ? 1.0f : 0.5f);
		if (m_EditorTab == 1)
			m_Renderer->DrawFilledRectUI(t1X, PY + 2.0f, tabW, 32.0f, 0.18f, 0.22f, 0.32f, 1.0f);
		else
			m_Renderer->DrawFilledRectUI(t1X, PY + 2.0f, tabW, 32.0f, 0.07f, 0.09f, 0.14f, 0.6f);
		m_UI->DrawTextElement(L"DECALS", t1X + 14.0f, PY + 11.0f, 11.5f, 0.5f, 0.88f, m_EditorTab == 1 ? 1.0f : 0.5f);

		float activeX = (m_EditorTab == 0) ? t0X : t1X;
		m_Renderer->DrawFilledRectUI(activeX, PY + 32.0f, tabW, 2.0f, 0.28f, 0.82f, 0.75f, 1.0f);
	}
	m_UI->DrawTextElement(L"[TAB]", PX + PW - 42.0f, PY + 38.0f, 9.0f, 0.4f, 0.5f, 0.35f);

	// Mode badge
	{
		float pillX = PX + PW - 68.0f;
		if (m_GrassPlaceMode)
		{
			m_Renderer->DrawFilledRectUI(pillX, PY + 9.0f, 62.0f, 17.0f, 0.1f, 0.42f, 0.18f, 0.95f);
			m_Renderer->DrawRectUI      (pillX, PY + 9.0f, 62.0f, 17.0f, 0.2f, 0.75f, 0.35f, 0.7f);
			m_UI->DrawTextElement(L"\x25CF KOYMA", pillX + 5.0f, PY + 12.0f, 11.0f, 0.3f, 1.0f, 0.5f);
		}
		else
		{
			m_Renderer->DrawFilledRectUI(pillX, PY + 9.0f, 62.0f, 17.0f, 0.42f, 0.28f, 0.04f, 0.95f);
			m_Renderer->DrawRectUI      (pillX, PY + 9.0f, 62.0f, 17.0f, 0.85f, 0.65f, 0.15f, 0.6f);
			m_UI->DrawTextElement(L"\x25C6 SECIM", pillX + 5.0f, PY + 12.0f, 11.0f, 1.0f, 0.85f, 0.2f);
		}
	}

	// Placement count
	{
		float statY = PY + 38.0f;
		m_Renderer->DrawFilledRectUI(PX + 3.0f, statY, PW - 3.0f, 13.0f, 0.06f, 0.07f, 0.11f, 0.9f);
		std::wstring statStr = L"Toplam: " + std::to_wstring(totalPlaced) +
			L"   Kat: " + std::to_wstring(m_ObjectCatalog.size());
		m_UI->DrawTextElement(statStr, PX + 10.0f, statY + 1.5f, 10.5f, 0.45f, 0.55f, 0.65f);
	}

	const float BX = PX + 5.0f, BW = PW - 10.0f;
	const float panelTop = 65.0f;
	const float panelBot = PY + panelH - 35.0f;
	float curY = panelTop - m_CatalogScrollY;

	// Category colors (cycle through a palette)
	static const float catColors[][3] = {
		{0.22f, 0.88f, 0.35f}, {0.32f, 0.72f, 0.22f}, {0.18f, 0.62f, 0.28f},
		{0.72f, 0.62f, 0.42f}, {0.75f, 0.42f, 0.92f}, {0.42f, 0.62f, 0.88f},
		{0.88f, 0.55f, 0.22f}
	};
	int colorCount = sizeof(catColors) / sizeof(catColors[0]);

	for (int ci = 0; ci < (int)m_ObjectCatalog.size(); ci++)
	{
		auto& cat = m_ObjectCatalog[ci];
		float cr = catColors[ci % colorCount][0];
		float cg = catColors[ci % colorCount][1];
		float cb = catColors[ci % colorCount][2];
		bool isActiveCat = (m_GrassPlaceMode && m_ActiveCatalogIdx == ci);

		// Draw category header (only if visible)
		if (curY + 28.0f >= panelTop && curY < panelBot)
		{
			if (cat.Expanded)
			{
				m_Renderer->DrawFilledRectUI(BX, curY, BW, 28.0f, cr*0.28f, cg*0.28f, cb*0.28f, 0.97f);
				m_Renderer->DrawFilledRectUI(BX, curY, 3.0f, 28.0f, cr, cg, cb, 1.0f);
				m_Renderer->DrawRectUI      (BX, curY, BW, 28.0f, cr*0.6f, cg*0.6f, cb*0.6f, 0.5f);
				std::wstring catName(cat.Name.begin(), cat.Name.end());
				std::wstring lbl = L"\x25BC  " + catName;
				float lr = cr + (1.0f - cr)*0.45f, lg = cg + (1.0f - cg)*0.45f, lb = cb + (1.0f - cb)*0.45f;
				m_UI->DrawTextElement(lbl, BX + 12.0f, curY + 6.0f, 13.5f, lr, lg, lb);
			}
			else
			{
				m_Renderer->DrawFilledRectUI(BX, curY, BW, 28.0f, 0.08f, 0.09f, 0.13f, 0.88f);
				m_Renderer->DrawRectUI      (BX, curY, BW, 28.0f, 0.13f, 0.15f, 0.22f, 0.5f);
				std::wstring catName(cat.Name.begin(), cat.Name.end());
				std::wstring lbl = L"\x25B6  " + catName;
				m_UI->DrawTextElement(lbl, BX + 12.0f, curY + 6.0f, 13.5f, 0.5f, 0.52f, 0.58f);
			}

			// File count badge
			int fileCnt = (int)cat.Files.size();
			std::wstring cntStr = std::to_wstring(fileCnt);
			float bw2 = (float)cntStr.size() * 7.5f + 10.0f;
			float bx2 = BX + BW - bw2 - 4.0f;
			float br2 = cat.Expanded ? cr*0.45f : 0.14f;
			float bg2 = cat.Expanded ? cg*0.45f : 0.15f;
			float bb2 = cat.Expanded ? cb*0.45f : 0.2f;
			m_Renderer->DrawFilledRectUI(bx2, curY + 7.0f, bw2, 14.0f, br2, bg2, bb2, 0.95f);
			m_UI->DrawTextElement(cntStr, bx2 + 5.0f, curY + 9.0f, 10.5f,
				cat.Expanded ? 1.0f : 0.5f, cat.Expanded ? 1.0f : 0.52f, cat.Expanded ? 1.0f : 0.58f);
		}
		curY += 35.0f;

		// Draw file rows if expanded
		if (cat.Expanded)
		{
			for (int fi = 0; fi < (int)cat.Files.size(); fi++)
			{
				if (curY + 21.0f >= panelTop && curY < panelBot)
				{
					auto& file = cat.Files[fi];
					bool isSel = (isActiveCat && m_ActiveFileIdx == fi);
					float sbX = BX + 10.0f, sbW = BW - 10.0f;

					if (isSel)
					{
						m_Renderer->DrawFilledRectUI(sbX, curY, sbW, 21.0f, cr*0.22f, cg*0.22f, cb*0.22f, 0.92f);
						m_Renderer->DrawFilledRectUI(sbX, curY, 2.0f, 21.0f, cr, cg, cb, 1.0f);
					}
					else
					{
						m_Renderer->DrawFilledRectUI(sbX, curY, sbW, 21.0f, 0.065f, 0.065f, 0.10f, 0.75f);
					}

					std::wstring fname(file.Stem.begin(), file.Stem.end());
					std::wstring flabel = isSel ? (L"\x25B8  " + fname) : fname;
					m_UI->DrawTextElement(flabel, sbX + 8.0f, curY + 4.0f, 11.0f,
						isSel ? 0.95f : 0.42f, isSel ? 0.72f : 0.43f, isSel ? 1.0f : 0.5f);

					// Scale: [-] value [+]
					float sc = file.Scale;
					m_Renderer->DrawFilledRectUI(1480.0f, curY + 2.0f, 15.0f, 17.0f, 0.32f, 0.06f, 0.06f, 0.95f);
					m_UI->DrawTextElement(L"-", 1484.0f, curY + 4.0f, 13.0f, 1.0f, 0.4f, 0.4f);
					std::wstring scStr = std::to_wstring(sc).substr(0, 5);
					m_UI->DrawTextElement(scStr, 1498.0f, curY + 4.0f, 10.0f, 0.88f, 0.88f, 0.42f);
					m_Renderer->DrawFilledRectUI(1555.0f, curY + 2.0f, 15.0f, 17.0f, 0.06f, 0.32f, 0.06f, 0.95f);
					m_UI->DrawTextElement(L"+", 1558.0f, curY + 4.0f, 13.0f, 0.4f, 1.0f, 0.4f);
				}
				curY += 23.0f;
			}
		}
	}

	// Separator
	curY += 8.0f;
	if (curY >= panelTop && curY < panelBot)
		m_Renderer->DrawFilledRectUI(BX, curY, BW, 1.0f, 0.18f, 0.22f, 0.32f, 0.8f);
	curY += 6.0f;

	// Save button
	if (curY + 28.0f >= panelTop && curY < panelBot)
	{
		m_Renderer->DrawFilledRectUI(BX, curY, BW, 28.0f, 0.08f, 0.35f, 0.14f, 0.97f);
		m_Renderer->DrawRectUI      (BX, curY, BW, 28.0f, 0.22f, 0.75f, 0.32f, 0.65f);
		m_UI->DrawTextElement(L"\x2714  Kaydet", BX + 18.0f, curY + 6.5f, 14.5f, 0.35f, 1.0f, 0.48f);
	}
	curY += 35.0f;

	// Debug Colliders toggle
	if (curY + 28.0f >= panelTop && curY < panelBot)
	{
		bool dbgOn = m_Scene && m_Scene->GetDebugColliders();
		if (dbgOn)
		{
			m_Renderer->DrawFilledRectUI(BX, curY, BW, 28.0f, 0.10f, 0.20f, 0.35f, 0.97f);
			m_Renderer->DrawRectUI      (BX, curY, BW, 28.0f, 0.25f, 0.55f, 0.95f, 0.65f);
			m_Renderer->DrawFilledRectUI(BX, curY, 3.0f, 28.0f, 0.3f, 0.85f, 1.0f, 1.0f);
			m_UI->DrawTextElement(L"\x25CF  Colliders  ON", BX + 12.0f, curY + 6.5f, 14.0f, 0.4f, 0.9f, 1.0f);
		}
		else
		{
			m_Renderer->DrawFilledRectUI(BX, curY, BW, 28.0f, 0.08f, 0.09f, 0.13f, 0.88f);
			m_Renderer->DrawRectUI      (BX, curY, BW, 28.0f, 0.13f, 0.15f, 0.22f, 0.5f);
			m_UI->DrawTextElement(L"\x25CB  Colliders  OFF", BX + 12.0f, curY + 6.5f, 14.0f, 0.5f, 0.52f, 0.58f);
		}
	}
	curY += 35.0f;

	// Selected file scale hint
	if (m_GrassPlaceMode && m_ActiveCatalogIdx >= 0 && m_ActiveCatalogIdx < (int)m_ObjectCatalog.size() &&
		m_ActiveFileIdx >= 0 && m_ActiveFileIdx < (int)m_ObjectCatalog[m_ActiveCatalogIdx].Files.size())
	{
		if (curY + 17.0f >= panelTop && curY < panelBot)
		{
			float sc = m_ObjectCatalog[m_ActiveCatalogIdx].Files[m_ActiveFileIdx].Scale;
			m_Renderer->DrawFilledRectUI(BX, curY, BW, 17.0f, 0.06f, 0.07f, 0.11f, 0.8f);
			std::wstring scaleText = L"Olcek: " + std::to_wstring(sc).substr(0, 5) + L"   [Scroll]";
			m_UI->DrawTextElement(scaleText, BX + 6.0f, curY + 2.0f, 11.0f, 0.55f, 0.68f, 0.88f);
		}
		curY += 20.0f;
	}

	// Bottom hint
	if (curY + 28.0f >= panelTop && curY < panelBot)
	{
		m_Renderer->DrawFilledRectUI(BX, curY, BW, 1.0f, 0.18f, 0.22f, 0.32f, 0.8f);
		curY += 5.0f;
		m_Renderer->DrawFilledRectUI(BX, curY, BW, 22.0f, 0.065f, 0.065f, 0.10f, 0.75f);
		if (m_GrassPlaceMode)
			m_UI->DrawTextElement(L"Scroll=olcek | Q/E=dondur | Sol tik=koy", BX + 6.0f, curY + 4.5f, 10.5f, 0.38f, 0.48f, 0.58f);
		else
			m_UI->DrawTextElement(L"Sol tik=sec  |  Klasor sec=koy", BX + 6.0f, curY + 4.5f, 10.5f, 0.38f, 0.48f, 0.58f);
	}
}

void HomecEngine::SaveVegetation()
{
	if (!m_MapManager || !m_Scene) return;

	std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty()) return;

	nlohmann::json root;
	nlohmann::json arr = nlohmann::json::array();
	for (const auto& [vp, ent] : m_VegetationPlacements)
	{
		nlohmann::json obj;
		if      (vp.Type == VegetationType::Grass)       obj["type"] = "grass";
		else if (vp.Type == VegetationType::Bush)        obj["type"] = "bush";
		else if (vp.Type == VegetationType::Tree)        obj["type"] = "tree";
		else if (vp.Type == VegetationType::Rock)        obj["type"] = "rock";
		else                                             obj["type"] = "decoration";
		obj["model"] = vp.ModelFile;
		obj["position"] = { vp.Position.x, vp.Position.y, vp.Position.z };
		obj["rotation"] = vp.Rotation;
		obj["scale"] = vp.Scale;
		arr.push_back(obj);
	}
	root["placements"] = arr;

	std::string filePath = mapDir + "/vegetation.json";
	std::ofstream ofs(filePath);
	if (ofs.is_open())
	{
		ofs << root.dump(2);
		ofs.close();
	}

	int total = (int)m_VegetationPlacements.size();
	if (m_Console)
		m_Console->SetResult(L"Kaydedildi: " + std::to_wstring(total) + L" obje");

	OutputDebugStringA(("[VegEditor] Kaydedildi: " + std::to_string(total) + " obje\n").c_str());
}

// ==================== Ground Decal Editor ====================

void HomecEngine::UpdateDecalEditor(float deltaTime)
{
	if (!m_OfflineMode || !m_Scene || !m_DecalSystem) return;

	bool consoleOpen = m_Console && m_Console->IsOpen();

	bool key1Down = Input::IsKeyDown('1');
	bool key1Just = key1Down && !m_DecalKey1WasDown;
	bool key2Down = Input::IsKeyDown('2');
	bool key2Just = key2Down && !m_DecalKey2WasDown;
	bool delDown  = Input::IsKeyDown(VK_DELETE);
	bool lDown    = Input::IsKeyDown(VK_LBUTTON);
	bool lJust    = lDown && !m_DecalLClickWasDown;

	// --- Delete confirmation (editor kapali olsa bile aktif) ---
	if (m_DecalDeleteConfirm && !consoleOpen)
	{
		if (key2Just)
			m_DecalDeleteConfirm = false;
		else if (key1Just)
		{
			if (m_SelectedDecalIdx >= 0 && m_SelectedDecalIdx < m_DecalSystem->GetDecalCount())
			{
				m_DecalSystem->RemoveDecal(m_SelectedDecalIdx);
				m_SelectedDecalIdx = -1;
				SaveDecals();
			}
			m_DecalDeleteConfirm = false;
		}
		m_DecalLClickWasDown = lDown;
		m_DecalDelKeyWasDown = delDown;
		m_DecalKey1WasDown = key1Down;
		m_DecalKey2WasDown = key2Down;
		return;
	}

	// --- Delete key (editor kapali olsa bile aktif) ---
	if (delDown && !m_DecalDelKeyWasDown && m_SelectedDecalIdx >= 0 && !consoleOpen)
	{
		m_DecalDeleteConfirm = true;
		m_DecalLClickWasDown = lDown;
		m_DecalDelKeyWasDown = delDown;
		m_DecalKey1WasDown = key1Down;
		m_DecalKey2WasDown = key2Down;
		return;
	}

	// --- Selection click (editor kapali olsa bile aktif) ---
	if (lJust && !consoleOpen && !m_DecalPlaceMode && m_ViewportW > 0 && m_Scene->GetMainCamera())
	{
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;
		if (mx < 1370)
		{
			auto* cam = m_Scene->GetMainCamera();
			XMMATRIX vp = cam->GetView() * cam->GetProjection();
			float closestDist = 28.0f;
			int closestIdx = -1;
			for (int i = 0; i < m_DecalSystem->GetDecalCount(); i++)
			{
				auto& d = m_DecalSystem->GetDecal(i);
				XMVECTOR clip = XMVector4Transform(
					XMVectorSet(d.position.x, d.position.y, d.position.z, 1.0f), vp);
				float w = XMVectorGetW(clip);
				if (w <= 0.0f) continue;
				float sx = (XMVectorGetX(clip) / w + 1.0f) * 0.5f * (float)m_ViewportW;
				float sy = (1.0f - XMVectorGetY(clip) / w) * 0.5f * (float)m_ViewportH;
				float dx = sx - (float)mx;
				float dy = sy - (float)my;
				float dist = sqrtf(dx * dx + dy * dy);
				if (dist < closestDist) { closestDist = dist; closestIdx = i; }
			}
			m_SelectedDecalIdx = closestIdx;
		}
	}

	if (!m_EditorOpen || m_EditorTab != 1)
	{
		m_DecalLClickWasDown = lDown;
		m_DecalDelKeyWasDown = delDown;
		m_DecalKey1WasDown = key1Down;
		m_DecalKey2WasDown = key2Down;
		return;
	}

	bool rDown = Input::IsKeyDown(VK_RBUTTON);

	// --- Scroll: decal size ---
	if (m_DecalPlaceMode && Input::ScrollDelta != 0)
	{
		m_DecalSize += (Input::ScrollDelta / 120.0f) * 0.5f;
		if (m_DecalSize < 0.5f)  m_DecalSize = 0.5f;
		if (m_DecalSize > 50.0f) m_DecalSize = 50.0f;
		Input::ScrollDelta = 0;
	}

	// --- R key: rotate ---
	if (m_DecalPlaceMode && Input::IsKeyDown('R') && !consoleOpen)
	{
		m_DecalRotation += deltaTime * 2.0f;
		if (m_DecalRotation > 6.2832f) m_DecalRotation -= 6.2832f;
	}

	// --- Preview raycast ---
	m_DecalPreviewHitValid = false;
	if (m_DecalPlaceMode && !consoleOpen && m_ViewportW > 0 && m_Scene->GetMainCamera())
	{
		int pmx = Input::MouseScreenX;
		int pmy = Input::MouseScreenY;
		if (pmx < 1370)
		{
			auto* cam = m_Scene->GetMainCamera();
			XMMATRIX invVP = XMMatrixInverse(nullptr, cam->GetView() * cam->GetProjection());
			float ndcX =  (2.0f * pmx / (float)m_ViewportW) - 1.0f;
			float ndcY = -(2.0f * pmy / (float)m_ViewportH) + 1.0f;
			XMVECTOR rayNear = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invVP);
			XMVECTOR rayFar  = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invVP);
			XMVECTOR rayDir  = XMVector3Normalize(rayFar - rayNear);
			XMFLOAT3 ro, rd;
			XMStoreFloat3(&ro, rayNear);
			XMStoreFloat3(&rd, rayDir);
			Entity* terrainEnt = m_Scene->FindEntityByName("Terrain");
			auto* terrainRC = terrainEnt ? terrainEnt->GetComponent<RenderComponent>() : nullptr;
			auto* terrain   = terrainRC ? terrainRC->GetTerrain() : nullptr;
			if (terrain)
			{
				auto* terrainT = terrainEnt->GetComponent<TransformComponent>();
				float offX = terrainT ? terrainT->Position.x : 0.0f;
				float offY = terrainT ? terrainT->Position.y : 0.0f;
				float offZ = terrainT ? terrainT->Position.z : 0.0f;
				const int steps = 128;
				const float maxDist = 400.0f;
				const float step = maxDist / steps;
				for (int i = 0; i < steps; i++)
				{
					float t  = step * i;
					float wx = ro.x + rd.x * t;
					float wy = ro.y + rd.y * t;
					float wz = ro.z + rd.z * t;
					float ty = terrain->GetHeightAtWorld(wx - offX, wz - offZ) + offY;
					if (wy <= ty)
					{
						m_DecalPreviewHitValid = true;
						m_DecalPreviewHitPos   = { wx, ty, wz };
						break;
					}
				}
			}
		}
	}

	// --- Ctrl+Z: undo last splat-paint stroke ---
	{
		bool ctrlDown  = Input::IsKeyDown(VK_CONTROL);
		bool zDown     = Input::IsKeyDown('Z');
		bool ctrlZ     = ctrlDown && zDown;
		bool ctrlZJust = ctrlZ && !m_DecalCtrlZWasDown;
		m_DecalCtrlZWasDown = ctrlZ;
		if (ctrlZJust && !consoleOpen && !m_SplatUndoStack.empty())
		{
			Entity* uTerEnt = m_Scene->FindEntityByName("Terrain");
			auto* uTerRC   = uTerEnt ? uTerEnt->GetComponent<RenderComponent>() : nullptr;
			auto* uTerObj  = uTerRC  ? uTerRC->GetTerrain() : nullptr;
			if (uTerObj && m_Renderer)
			{
				SplatUndoEntry entry = std::move(m_SplatUndoStack.back());
				m_SplatUndoStack.pop_back();
				int W = uTerObj->GetWidth();
				int H = uTerObj->GetHeight();
				if ((int)entry.data.size() == W * H * 4)
				{
					uTerObj->LoadSplat(W, H, entry.data.data(), m_Renderer->GetDevice());
					for (int L = 0; L < Homec::Renderer::Terrain::kSplatLayers; ++L)
					{
						uTerObj->SetLayerTextureName(L, entry.names[L]);
						ID3D11ShaderResourceView* srv = nullptr;
						if (!entry.names[L].empty())
						{
							for (int t = 0; t < m_DecalSystem->GetTextureCount(); ++t)
							{
								if (m_DecalSystem->GetTexture(t).name == entry.names[L])
								{
									srv = m_DecalSystem->GetTexture(t).srv;
									break;
								}
							}
						}
						uTerObj->SetLayerTexture(L, srv);
					}
					if (m_Console)
						m_Console->SetResult(L"Undo: splat geri alindi");
				}
			}
			// A successful undo also ends any in-progress stroke so the next
			// LMB press starts a fresh snapshot.
			m_DecalPaintStrokeActive = false;
			m_DecalPaintActiveLayer  = -1;
		}
	}

	// --- Spray paint: held LMB sprays selected pattern into splat layer ---
	// Per kullanici istemi: H Decal sekmesi seçili patterni splat-map yontemiyle
	// terrain'e spray'liyor (her view-mode'da çalýþýr, top-down zorunlu deðil).

	bool lmbHeld = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
	if (!lmbHeld)
	{
		// Stroke ended (LMB released or never held this frame).
		m_DecalPaintStrokeActive = false;
		m_DecalPaintActiveLayer  = -1;
	}

	if (m_DecalPlaceMode && m_SelectedDecalTexIdx >= 0
		&& m_DecalPreviewHitValid && !consoleOpen
		&& Input::MouseScreenX < 1370
		&& lmbHeld)
	{
		Entity* terEnt = m_Scene->FindEntityByName("Terrain");
		auto* terRC  = terEnt ? terEnt->GetComponent<RenderComponent>() : nullptr;
		auto* terObj = terRC ? terRC->GetTerrain() : nullptr;
		if (terObj && m_Renderer)
		{
			auto* terT = terEnt->GetComponent<TransformComponent>();
			float oX = terT ? terT->Position.x : 0.0f;
			float oZ = terT ? terT->Position.z : 0.0f;
			float ws = terObj->GetWorldScale();
			if (ws < 0.0001f) ws = 1.0f;
			int W = terObj->GetWidth();
			int H = terObj->GetHeight();
			int px = (int)std::round((m_DecalPreviewHitPos.x - oX) / ws + (W - 1) * 0.5f);
			int py = (int)std::round((m_DecalPreviewHitPos.z - oZ) / ws + (H - 1) * 0.5f);

			terObj->EnsureSplat(m_Renderer->GetDevice());

			// --- Stroke start: snapshot for undo + resolve splat layer once. ---
			if (!m_DecalPaintStrokeActive)
			{
				// Snapshot current splat + layer-name bindings so Ctrl+Z can
				// restore exactly this state.
				SplatUndoEntry snap;
				snap.data = terObj->GetSplatData();
				for (int L = 0; L < Homec::Renderer::Terrain::kSplatLayers; ++L)
					snap.names[L] = terObj->GetLayerTextureName(L);
				if (!snap.data.empty())
				{
					m_SplatUndoStack.push_back(std::move(snap));
					if (m_SplatUndoStack.size() > kSplatUndoMax)
						m_SplatUndoStack.erase(m_SplatUndoStack.begin());
				}

				// Resolve which splat channel this texture should paint into.
				// We never re-use a layer that already has a different texture
				// painted on it -- that was the bug where switching pattern
				// re-coloured the previously-painted area.
				const std::string& wantName =
					m_DecalSystem->GetTexture(m_SelectedDecalTexIdx).name;
				const int kN = Homec::Renderer::Terrain::kSplatLayers;
				int chosen = -1;
				// 1) Already bound to this texture name.
				for (int L = 0; L < kN; ++L)
					if (terObj->GetLayerTextureName(L) == wantName) { chosen = L; break; }
				// 2) Empty (unnamed) slot.
				if (chosen < 0)
					for (int L = 0; L < kN; ++L)
						if (terObj->GetLayerTextureName(L).empty()) { chosen = L; break; }
				// 3) Slot with no painted weight (safe to repurpose).
				if (chosen < 0)
				{
					const auto& sd = terObj->GetSplatData();
					if (!sd.empty())
					{
						size_t pixels = (size_t)W * H;
						for (int L = 0; L < kN && chosen < 0; ++L)
						{
							bool any = false;
							for (size_t i = 0; i < pixels; ++i)
								if (sd[i * 4 + L] != 0) { any = true; break; }
							if (!any) chosen = L;
						}
					}
				}
				// 4) Hard fallback: warn the user we are out of layers.
				if (chosen < 0)
				{
					chosen = 0;
					if (m_Console)
						m_Console->SetResult(L"Tum splat katmanlari dolu - layer 0 yeniden kullanildi");
				}

				m_DecalPaintActiveLayer = chosen;
				// Per-stroke seed: stays stable while LMB is held so the spray
				// pattern doesn't "march" frame-to-frame (karincalanma fix).
				++m_DecalSpraySeed;
				m_DecalPaintStrokeActive = true;
			}

			int layer  = m_DecalPaintActiveLayer;
			// Boyutu world-unit'tan splat-pixel'e çevir (yoksa 4-piksel görünmez fýrça olur)
			int radius = (int)((std::max)(1.0f, m_DecalSize / ws));
			// Bind the user's selected ground pattern SRV to this splat layer so
			// the painted area immediately shows the actual pattern, not a flat
			// weight-tinted color band.
			terObj->SetLayerTexture(layer, m_DecalSystem->GetTexture(m_SelectedDecalTexIdx).srv);
			// Remember which texture is bound to this layer so SaveDecals can
			// persist it and the next map load can re-bind the same pattern.
			terObj->SetLayerTextureName(layer, m_DecalSystem->GetTexture(m_SelectedDecalTexIdx).name);
			terObj->PaintSplat(px, py, radius, layer,
				(Homec::Renderer::Terrain::BrushShape)m_DecalBrushShape,
				m_DecalBrushStrength, m_DecalBrushSpray, m_DecalSpraySeed);
			terObj->UploadSplatDirty(m_Renderer->GetContext());
		}
	}

	// --- Left click ---
	if (lJust && !consoleOpen)
	{
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;

		if (mx >= 1370 && mx <= 1595 && my >= 46)
		{
			int texCount = m_DecalSystem->GetTextureCount();
			float cy = 65.0f;
			float texListEndY = cy + texCount * 25.0f;
			float shapeRowY = texListEndY + 18.0f;       // shape buttons row
			float saveY = shapeRowY + 30.0f + 10.0f;     // KAYDET button moves down

			if (my >= (int)cy && my < (int)texListEndY)
			{
				int idx = (int)((my - (int)cy) / 25);
				if (idx >= 0 && idx < texCount)
				{
					if (m_SelectedDecalTexIdx == idx && m_DecalPlaceMode)
					{
						m_DecalPlaceMode = false;
						m_SelectedDecalTexIdx = -1;
					}
					else
					{
						m_SelectedDecalTexIdx = idx;
						m_DecalPlaceMode = true;
					}
				}
			}
			else if (my >= (int)shapeRowY && my < (int)(shapeRowY + 24))
			{
				// 5 fýrça þekli butonu (Circle/Square/Diamond/Ellipse/Trapezoid)
				const float bx0 = 1375.0f;
				const float btnW = 41.0f;
				const float gap = 2.0f;
				int sb = (int)((mx - bx0) / (btnW + gap));
				if (sb >= 0 && sb <= 4)
					m_DecalBrushShape = sb;
			}
			else if (my >= (int)saveY && my < (int)(saveY + 30))
			{
				SaveDecals();
			}
		}
		else if (m_DecalPlaceMode && mx < 1370)
		{
			// Tek-týklama spray: held-LMB döngüsü ile ayný kod yolu (anlýk tek leke).
			// Buradan AddDecal çaðýrmýyoruz — patternler artýk splat-map'e boyanýyor.
		}
	}

	// Right click: cancel placement
	if (rDown && m_DecalPlaceMode)
	{
		m_DecalPlaceMode = false;
		m_SelectedDecalTexIdx = -1;
	}

	m_DecalLClickWasDown = lDown;
	m_DecalDelKeyWasDown = delDown;
	m_DecalKey1WasDown = key1Down;
	m_DecalKey2WasDown = key2Down;
}

void HomecEngine::DrawDecalEditorUI()
{
	if (!m_DecalSystem || !m_Renderer) return;

	// --- Selected decal highlight (editor kapali olsa bile gorunur) ---
	int decalCount = m_DecalSystem->GetDecalCount();
	if (m_SelectedDecalIdx >= 0 && m_SelectedDecalIdx < decalCount && m_Scene && m_Scene->GetMainCamera())
	{
		auto& d = m_DecalSystem->GetDecal(m_SelectedDecalIdx);
		auto* cam = m_Scene->GetMainCamera();
		XMMATRIX vpMat = cam->GetView() * cam->GetProjection();
		XMVECTOR wp = XMVectorSet(d.position.x, d.position.y + 0.2f, d.position.z, 1.0f);
		XMVECTOR clip = XMVector4Transform(wp, vpMat);
		float cw = XMVectorGetW(clip);
		if (cw > 0.01f)
		{
			float ndx = XMVectorGetX(clip) / cw;
			float ndy = XMVectorGetY(clip) / cw;
			float sx = (ndx * 0.5f + 0.5f) * (float)m_ViewportW;
			float sy = (-ndy * 0.5f + 0.5f) * (float)m_ViewportH;
			m_Renderer->DrawRectUI(sx - 18.0f, sy - 18.0f, 36.0f, 36.0f, 1.0f, 1.0f, 0.2f, 0.9f);
			m_Renderer->DrawRectUI(sx - 20.0f, sy - 20.0f, 40.0f, 40.0f, 1.0f, 0.8f, 0.0f, 0.6f);
		}
	}

	// --- Delete confirmation dialog (editor kapali olsa bile gorunur) ---
	if (m_DecalDeleteConfirm)
	{
		float dW = 300.0f, dH = 80.0f;
		float dX = ((float)m_ViewportW - dW) * 0.5f;
		float dY = ((float)m_ViewportH - dH) * 0.5f;
		m_Renderer->DrawFilledRectUI(dX, dY, dW, dH, 0.1f, 0.0f, 0.0f, 0.92f);
		m_Renderer->DrawRectUI      (dX, dY, dW, dH, 1.0f, 0.3f, 0.3f, 1.0f);
		m_UI->DrawTextElement(L"Decali silmek istiyor musun?", dX + 20.0f, dY + 12.0f, 15.0f, 1.0f, 0.8f, 0.8f);
		m_UI->DrawTextElement(L"[1] Evet    [2] Hayir", dX + 60.0f, dY + 45.0f, 14.0f, 1.0f, 1.0f, 0.5f);
	}

	if (!m_EditorOpen || m_EditorTab != 1) return;

	// Preview info bar (top center)
	if (m_DecalPlaceMode && m_DecalPreviewHitValid && m_Scene->GetMainCamera())
	{
		std::wstring pvPos =
			L"(" + std::to_wstring((int)m_DecalPreviewHitPos.x) +
			L", " + std::to_wstring((int)m_DecalPreviewHitPos.z) + L")";
		std::wstring sizeStr = std::to_wstring(m_DecalSize).substr(0, 5);
		int texIdx = m_SelectedDecalTexIdx;
		std::string texName = (texIdx >= 0 && texIdx < m_DecalSystem->GetTextureCount())
			? m_DecalSystem->GetTexture(texIdx).name : "?";
		std::wstring texNameW(texName.begin(), texName.end());
		std::wstring pvInfo = L"\x25A3  " + texNameW + L"   boyut:" + sizeStr + L"   " + pvPos + L"   [Sol tik=koy | Sag tik=iptal]";
		const float phW = 520.0f, phH = 34.0f;
		const float phX = (1600.0f - phW) * 0.5f, phY = 8.0f;
		m_Renderer->DrawFilledRectUI(phX, phY, phW, phH, 0.03f, 0.07f, 0.08f, 0.93f);
		m_Renderer->DrawRectUI      (phX, phY, phW, phH, 0.10f, 0.55f, 0.50f, 0.70f);
		m_Renderer->DrawFilledRectUI(phX, phY, phW, 1.5f, 0.15f, 0.95f, 0.80f, 0.85f);
		m_UI->DrawTextElement(pvInfo, phX + 10.0f, phY + 10.0f, 12.0f, 0.2f, 1.0f, 0.88f);

		// Screen crosshair at terrain hit
		auto* cam = m_Scene->GetMainCamera();
		XMMATRIX vpMat = cam->GetView() * cam->GetProjection();
		XMVECTOR wp = XMVectorSet(m_DecalPreviewHitPos.x, m_DecalPreviewHitPos.y + 0.1f,
			m_DecalPreviewHitPos.z, 1.0f);
		XMVECTOR clip = XMVector4Transform(wp, vpMat);
		float cw = XMVectorGetW(clip);
		if (cw > 0.01f)
		{
			float ndx = XMVectorGetX(clip) / cw;
			float ndy = XMVectorGetY(clip) / cw;
			float sx = (ndx * 0.5f + 0.5f) * (float)m_ViewportW;
			float sy = (-ndy * 0.5f + 0.5f) * (float)m_ViewportH;
			m_Renderer->DrawFilledRectUI(sx - 5.0f, sy - 5.0f, 10.0f, 10.0f, 0.2f, 0.8f, 1.0f, 0.8f);
			m_Renderer->DrawRectUI      (sx - 7.0f, sy - 7.0f, 14.0f, 14.0f, 0.4f, 0.9f, 1.0f, 1.0f);
		}

		// === Brush-area preview outline (world-space polygon at hit point) ===
		{
			const float r = m_DecalSize;
			const float yh = m_DecalPreviewHitPos.y + 0.05f;
			const float cosR = cosf(m_DecalRotation);
			const float sinR = sinf(m_DecalRotation);
			auto rot = [&](float lx, float lz, float& wx, float& wz)
			{
				wx = m_DecalPreviewHitPos.x + (lx * cosR - lz * sinR);
				wz = m_DecalPreviewHitPos.z + (lx * sinR + lz * cosR);
			};

			std::vector<DirectX::XMFLOAT3> poly;
			switch (m_DecalBrushShape)
			{
			case 0: // Circle
			{
				const int N = 36;
				for (int i = 0; i < N; i++)
				{
					float a = (float)i / (float)N * DirectX::XM_2PI;
					float lx = cosf(a) * r;
					float lz = sinf(a) * r;
					float wx, wz; rot(lx, lz, wx, wz);
					poly.push_back({ wx, yh, wz });
				}
				break;
			}
			case 1: // Square
			{
				float c[4][2] = { {-r,-r}, { r,-r}, { r, r}, {-r, r} };
				for (auto& p : c) { float wx, wz; rot(p[0], p[1], wx, wz); poly.push_back({ wx, yh, wz }); }
				break;
			}
			case 2: // Diamond
			{
				float c[4][2] = { { 0,-r}, { r, 0}, { 0, r}, {-r, 0} };
				for (auto& p : c) { float wx, wz; rot(p[0], p[1], wx, wz); poly.push_back({ wx, yh, wz }); }
				break;
			}
			case 3: // Ellipse
			{
				const int N = 36;
				const float rx = r * 1.5f;
				const float rz = r;
				for (int i = 0; i < N; i++)
				{
					float a = (float)i / (float)N * DirectX::XM_2PI;
					float lx = cosf(a) * rx;
					float lz = sinf(a) * rz;
					float wx, wz; rot(lx, lz, wx, wz);
					poly.push_back({ wx, yh, wz });
				}
				break;
			}
			case 4: // Trapezoid
			{
				float c[4][2] = { {-r * 0.6f, -r}, { r * 0.6f, -r}, { r, r}, {-r, r} };
				for (auto& p : c) { float wx, wz; rot(p[0], p[1], wx, wz); poly.push_back({ wx, yh, wz }); }
				break;
			}
			}

			// Project & draw line strip
			XMMATRIX vp2 = cam->GetView() * cam->GetProjection();
			float prevX = 0.0f, prevY = 0.0f; bool prevValid = false; float firstX = 0.0f, firstY = 0.0f; bool firstSet = false;
			for (size_t i = 0; i < poly.size(); i++)
			{
				XMVECTOR v = XMVectorSet(poly[i].x, poly[i].y, poly[i].z, 1.0f);
				XMVECTOR cl = XMVector4Transform(v, vp2);
				float w2 = XMVectorGetW(cl);
				if (w2 < 0.05f) { prevValid = false; continue; }
				float nx = XMVectorGetX(cl) / w2;
				float ny = XMVectorGetY(cl) / w2;
				float ssx = (nx * 0.5f + 0.5f) * (float)m_ViewportW;
				float ssy = (-ny * 0.5f + 0.5f) * (float)m_ViewportH;
				if (!firstSet) { firstX = ssx; firstY = ssy; firstSet = true; }
				if (prevValid)
					m_Renderer->DrawLineUI(prevX, prevY, ssx, ssy, 0.2f, 1.0f, 0.6f, 0.95f, 2.0f);
				prevX = ssx; prevY = ssy; prevValid = true;
			}
			// Close polygon
			if (prevValid && firstSet)
				m_Renderer->DrawLineUI(prevX, prevY, firstX, firstY, 0.2f, 1.0f, 0.6f, 0.95f, 2.0f);
		}
	}

	// === Panel ===
	int texCount   = m_DecalSystem->GetTextureCount();
	float curY = 65.0f;
	float texListH = texCount * 25.0f;
	float panelH = curY + texListH + 18.0f + 30.0f + 10.0f + 30.0f + 10.0f + 24.0f + 10.0f + 24.0f + 30.0f;

	const float PX = 1370.0f, PY = 10.0f, PW = 225.0f;
	const float BX = PX + 5.0f, BW = PW - 10.0f;

	// Background
	m_Renderer->DrawFilledRectUI(PX, PY, PW, panelH, 0.05f, 0.06f, 0.09f, 0.93f);
	m_Renderer->DrawRectUI      (PX, PY, PW, panelH, 0.14f, 0.17f, 0.26f, 0.75f);
	m_Renderer->DrawFilledRectUI(PX, PY, 3.0f, panelH, 0.28f, 0.82f, 0.75f, 1.0f);
	m_Renderer->DrawFilledRectUI(PX + 3.0f, PY, PW - 3.0f, 36.0f, 0.07f, 0.09f, 0.14f, 0.98f);
	m_Renderer->DrawFilledRectUI(PX + 3.0f, PY + 35.0f, PW - 3.0f, 1.0f, 0.2f, 0.25f, 0.38f, 0.9f);

	// Tab buttons (same as vegetation panel)
	{
		float tabW = (PW - 3.0f) / 2.0f;
		float t0X = PX + 3.0f;
		float t1X = t0X + tabW;
		if (m_EditorTab == 0)
			m_Renderer->DrawFilledRectUI(t0X, PY + 2.0f, tabW, 32.0f, 0.18f, 0.22f, 0.32f, 1.0f);
		else
			m_Renderer->DrawFilledRectUI(t0X, PY + 2.0f, tabW, 32.0f, 0.07f, 0.09f, 0.14f, 0.6f);
		m_UI->DrawTextElement(L"VEGETATION", t0X + 8.0f, PY + 11.0f, 11.5f, 0.5f, 0.88f, m_EditorTab == 0 ? 1.0f : 0.5f);
		if (m_EditorTab == 1)
			m_Renderer->DrawFilledRectUI(t1X, PY + 2.0f, tabW, 32.0f, 0.18f, 0.22f, 0.32f, 1.0f);
		else
			m_Renderer->DrawFilledRectUI(t1X, PY + 2.0f, tabW, 32.0f, 0.07f, 0.09f, 0.14f, 0.6f);
		m_UI->DrawTextElement(L"DECALS", t1X + 14.0f, PY + 11.0f, 11.5f, 0.5f, 0.88f, m_EditorTab == 1 ? 1.0f : 0.5f);

		// Aktif tab altçizgisi
		float activeX = (m_EditorTab == 0) ? t0X : t1X;
		m_Renderer->DrawFilledRectUI(activeX, PY + 32.0f, tabW, 2.0f, 0.28f, 0.82f, 0.75f, 1.0f);
	}
	// TAB kýsayol ipucu
	m_UI->DrawTextElement(L"[TAB]", PX + PW - 42.0f, PY + 38.0f, 9.0f, 0.4f, 0.5f, 0.35f);

	// Mode badge
	{
		float pillX = PX + PW - 68.0f;
		if (m_DecalPlaceMode)
		{
			m_Renderer->DrawFilledRectUI(pillX, PY + 9.0f, 62.0f, 17.0f, 0.1f, 0.42f, 0.18f, 0.95f);
			m_Renderer->DrawRectUI      (pillX, PY + 9.0f, 62.0f, 17.0f, 0.2f, 0.75f, 0.35f, 0.7f);
			m_UI->DrawTextElement(L"\x25CF KOYMA", pillX + 5.0f, PY + 12.0f, 11.0f, 0.3f, 1.0f, 0.5f);
		}
		else
		{
			m_Renderer->DrawFilledRectUI(pillX, PY + 9.0f, 62.0f, 17.0f, 0.12f, 0.14f, 0.22f, 0.95f);
			m_Renderer->DrawRectUI      (pillX, PY + 9.0f, 62.0f, 17.0f, 0.35f, 0.42f, 0.55f, 0.7f);
			m_UI->DrawTextElement(L"\x25CB SECIM", pillX + 5.0f, PY + 12.0f, 11.0f, 0.55f, 0.65f, 0.80f);
		}
	}

	// Separator
	m_Renderer->DrawFilledRectUI(PX + 8.0f, PY + 47.0f, PW - 16.0f, 1.0f, 0.2f, 0.24f, 0.33f, 0.65f);

	// Texture list
	for (int i = 0; i < texCount; i++)
	{
		float btnY = PY + curY + i * 25.0f;
		bool sel = (i == m_SelectedDecalTexIdx);
		if (sel)
		{
			m_Renderer->DrawFilledRectUI(BX, btnY, BW, 23.0f, 0.15f, 0.35f, 0.25f, 0.9f);
			m_Renderer->DrawRectUI      (BX, btnY, BW, 23.0f, 0.25f, 0.70f, 0.40f, 0.8f);
		}
		else
		{
			m_Renderer->DrawFilledRectUI(BX, btnY, BW, 23.0f, 0.10f, 0.12f, 0.18f, 0.7f);
			m_Renderer->DrawRectUI      (BX, btnY, BW, 23.0f, 0.18f, 0.22f, 0.30f, 0.5f);
		}
		std::string name = m_DecalSystem->GetTexture(i).name;
		std::wstring nameW(name.begin(), name.end());
		m_UI->DrawTextElement(nameW, BX + 6.0f, btnY + 5.0f, 11.0f,
			sel ? 0.4f : 0.6f, sel ? 1.0f : 0.75f, sel ? 0.6f : 0.80f);
	}
	curY += texListH + 10.0f;

	// Brush shape buttons (Circle / Square / Diamond / Ellipse / Trapezoid)
	{
		const wchar_t* labels[5] = { L"O", L"\x25A0", L"\x25C6", L"O\xFE", L"\x25B2" };
		const wchar_t* names[5]  = { L"Circle", L"Square", L"Diamond", L"Ellipse", L"Trapezoid" };
		float shapeY = PY + curY;
		float bx0 = BX;
		float btnW = 41.0f;
		float gap = 2.0f;
		for (int s = 0; s < 5; s++)
		{
			float bx = bx0 + s * (btnW + gap);
			bool sel = (m_DecalBrushShape == s);
			if (sel)
			{
				m_Renderer->DrawFilledRectUI(bx, shapeY, btnW, 24.0f, 0.18f, 0.32f, 0.55f, 0.95f);
				m_Renderer->DrawRectUI      (bx, shapeY, btnW, 24.0f, 0.4f, 0.75f, 1.0f, 0.9f);
			}
			else
			{
				m_Renderer->DrawFilledRectUI(bx, shapeY, btnW, 24.0f, 0.08f, 0.10f, 0.16f, 0.85f);
				m_Renderer->DrawRectUI      (bx, shapeY, btnW, 24.0f, 0.18f, 0.22f, 0.30f, 0.5f);
			}
			m_UI->DrawTextElement(labels[s], bx + btnW * 0.5f - 6.0f, shapeY + 4.0f, 14.0f,
				sel ? 1.0f : 0.6f, sel ? 1.0f : 0.65f, sel ? 1.0f : 0.7f);
		}
		// Active shape name under buttons
		std::wstring nm = std::wstring(L"Sekil: ") + names[m_DecalBrushShape];
		m_UI->DrawTextElement(nm, BX + 4.0f, shapeY + 26.0f, 10.5f, 0.5f, 0.7f, 1.0f);
		curY += 30.0f;
	}

	// Save button
	{
		float saveY = PY + curY;
		m_Renderer->DrawFilledRectUI(BX, saveY, BW, 28.0f, 0.10f, 0.30f, 0.55f, 0.90f);
		m_Renderer->DrawRectUI      (BX, saveY, BW, 28.0f, 0.20f, 0.55f, 0.85f, 0.80f);
		m_UI->DrawTextElement(L"\x2714 KAYDET", BX + BW * 0.5f - 40.0f, saveY + 7.0f, 13.0f, 0.9f, 0.95f, 1.0f);
		curY += 38.0f;
	}

	// Decal count
	{
		std::wstring info = L"Decal: " + std::to_wstring(decalCount);
		m_UI->DrawTextElement(info, BX + 6.0f, PY + curY, 11.0f, 0.45f, 0.50f, 0.60f);
		curY += 24.0f;
	}

	// Size / rotation info
	{
		std::wstring sizeInfo = L"Boyut: " + std::to_wstring(m_DecalSize).substr(0, 5) +
			L"  Rot: " + std::to_wstring((int)(m_DecalRotation * 57.2958f)) + L"\x00B0";
		m_UI->DrawTextElement(sizeInfo, BX + 6.0f, PY + curY, 10.5f, 0.38f, 0.48f, 0.58f);
		curY += 24.0f;
	}

	// Help text
	if (m_DecalPlaceMode)
		m_UI->DrawTextElement(L"Scroll=boyut | R=dondur", BX + 6.0f, PY + curY + 4.5f, 10.5f, 0.38f, 0.48f, 0.58f);
	else
		m_UI->DrawTextElement(L"Sol tik=sec | Del=sil", BX + 6.0f, PY + curY + 4.5f, 10.5f, 0.38f, 0.48f, 0.58f);
}

void HomecEngine::SaveDecals()
{
	if (!m_MapManager || !m_DecalSystem) return;
	std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty()) return;

	m_DecalSystem->SaveToJson(mapDir);

	// Persist the live terrain splat painting (the "decals" UI actually paints
	// into the terrain splat texture, not into m_DecalSystem's placement list).
	int splatPainted = 0;
	if (m_Scene)
	{
		Entity* terEnt = m_Scene->FindEntityByName("Terrain");
		auto* terRC = terEnt ? terEnt->GetComponent<RenderComponent>() : nullptr;
		auto* terObj = terRC ? terRC->GetTerrain() : nullptr;
		if (terObj && terObj->HasSplat())
		{
			const auto& splat = terObj->GetSplatData();
			int W = terObj->GetWidth();
			int H = terObj->GetHeight();
			if (!splat.empty() && W > 0 && H > 0)
			{
				std::string binPath = mapDir + "/decals_splat.bin";
				std::ofstream bf(binPath, std::ios::binary | std::ios::trunc);
				if (bf.is_open())
				{
					int32_t w32 = W, h32 = H;
					bf.write(reinterpret_cast<const char*>(&w32), sizeof(int32_t));
					bf.write(reinterpret_cast<const char*>(&h32), sizeof(int32_t));
					bf.write(reinterpret_cast<const char*>(splat.data()),
							 static_cast<std::streamsize>(splat.size()));
					bf.close();
					splatPainted = 1;
				}
			}

			// Save which texture is bound to each splat layer.
			nlohmann::json layersRoot;
			nlohmann::json arr = nlohmann::json::array();
			for (int i = 0; i < Homec::Renderer::Terrain::kSplatLayers; i++)
				arr.push_back(terObj->GetLayerTextureName(i));
			layersRoot["layers"] = arr;
			std::ofstream lf(mapDir + "/decals_layers.json");
			if (lf.is_open()) { lf << layersRoot.dump(2); lf.close(); }
		}
	}

	int total = m_DecalSystem->GetDecalCount();
	if (m_Console)
		m_Console->SetResult(L"Decal kaydedildi: " + std::to_wstring(total));

	OutputDebugStringA(("[DecalEditor] Kaydedildi: " + std::to_string(total) +
						" decal, splat=" + std::to_string(splatPainted) + "\n").c_str());
}

void HomecEngine::LoadDecals()
{
	if (!m_MapManager || !m_DecalSystem || !m_Renderer) return;
	std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty()) return;

	// Placement-style decals (kept for compatibility; UI currently paints
	// into the splat instead, but the file may exist on older maps).
	std::wstring assetsW = m_Renderer->GetAssetsPath();
	std::string assetsPath(assetsW.begin(), assetsW.end());
	m_DecalSystem->LoadFromJson(mapDir, assetsPath, m_Renderer->GetDevice());

	if (!m_Scene) return;
	Entity* terEnt = m_Scene->FindEntityByName("Terrain");
	auto* terRC = terEnt ? terEnt->GetComponent<RenderComponent>() : nullptr;
	auto* terObj = terRC ? terRC->GetTerrain() : nullptr;
	if (!terObj) return;

	// 1) Restore per-layer texture bindings (so painted patterns show up).
	auto layersFile = std::filesystem::path(mapDir) / "decals_layers.json";
	if (std::filesystem::exists(layersFile))
	{
		try
		{
			std::ifstream lf(layersFile);
			nlohmann::json root; lf >> root; lf.close();
			if (root.contains("layers") && root["layers"].is_array())
			{
				int n = (std::min)((int)root["layers"].size(),
								   Homec::Renderer::Terrain::kSplatLayers);
				for (int i = 0; i < n; i++)
				{
					std::string name = root["layers"][i].get<std::string>();
					if (name.empty()) continue;
					terObj->SetLayerTextureName(i, name);
					for (int t = 0; t < m_DecalSystem->GetTextureCount(); t++)
					{
						if (m_DecalSystem->GetTexture(t).name == name)
						{
							terObj->SetLayerTexture(i, m_DecalSystem->GetTexture(t).srv);
							break;
						}
					}
				}
			}
		}
		catch (const std::exception& e)
		{
			OutputDebugStringA(("[DecalEditor] decals_layers.json parse hatasi: " +
								std::string(e.what()) + "\n").c_str());
		}
	}

	// 2) Restore the splat texture bytes.
	auto binFile = std::filesystem::path(mapDir) / "decals_splat.bin";
	if (std::filesystem::exists(binFile))
	{
		std::ifstream bf(binFile, std::ios::binary);
		if (bf.is_open())
		{
			int32_t w32 = 0, h32 = 0;
			bf.read(reinterpret_cast<char*>(&w32), sizeof(int32_t));
			bf.read(reinterpret_cast<char*>(&h32), sizeof(int32_t));
			if (bf && w32 == terObj->GetWidth() && h32 == terObj->GetHeight() &&
				w32 > 0 && h32 > 0)
			{
				std::vector<unsigned char> rgba(static_cast<size_t>(w32) * h32 * 4);
				bf.read(reinterpret_cast<char*>(rgba.data()),
						static_cast<std::streamsize>(rgba.size()));
				if (bf.gcount() == static_cast<std::streamsize>(rgba.size()))
				{
					terObj->LoadSplat(w32, h32, rgba.data(), m_Renderer->GetDevice());
					OutputDebugStringA("[DecalEditor] Splat yuklendi.\n");
				}
			}
			bf.close();
		}
	}
}

// ==================== Monster Editor ====================

void HomecEngine::ScanMonsterDirs()
{
	m_MonsterDirs.clear();
	if (!m_Renderer) return;

	std::wstring assetsW = m_Renderer->GetAssetsPath();
	std::string assetsPath(assetsW.begin(), assetsW.end());
	std::string monstersDir = assetsPath + "/Monsters";

	if (!std::filesystem::exists(monstersDir)) return;

	for (auto& entry : std::filesystem::directory_iterator(monstersDir))
	{
		if (!entry.is_directory()) continue;
		// Klasor icinde en az bir .fbx varsa ekle
		bool hasFbx = false;
		for (auto& f : std::filesystem::directory_iterator(entry.path()))
		{
			if (f.is_regular_file())
			{
				auto ext = f.path().extension().string();
				if (ext == ".fbx" || ext == ".FBX") { hasFbx = true; break; }
			}
		}
		if (hasFbx)
			m_MonsterDirs.push_back(entry.path().filename().string());
	}

	OutputDebugStringA(("[MonsterEditor] " + std::to_string(m_MonsterDirs.size()) + " monster klasoru bulundu.\n").c_str());
}

void HomecEngine::LoadMonsters()
{
	if (!m_MonsterSystem || !m_MapManager) return;

	std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty()) return;

	std::string jsonPath = mapDir + "/monsters.json";
	if (std::filesystem::exists(jsonPath))
	{
		m_MonsterSystem->LoadFromJSON(jsonPath);
		OutputDebugStringA(("[HomecEngine] monsters.json yuklendi: " +
			std::to_string(m_MonsterSystem->GetCount()) + " monster\n").c_str());
	}
	else
	{
		OutputDebugStringA("[HomecEngine] monsters.json bulunamadi, monster yok.\n");
	}
}

void HomecEngine::SaveMonsters()
{
	if (!m_MonsterSystem || !m_MapManager) return;

	std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty()) return;

	nlohmann::json root;
	nlohmann::json arr = nlohmann::json::array();

	auto& instances = m_MonsterSystem->GetInstances();
	for (const auto& mi : instances)
	{
		nlohmann::json obj;
		obj["model_dir"]     = mi.Data.ModelDir;
		obj["model_file"]    = mi.Data.ModelFile;
		obj["idle_anim"]     = mi.Data.IdleAnim;
		obj["run_anim"]      = mi.Data.RunAnim;
		obj["position"]      = { mi.Data.Position.x, mi.Data.Position.y, mi.Data.Position.z };
		obj["scale"]         = mi.Data.Scale;
		obj["max_hp"]        = mi.Data.MaxHP;
		obj["exp_reward"]    = mi.Data.ExpReward;
		obj["respawn_time"]  = mi.Data.RespawnTime;
		arr.push_back(obj);
	}
	root["spawns"] = arr;

	std::string filePath = mapDir + "/monsters.json";
	std::ofstream ofs(filePath);
	if (ofs.is_open())
	{
		ofs << root.dump(2);
		ofs.close();
	}

	int total = (int)instances.size();
	if (m_Console)
		m_Console->SetResult(L"Monster kaydedildi: " + std::to_wstring(total) + L" adet");
	OutputDebugStringA(("[MonsterEditor] Kaydedildi: " + std::to_string(total) + " monster\n").c_str());
}

void HomecEngine::UpdateMonsterEditor(float deltaTime)
{
	if (!m_OfflineMode || !m_Scene || !m_MonsterSystem) return;

	bool consoleOpen = m_Console && m_Console->IsOpen();

	// --- M tusu: editor ac/kapat ---
	bool mDown = Input::IsKeyDown('M');
	if (mDown && !m_MKeyWasDown && !consoleOpen)
	{
		m_MonsterEditorOpen = !m_MonsterEditorOpen;
		if (m_MonsterEditorOpen)
		{
			ScanMonsterDirs();
			m_MonsterPlaceMode = false;
			m_SelectedMonsterIdx = -1;
			m_MonsterDeleteConfirm = false;
		}
		else
		{
			m_MonsterPlaceMode = false;
			m_SelectedMonsterIdx = -1;
			m_MonsterDeleteConfirm = false;
		}
	}
	m_MKeyWasDown = mDown;

	// --- DEL tusu: silme onay diyalogu ---
	bool delDown = Input::IsKeyDown(VK_DELETE);
	bool delJust = delDown && !m_DelKeyWasDownM;
	m_DelKeyWasDownM = delDown;

	bool key1Down = Input::IsKeyDown('1');
	bool key2Down = Input::IsKeyDown('2');

	// Silme onay diyalogu (editor acik/kapali fark etmez)
	if (m_MonsterDeleteConfirm && !consoleOpen)
	{
		if (key2Down) // 2 = Hayir / Iptal
		{
			m_MonsterDeleteConfirm = false;
		}
		else if (key1Down) // 1 = Evet / Sil
		{
			if (m_SelectedMonsterIdx >= 0 && m_SelectedMonsterIdx < m_MonsterSystem->GetCount())
			{
				m_MonsterSystem->RemoveMonster(m_SelectedMonsterIdx);
				m_SelectedMonsterIdx = -1;
				SaveMonsters();
			}
			m_MonsterDeleteConfirm = false;
		}
		m_MonsterLClickWasDown = Input::IsKeyDown(VK_LBUTTON);
		return;
	}

	// DEL tusu: secili monster varsa onay sor
	if (delJust && m_SelectedMonsterIdx >= 0 && !consoleOpen)
	{
		m_MonsterDeleteConfirm = true;
		m_MonsterLClickWasDown = Input::IsKeyDown(VK_LBUTTON);
		return;
	}

	if (!m_MonsterEditorOpen)
	{
		m_MonsterLClickWasDown = Input::IsKeyDown(VK_LBUTTON);
		return;
	}

	// --- Scroll: scale ayarla ---
	if (m_MonsterPlaceMode && Input::ScrollDelta != 0)
	{
		m_MonsterScale += (Input::ScrollDelta / 120.0f) * 0.005f;
		if (m_MonsterScale < 0.001f) m_MonsterScale = 0.001f;
		if (m_MonsterScale > 1.0f)   m_MonsterScale = 1.0f;
		Input::ScrollDelta = 0;
	}

	// --- Terrain on izleme ---
	m_MonsterPreviewHitValid = false;
	if (m_MonsterPlaceMode && !consoleOpen && m_ViewportW > 0 && m_Scene->GetMainCamera())
	{
		int pmx = Input::MouseScreenX;
		int pmy = Input::MouseScreenY;
		if (pmx < 1380)
		{
			auto* pcam = m_Scene->GetMainCamera();
			XMMATRIX pInvVP = XMMatrixInverse(nullptr, pcam->GetView() * pcam->GetProjection());
			float pNdcX =  (2.0f * pmx / (float)m_ViewportW) - 1.0f;
			float pNdcY = -(2.0f * pmy / (float)m_ViewportH) + 1.0f;
			XMVECTOR pRayNear = XMVector3TransformCoord(XMVectorSet(pNdcX, pNdcY, 0.0f, 1.0f), pInvVP);
			XMVECTOR pRayFar  = XMVector3TransformCoord(XMVectorSet(pNdcX, pNdcY, 1.0f, 1.0f), pInvVP);
			XMVECTOR pRayDir  = XMVector3Normalize(pRayFar - pRayNear);
			XMFLOAT3 pRo, pRd;
			XMStoreFloat3(&pRo, pRayNear);
			XMStoreFloat3(&pRd, pRayDir);
			Entity* pTerEnt = m_Scene->FindEntityByName("Terrain");
			auto* pTerRC    = pTerEnt ? pTerEnt->GetComponent<RenderComponent>() : nullptr;
			auto* pTerObj   = pTerRC  ? pTerRC->GetTerrain() : nullptr;
			if (pTerObj)
			{
				auto* pTerT = pTerEnt->GetComponent<TransformComponent>();
				float oX = pTerT ? pTerT->Position.x : 0.0f;
				float oY = pTerT ? pTerT->Position.y : 0.0f;
				float oZ = pTerT ? pTerT->Position.z : 0.0f;
				const int   pS   = 128;
				const float pD   = 400.0f;
				const float pStp = pD / pS;
				for (int pi = 0; pi < pS; pi++)
				{
					float t  = pStp * pi;
					float wx = pRo.x + pRd.x * t;
					float wy = pRo.y + pRd.y * t;
					float wz = pRo.z + pRd.z * t;
					float ty = pTerObj->GetHeightAtWorld(wx - oX, wz - oZ) + oY;
					if (wy <= ty)
					{
						m_MonsterPreviewHitValid = true;
						m_MonsterPreviewHitPos   = { wx, ty, wz };
						break;
					}
				}
			}
		}
	}

	// --- Sol tik: panel, secim veya terrain'e yerlesim ---
	bool lDown = Input::IsKeyDown(VK_LBUTTON);
	bool lJust = lDown && !m_MonsterLClickWasDown;

	if (lJust && !consoleOpen)
	{
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;

		// Sag panel tiklama (monster turleri + istatistikler + kaydet)
		if (mx >= 1380 && mx <= 1600)
		{
			float cy = 65.0f;
			int dirCount = (int)m_MonsterDirs.size();

			// Her monster klasoru icin buton
			for (int d = 0; d < dirCount; d++)
			{
				if (my >= (int)cy && my < (int)(cy + 28))
				{
					m_SelectedMonsterDir = d;
					m_MonsterPlaceMode = true;
					m_SelectedMonsterIdx = -1;
					break;
				}
				cy += 30.0f;
			}

			// Scale gostergesi alanini atla
			cy += 35.0f;

			// --- HP: [-] [+] butonlari ---
			float statBtnY = cy + 2.0f;
			// [-] HP butonu: panelX+10 -> panelX+35
			if (my >= (int)statBtnY && my < (int)(statBtnY + 22))
			{
				if (mx >= 1390 && mx < 1415) // [-]
				{
					m_MonsterMaxHP -= 50;
					if (m_MonsterMaxHP < 10) m_MonsterMaxHP = 10;
				}
				else if (mx >= 1565 && mx < 1590) // [+]
				{
					m_MonsterMaxHP += 50;
					if (m_MonsterMaxHP > 100000) m_MonsterMaxHP = 100000;
				}
			}
			cy += 26.0f;

			// --- EXP: [-] [+] butonlari ---
			statBtnY = cy + 2.0f;
			if (my >= (int)statBtnY && my < (int)(statBtnY + 22))
			{
				if (mx >= 1390 && mx < 1415) // [-]
				{
					m_MonsterExpReward -= 100;
					if (m_MonsterExpReward < 0) m_MonsterExpReward = 0;
				}
				else if (mx >= 1565 && mx < 1590) // [+]
				{
					m_MonsterExpReward += 100;
					if (m_MonsterExpReward > 1000000) m_MonsterExpReward = 1000000;
				}
			}
			cy += 26.0f;

			// --- Respawn: [-] [+] butonlari ---
			statBtnY = cy + 2.0f;
			if (my >= (int)statBtnY && my < (int)(statBtnY + 22))
			{
				if (mx >= 1390 && mx < 1415) // [-]
				{
					m_MonsterRespawnTime -= 1.0f;
					if (m_MonsterRespawnTime < 1.0f) m_MonsterRespawnTime = 1.0f;
				}
				else if (mx >= 1565 && mx < 1590) // [+]
				{
					m_MonsterRespawnTime += 1.0f;
					if (m_MonsterRespawnTime > 300.0f) m_MonsterRespawnTime = 300.0f;
				}
			}
			cy += 30.0f;

			// Kaydet butonu
			float saveY = cy + 5.0f;
			if (my >= (int)saveY && my < (int)(saveY + 30))
			{
				SaveMonsters();
			}
		}
		else if (m_MonsterPlaceMode && m_MonsterPreviewHitValid && mx < 1380)
		{
			// Terrain'e monster yerlestir
			if (m_SelectedMonsterDir >= 0 && m_SelectedMonsterDir < (int)m_MonsterDirs.size())
			{
				std::string dir = m_MonsterDirs[m_SelectedMonsterDir];

				// Klasordeki dosyalari tara: model, idle, run animasyonlarini bul
				std::wstring assetsW = m_Renderer->GetAssetsPath();
				std::string assetsPath(assetsW.begin(), assetsW.end());
				std::string scanDir = assetsPath + "/Monsters/" + dir + "/";

				std::string modelFile;
				std::string idleFile;
				std::string runFile;

				// Tum fbx dosyalarini topla
				std::vector<std::string> fbxFiles;
				for (auto& entry : std::filesystem::directory_iterator(scanDir))
				{
					if (!entry.is_regular_file()) continue;
					auto ext = entry.path().extension().string();
					if (ext != ".fbx" && ext != ".FBX") continue;
					fbxFiles.push_back(entry.path().filename().string());
				}

				auto toLower = [](std::string s)
				{
					for (auto& c : s) c = (char)std::tolower((unsigned char)c);
					return s;
				};
				auto stemOf = [](const std::string& f)
				{
					auto dot = f.find_last_of('.');
					return dot == std::string::npos ? f : f.substr(0, dot);
				};

				std::string dirLower = toLower(dir);

				// Anahtar kelime ile siniflandir
				std::string tposeFile;
				std::string dirNamedFile;
				std::string walkFile;
				std::vector<std::string> nonAnimFiles;

				const char* animKeywords[] = {
					"idle", "walk", "walking", "run", "running",
					"attack", "death", "die", "dead", "hit", "stun", "spawn",
					"t-pose", "tpose", "t_pose"
				};

				for (auto& fname : fbxFiles)
				{
					std::string stem  = stemOf(fname);
					std::string slow  = toLower(stem);

					if (slow.find("idle") != std::string::npos)
					{
						if (idleFile.empty()) idleFile = fname;
						continue;
					}
					if (slow.find("run") != std::string::npos)
					{
						if (runFile.empty()) runFile = fname;
						continue;
					}
					if (slow.find("walk") != std::string::npos)
					{
						if (walkFile.empty()) walkFile = fname;
						continue;
					}
					if (slow.find("t-pose") != std::string::npos ||
						slow.find("tpose")  != std::string::npos ||
						slow.find("t_pose") != std::string::npos)
					{
						tposeFile = fname;
						continue;
					}
					if (slow == dirLower)
					{
						dirNamedFile = fname;
						continue;
					}

					// Diger animasyon anahtar kelimeleri -> model adayi degil
					bool isAnim = false;
					for (auto* kw : animKeywords)
					{
						if (slow.find(kw) != std::string::npos) { isAnim = true; break; }
					}
					if (isAnim) continue;

					nonAnimFiles.push_back(fname);
				}

				// Model secimi: dir-named > T-Pose > anim olmayan ilk dosya > ilk fbx (son care)
				if (!dirNamedFile.empty())      modelFile = dirNamedFile;
				else if (!tposeFile.empty())    modelFile = tposeFile;
				else if (!nonAnimFiles.empty()) modelFile = nonAnimFiles.front();
				else if (!fbxFiles.empty())     modelFile = fbxFiles.front();

				// Run yoksa walk'u kullan
				if (runFile.empty() && !walkFile.empty()) runFile = walkFile;

				// Idle yoksa T-Pose'u sahte idle olarak kullan
				if (idleFile.empty() && !tposeFile.empty()) idleFile = tposeFile;

				if (!modelFile.empty())
				{
					MonsterSpawnData data;
					data.ModelDir    = dir;
					data.ModelFile   = modelFile;
					data.IdleAnim    = idleFile;
					data.RunAnim     = runFile;
					data.Position    = m_MonsterPreviewHitPos;
					data.Scale       = m_MonsterScale;
					data.MaxHP       = m_MonsterMaxHP;
					data.ExpReward   = m_MonsterExpReward;
					data.RespawnTime = m_MonsterRespawnTime;

					int idx = m_MonsterSystem->AddMonster(data);
					if (idx >= 0)
					{
						OutputDebugStringA(("[MonsterEditor] Monster yerlestirildi: " + dir + "/" + modelFile +
							" idle=" + idleFile + " run=" + runFile +
							" pos=(" + std::to_string(data.Position.x) + "," +
							std::to_string(data.Position.y) + "," +
							std::to_string(data.Position.z) + ")" +
							" HP=" + std::to_string(data.MaxHP) +
							" EXP=" + std::to_string(data.ExpReward) +
							" Respawn=" + std::to_string(data.RespawnTime) + "s\n").c_str());
					}
					else
					{
						OutputDebugStringA(("[MonsterEditor] HATA: AddMonster basarisiz. dir=" + dir +
							" model=" + modelFile + " idle=" + idleFile + " run=" + runFile + "\n").c_str());
					}
				}
				else
				{
					OutputDebugStringA(("[MonsterEditor] HATA: " + dir + " klasorunde uygun .fbx model bulunamadi.\n").c_str());
				}
			}
		}
		else if (!m_MonsterPlaceMode && mx < 1380 && m_MonsterSystem->GetCount() > 0 && m_Scene->GetMainCamera())
		{
			// Secim modu: en yakin monsteri sec (ekran koordinat mesafesi)
			auto* cam = m_Scene->GetMainCamera();
			XMMATRIX vpMat = cam->GetView() * cam->GetProjection();

			float closestPx = 30.0f;
			int   closestIdx = -1;

			for (int mi = 0; mi < m_MonsterSystem->GetCount(); mi++)
			{
				auto mpos = m_MonsterSystem->GetPosition(mi);
				XMVECTOR clip = XMVector4Transform(
					XMVectorSet(mpos.x, mpos.y, mpos.z, 1.0f), vpMat);
				float cw = XMVectorGetW(clip);
				if (cw <= 0.0f) continue;

				float sx = (XMVectorGetX(clip) / cw + 1.0f) * 0.5f * (float)m_ViewportW;
				float sy = (1.0f - XMVectorGetY(clip) / cw) * 0.5f * (float)m_ViewportH;

				float dx = sx - (float)mx;
				float dy = sy - (float)my;
				float dist = sqrtf(dx * dx + dy * dy);
				if (dist < closestPx) { closestPx = dist; closestIdx = mi; }
			}

			m_SelectedMonsterIdx = closestIdx;
			if (closestIdx >= 0)
			{
				auto& sd = m_MonsterSystem->GetSpawnData(closestIdx);
				OutputDebugStringA(("[MonsterEditor] Secildi: " + sd.ModelDir + "/" + sd.ModelFile + "\n").c_str());
			}
		}
	}

	m_MonsterLClickWasDown = lDown;
}

void HomecEngine::DrawMonsterEditorUI()
{
	if (!m_Renderer || !m_MonsterEditorOpen) return;

	float panelX = 1380.0f;
	float panelW = 220.0f;
	float panelH = (float)m_ViewportH;

	// Panel arka plan
	m_Renderer->DrawFilledRectUI(panelX, 0.0f, panelW, panelH, 0.05f, 0.02f, 0.02f, 0.85f);
	m_Renderer->DrawRectUI(panelX, 0.0f, panelW, panelH, 0.8f, 0.2f, 0.2f, 0.8f);

	// Baslik
	m_UI->DrawTextElement(L"Monster Editor [M]", panelX + 10.0f, 10.0f, 16.0f, 1.0f, 0.4f, 0.4f);
	m_UI->DrawTextElement(L"Tikla = yerlestir | DEL = sil", panelX + 10.0f, 32.0f, 10.0f, 0.7f, 0.7f, 0.7f);

	float cy = 65.0f;
	int dirCount = (int)m_MonsterDirs.size();

	for (int d = 0; d < dirCount; d++)
	{
		bool isSel = (d == m_SelectedMonsterDir && m_MonsterPlaceMode);
		float r = isSel ? 1.0f : 0.6f;
		float g = isSel ? 0.5f : 0.6f;
		float b = isSel ? 0.5f : 0.6f;

		// Buton arka plan
		if (isSel)
			m_Renderer->DrawFilledRectUI(panelX + 8.0f, cy, panelW - 16.0f, 26.0f, 0.4f, 0.1f, 0.1f, 0.6f);

		std::wstring wDir(m_MonsterDirs[d].begin(), m_MonsterDirs[d].end());
		m_UI->DrawTextElement(wDir, panelX + 14.0f, cy + 4.0f, 13.0f, r, g, b);
		cy += 30.0f;
	}

	// Scale gostergesi
	cy += 10.0f;
	std::wstring scaleStr = L"Scale: " + std::to_wstring(m_MonsterScale).substr(0, 6);
	m_UI->DrawTextElement(scaleStr, panelX + 10.0f, cy, 12.0f, 0.8f, 0.8f, 0.8f);
	cy += 16.0f;
	m_UI->DrawTextElement(L"(Scroll ile ayarla)", panelX + 10.0f, cy, 10.0f, 0.5f, 0.5f, 0.5f);
	cy += 18.0f;

	// --- HP istatistik duzenleme ---
	float btnW = 24.0f;
	float btnH = 20.0f;
	// [-] HP
	m_Renderer->DrawFilledRectUI(panelX + 10.0f, cy + 2.0f, btnW, btnH, 0.35f, 0.1f, 0.1f, 0.8f);
	m_UI->DrawTextElement(L"-", panelX + 17.0f, cy + 3.0f, 13.0f, 1.0f, 1.0f, 1.0f);
	// [+] HP
	m_Renderer->DrawFilledRectUI(panelX + panelW - 35.0f, cy + 2.0f, btnW, btnH, 0.1f, 0.35f, 0.1f, 0.8f);
	m_UI->DrawTextElement(L"+", panelX + panelW - 28.0f, cy + 3.0f, 13.0f, 1.0f, 1.0f, 1.0f);
	// HP deger
	std::wstring hpStr = L"HP: " + std::to_wstring(m_MonsterMaxHP);
	m_UI->DrawTextElement(hpStr, panelX + 42.0f, cy + 3.0f, 12.0f, 1.0f, 0.6f, 0.6f);
	cy += 26.0f;

	// --- EXP istatistik duzenleme ---
	m_Renderer->DrawFilledRectUI(panelX + 10.0f, cy + 2.0f, btnW, btnH, 0.35f, 0.1f, 0.1f, 0.8f);
	m_UI->DrawTextElement(L"-", panelX + 17.0f, cy + 3.0f, 13.0f, 1.0f, 1.0f, 1.0f);
	m_Renderer->DrawFilledRectUI(panelX + panelW - 35.0f, cy + 2.0f, btnW, btnH, 0.1f, 0.35f, 0.1f, 0.8f);
	m_UI->DrawTextElement(L"+", panelX + panelW - 28.0f, cy + 3.0f, 13.0f, 1.0f, 1.0f, 1.0f);
	std::wstring expStr = L"EXP: " + std::to_wstring(m_MonsterExpReward);
	m_UI->DrawTextElement(expStr, panelX + 42.0f, cy + 3.0f, 12.0f, 0.6f, 1.0f, 0.6f);
	cy += 26.0f;

	// --- Respawn istatistik duzenleme ---
	m_Renderer->DrawFilledRectUI(panelX + 10.0f, cy + 2.0f, btnW, btnH, 0.35f, 0.1f, 0.1f, 0.8f);
	m_UI->DrawTextElement(L"-", panelX + 17.0f, cy + 3.0f, 13.0f, 1.0f, 1.0f, 1.0f);
	m_Renderer->DrawFilledRectUI(panelX + panelW - 35.0f, cy + 2.0f, btnW, btnH, 0.1f, 0.35f, 0.1f, 0.8f);
	m_UI->DrawTextElement(L"+", panelX + panelW - 28.0f, cy + 3.0f, 13.0f, 1.0f, 1.0f, 1.0f);
	std::wstring respStr = L"Respawn: " + std::to_wstring((int)m_MonsterRespawnTime) + L"s";
	m_UI->DrawTextElement(respStr, panelX + 42.0f, cy + 3.0f, 12.0f, 0.6f, 0.6f, 1.0f);
	cy += 30.0f;

	// Kaydet butonu
	cy += 5.0f;
	m_Renderer->DrawFilledRectUI(panelX + 10.0f, cy, panelW - 20.0f, 28.0f, 0.15f, 0.5f, 0.15f, 0.8f);
	m_UI->DrawTextElement(L"Kaydet", panelX + 65.0f, cy + 6.0f, 14.0f, 1.0f, 1.0f, 1.0f);

	// Monster sayisi
	cy += 38.0f;
	int monsterCount = m_MonsterSystem ? m_MonsterSystem->GetCount() : 0;
	m_UI->DrawTextElement(L"Toplam: " + std::to_wstring(monsterCount) + L" monster",
		panelX + 10.0f, cy, 12.0f, 0.7f, 0.7f, 0.7f);

	// Secili monster bilgisi
	if (m_SelectedMonsterIdx >= 0 && m_SelectedMonsterIdx < monsterCount)
	{
		cy += 20.0f;
		auto& sd = m_MonsterSystem->GetSpawnData(m_SelectedMonsterIdx);
		std::wstring selLabel = L"Secili: " + std::wstring(sd.ModelDir.begin(), sd.ModelDir.end());
		m_UI->DrawTextElement(selLabel, panelX + 10.0f, cy, 11.0f, 1.0f, 0.8f, 0.3f);
		cy += 16.0f;
		std::wstring selInfo = L"HP:" + std::to_wstring(sd.MaxHP) +
			L" EXP:" + std::to_wstring(sd.ExpReward) +
			L" R:" + std::to_wstring((int)sd.RespawnTime) + L"s";
		m_UI->DrawTextElement(selInfo, panelX + 10.0f, cy, 10.0f, 0.8f, 0.8f, 0.5f);
		cy += 14.0f;
		m_UI->DrawTextElement(L"[DEL] Sil", panelX + 10.0f, cy, 10.0f, 1.0f, 0.3f, 0.3f);
	}

	// On izleme noktasi (terrain uzerinde kirmizi nokta)
	if (m_MonsterPlaceMode && m_MonsterPreviewHitValid && m_Scene->GetMainCamera())
	{
		auto* cam = m_Scene->GetMainCamera();
		XMMATRIX vpMat = cam->GetView() * cam->GetProjection();
		XMVECTOR wp = XMVectorSet(m_MonsterPreviewHitPos.x, m_MonsterPreviewHitPos.y + 0.5f,
			m_MonsterPreviewHitPos.z, 1.0f);
		XMVECTOR clip = XMVector4Transform(wp, vpMat);
		float cw = XMVectorGetW(clip);
		if (cw > 0.01f)
		{
			float ndx = XMVectorGetX(clip) / cw;
			float ndy = XMVectorGetY(clip) / cw;
			float sx = (ndx * 0.5f + 0.5f) * (float)m_ViewportW;
			float sy = (-ndy * 0.5f + 0.5f) * (float)m_ViewportH;
			// Kirmizi hedef isareti
			m_Renderer->DrawFilledRectUI(sx - 6.0f, sy - 6.0f, 12.0f, 12.0f, 1.0f, 0.2f, 0.2f, 0.8f);
			m_Renderer->DrawRectUI(sx - 8.0f, sy - 8.0f, 16.0f, 16.0f, 1.0f, 0.5f, 0.5f, 1.0f);
		}
	}

	// Secili monster vurgulama (sari daire)
	if (m_SelectedMonsterIdx >= 0 && m_SelectedMonsterIdx < monsterCount && m_Scene->GetMainCamera())
	{
		auto mpos = m_MonsterSystem->GetPosition(m_SelectedMonsterIdx);
		auto* cam = m_Scene->GetMainCamera();
		XMMATRIX vpMat = cam->GetView() * cam->GetProjection();
		XMVECTOR wp = XMVectorSet(mpos.x, mpos.y + 0.2f, mpos.z, 1.0f);
		XMVECTOR clip = XMVector4Transform(wp, vpMat);
		float cw = XMVectorGetW(clip);
		if (cw > 0.01f)
		{
			float ndx = XMVectorGetX(clip) / cw;
			float ndy = XMVectorGetY(clip) / cw;
			float sx = (ndx * 0.5f + 0.5f) * (float)m_ViewportW;
			float sy = (-ndy * 0.5f + 0.5f) * (float)m_ViewportH;
			m_Renderer->DrawRectUI(sx - 18.0f, sy - 18.0f, 36.0f, 36.0f, 1.0f, 1.0f, 0.2f, 0.9f);
			m_Renderer->DrawRectUI(sx - 20.0f, sy - 20.0f, 40.0f, 40.0f, 1.0f, 0.8f, 0.0f, 0.6f);
		}
	}

	// Silme onay diyalogu
	if (m_MonsterDeleteConfirm)
	{
		float dW = 300.0f;
		float dH = 80.0f;
		float dX = ((float)m_ViewportW - dW) * 0.5f;
		float dY = ((float)m_ViewportH - dH) * 0.5f;
		m_Renderer->DrawFilledRectUI(dX, dY, dW, dH, 0.1f, 0.0f, 0.0f, 0.92f);
		m_Renderer->DrawRectUI(dX, dY, dW, dH, 1.0f, 0.3f, 0.3f, 1.0f);
		m_UI->DrawTextElement(L"Monsteri silmek istiyor musun?", dX + 20.0f, dY + 12.0f, 15.0f, 1.0f, 0.8f, 0.8f);
		m_UI->DrawTextElement(L"[1] Evet    [2] Hayir", dX + 60.0f, dY + 45.0f, 14.0f, 1.0f, 1.0f, 0.5f);
	}
}

// ==================== Loading Screen ====================

void HomecEngine::DrawLoadingScreen(float progress, const std::string& status, float deltaTime)
{
	m_LoadingTimer += deltaTime;

	const float W = (float)m_ViewportW;
	const float H = (float)m_ViewportH;

	if (m_Renderer->HasLoadingBackground())
	{
		m_Renderer->DrawLoadingBackground(0.0f, 0.0f, W, H, 0.9f);
		m_Renderer->DrawFilledRectUI(0.0f, 0.0f, W, H, 0.0f, 0.0f, 0.0f, 0.45f);
	}
	else
	{
		m_Renderer->DrawFilledRectUI(0.0f, 0.0f, W, H, 0.02f, 0.03f, 0.07f, 1.0f);
	}

	// (Phase 9: vignette siyah seritler kaldirildi — kullanici istemi)

	const float panelY = H - 210.0f;
	m_Renderer->DrawFilledRectUI(0.0f, panelY, W, 210.0f, 0.025f, 0.03f, 0.055f, 0.95f);

	m_Renderer->DrawLineUI(0.0f, panelY,       W, panelY,       0.82f, 0.60f, 0.10f, 1.0f, 3.0f);
	m_Renderer->DrawLineUI(0.0f, panelY + 5.0f, W, panelY + 5.0f, 0.45f, 0.30f, 0.05f, 0.7f, 1.0f);

	m_Renderer->DrawLineUI(20.0f, panelY + 12.0f, W - 20.0f, panelY + 12.0f,
		0.35f, 0.25f, 0.05f, 0.5f, 1.0f);

	const float titleY = panelY - 115.0f;
	const float titleX = W * 0.5f - 155.0f;

	m_UI->DrawTextElement(L"HOMEC", titleX + 4.0f, titleY + 4.0f, 78.0f, 0.0f, 0.0f, 0.0f, 0.65f);
	m_UI->DrawTextElement(L"HOMEC", titleX, titleY, 78.0f, 0.95f, 0.78f, 0.18f, 1.0f);

	const float subX = W * 0.5f - 70.0f;
	m_UI->DrawTextElement(L"ENGINE", subX, titleY + 76.0f, 26.0f, 0.68f, 0.72f, 0.85f, 0.88f);

	float lineY = titleY + 108.0f;
	float lineHalf = 120.0f;
	float cx = W * 0.5f;
	m_Renderer->DrawLineUI(cx - lineHalf - 30.0f, lineY, cx - 30.0f, lineY,
		0.7f, 0.52f, 0.1f, 0.7f, 1.5f);
	m_Renderer->DrawLineUI(cx + 30.0f, lineY, cx + lineHalf + 30.0f, lineY,
		0.7f, 0.52f, 0.1f, 0.7f, 1.5f);
	m_Renderer->DrawLineUI(cx - 8.0f, lineY,      cx,       lineY - 7.0f, 0.9f, 0.70f, 0.15f, 0.9f, 1.5f);
	m_Renderer->DrawLineUI(cx,        lineY - 7.0f, cx + 8.0f, lineY,    0.9f, 0.70f, 0.15f, 0.9f, 1.5f);
	m_Renderer->DrawLineUI(cx + 8.0f, lineY,      cx,       lineY + 7.0f, 0.9f, 0.70f, 0.15f, 0.9f, 1.5f);
	m_Renderer->DrawLineUI(cx,        lineY + 7.0f, cx - 8.0f, lineY,    0.9f, 0.70f, 0.15f, 0.9f, 1.5f);

	static const wchar_t* s_Tips[] = {
		L"Ipucu: [H] tusu ile Grass Editor'u acabilirsiniz.",
		L"Ipucu: /weather <sunny|cloudy|night|sunset|rainy|foggy> ile hava durumu degistirin.",
		L"Ipucu: Konsolda /help yazarak tum komutlari gorebilirsiniz.",
		L"Ipucu: /charSwap <isim> komutu ile oyuncu karakterini degistirin.",
		L"Ipucu: Scroll teker ile Grass editor yaricapini ayarlayabilirsiniz.",
	};
	constexpr int kTipCount = 5;
	int tipIdx = (int)(m_LoadingTimer * 0.25f) % kTipCount;
	float tipAlpha = 0.78f + 0.12f * sinf(m_LoadingTimer * 1.5f);
	m_UI->DrawTextElement(s_Tips[tipIdx], W * 0.5f - 300.0f, panelY + 18.0f,
		15.0f, 0.55f, 0.65f, 0.80f, tipAlpha);

	const float barW = W * 0.52f;
	const float barH = 24.0f;
	const float barX = (W - barW) * 0.5f;
	const float barY = H - 95.0f;

	m_Renderer->DrawFilledRectUI(barX - 5.0f, barY - 5.0f, barW + 10.0f, barH + 10.0f,
		0.48f, 0.35f, 0.06f, 1.0f);
	m_Renderer->DrawFilledRectUI(barX - 2.0f, barY - 2.0f, barW + 4.0f, barH + 4.0f,
		0.05f, 0.06f, 0.09f, 1.0f);

	m_Renderer->DrawFilledRectUI(barX, barY, barW, barH, 0.06f, 0.07f, 0.11f, 1.0f);

	// Progress is already smoothed & min-duration gated by LoadingManager.
	float shownProgress = progress;
	if (shownProgress < 0.0f) shownProgress = 0.0f;
	if (shownProgress > 1.0f) shownProgress = 1.0f;

	float fillW = barW * shownProgress;
	if (fillW > 2.0f)
	{
		m_Renderer->DrawFilledRectUI(barX, barY, fillW, barH, 0.62f, 0.32f, 0.04f, 1.0f);
		m_Renderer->DrawFilledRectUI(barX, barY, fillW, barH * 0.38f, 0.92f, 0.68f, 0.14f, 0.65f);
		m_Renderer->DrawFilledRectUI(barX, barY, 5.0f, barH, 1.0f, 0.88f, 0.38f, 0.72f);
		float shimmer = 0.5f + 0.5f * sinf(m_LoadingTimer * 4.0f);
		if (fillW > 12.0f)
			m_Renderer->DrawFilledRectUI(barX + fillW - 10.0f, barY, 10.0f, barH,
				1.0f, 0.9f, 0.5f, 0.35f * shimmer);
	}

	m_Renderer->DrawRectUI(barX - 2.0f, barY - 2.0f, barW + 4.0f, barH + 4.0f,
		0.75f, 0.55f, 0.08f, 0.9f);

	const float dY  = barY + barH * 0.5f;
	const float dSz = 9.0f;
	auto DrawDiamond = [&](float dx)
	{
		m_Renderer->DrawLineUI(dx,        dY - dSz, dx + dSz, dY,        0.88f, 0.68f, 0.12f, 1.0f, 1.5f);
		m_Renderer->DrawLineUI(dx + dSz, dY,        dx,        dY + dSz, 0.88f, 0.68f, 0.12f, 1.0f, 1.5f);
		m_Renderer->DrawLineUI(dx,        dY + dSz, dx - dSz, dY,        0.88f, 0.68f, 0.12f, 1.0f, 1.5f);
		m_Renderer->DrawLineUI(dx - dSz, dY,        dx,        dY - dSz, 0.88f, 0.68f, 0.12f, 1.0f, 1.5f);
	};
	DrawDiamond(barX - 20.0f);
	DrawDiamond(barX + barW + 20.0f);

	int percent = static_cast<int>(shownProgress * 100.0f + 0.5f);

	int dotCount = (int)(m_LoadingTimer * 2.2f) % 4;
	std::wstring dots(dotCount, L'.');

	std::wstring statusW = L"Yukleniyor" + dots;
	if (!status.empty())
	{
		std::wstring sw(status.begin(), status.end());
		statusW = sw + dots;
	}

	m_UI->DrawTextElement(statusW, barX, barY - 26.0f, 17.0f, 0.80f, 0.82f, 0.88f, 1.0f);

	std::wstring percentW = std::to_wstring(percent) + L"%";
	m_UI->DrawTextElement(percentW, barX + barW - 46.0f, barY + 3.0f, 15.0f,
		1.0f, 0.90f, 0.42f, 1.0f);

	m_UI->DrawTextElement(L"Homec Engine v1.0",
		14.0f, H - 20.0f, 12.0f, 0.38f, 0.38f, 0.42f, 0.75f);
	m_UI->DrawTextElement(L"(C) 2025 Homec Studio",
		W - 210.0f, H - 20.0f, 12.0f, 0.38f, 0.38f, 0.42f, 0.75f);
}

// ==================== Remote Player Sync ====================

void HomecEngine::SyncRemotePlayerEntities()
{
	if (!m_RemotePlayers || !m_Scene || !m_Renderer) return;

	auto snapshot = m_RemotePlayers->GetSnapshot();

	// 1) Despawn: entity var ama snapshot'ta yok -> sil
	std::vector<uint32_t> toRemove;
	for (auto& [eid, entity] : m_RemoteEntities)
	{
		if (snapshot.find(eid) == snapshot.end())
			toRemove.push_back(eid);
	}
	for (auto eid : toRemove)
	{
		auto it = m_RemoteEntities.find(eid);
		if (it != m_RemoteEntities.end())
		{
			m_Scene->RemoveEntity(it->second);
			m_RemoteEntities.erase(it);
		}
	}

	// Assets path bul (MapManager uzerinden)
	std::string assetsPath;
	if (m_MapManager)
		assetsPath = m_MapManager->GetAssetsPath();

	// 2) Spawn + pozisyon guncelle
	for (auto& [eid, data] : snapshot)
	{
		auto it = m_RemoteEntities.find(eid);
		if (it == m_RemoteEntities.end())
		{
			// Yeni remote player entity olustur
			std::string entName = "RemotePlayer_" + std::to_string(eid);
			auto* entity = new Entity(entName, "RemotePlayer");

			auto* tf = entity->AddComponent<TransformComponent>();
			tf->Position = { data.PosX, data.PosY, data.PosZ };
			tf->Scale    = { 0.02f, 0.02f, 0.02f };

			// Player ile ayni modeli yukle
			if (!assetsPath.empty())
			{
				std::string basePath = assetsPath + "/Models/hunter/hunter.fbx";
				std::string idlePath = assetsPath + "/Models/hunter/idle.fbx";
				std::string runPath  = assetsPath + "/Models/hunter/run.fbx";

				auto* playerModel = new Homec::Renderer::Model();
				if (playerModel->LoadFromFile(basePath, m_Renderer->GetDevice()))
				{
					playerModel->LoadAnimFromFile(idlePath, "idle");
					playerModel->LoadAnimFromFile(runPath,  "run");
					playerModel->SetActiveClip("idle");

					auto* rc = entity->AddComponent<RenderComponent>();
					rc->SetModel(playerModel);

					auto* animator = entity->AddComponent<CharacterAnimatorComponent>();
					animator->SetModel(playerModel, "idle", "run");
				}
				else
				{
					delete playerModel;
				}
			}

			m_Scene->AddEntity(entity);
			m_RemoteEntities[eid] = entity;

			OutputDebugStringA(("[RemoteSync] Entity olusturuldu: " + entName + "\n").c_str());
		}
		else
		{
			// Mevcut entity'nin pozisyonunu guncelle
			auto* tf = it->second->GetComponent<TransformComponent>();
			if (tf)
			{
				tf->Position = { data.PosX, data.PosY, data.PosZ };

				if (data.DirX != 0.0f || data.DirZ != 0.0f)
				{
					float yaw = atan2f(data.DirX, data.DirZ);
					tf->Rotation.y = DirectX::XMConvertToDegrees(yaw);
				}
			}

			// Kosuyor mu idle mi
			auto* anim = it->second->GetComponent<CharacterAnimatorComponent>();
			if (anim)
				anim->IsMoving = (data.Speed > 0.1f);
		}
	}
}

// ==================== Target Selection ====================

void HomecEngine::HandleTargetSelection()
{
	if (!m_Scene || !m_Renderer) return;
	if (m_Console && m_Console->IsOpen()) return;
	if (m_EditorOpen) return;

	// ESC ile secimi kaldir
	if (Input::EscJustPressed && (m_SelectedEntityId != 0 || m_SelectedMonsterIdx >= 0))
	{
		m_SelectedEntityId = 0;
		m_SelectedMonsterIdx = -1;
		return;
	}

	bool lDown = Input::IsKeyDown(VK_LBUTTON);
	bool lJust = lDown && !m_TargetSelectClickWasDown;
	m_TargetSelectClickWasDown = lDown;
	if (!lJust) return;

	auto* cam = m_Scene->GetMainCamera();
	if (!cam) return;

	XMMATRIX vp = cam->GetView() * cam->GetProjection();
	float mx = (float)Input::MouseScreenX;
	float my = (float)Input::MouseScreenY;
	uint32_t newTarget = 0;
	int newMonsterTarget = -1;
	float bestDist = FLT_MAX;

	// --- Remote player click detection ---
	if (m_RemotePlayers)
	{
		auto snapshot = m_RemotePlayers->GetSnapshot();
		for (auto& [eid, data] : snapshot)
		{
			XMVECTOR headW = XMVectorSet(data.PosX, data.PosY + 3.2f, data.PosZ, 1.0f);
			XMVECTOR feetW = XMVectorSet(data.PosX, data.PosY, data.PosZ, 1.0f);
			XMVECTOR hClip = XMVector4Transform(headW, vp);
			XMVECTOR fClip = XMVector4Transform(feetW, vp);
			float hcw = XMVectorGetW(hClip);
			float fcw = XMVectorGetW(fClip);
			if (hcw < 0.01f || fcw < 0.01f) continue;

			float hsx = (XMVectorGetX(hClip) / hcw * 0.5f + 0.5f) * (float)m_ViewportW;
			float hsy = (-XMVectorGetY(hClip) / hcw * 0.5f + 0.5f) * (float)m_ViewportH;
			float fsy = (-XMVectorGetY(fClip) / fcw * 0.5f + 0.5f) * (float)m_ViewportH;

			float hitW = 140.0f;
			float hitTop = hsy - 26.0f;
			float hitBot = fsy;
			float hitL = hsx - hitW * 0.5f;
			float hitR = hsx + hitW * 0.5f;

			if (mx >= hitL && mx <= hitR && my >= hitTop && my <= hitBot)
			{
				float dx = mx - hsx;
				float dy = my - (hitTop + hitBot) * 0.5f;
				float d2 = dx * dx + dy * dy;
				if (d2 < bestDist) { bestDist = d2; newTarget = eid; }
			}
		}
	}

	// --- Monster click detection (world-to-screen bounding box) ---
	if (m_MonsterSystem && m_MonsterSystem->GetCount() > 0)
	{
		for (int mi = 0; mi < m_MonsterSystem->GetCount(); mi++)
		{
			if (!m_MonsterSystem->IsAlive(mi) || !m_MonsterSystem->GetEntity(mi)) continue;
			auto mpos = m_MonsterSystem->GetPosition(mi);
			float mh = m_MonsterSystem->GetHeight(mi);

			XMVECTOR headW = XMVectorSet(mpos.x, mpos.y + mh + 0.5f, mpos.z, 1.0f);
			XMVECTOR feetW = XMVectorSet(mpos.x, mpos.y, mpos.z, 1.0f);
			XMVECTOR hClip = XMVector4Transform(headW, vp);
			XMVECTOR fClip = XMVector4Transform(feetW, vp);
			float hcw = XMVectorGetW(hClip);
			float fcw = XMVectorGetW(fClip);
			if (hcw < 0.01f || fcw < 0.01f) continue;

			float hsx = (XMVectorGetX(hClip) / hcw * 0.5f + 0.5f) * (float)m_ViewportW;
			float hsy = (-XMVectorGetY(hClip) / hcw * 0.5f + 0.5f) * (float)m_ViewportH;
			float fsy = (-XMVectorGetY(fClip) / fcw * 0.5f + 0.5f) * (float)m_ViewportH;

			float hitW = 120.0f;
			float hitTop = hsy - 26.0f;
			float hitBot = fsy;
			float hitL = hsx - hitW * 0.5f;
			float hitR = hsx + hitW * 0.5f;

			if (mx >= hitL && mx <= hitR && my >= hitTop && my <= hitBot)
			{
				float dx = mx - hsx;
				float dy = my - (hitTop + hitBot) * 0.5f;
				float d2 = dx * dx + dy * dy;
				if (d2 < bestDist)
				{
					bestDist = d2;
					newMonsterTarget = mi;
					newTarget = 0;  // monster wins over remote player if closer
				}
			}
		}
	}

	// Apply selection — only one type at a time
	if (newMonsterTarget >= 0)
	{
		m_SelectedMonsterIdx = newMonsterTarget;
		m_SelectedEntityId = 0;
	}
	else
	{
		m_SelectedEntityId = newTarget;
		if (newTarget != 0) m_SelectedMonsterIdx = -1;
	}
}

// ==================== Nameplates & Selection Indicator ====================

void HomecEngine::DrawNameplatesAndSelection()
{
	if (!m_Scene || !m_Renderer) return;
	auto* cam = m_Scene->GetMainCamera();
	if (!cam) return;

	XMMATRIX vp = cam->GetView() * cam->GetProjection();

	// --- Lokal oyuncu nameplate ---
	if (!m_LocalPlayerName.empty())
	{
		Entity* localPlayer = m_Scene->FindEntityByName("Player");
		if (localPlayer)
		{
			auto* tf = localPlayer->GetComponent<TransformComponent>();
			if (tf)
			{
				XMVECTOR wp = XMVectorSet(tf->Position.x, tf->Position.y + 3.2f, tf->Position.z, 1.0f);
				XMVECTOR clip = XMVector4Transform(wp, vp);
				float cw = XMVectorGetW(clip);
				if (cw > 0.01f)
				{
					float ndx = XMVectorGetX(clip) / cw;
					float ndy = XMVectorGetY(clip) / cw;
					if (ndx > -1.1f && ndx < 1.1f && ndy > -1.1f && ndy < 1.1f)
					{
						float sx = (ndx * 0.5f + 0.5f) * (float)m_ViewportW;
						float sy = (-ndy * 0.5f + 0.5f) * (float)m_ViewportH;
						float npW = (float)m_LocalPlayerName.size() * 9.0f + 16.0f;
						if (npW < 80.0f) npW = 80.0f;
						float npH = 22.0f;
						float npX = sx - npW * 0.5f;
						float npY = sy - npH;
						m_Renderer->DrawFilledRectUI(npX, npY, npW, npH, 0.0f, 0.0f, 0.0f, 0.45f);
						m_UI->DrawTextElement(m_LocalPlayerName, npX + 8.0f, npY + 3.0f, 14.0f, 0.4f, 1.0f, 0.4f);
					}
				}
			}
		}
	}

	// --- Remote oyuncu nameplate + secim ---
	if (m_RemotePlayers)
	{
	auto snapshot = m_RemotePlayers->GetSnapshot();

	for (auto& [eid, data] : snapshot)
	{
		bool isSelected = (eid == m_SelectedEntityId);

		// Selection circle via reusable SelectionCircle component (drawn below, after UI block)

		// Kafa ustu isim etiketi
		std::wstring nameW = L"Lv." + std::to_wstring(data.Level) + L" " + std::wstring(data.Name.begin(), data.Name.end());
		XMVECTOR wp = XMVectorSet(data.PosX, data.PosY + 3.2f, data.PosZ, 1.0f);
		XMVECTOR clip = XMVector4Transform(wp, vp);
		float cw = XMVectorGetW(clip);
		if (cw < 0.01f) continue;
		float ndx = XMVectorGetX(clip) / cw;
		float ndy = XMVectorGetY(clip) / cw;
		if (ndx < -1.1f || ndx > 1.1f || ndy < -1.1f || ndy > 1.1f) continue;
		float sx = (ndx * 0.5f + 0.5f) * (float)m_ViewportW;
		float sy = (-ndy * 0.5f + 0.5f) * (float)m_ViewportH;
		float npW = (float)nameW.size() * 8.0f + 16.0f;
		if (npW < 100.0f) npW = 100.0f;
		float npH = 22.0f;
		float npX = sx - npW * 0.5f;
		float npY = sy - npH;

		m_Renderer->DrawFilledRectUI(npX, npY, npW, npH, 0.0f, 0.0f, 0.0f, 0.55f);
		if (isSelected)
			m_Renderer->DrawRectUI(npX, npY, npW, npH, 1.0f, 0.85f, 0.0f, 0.9f);
		else
			m_Renderer->DrawRectUI(npX, npY, npW, npH, 0.4f, 0.4f, 0.4f, 0.5f);

		float tg = isSelected ? 0.88f : 1.0f;
		float tb = isSelected ? 0.1f : 1.0f;
		m_UI->DrawTextElement(nameW, npX + 8.0f, npY + 2.0f, 14.0f, 1.0f, tg, tb);
	}

	// --- Hedef cubugu (ekran ust orta) ---
	if (m_SelectedEntityId != 0)
	{
		auto sit = snapshot.find(m_SelectedEntityId);
		if (sit == snapshot.end())
		{
			m_SelectedEntityId = 0;
		}
		else
		{
			const auto& sd = sit->second;
			std::wstring tName = std::wstring(sd.Name.begin(), sd.Name.end());
			std::wstring label = L"Lv." + std::to_wstring(sd.Level) + L"  " + tName;
			float barW = (float)label.size() * 10.0f + 40.0f;
			if (barW < 220.0f) barW = 220.0f;
			const float barH = 34.0f;
			const float barX = (float)m_ViewportW * 0.5f - barW * 0.5f;
			const float barY = 8.0f;
			m_Renderer->DrawFilledRectUI(barX + 3.0f, barY + 3.0f, barW, barH, 0.0f, 0.0f, 0.0f, 0.4f);
			m_Renderer->DrawFilledRectUI(barX, barY, barW, barH, 0.04f, 0.06f, 0.12f, 0.88f);
			m_Renderer->DrawRectUI(barX, barY, barW, barH, 0.9f, 0.72f, 0.05f, 0.9f);
			m_Renderer->DrawRectUI(barX + 2.0f, barY + 2.0f, barW - 4.0f, barH - 4.0f, 0.5f, 0.38f, 0.02f, 0.5f);
			float textX = barX + barW * 0.5f - (float)label.size() * 5.5f;
			m_UI->DrawTextElement(label, textX, barY + 7.0f, 18.0f, 1.0f, 0.9f, 0.2f);
		}
	}
	} // end if(m_RemotePlayers)

	// --- Monster selection circle + target bar ---
	if (m_SelectedMonsterIdx >= 0 && m_MonsterSystem && m_SelectedMonsterIdx < m_MonsterSystem->GetCount())
	{
		if (!m_MonsterSystem->IsAlive(m_SelectedMonsterIdx))
		{
			m_SelectedMonsterIdx = -1;
		}
		else
		{
			// Selection circle drawn via reusable SelectionCircle (updated in Update loop)

			// Monster target bar (top center, with HP)
			std::wstring mname(m_MonsterSystem->GetSpawnData(m_SelectedMonsterIdx).ModelDir.begin(),
				m_MonsterSystem->GetSpawnData(m_SelectedMonsterIdx).ModelDir.end());
			int hp = m_MonsterSystem->GetHP(m_SelectedMonsterIdx);
			int maxHP = m_MonsterSystem->GetMaxHP(m_SelectedMonsterIdx);
			std::wstring label = mname + L"  HP " + std::to_wstring(hp) + L"/" + std::to_wstring(maxHP);
			float barW = (float)label.size() * 10.0f + 40.0f;
			if (barW < 260.0f) barW = 260.0f;
			const float barH = 34.0f;
			const float barX = (float)m_ViewportW * 0.5f - barW * 0.5f;
			const float barY = 8.0f;
			m_Renderer->DrawFilledRectUI(barX + 3.0f, barY + 3.0f, barW, barH, 0.0f, 0.0f, 0.0f, 0.4f);
			m_Renderer->DrawFilledRectUI(barX, barY, barW, barH, 0.12f, 0.04f, 0.04f, 0.88f);
			m_Renderer->DrawRectUI(barX, barY, barW, barH, 0.9f, 0.2f, 0.05f, 0.9f);
			m_Renderer->DrawRectUI(barX + 2.0f, barY + 2.0f, barW - 4.0f, barH - 4.0f, 0.5f, 0.1f, 0.02f, 0.5f);
			// HP fill bar inside target bar
			float hpPct = (maxHP > 0) ? (float)hp / (float)maxHP : 0.0f;
			m_Renderer->DrawFilledRectUI(barX + 4.0f, barY + barH - 6.0f, (barW - 8.0f) * hpPct, 3.0f, 1.0f, 0.2f, 0.2f, 0.9f);
			float textX = barX + barW * 0.5f - (float)label.size() * 5.5f;
			m_UI->DrawTextElement(label, textX, barY + 5.0f, 16.0f, 1.0f, 0.5f, 0.3f);
		}
	}

	// --- Draw in-game selection circles (reusable SelectionCircle component) ---
	// NOTE: This function is called inside m_UI->Begin()/End() which already owns
	// the D2D BeginDraw/EndDraw pair. Do NOT open another BeginUI/EndUI here —
	// nested BeginDraw is illegal and would close the outer batch prematurely,
	// causing the cursor to vanish and subsequent UI draws to fail.
	m_MonsterSelCircle.Draw(vp, false);   // manageBatch=false (already in D2D batch)
	m_PlayerSelCircle.Draw(vp, false);
}

// ==================== CharSelect Slot Editor (J key overlay) ====================

bool HomecEngine::LoadCharSlots()
{
	m_SlotEntries.clear();
	m_CamEntries.clear();

	std::wstring wAssets = m_Renderer->GetAssetsPath();
	std::string assetsPath(wAssets.begin(), wAssets.end());
	std::string path = assetsPath + "/Maps/CharSelect/charSlots.json";

	std::ifstream file(path);
	if (!file.is_open())
	{
		OutputDebugStringA("[SlotEditor] charSlots.json acilamadi!\n");
		return false;
	}

	try
	{
		nlohmann::json j;
		file >> j;

		if (j.contains("slots") && j["slots"].is_array())
		{
			for (auto& s : j["slots"])
			{
				SlotEntry se{};
				if (s.contains("position") && s["position"].is_array() && s["position"].size() >= 3)
				{
					se.pos[0] = s["position"][0].get<float>();
					se.pos[1] = s["position"][1].get<float>();
					se.pos[2] = s["position"][2].get<float>();
				}
				se.rotation = s.value("rotation", 0.0f);
				se.scale    = s.value("scale", 0.02f);
				m_SlotEntries.push_back(se);
			}
		}

		if (j.contains("cameraSpots") && j["cameraSpots"].is_array())
		{
			for (auto& c : j["cameraSpots"])
			{
				CamEntry ce{};
				if (c.contains("position") && c["position"].is_array() && c["position"].size() >= 3)
				{
					ce.pos[0] = c["position"][0].get<float>();
					ce.pos[1] = c["position"][1].get<float>();
					ce.pos[2] = c["position"][2].get<float>();
				}
				if (c.contains("lookAt") && c["lookAt"].is_array() && c["lookAt"].size() >= 3)
				{
					ce.lookAt[0] = c["lookAt"][0].get<float>();
					ce.lookAt[1] = c["lookAt"][1].get<float>();
					ce.lookAt[2] = c["lookAt"][2].get<float>();
				}
				m_CamEntries.push_back(ce);
			}
		}
	}
	catch (...)
	{
		OutputDebugStringA("[SlotEditor] charSlots.json parse hatasi!\n");
		return false;
	}

	OutputDebugStringA("[SlotEditor] charSlots.json yuklendi.\n");
	return true;
}

void HomecEngine::SaveCharSlots()
{
	std::wstring wAssets = m_Renderer->GetAssetsPath();
	std::string assetsPath(wAssets.begin(), wAssets.end());
	std::string path = assetsPath + "/Maps/CharSelect/charSlots.json";

	nlohmann::json j;

	// Slots
	j["slots"] = nlohmann::json::array();
	for (int i = 0; i < (int)m_SlotEntries.size(); i++)
	{
		auto& s = m_SlotEntries[i];
		j["slots"].push_back({
			{"index", i},
			{"position", {s.pos[0], s.pos[1], s.pos[2]}},
			{"rotation", s.rotation},
			{"scale", s.scale}
		});
	}

	// Camera Spots
	j["cameraSpots"] = nlohmann::json::array();
	for (auto& c : m_CamEntries)
	{
		j["cameraSpots"].push_back({
			{"position", {c.pos[0], c.pos[1], c.pos[2]}},
			{"lookAt",   {c.lookAt[0], c.lookAt[1], c.lookAt[2]}}
		});
	}

	// defaultCamera (ilk kamera noktasi) & focusCamera
	j["defaultCamera"] = {
		{"position", {0.0f, 65.0f, -18.0f}},
		{"lookAt",   {0.0f, 55.0f, 0.0f}}
	};
	if (!m_CamEntries.empty())
	{
		auto& c0 = m_CamEntries[0];
		j["defaultCamera"]["position"] = {c0.pos[0], c0.pos[1], c0.pos[2]};
		j["defaultCamera"]["lookAt"]   = {c0.lookAt[0], c0.lookAt[1], c0.lookAt[2]};
	}
	j["focusCamera"] = {
		{"distance", 4.0f},
		{"height", 1.5f},
		{"lerpSpeed", 3.0f}
	};

	std::ofstream out(path);
	if (out.is_open())
	{
		out << j.dump(2);
		OutputDebugStringA("[SlotEditor] charSlots.json kaydedildi.\n");
	}
}

void HomecEngine::DrawSlotEditorUI()
{
	// Edge detection: her zaman güncelle (editör kapalýyken de)
	bool lDown = Input::IsKeyDown(VK_LBUTTON);
	bool lJust = lDown && !m_SlotLClickWas;
	m_SlotLClickWas = lDown;

	bool tabDown = Input::IsKeyDown(VK_TAB);
	bool tabJust = tabDown && !m_SlotTabKeyWas;
	m_SlotTabKeyWas = tabDown;

	bool np2Down = Input::IsKeyDown(VK_NUMPAD2);
	bool np2Just = np2Down && !m_SlotNumPad2Was;
	m_SlotNumPad2Was = np2Down;

	bool np8Down = Input::IsKeyDown(VK_NUMPAD8);
	bool np8Just = np8Down && !m_SlotNumPad8Was;
	m_SlotNumPad8Was = np8Down;

	// NumPad 8/2: secili entrynin Y koordinatini yukari/asagi ayarla (panel kapali olsa bile)
	if (m_SlotEditorSel >= 0 && (np8Just || np2Just))
	{
		bool shiftDown = Input::IsKeyDown(VK_SHIFT);
		float yInc = shiftDown ? 0.1f : 0.5f;
		if (m_SlotEditorTab == 0 && m_SlotEditorSel < (int)m_SlotEntries.size())
		{
			if (np8Just) m_SlotEntries[m_SlotEditorSel].pos[1] += yInc;
			if (np2Just) m_SlotEntries[m_SlotEditorSel].pos[1] -= yInc;
		}
		else if (m_SlotEditorTab == 1 && m_SlotEditorSel < (int)m_CamEntries.size())
		{
			if (np8Just) m_CamEntries[m_SlotEditorSel].pos[1] += yInc;
			if (np2Just) m_CamEntries[m_SlotEditorSel].pos[1] -= yInc;
		}
	}

	if (!m_SlotEditorOpen) return;

	const float PX = 10.0f, PY = 140.0f, PW = 320.0f;
	float panelH = 0.0f;

	if (m_SlotEditorTab == 0)
		panelH = 46.0f + (float)m_SlotEntries.size() * 120.0f + 40.0f;
	else
		panelH = 46.0f + (float)m_CamEntries.size() * 124.0f + 40.0f;

	// Panel background
	m_Renderer->DrawFilledRectUI(PX, PY, PW, panelH, 0.04f, 0.05f, 0.08f, 0.92f);
	m_Renderer->DrawRectUI(PX, PY, PW, panelH, 0.2f, 0.5f, 0.8f, 0.7f);
	m_Renderer->DrawFilledRectUI(PX, PY, 3.0f, panelH, 0.3f, 0.7f, 1.0f, 1.0f);

	// Baslik
	m_Renderer->DrawFilledRectUI(PX + 3.0f, PY, PW - 3.0f, 36.0f, 0.06f, 0.08f, 0.14f, 0.98f);
	m_UI->DrawTextElement(L"CharSelect Slot Editor", PX + 10.0f, PY + 4.0f, 13.0f, 0.3f, 0.7f, 1.0f);
	m_UI->DrawTextElement(L"[J] Kapat  [TAB] Sekme", PX + 10.0f, PY + 20.0f, 10.0f, 0.5f, 0.5f, 0.4f);

	// Tab butonlari
	{
		float tabW = (PW - 3.0f) / 2.0f;
		float t0X = PX + 3.0f;
		float t1X = t0X + tabW;
		float tabY = PY + 36.0f;

		bool s0 = (m_SlotEditorTab == 0);
		bool s1 = (m_SlotEditorTab == 1);

		m_Renderer->DrawFilledRectUI(t0X, tabY, tabW, 24.0f,
			s0 ? 0.15f : 0.06f, s0 ? 0.18f : 0.07f, s0 ? 0.28f : 0.1f, 1.0f);
		m_UI->DrawTextElement(L"SLOTLAR", t0X + 10.0f, tabY + 5.0f, 11.0f,
			0.5f, 0.8f, s0 ? 1.0f : 0.4f);

		m_Renderer->DrawFilledRectUI(t1X, tabY, tabW, 24.0f,
			s1 ? 0.15f : 0.06f, s1 ? 0.18f : 0.07f, s1 ? 0.28f : 0.1f, 1.0f);
		m_UI->DrawTextElement(L"KAMERA", t1X + 10.0f, tabY + 5.0f, 11.0f,
			0.5f, 0.8f, s1 ? 1.0f : 0.4f);

		// Aktif tab altcizgi
		float activeX = s0 ? t0X : t1X;
		m_Renderer->DrawFilledRectUI(activeX, tabY + 22.0f, tabW, 2.0f, 0.3f, 0.7f, 1.0f, 1.0f);

		// Mouse click tab switch
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;
		if (lJust)
		{
			if (mx >= (int)t0X && mx < (int)(t0X + tabW) && my >= (int)tabY && my < (int)(tabY + 24))
				m_SlotEditorTab = 0;
			if (mx >= (int)t1X && mx < (int)(t1X + tabW) && my >= (int)tabY && my < (int)(tabY + 24))
				m_SlotEditorTab = 1;
		}

		// TAB key switch
		if (tabJust)
			m_SlotEditorTab = (m_SlotEditorTab == 0) ? 1 : 0;
	}

	float y = PY + 62.0f;
	const float LX = PX + 8.0f;
	const float BW = PW - 16.0f;
	const float step = 0.5f;
	const float stepFine = 0.1f;
	bool shift = Input::IsKeyDown(VK_SHIFT);
	float inc = shift ? stepFine : step;

	int mx = Input::MouseScreenX;
	int my = Input::MouseScreenY;

	// ===== Tab 0: Slotlar =====
	if (m_SlotEditorTab == 0)
	{
		for (int i = 0; i < (int)m_SlotEntries.size(); i++)
		{
			auto& s = m_SlotEntries[i];
			bool sel = (m_SlotEditorSel == i);
			float bgA = sel ? 0.5f : 0.25f;

			m_Renderer->DrawFilledRectUI(LX, y, BW, 116.0f, 0.06f, 0.07f, 0.1f, bgA);
			if (sel)
				m_Renderer->DrawRectUI(LX, y, BW, 116.0f, 0.3f, 0.7f, 1.0f, 0.6f);

			if (lJust &&
				mx >= (int)LX && mx < (int)(LX + BW) && my >= (int)y && my < (int)(y + 116))
				m_SlotEditorSel = i;

			wchar_t buf[128];
			swprintf_s(buf, L"Slot %d", i);
			m_UI->DrawTextElement(buf, LX + 4.0f, y + 2.0f, 12.0f, 0.3f, 0.8f, 1.0f);

			swprintf_s(buf, L"Pos:  %.1f  %.1f  %.1f", s.pos[0], s.pos[1], s.pos[2]);
			m_UI->DrawTextElement(buf, LX + 4.0f, y + 18.0f, 11.0f, 0.8f, 0.8f, 0.8f);

			swprintf_s(buf, L"Rot: %.1f   Scale: %.3f", s.rotation, s.scale);
			m_UI->DrawTextElement(buf, LX + 4.0f, y + 34.0f, 11.0f, 0.8f, 0.8f, 0.8f);

			if (sel)
			{
				float btnY = y + 50.0f;
				float bx = LX + 4.0f;

				// X -/+
				m_UI->DrawTextElement(L"X", bx, btnY, 10.0f, 1.0f, 0.5f, 0.5f);
				m_Renderer->DrawFilledRectUI(bx + 12.0f, btnY, 18.0f, 16.0f, 0.15f, 0.08f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"-", bx + 16.0f, btnY + 1.0f, 11.0f, 1.0f, 0.4f, 0.4f);
				m_Renderer->DrawFilledRectUI(bx + 32.0f, btnY, 18.0f, 16.0f, 0.08f, 0.15f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"+", bx + 35.0f, btnY + 1.0f, 11.0f, 0.4f, 1.0f, 0.4f);
				if (lJust) {
					if (mx >= (int)(bx+12) && mx < (int)(bx+30) && my >= (int)btnY && my < (int)(btnY+16)) s.pos[0] -= inc;
					if (mx >= (int)(bx+32) && mx < (int)(bx+50) && my >= (int)btnY && my < (int)(btnY+16)) s.pos[0] += inc;
				}

				// Y -/+
				bx += 60.0f;
				m_UI->DrawTextElement(L"Y", bx, btnY, 10.0f, 0.5f, 1.0f, 0.5f);
				m_Renderer->DrawFilledRectUI(bx + 12.0f, btnY, 18.0f, 16.0f, 0.15f, 0.08f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"-", bx + 16.0f, btnY + 1.0f, 11.0f, 1.0f, 0.4f, 0.4f);
				m_Renderer->DrawFilledRectUI(bx + 32.0f, btnY, 18.0f, 16.0f, 0.08f, 0.15f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"+", bx + 35.0f, btnY + 1.0f, 11.0f, 0.4f, 1.0f, 0.4f);
				if (lJust) {
					if (mx >= (int)(bx+12) && mx < (int)(bx+30) && my >= (int)btnY && my < (int)(btnY+16)) s.pos[1] -= inc;
					if (mx >= (int)(bx+32) && mx < (int)(bx+50) && my >= (int)btnY && my < (int)(btnY+16)) s.pos[1] += inc;
				}

				// Z -/+
				bx += 60.0f;
				m_UI->DrawTextElement(L"Z", bx, btnY, 10.0f, 0.5f, 0.5f, 1.0f);
				m_Renderer->DrawFilledRectUI(bx + 12.0f, btnY, 18.0f, 16.0f, 0.15f, 0.08f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"-", bx + 16.0f, btnY + 1.0f, 11.0f, 1.0f, 0.4f, 0.4f);
				m_Renderer->DrawFilledRectUI(bx + 32.0f, btnY, 18.0f, 16.0f, 0.08f, 0.15f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"+", bx + 35.0f, btnY + 1.0f, 11.0f, 0.4f, 1.0f, 0.4f);
				if (lJust) {
					if (mx >= (int)(bx+12) && mx < (int)(bx+30) && my >= (int)btnY && my < (int)(btnY+16)) s.pos[2] -= inc;
					if (mx >= (int)(bx+32) && mx < (int)(bx+50) && my >= (int)btnY && my < (int)(btnY+16)) s.pos[2] += inc;
				}

				// Rot -/+
				bx += 60.0f;
				m_UI->DrawTextElement(L"R", bx, btnY, 10.0f, 1.0f, 0.8f, 0.3f);
				m_Renderer->DrawFilledRectUI(bx + 12.0f, btnY, 18.0f, 16.0f, 0.15f, 0.08f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"-", bx + 16.0f, btnY + 1.0f, 11.0f, 1.0f, 0.4f, 0.4f);
				m_Renderer->DrawFilledRectUI(bx + 32.0f, btnY, 18.0f, 16.0f, 0.08f, 0.15f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"+", bx + 35.0f, btnY + 1.0f, 11.0f, 0.4f, 1.0f, 0.4f);
				if (lJust) {
					if (mx >= (int)(bx+12) && mx < (int)(bx+30) && my >= (int)btnY && my < (int)(btnY+16)) s.rotation -= 15.0f;
					if (mx >= (int)(bx+32) && mx < (int)(bx+50) && my >= (int)btnY && my < (int)(btnY+16)) s.rotation += 15.0f;
				}

				// Scale -/+
				float btnY2 = btnY + 18.0f;
				float bx2 = LX + 4.0f;
				float scaleInc = shift ? 0.001f : 0.005f;
				m_UI->DrawTextElement(L"S", bx2, btnY2, 10.0f, 0.7f, 0.5f, 1.0f);
				m_Renderer->DrawFilledRectUI(bx2 + 12.0f, btnY2, 18.0f, 16.0f, 0.15f, 0.08f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"-", bx2 + 16.0f, btnY2 + 1.0f, 11.0f, 1.0f, 0.4f, 0.4f);
				m_Renderer->DrawFilledRectUI(bx2 + 32.0f, btnY2, 18.0f, 16.0f, 0.08f, 0.15f, 0.08f, 0.9f);
				m_UI->DrawTextElement(L"+", bx2 + 35.0f, btnY2 + 1.0f, 11.0f, 0.4f, 1.0f, 0.4f);
				wchar_t scBuf[64];
				swprintf_s(scBuf, L"%.4f", s.scale);
				m_UI->DrawTextElement(scBuf, bx2 + 58.0f, btnY2 + 2.0f, 10.0f, 0.8f, 0.7f, 1.0f);
				if (lJust) {
					if (mx >= (int)(bx2+12) && mx < (int)(bx2+30) && my >= (int)btnY2 && my < (int)(btnY2+16)) { s.scale -= scaleInc; if (s.scale < 0.001f) s.scale = 0.001f; }
					if (mx >= (int)(bx2+32) && mx < (int)(bx2+50) && my >= (int)btnY2 && my < (int)(btnY2+16)) { s.scale += scaleInc; if (s.scale > 1.0f) s.scale = 1.0f; }
				}

				// Karakterin Konumunu Al butonu
				float capBtnY = btnY2 + 20.0f;
				float capBtnW = BW - 12.0f;
				m_Renderer->DrawFilledRectUI(LX + 4.0f, capBtnY, capBtnW, 18.0f, 0.12f, 0.28f, 0.45f, 0.95f);
				m_Renderer->DrawRectUI(LX + 4.0f, capBtnY, capBtnW, 18.0f, 0.3f, 0.6f, 0.9f, 0.7f);
				m_UI->DrawTextElement(L"\x25CF Karakterin Konumunu Al", LX + 10.0f, capBtnY + 2.0f, 11.0f, 0.4f, 0.85f, 1.0f);
				if (lJust && mx >= (int)(LX + 4) && mx < (int)(LX + 4 + capBtnW) && my >= (int)capBtnY && my < (int)(capBtnY + 18))
				{
					Entity* player = m_Scene ? m_Scene->FindEntityByName("Player") : nullptr;
					if (player)
					{
						auto* ptf = player->GetComponent<TransformComponent>();
						if (ptf)
						{
							s.pos[0] = ptf->Position.x;
							s.pos[1] = ptf->Position.y;
							s.pos[2] = ptf->Position.z;
							s.rotation = XMConvertToDegrees(ptf->Rotation.y);
							SaveCharSlots();
						}
					}
				}
			}

			y += 120.0f;
		}
	}

	// ===== Tab 1: Camera Spots =====
	if (m_SlotEditorTab == 1)
	{
		for (int i = 0; i < (int)m_CamEntries.size(); i++)
		{
			auto& c = m_CamEntries[i];
				bool sel = (m_SlotEditorSel == i);
				float bgA = sel ? 0.5f : 0.25f;

				m_Renderer->DrawFilledRectUI(LX, y, BW, 120.0f, 0.06f, 0.07f, 0.1f, bgA);
				if (sel)
					m_Renderer->DrawRectUI(LX, y, BW, 120.0f, 0.3f, 0.7f, 1.0f, 0.6f);

				if (lJust &&
					mx >= (int)LX && mx < (int)(LX + BW) && my >= (int)y && my < (int)(y + 120))
					m_SlotEditorSel = i;

				wchar_t buf[128];
				swprintf_s(buf, L"CameraSpot %d", i);
			m_UI->DrawTextElement(buf, LX + 4.0f, y + 2.0f, 12.0f, 0.3f, 0.8f, 1.0f);

			swprintf_s(buf, L"Pos:    %.1f  %.1f  %.1f", c.pos[0], c.pos[1], c.pos[2]);
			m_UI->DrawTextElement(buf, LX + 4.0f, y + 18.0f, 11.0f, 0.8f, 0.8f, 0.8f);

			swprintf_s(buf, L"LookAt: %.1f  %.1f  %.1f", c.lookAt[0], c.lookAt[1], c.lookAt[2]);
			m_UI->DrawTextElement(buf, LX + 4.0f, y + 34.0f, 11.0f, 0.8f, 0.8f, 0.8f);

			if (sel)
			{
				// Pos +/- butonlari
				float btnY = y + 52.0f;
				float bx = LX + 4.0f;
				m_UI->DrawTextElement(L"Pos", bx, btnY, 10.0f, 0.7f, 0.7f, 0.3f);
				bx += 24.0f;
				for (int ax = 0; ax < 3; ax++)
				{
					const wchar_t* labels[] = {L"X", L"Y", L"Z"};
					float r = ax == 0 ? 1.0f : 0.5f, g = ax == 1 ? 1.0f : 0.5f, b = ax == 2 ? 1.0f : 0.5f;
					m_UI->DrawTextElement(labels[ax], bx, btnY, 10.0f, r, g, b);
					m_Renderer->DrawFilledRectUI(bx + 12.0f, btnY, 18.0f, 16.0f, 0.15f, 0.08f, 0.08f, 0.9f);
					m_UI->DrawTextElement(L"-", bx + 16.0f, btnY + 1.0f, 11.0f, 1.0f, 0.4f, 0.4f);
					m_Renderer->DrawFilledRectUI(bx + 32.0f, btnY, 18.0f, 16.0f, 0.08f, 0.15f, 0.08f, 0.9f);
					m_UI->DrawTextElement(L"+", bx + 35.0f, btnY + 1.0f, 11.0f, 0.4f, 1.0f, 0.4f);
					if (lJust) {
						if (mx >= (int)(bx+12) && mx < (int)(bx+30) && my >= (int)btnY && my < (int)(btnY+16)) c.pos[ax] -= inc;
						if (mx >= (int)(bx+32) && mx < (int)(bx+50) && my >= (int)btnY && my < (int)(btnY+16)) c.pos[ax] += inc;
					}
					bx += 55.0f;
				}

				// LookAt +/- butonlari
				btnY += 22.0f;
				bx = LX + 4.0f;
				m_UI->DrawTextElement(L"Look", bx, btnY, 10.0f, 0.3f, 0.7f, 0.7f);
				bx += 24.0f;
				for (int ax = 0; ax < 3; ax++)
				{
					const wchar_t* labels[] = {L"X", L"Y", L"Z"};
					float r = ax == 0 ? 1.0f : 0.5f, g = ax == 1 ? 1.0f : 0.5f, b = ax == 2 ? 1.0f : 0.5f;
					m_UI->DrawTextElement(labels[ax], bx, btnY, 10.0f, r, g, b);
					m_Renderer->DrawFilledRectUI(bx + 12.0f, btnY, 18.0f, 16.0f, 0.15f, 0.08f, 0.08f, 0.9f);
					m_UI->DrawTextElement(L"-", bx + 16.0f, btnY + 1.0f, 11.0f, 1.0f, 0.4f, 0.4f);
					m_Renderer->DrawFilledRectUI(bx + 32.0f, btnY, 18.0f, 16.0f, 0.08f, 0.15f, 0.08f, 0.9f);
					m_UI->DrawTextElement(L"+", bx + 35.0f, btnY + 1.0f, 11.0f, 0.4f, 1.0f, 0.4f);
					if (lJust) {
						if (mx >= (int)(bx+12) && mx < (int)(bx+30) && my >= (int)btnY && my < (int)(btnY+16)) c.lookAt[ax] -= inc;
						if (mx >= (int)(bx+32) && mx < (int)(bx+50) && my >= (int)btnY && my < (int)(btnY+16)) c.lookAt[ax] += inc;
					}
					bx += 55.0f;
				}

				// Mevcut Konumu Al butonu
				btnY += 22.0f;
				bx = LX + 4.0f;
				float capW = BW - 12.0f;
				m_Renderer->DrawFilledRectUI(bx, btnY, capW, 18.0f, 0.12f, 0.28f, 0.45f, 0.95f);
				m_Renderer->DrawRectUI(bx, btnY, capW, 18.0f, 0.3f, 0.6f, 0.9f, 0.7f);
				m_UI->DrawTextElement(L"\x25CF Mevcut Konumu Al", bx + 6.0f, btnY + 2.0f, 11.0f, 0.4f, 0.85f, 1.0f);
				if (lJust && mx >= (int)bx && mx < (int)(bx + capW) && my >= (int)btnY && my < (int)(btnY + 18))
				{
					if (m_Scene)
					{
						auto* cam = m_Scene->GetMainCamera();
						if (cam)
						{
							auto* camTf = cam->GetOwner()->GetComponent<TransformComponent>();
							if (camTf)
							{
								c.pos[0] = camTf->Position.x;
								c.pos[1] = camTf->Position.y;
								c.pos[2] = camTf->Position.z;
								XMMATRIX invView = XMMatrixInverse(nullptr, cam->GetView());
								XMFLOAT4X4 inv;
								XMStoreFloat4x4(&inv, invView);
								c.lookAt[0] = camTf->Position.x + inv._31 * 5.0f;
								c.lookAt[1] = camTf->Position.y + inv._32 * 5.0f;
								c.lookAt[2] = camTf->Position.z + inv._33 * 5.0f;
							}
						}
					}
				}
			}

			y += 124.0f;
		}
	}

	// KAYDET butonu
	{
		float btnX = LX;
		float btnW = BW;
		m_Renderer->DrawFilledRectUI(btnX, y + 4.0f, btnW, 28.0f, 0.08f, 0.25f, 0.08f, 0.95f);
		m_Renderer->DrawRectUI(btnX, y + 4.0f, btnW, 28.0f, 0.2f, 0.8f, 0.2f, 0.7f);
		m_UI->DrawTextElement(L"KAYDET (charSlots.json)", btnX + 60.0f, y + 10.0f, 13.0f, 0.3f, 1.0f, 0.3f);

		if (lJust &&
			mx >= (int)btnX && mx < (int)(btnX + btnW) && my >= (int)(y + 4) && my < (int)(y + 32))
		{
			SaveCharSlots();
		}
	}

	// SHIFT ipucu
	m_UI->DrawTextElement(L"SHIFT: ince ayar  |  NumPad 8/2: Y yukari/asagi", PX + 10.0f, PY + panelH + 4.0f, 10.0f, 0.4f, 0.4f, 0.3f);

	// ===== 3D Viewport: Slot (mor daire + yon oku) & Kamera (mavi ok) =====
	if (m_Scene && m_Scene->GetMainCamera() && m_ViewportW > 0 && m_ViewportH > 0)
	{
		auto* visCam = m_Scene->GetMainCamera();
		XMMATRIX visVP = visCam->GetView() * visCam->GetProjection();

		// --- Slot pozisyonlari: mor yuvarlak + yon oku ---
		for (int si = 0; si < (int)m_SlotEntries.size(); si++)
		{
			auto& slot = m_SlotEntries[si];
			bool isSel = (m_SlotEditorTab == 0 && m_SlotEditorSel == si);

			XMVECTOR slotClip = XMVector4Transform(
				XMVectorSet(slot.pos[0], slot.pos[1], slot.pos[2], 1.0f), visVP);
			float scw = XMVectorGetW(slotClip);
			if (scw < 0.01f) continue;

			float sndx = XMVectorGetX(slotClip) / scw;
			float sndy = XMVectorGetY(slotClip) / scw;
			if (sndx < -1.2f || sndx > 1.2f || sndy < -1.2f || sndy > 1.2f) continue;

			float ssx = (sndx * 0.5f + 0.5f) * (float)m_ViewportW;
			float ssy = (-sndy * 0.5f + 0.5f) * (float)m_ViewportH;

			float circleR = isSel ? 28.0f : 22.0f;
			float thick   = isSel ? 3.0f : 2.0f;
			float alpha   = isSel ? 1.0f : 0.7f;

			// Mor daire ciz
			const int circleSegs = 36;
			float cpxS = 0.0f, cpyS = 0.0f;
			for (int ci = 0; ci <= circleSegs; ci++)
			{
				float ang = (float)ci / (float)circleSegs * XM_2PI;
				float cxS = ssx + cosf(ang) * circleR;
				float cyS = ssy + sinf(ang) * circleR;
				if (ci > 0)
					m_Renderer->DrawLineUI(cpxS, cpyS, cxS, cyS, 0.7f, 0.2f, 0.9f, alpha, thick);
				cpxS = cxS;
				cpyS = cyS;
			}

			// Merkez noktasi
			m_Renderer->DrawFilledRectUI(ssx - 3.0f, ssy - 3.0f, 6.0f, 6.0f, 0.7f, 0.2f, 0.9f, 0.8f);

			// Rotation yon oku (daire icinde)
			float rotRad = slot.rotation * (XM_PI / 180.0f);
			float fwdX = sinf(rotRad);
			float fwdZ = cosf(rotRad);
			float fwdDist = 2.0f;
			XMVECTOR fwdClip = XMVector4Transform(
				XMVectorSet(slot.pos[0] + fwdX * fwdDist, slot.pos[1],
					slot.pos[2] + fwdZ * fwdDist, 1.0f), visVP);
			float fcw = XMVectorGetW(fwdClip);
			if (fcw > 0.01f)
			{
				float fndx = XMVectorGetX(fwdClip) / fcw;
				float fndy = XMVectorGetY(fwdClip) / fcw;
				float fsx = (fndx * 0.5f + 0.5f) * (float)m_ViewportW;
				float fsy = (-fndy * 0.5f + 0.5f) * (float)m_ViewportH;

				float dirSX = fsx - ssx;
				float dirSY = fsy - ssy;
				float dirLen = sqrtf(dirSX * dirSX + dirSY * dirSY);
				if (dirLen > 0.1f)
				{
					float ndirX = dirSX / dirLen;
					float ndirY = dirSY / dirLen;
					float arrowLen = circleR - 4.0f;
					float tipX = ssx + ndirX * arrowLen;
					float tipY = ssy + ndirY * arrowLen;

					// Ok govdesi
					m_Renderer->DrawLineUI(ssx, ssy, tipX, tipY, 1.0f, 0.6f, 1.0f, alpha, thick);

					// Ok ucu
					float headLen = 7.0f;
					float perpX = -ndirY;
					float perpY = ndirX;
					float hbX = tipX - ndirX * headLen;
					float hbY = tipY - ndirY * headLen;
					m_Renderer->DrawLineUI(tipX, tipY, hbX + perpX * 5.0f, hbY + perpY * 5.0f,
						1.0f, 0.6f, 1.0f, alpha, thick);
					m_Renderer->DrawLineUI(tipX, tipY, hbX - perpX * 5.0f, hbY - perpY * 5.0f,
						1.0f, 0.6f, 1.0f, alpha, thick);
				}
			}

			// Slot index etiketi
			wchar_t slotLbl[16];
			swprintf_s(slotLbl, L"S%d", si);
			m_UI->DrawTextElement(slotLbl, ssx - 8.0f, ssy + circleR + 4.0f, 12.0f,
				0.8f, 0.4f, 1.0f, alpha);
		}

		// --- Kamera pozisyonlari: mavi baklava + ok ---
		for (int ci = 0; ci < (int)m_CamEntries.size(); ci++)
		{
			auto& camE = m_CamEntries[ci];
			bool isSel = (m_SlotEditorTab == 1 && m_SlotEditorSel == ci);

			XMVECTOR camClip = XMVector4Transform(
				XMVectorSet(camE.pos[0], camE.pos[1], camE.pos[2], 1.0f), visVP);
			float ccw = XMVectorGetW(camClip);
			if (ccw < 0.01f) continue;

			float cndx = XMVectorGetX(camClip) / ccw;
			float cndy = XMVectorGetY(camClip) / ccw;
			if (cndx < -1.2f || cndx > 1.2f || cndy < -1.2f || cndy > 1.2f) continue;

			float csx = (cndx * 0.5f + 0.5f) * (float)m_ViewportW;
			float csy = (-cndy * 0.5f + 0.5f) * (float)m_ViewportH;

			float thick   = isSel ? 3.5f : 2.0f;
			float alpha   = isSel ? 1.0f : 0.7f;
			float dotSize = isSel ? 10.0f : 7.0f;

			// Mavi baklava (diamond)
			m_Renderer->DrawLineUI(csx, csy - dotSize, csx + dotSize, csy,
				0.2f, 0.6f, 1.0f, alpha, thick);
			m_Renderer->DrawLineUI(csx + dotSize, csy, csx, csy + dotSize,
				0.2f, 0.6f, 1.0f, alpha, thick);
			m_Renderer->DrawLineUI(csx, csy + dotSize, csx - dotSize, csy,
				0.2f, 0.6f, 1.0f, alpha, thick);
			m_Renderer->DrawLineUI(csx - dotSize, csy, csx, csy - dotSize,
				0.2f, 0.6f, 1.0f, alpha, thick);
			m_Renderer->DrawFilledRectUI(csx - 3.0f, csy - 3.0f, 6.0f, 6.0f,
				0.3f, 0.7f, 1.0f, alpha);

			// lookAt yonune ok ciz
			XMVECTOR lookClip = XMVector4Transform(
				XMVectorSet(camE.lookAt[0], camE.lookAt[1], camE.lookAt[2], 1.0f), visVP);
			float lcw = XMVectorGetW(lookClip);
			if (lcw > 0.01f)
			{
				float lndx = XMVectorGetX(lookClip) / lcw;
				float lndy = XMVectorGetY(lookClip) / lcw;
				float lsx = (lndx * 0.5f + 0.5f) * (float)m_ViewportW;
				float lsy = (-lndy * 0.5f + 0.5f) * (float)m_ViewportH;

				float adx = lsx - csx;
				float ady = lsy - csy;
				float adist = sqrtf(adx * adx + ady * ady);
				if (adist > 1.0f)
				{
					float maxLen = isSel ? 65.0f : 50.0f;
					float drawLen = (adist > maxLen) ? maxLen : adist;
					float ndx2 = adx / adist;
					float ndy2 = ady / adist;
					float endX = csx + ndx2 * drawLen;
					float endY = csy + ndy2 * drawLen;

					// Ok govdesi
					m_Renderer->DrawLineUI(csx, csy, endX, endY,
						0.2f, 0.6f, 1.0f, alpha, thick);

					// Ok ucu
					float headLen = 9.0f;
					float perpX = -ndy2;
					float perpY = ndx2;
					float abX = endX - ndx2 * headLen;
					float abY = endY - ndy2 * headLen;
					m_Renderer->DrawLineUI(endX, endY, abX + perpX * 6.0f, abY + perpY * 6.0f,
						0.3f, 0.7f, 1.0f, alpha, thick);
					m_Renderer->DrawLineUI(endX, endY, abX - perpX * 6.0f, abY - perpY * 6.0f,
						0.3f, 0.7f, 1.0f, alpha, thick);
				}
			}

			// Kamera index etiketi
			wchar_t camLbl[16];
			swprintf_s(camLbl, L"C%d", ci);
			m_UI->DrawTextElement(camLbl, csx - 8.0f, csy - dotSize - 16.0f, 12.0f,
				0.3f, 0.7f, 1.0f, alpha);
		}
	}
}

// ==================== CharSelect Preview: Kamera Kureleri (3D) ====================

void HomecEngine::DrawCameraSpheres()
{
	if (!m_Renderer || m_CamEntries.empty() || !m_Scene) return;

	auto* cam = m_Scene->GetMainCamera();
	if (!cam) return;

	XMMATRIX vpMat = cam->GetView() * cam->GetProjection();

	for (int ci = 0; ci < (int)m_CamEntries.size(); ci++)
	{
		auto& camE = m_CamEntries[ci];
		bool isSel = (m_SlotEditorTab == 1 && m_SlotEditorSel == ci);

		// --- Kamera pozisyonunu ekrana project et ---
		XMVECTOR camClip = XMVector4Transform(
			XMVectorSet(camE.pos[0], camE.pos[1], camE.pos[2], 1.0f), vpMat);
		float ccw = XMVectorGetW(camClip);
		if (ccw < 0.01f) continue;

		float cndx = XMVectorGetX(camClip) / ccw;
		float cndy = XMVectorGetY(camClip) / ccw;
		if (cndx < -1.3f || cndx > 1.3f || cndy < -1.3f || cndy > 1.3f) continue;

		float csx = (cndx * 0.5f + 0.5f) * (float)m_ViewportW;
		float csy = (-cndy * 0.5f + 0.5f) * (float)m_ViewportH;

		float alpha = isSel ? 1.0f : 0.7f;
		float thick = isSel ? 3.0f : 2.0f;
		float sphereR = isSel ? 18.0f : 13.0f;

		// --- 3D kure ciz (3 halka: XY, XZ elips, YZ elips) ---
		const int segs = 24;
		// XY halkasi (on cephe)
		for (int si = 0; si < segs; si++)
		{
			float a0 = (float)si / (float)segs * XM_2PI;
			float a1 = (float)(si + 1) / (float)segs * XM_2PI;
			float x0 = csx + cosf(a0) * sphereR, y0 = csy + sinf(a0) * sphereR;
			float x1 = csx + cosf(a1) * sphereR, y1 = csy + sinf(a1) * sphereR;
			m_Renderer->DrawLineUI(x0, y0, x1, y1, 0.2f, 0.6f, 1.0f, alpha, thick);
		}
		// XZ elipsi (yatay)
		for (int si = 0; si < segs; si++)
		{
			float a0 = (float)si / (float)segs * XM_2PI;
			float a1 = (float)(si + 1) / (float)segs * XM_2PI;
			float x0 = csx + cosf(a0) * sphereR, y0 = csy + sinf(a0) * sphereR * 0.4f;
			float x1 = csx + cosf(a1) * sphereR, y1 = csy + sinf(a1) * sphereR * 0.4f;
			m_Renderer->DrawLineUI(x0, y0, x1, y1, 0.15f, 0.45f, 0.85f, alpha * 0.6f, thick * 0.7f);
		}
		// YZ elipsi (dikey)
		for (int si = 0; si < segs; si++)
		{
			float a0 = (float)si / (float)segs * XM_2PI;
			float a1 = (float)(si + 1) / (float)segs * XM_2PI;
			float x0 = csx + cosf(a0) * sphereR * 0.4f, y0 = csy + sinf(a0) * sphereR;
			float x1 = csx + cosf(a1) * sphereR * 0.4f, y1 = csy + sinf(a1) * sphereR;
			m_Renderer->DrawLineUI(x0, y0, x1, y1, 0.15f, 0.45f, 0.85f, alpha * 0.6f, thick * 0.7f);
		}

		// Merkez nokta
		m_Renderer->DrawFilledRectUI(csx - 3.0f, csy - 3.0f, 6.0f, 6.0f, 0.3f, 0.7f, 1.0f, alpha);

		// --- LookAt yonune ok ciz ---
		XMVECTOR lookClip = XMVector4Transform(
			XMVectorSet(camE.lookAt[0], camE.lookAt[1], camE.lookAt[2], 1.0f), vpMat);
		float lcw = XMVectorGetW(lookClip);
		if (lcw > 0.01f)
		{
			float lndx = XMVectorGetX(lookClip) / lcw;
			float lndy = XMVectorGetY(lookClip) / lcw;
			float lsx = (lndx * 0.5f + 0.5f) * (float)m_ViewportW;
			float lsy = (-lndy * 0.5f + 0.5f) * (float)m_ViewportH;

			float adx = lsx - csx;
			float ady = lsy - csy;
			float adist = sqrtf(adx * adx + ady * ady);
			if (adist > 1.0f)
			{
				float maxLen = isSel ? 80.0f : 55.0f;
				float drawLen = (adist > maxLen) ? maxLen : adist;
				float ndx2 = adx / adist;
				float ndy2 = ady / adist;
				float endX = csx + ndx2 * drawLen;
				float endY = csy + ndy2 * drawLen;

				m_Renderer->DrawLineUI(csx, csy, endX, endY, 0.3f, 0.8f, 1.0f, alpha, thick);

				float headLen = 9.0f;
				float perpX = -ndy2;
				float perpY = ndx2;
				float abX = endX - ndx2 * headLen;
				float abY = endY - ndy2 * headLen;
				m_Renderer->DrawLineUI(endX, endY, abX + perpX * 6.0f, abY + perpY * 6.0f,
					0.3f, 0.8f, 1.0f, alpha, thick);
				m_Renderer->DrawLineUI(endX, endY, abX - perpX * 6.0f, abY - perpY * 6.0f,
					0.3f, 0.8f, 1.0f, alpha, thick);
			}
		}

		// Kamera etiket
		wchar_t camLbl2[32];
		const wchar_t* spotNames[] = { L"Genel", L"Olusturma", L"Yedek" };
		const wchar_t* name = (ci < 3) ? spotNames[ci] : L"Cam";
		swprintf_s(camLbl2, L"C%d %s", ci, name);
		m_UI->DrawTextElement(camLbl2, csx - 30.0f, csy - sphereR - 18.0f, 12.0f,
			0.3f, 0.8f, 1.0f, alpha);
	}
}

// ==================== Slot Preview: Ana sahneye hunter modelleri ekle ====================

void HomecEngine::SpawnSlotPreviewsInScene()
{
	if (!m_Renderer || !m_Scene || m_SlotEntries.empty()) return;

	ClearSlotPreviews();

	std::wstring wAssets = m_Renderer->GetAssetsPath();
	std::string assetsPath(wAssets.begin(), wAssets.end());
	std::string modelPath = assetsPath + "/Models/hunter/hunter.fbx";
	std::string idlePath  = assetsPath + "/Models/hunter/idle.fbx";

	for (int i = 0; i < (int)m_SlotEntries.size(); i++)
	{
		auto& se = m_SlotEntries[i];

		auto* model = new Renderer::Model();
		if (!model->LoadFromFile(modelPath, m_Renderer->GetDevice()))
		{
			delete model;
			OutputDebugStringA(("[SlotPreview] Model yuklenemedi slot " + std::to_string(i) + "\n").c_str());
			continue;
		}

		model->LoadAnimFromFile(idlePath, "idle");
		model->SetActiveClip("idle");

		std::string entName = "SlotPreview_" + std::to_string(i);
		auto* entity = new Entity(entName);

		auto* tf = entity->AddComponent<TransformComponent>();
		tf->Position = { se.pos[0], se.pos[1], se.pos[2] };
		tf->Rotation = { 0.0f, se.rotation, 0.0f };
		tf->Scale    = { se.scale, se.scale, se.scale };

		auto* rc = entity->AddComponent<RenderComponent>();
		rc->SetModel(model);

		m_Scene->AddEntity(entity);
		m_SlotPreviews.push_back({ entity, model });

		OutputDebugStringA(("[SlotPreview] Hunter slot " + std::to_string(i) +
			" pos=(" + std::to_string(se.pos[0]) + "," +
			std::to_string(se.pos[1]) + "," +
			std::to_string(se.pos[2]) + ")\n").c_str());
	}

	OutputDebugStringA(("[SlotPreview] " + std::to_string(m_SlotPreviews.size()) + " preview model yuklendi.\n").c_str());
}

void HomecEngine::ClearSlotPreviews()
{
	for (auto& sp : m_SlotPreviews)
	{
		if (sp.entity && m_Scene)
			m_Scene->RemoveEntity(sp.entity);  // RemoveEntity deletes entity + components
		delete sp.model;  // model is not owned by RenderComponent
	}
	m_SlotPreviews.clear();
}

void HomecEngine::SyncSlotPreviewTransforms()
{
	for (int i = 0; i < (int)m_SlotPreviews.size() && i < (int)m_SlotEntries.size(); i++)
	{
		auto& sp = m_SlotPreviews[i];
		auto& se = m_SlotEntries[i];
		if (!sp.entity) continue;

		auto* tf = sp.entity->GetComponent<TransformComponent>();
		if (tf)
		{
			tf->Position = { se.pos[0], se.pos[1], se.pos[2] };
			tf->Rotation = { 0.0f, se.rotation, 0.0f };
			tf->Scale    = { se.scale, se.scale, se.scale };
		}
	}
}

