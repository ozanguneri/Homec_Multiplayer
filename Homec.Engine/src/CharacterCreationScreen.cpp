#include "Homec/Engine/CharacterCreationScreen.h"
#include "Homec/Engine/CharSelectScene.h"
#include "Homec/Engine/UISystem.h"
#include "Homec/Engine/HttpClient.h"
#include "Homec/Engine/Input.h"
#include "Homec/Engine/Scene.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/CameraComponent.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"

#include <nlohmann/json.hpp>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <filesystem>

using namespace Homec::Engine;
using namespace Homec::Renderer;
using namespace DirectX;
using json = nlohmann::json;

namespace
{
    std::string ToLowerCopy(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return value;
    }

    std::string CharacterAssetFolderName(const std::string& modelFolder)
    {
        const std::string lower = ToLowerCopy(modelFolder);
        if (lower == "warrior") return "Warrior";
        if (lower == "hunter") return "Hunter";
        if (lower == "mage") return "Mage";
        if (lower == "priest") return "Priest";
        return "Hunter";
    }

    std::string ResolveCharacterBaseFilePath(const std::string& assetsPath,
                                             const std::string& modelFolder,
                                             const std::string& fileName)
    {
        const std::filesystem::path assetsRoot(assetsPath);
        const std::filesystem::path direct =
            assetsRoot / "Characters" / CharacterAssetFolderName(modelFolder) / "Base" / fileName;
        if (std::filesystem::exists(direct))
            return direct.string();

        const std::filesystem::path legacy =
            assetsRoot / "Models" / ToLowerCopy(modelFolder) / fileName;
        if (std::filesystem::exists(legacy))
            return legacy.string();

        return direct.string();
    }
}

// ==================== Lifecycle ====================

CharacterCreationScreen::~CharacterCreationScreen()
{
    Shutdown();
}

bool CharacterCreationScreen::Initialize(DX11Renderer* renderer, UISystem* ui,
                                         int viewportW, int viewportH,
                                         int serverId,
                                         const std::string& jwtToken,
                                         const std::string& apiBaseUrl)
{
    m_Renderer   = renderer;
    m_UI         = ui;
    m_ViewportW  = viewportW;
    m_ViewportH  = viewportH;
    m_ServerId   = serverId;
    m_JwtToken   = jwtToken;
    m_ApiBaseUrl = apiBaseUrl;
    m_Result     = CreationResult::None;
    m_Timer      = 0.0f;
    m_NameInput.clear();
    m_ClassIndex = 0;
    m_HairIndex  = 0;
    m_ArmorIndex = 0;

    // CharSelect haritasini 3D arka plan olarak olustur
    m_CharSelectScene = new CharSelectScene();
    if (m_CharSelectScene->Initialize(renderer, viewportW, viewportH, "CharSelect"))
    {
        m_OwnsCharSelectScene = true;

        // Ilk slotta preview entity olustur
        if (m_CharSelectScene->GetSlotCount() > 0)
        {
            m_CreationSlotIndex = 0;
            const auto& slot = m_CharSelectScene->GetSlot(0);

            m_PreviewEntity = new Entity("CreationPreview");
            auto* tf = m_PreviewEntity->AddComponent<TransformComponent>();
            tf->Position = slot.Position;
            tf->Rotation = { 0.0f, slot.Rotation, 0.0f };
            tf->Scale    = { slot.Scale, slot.Scale, slot.Scale };
            m_PreviewEntity->AddComponent<RenderComponent>();
            m_CharSelectScene->GetScene()->AddEntity(m_PreviewEntity);
        }

        // Varsayilan kamera noktasina odakla
        if (m_CharSelectScene->GetCameraSpotCount() > 1)
            m_CharSelectScene->FocusOnCameraSpot(1);

        OutputDebugStringA("[CharacterCreation] CharSelect haritasi yuklendi.\n");
    }
    else
    {
        OutputDebugStringA("[CharacterCreation] CharSelect haritasi yuklenemedi!\n");
        delete m_CharSelectScene;
        m_CharSelectScene     = nullptr;
        m_OwnsCharSelectScene = false;
    }

    RefreshPreviewModel();

    return true;
}

void CharacterCreationScreen::Shutdown()
{
    // CharSelectScene'deki preview entity'yi kaldir
    // Not: Scene::RemoveEntity entity'yi siler, ayrica delete yapmiyoruz
    if (m_PreviewEntity && m_CharSelectScene)
    {
        if (auto* scene = m_CharSelectScene->GetScene())
            scene->RemoveEntity(m_PreviewEntity);
        m_PreviewEntity = nullptr;
    }

    delete m_PreviewModel;
    m_PreviewModel = nullptr;

    // Kendi olusturdugumuz CharSelectScene'i temizle
    if (m_OwnsCharSelectScene && m_CharSelectScene)
    {
        m_CharSelectScene->Shutdown();
        delete m_CharSelectScene;
    }

    m_PreviewEntity  = nullptr;
    m_CharSelectScene     = nullptr;
    m_OwnsCharSelectScene = false;
}

// ==================== 3D Preview ====================

void CharacterCreationScreen::SetCharSelectScene(CharSelectScene* scene, int cameraSpotIndex, int slotIndex)
{
    // Eski preview entity'yi temizle
    // Not: Scene::RemoveEntity entity'yi siler, ayrica delete yapmiyoruz
    if (m_PreviewEntity && m_CharSelectScene)
    {
        if (auto* s = m_CharSelectScene->GetScene())
            s->RemoveEntity(m_PreviewEntity);
        m_PreviewEntity = nullptr;
    }
    delete m_PreviewModel;
    m_PreviewModel = nullptr;

    // Kendi olusturdugumuz ChampScene varsa sil
    if (m_OwnsCharSelectScene && m_CharSelectScene)
    {
        m_CharSelectScene->Shutdown();
        delete m_CharSelectScene;
    }

    m_CharSelectScene        = scene;
    m_CharSelectCamSpot      = cameraSpotIndex;
    m_CreationSlotIndex = slotIndex;
    m_OwnsCharSelectScene    = false;

    if (m_CharSelectScene && m_CharSelectScene->GetCameraSpotCount() > m_CharSelectCamSpot)
        m_CharSelectScene->FocusOnCameraSpot(m_CharSelectCamSpot);

    // charSlots.json'dan slot pozisyonunu kullanarak preview karakteri ChampScene'e yerlestir
    if (m_CharSelectScene && m_CreationSlotIndex >= 0 && m_CreationSlotIndex < m_CharSelectScene->GetSlotCount())
    {
        const auto& slot = m_CharSelectScene->GetSlot(m_CreationSlotIndex);

        m_PreviewEntity = new Entity("CreationPreview");
        auto* tf = m_PreviewEntity->AddComponent<TransformComponent>();
        tf->Position = slot.Position;
        tf->Rotation = { 0.0f, slot.Rotation, 0.0f };
        tf->Scale    = { slot.Scale, slot.Scale, slot.Scale };
        m_PreviewEntity->AddComponent<RenderComponent>();

        m_CharSelectScene->GetScene()->AddEntity(m_PreviewEntity);

        // Modeli yukle
        RefreshPreviewModel();

        OutputDebugStringA(("[CharacterCreation] charSlots.json slot " + std::to_string(m_CreationSlotIndex) +
            " kullaniliyor, pos=(" + std::to_string(slot.Position.x) + "," +
            std::to_string(slot.Position.y) + "," + std::to_string(slot.Position.z) + ")\n").c_str());
    }
}

void CharacterCreationScreen::RefreshPreviewModel()
{
    if (!m_PreviewEntity || !m_Renderer || !m_CharSelectScene) return;

    CharacterClass cls = static_cast<CharacterClass>(m_ClassIndex);

    std::string modelFolder;
    switch (cls)
    {
    case CharacterClass::Warrior: modelFolder = "warrior"; break;
    case CharacterClass::Hunter:  modelFolder = "hunter"; break;
    case CharacterClass::Priest:  modelFolder = "priest"; break;
    case CharacterClass::Mage:    modelFolder = "mage"; break;
    default:                      modelFolder = "hunter"; break;
    }

    std::wstring wAssets = m_Renderer->GetAssetsPath();
    std::string assetsPath(wAssets.begin(), wAssets.end());
    std::string modelPath = ResolveCharacterBaseFilePath(assetsPath, modelFolder, "T-Pose.fbx");
    std::string idlePath  = ResolveCharacterBaseFilePath(assetsPath, modelFolder, "Idle.fbx");

    auto* newModel = new Model();
    if (newModel->LoadFromFile(modelPath, m_Renderer->GetDevice()))
    {
        if (!idlePath.empty())
        {
            newModel->LoadAnimFromFile(idlePath, "idle");
            newModel->SetActiveClip("idle");
        }

        delete m_PreviewModel;
        m_PreviewModel = newModel;

        auto* rc = m_PreviewEntity->GetComponent<RenderComponent>();
        if (rc) rc->SetModel(m_PreviewModel);

        OutputDebugStringA(("[CharacterCreation] Preview model yuklendi: " + modelPath + "\n").c_str());
    }
    else
    {
        delete newModel;
        OutputDebugStringA(("[CharacterCreation] Preview model yuklenemedi: " + modelPath + "\n").c_str());
    }
}

// ==================== Input ====================

void CharacterCreationScreen::OnChar(wchar_t ch)
{
    if (!m_NameFieldFocused) return;
    if (ch < 32) return;   // control characters

    if (m_NameInput.size() < 16)
        m_NameInput += ch;
}

void CharacterCreationScreen::OnBackspace()
{
    if (m_NameFieldFocused && !m_NameInput.empty())
        m_NameInput.pop_back();
}

void CharacterCreationScreen::OnEnter()
{
    SubmitCharacter();
}

// ==================== Submit ====================

void CharacterCreationScreen::SubmitCharacter()
{
    // Validate name
    if (m_NameInput.size() < 2)
    {
        m_ErrorMsg   = L"Karakter adi en az 2 harf olmali!";
        m_ErrorTimer = 3.0f;
        return;
    }

    m_CharInfo.name      = m_NameInput;
    m_CharInfo.charClass = static_cast<CharacterClass>(m_ClassIndex);
    m_CharInfo.level     = 1;
    m_CharInfo.appearance.hairStyle = m_HairIndex;

    // Send to server
    HttpClient http;
    http.SetBaseUrl(m_ApiBaseUrl);

    json body;
    body["name"]     = std::string(m_NameInput.begin(), m_NameInput.end());
    body["serverId"] = m_ServerId;

    auto response = http.Post("/api/character/create", body.dump(), m_JwtToken);
    if (response.Success && response.StatusCode == 200)
    {
        try
        {
            auto j = json::parse(response.Body);
            m_CharInfo.characterId = j.value("characterId", 0);
        }
        catch (...) {}
    }
    else
    {
        // Parse error message from server
        std::string serverError;
        try
        {
            auto j = json::parse(response.Body);
            if (j.contains("error") && j["error"].is_string())
                serverError = j["error"].get<std::string>();
            else if (j.contains("message") && j["message"].is_string())
                serverError = j["message"].get<std::string>();
        }
        catch (...) {}

        if (!serverError.empty())
        {
            m_ErrorMsg = std::wstring(serverError.begin(), serverError.end());
        }
        else
        {
            m_ErrorMsg = L"Karakter olusturulamadi! Sunucuya baglanilamadi.";
        }
        m_ErrorTimer = 3.0f;

        OutputDebugStringA(("[CharacterCreation] Sunucu hatasi: " + std::to_string(response.StatusCode) + "\n").c_str());
        return;
    }

    m_Result = CreationResult::Confirmed;
}

// ==================== Update ====================

void CharacterCreationScreen::Update(float deltaTime)
{
    m_Timer += deltaTime;

    if (m_ErrorTimer > 0.0f)
        m_ErrorTimer -= deltaTime;

    // CharSelect sahnesini ve animasyonu guncelle
    if (m_CharSelectScene)
    {
        m_CharSelectScene->Update(deltaTime);
        if (m_PreviewModel && m_Renderer)
            m_PreviewModel->UpdateAnimation(deltaTime, m_Renderer->GetContext());
    }

    // Mouse interaction
    Input::UpdateMouseDelta(Input::OwnerWindow);
    int mx = Input::MouseScreenX;
    int my = Input::MouseScreenY;

    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    // Right-side panel position
    float panelX = W * 0.60f;

    if (Input::MouseLButtonJustPressed)
    {
        // Class selection buttons
        float classY = H * 0.18f;
        float classBtnW = 130.0f;
        float classBtnH = 38.0f;
        int classCount = static_cast<int>(CharacterClass::Count);
        for (int i = 0; i < classCount; i++)
        {
            float bx = panelX + 20.0f + i * (classBtnW + 12.0f);
            if (mx >= (int)bx && mx < (int)(bx + classBtnW) &&
                my >= (int)classY && my < (int)(classY + classBtnH))
            {
                if (m_ClassIndex != i)
                {
                    m_ClassIndex = i;
                    RefreshPreviewModel();
                }
                break;
            }
        }

        // Hair style arrows
        float hairY = H * 0.34f;
        float arrowW = 36.0f;
        float arrowH = 30.0f;
        float hairLabelX = panelX + 20.0f;

        // Left arrow
        float leftArrowX = hairLabelX + 110.0f;
        if (mx >= (int)leftArrowX && mx < (int)(leftArrowX + arrowW) &&
            my >= (int)hairY && my < (int)(hairY + arrowH))
        {
            m_HairIndex = (m_HairIndex - 1 + HAIR_STYLE_COUNT) % HAIR_STYLE_COUNT;
        }

        // Right arrow
        float rightArrowX = leftArrowX + arrowW + 50.0f;
        if (mx >= (int)rightArrowX && mx < (int)(rightArrowX + arrowW) &&
            my >= (int)hairY && my < (int)(hairY + arrowH))
        {
            m_HairIndex = (m_HairIndex + 1) % HAIR_STYLE_COUNT;
        }

        // Armor set arrows
        float armorY = H * 0.42f;
        float armorLeftX = hairLabelX + 110.0f;
        if (mx >= (int)armorLeftX && mx < (int)(armorLeftX + arrowW) &&
            my >= (int)armorY && my < (int)(armorY + arrowH))
        {
            m_ArmorIndex = (m_ArmorIndex - 1 + ARMOR_SET_COUNT) % ARMOR_SET_COUNT;
        }

        float armorRightX = armorLeftX + arrowW + 50.0f;
        if (mx >= (int)armorRightX && mx < (int)(armorRightX + arrowW) &&
            my >= (int)armorY && my < (int)(armorY + arrowH))
        {
            m_ArmorIndex = (m_ArmorIndex + 1) % ARMOR_SET_COUNT;
        }

        // Name field focus
        float nameY = H * 0.09f;
        float nameW = W * 0.32f;
        float nameH = 36.0f;
        if (mx >= (int)(panelX + 20.0f) && mx < (int)(panelX + 20.0f + nameW) &&
            my >= (int)nameY && my < (int)(nameY + nameH))
        {
            m_NameFieldFocused = true;
        }
        else
        {
            m_NameFieldFocused = false;
        }

        // Action buttons
        float btnW = 150.0f;
        float btnH = 42.0f;
        float btnY = H * 0.85f;

        // Create button
        float createX = panelX + 20.0f;
        if (mx >= (int)createX && mx < (int)(createX + btnW) &&
            my >= (int)btnY && my < (int)(btnY + btnH))
        {
            SubmitCharacter();
            return;
        }

        // Back button
        float backX = createX + btnW + 20.0f;
        if (mx >= (int)backX && mx < (int)(backX + btnW) &&
            my >= (int)btnY && my < (int)(btnY + btnH))
        {
            m_Result = CreationResult::Cancelled;
            return;
        }
    }
}

// ==================== Draw ====================

void CharacterCreationScreen::Draw()
{
    if (!m_Renderer || !m_UI) return;

    m_Renderer->BeginFrame(0.02f, 0.02f, 0.05f);

    // 3D preview - CharSelect haritasi arka plan
    if (m_CharSelectScene)
    {
        m_Renderer->PrepareScene();
        m_CharSelectScene->Draw();
    }

    // UI overlay
    m_UI->Begin();

    DrawBackground();

    // Title
    float W = (float)m_ViewportW;
    m_UI->DrawTextElement(L"KARAKTER OLUSTURMA",
        W * 0.5f - 145.0f, 15.0f, 30.0f, 0.95f, 0.78f, 0.18f);

    DrawNameInput();
    DrawClassSelection();
    DrawAppearanceOptions();
    DrawActionButtons();

    // Error message
    if (m_ErrorTimer > 0.0f)
    {
        float alpha = (std::min)(m_ErrorTimer, 1.0f);
        m_UI->DrawTextElement(m_ErrorMsg,
            W * 0.62f + 20.0f, (float)m_ViewportH * 0.80f,
            16.0f, 1.0f, 0.3f, 0.3f, alpha);
    }

    m_UI->End();
    m_Renderer->EndFrame();
}

void CharacterCreationScreen::DrawBackground()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;

    // Right-side panel
    float panelX = W * 0.58f;
    m_Renderer->DrawFilledRectUI(panelX, 0.0f, W - panelX, H, 0.02f, 0.02f, 0.06f, 0.8f);
    m_Renderer->DrawLineUI(panelX, 0.0f, panelX, H, 0.6f, 0.45f, 0.1f, 0.5f, 2.0f);

    // Ambient particles on left (3D area)
    for (int i = 0; i < 5; i++)
    {
        float px = W * (0.05f + 0.1f * i) + 25.0f * sinf(m_Timer * 0.3f + i * 1.3f);
        float py = H * 0.15f + 70.0f * cosf(m_Timer * 0.2f + i * 1.0f);
        float alpha = 0.08f + 0.06f * sinf(m_Timer * 0.35f + (float)i);
        m_Renderer->DrawFilledRectUI(px, py, 2.5f, 2.5f, 0.6f, 0.5f, 0.3f, alpha);
    }
}

void CharacterCreationScreen::DrawNameInput()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;
    float panelX = W * 0.60f;

    float nameY = H * 0.09f;
    float nameW = W * 0.32f;
    float nameH = 36.0f;
    float nx = panelX + 20.0f;

    m_UI->DrawTextElement(L"Karakter Adi", nx, nameY - 22.0f, 14.0f, 0.7f, 0.7f, 0.7f);

    float borderR = m_NameFieldFocused ? 0.8f : 0.3f;
    float borderG = m_NameFieldFocused ? 0.65f : 0.25f;
    float borderB = m_NameFieldFocused ? 0.1f : 0.1f;

    m_Renderer->DrawFilledRectUI(nx, nameY, nameW, nameH, 0.05f, 0.05f, 0.08f, 0.9f);
    m_Renderer->DrawRectUI(nx, nameY, nameW, nameH, borderR, borderG, borderB, 0.8f);

    std::wstring display = m_NameInput;
    if (m_NameFieldFocused)
        display += L"_";

    m_UI->DrawTextElement(display, nx + 10.0f, nameY + 8.0f, 20.0f, 0.95f, 0.9f, 0.7f);
}

void CharacterCreationScreen::DrawClassSelection()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;
    float panelX = W * 0.60f;

    float classY = H * 0.18f;
    m_UI->DrawTextElement(L"Sinif", panelX + 20.0f, classY - 22.0f, 14.0f, 0.7f, 0.7f, 0.7f);

    Input::UpdateMouseDelta(Input::OwnerWindow);
    int mx = Input::MouseScreenX;
    int my = Input::MouseScreenY;

    int classCount = static_cast<int>(CharacterClass::Count);
    float btnW = 130.0f;
    float btnH = 38.0f;

    for (int i = 0; i < classCount; i++)
    {
        float bx = panelX + 20.0f + i * (btnW + 12.0f);
        bool selected = (i == m_ClassIndex);
        bool hovered = (mx >= (int)bx && mx < (int)(bx + btnW) &&
                        my >= (int)classY && my < (int)(classY + btnH));

        float bgR = selected ? 0.2f  : (hovered ? 0.12f : 0.06f);
        float bgG = selected ? 0.15f : (hovered ? 0.10f : 0.05f);
        float bgB = selected ? 0.05f : (hovered ? 0.06f : 0.03f);

        m_Renderer->DrawFilledRectUI(bx, classY, btnW, btnH, bgR, bgG, bgB, 0.9f);
        m_Renderer->DrawRectUI(bx, classY, btnW, btnH,
            selected ? 0.85f : 0.35f,
            selected ? 0.65f : 0.28f,
            selected ? 0.1f  : 0.08f, 0.8f);

        const wchar_t* className = CharacterClassName(static_cast<CharacterClass>(i));
        m_UI->DrawTextElement(className, bx + 20.0f, classY + 10.0f,
                              18.0f, 0.95f, 0.85f, 0.5f);
    }
}

void CharacterCreationScreen::DrawAppearanceOptions()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;
    float panelX = W * 0.60f;

    Input::UpdateMouseDelta(Input::OwnerWindow);
    int mx = Input::MouseScreenX;
    int my = Input::MouseScreenY;

    float arrowW = 36.0f;
    float arrowH = 30.0f;
    float labelX = panelX + 20.0f;

    // --- Hair Style ---
    float hairY = H * 0.34f;
    m_UI->DrawTextElement(L"Sac Stili", labelX, hairY - 22.0f, 14.0f, 0.7f, 0.7f, 0.7f);

    float leftX = labelX + 110.0f;
    bool lHover = (mx >= (int)leftX && mx < (int)(leftX + arrowW) &&
                   my >= (int)hairY && my < (int)(hairY + arrowH));
    m_Renderer->DrawFilledRectUI(leftX, hairY, arrowW, arrowH,
        lHover ? 0.15f : 0.08f, lHover ? 0.12f : 0.06f, lHover ? 0.06f : 0.03f, 0.9f);
    m_Renderer->DrawRectUI(leftX, hairY, arrowW, arrowH, 0.5f, 0.4f, 0.1f, 0.7f);
    m_UI->DrawTextElement(L"<", leftX + 12.0f, hairY + 5.0f, 18.0f, 0.9f, 0.8f, 0.4f);

    std::wstring hairLabel = std::to_wstring(m_HairIndex + 1) + L"/" + std::to_wstring(HAIR_STYLE_COUNT);
    m_UI->DrawTextElement(hairLabel, leftX + arrowW + 10.0f, hairY + 5.0f, 16.0f, 0.8f, 0.8f, 0.8f);

    float rightX = leftX + arrowW + 50.0f;
    bool rHover = (mx >= (int)rightX && mx < (int)(rightX + arrowW) &&
                   my >= (int)hairY && my < (int)(hairY + arrowH));
    m_Renderer->DrawFilledRectUI(rightX, hairY, arrowW, arrowH,
        rHover ? 0.15f : 0.08f, rHover ? 0.12f : 0.06f, rHover ? 0.06f : 0.03f, 0.9f);
    m_Renderer->DrawRectUI(rightX, hairY, arrowW, arrowH, 0.5f, 0.4f, 0.1f, 0.7f);
    m_UI->DrawTextElement(L">", rightX + 12.0f, hairY + 5.0f, 18.0f, 0.9f, 0.8f, 0.4f);

    // --- Armor Set ---
    float armorY = H * 0.42f;
    m_UI->DrawTextElement(L"Zirh Seti", labelX, armorY - 22.0f, 14.0f, 0.7f, 0.7f, 0.7f);

    float aLeftX = labelX + 110.0f;
    bool aLHover = (mx >= (int)aLeftX && mx < (int)(aLeftX + arrowW) &&
                    my >= (int)armorY && my < (int)(armorY + arrowH));
    m_Renderer->DrawFilledRectUI(aLeftX, armorY, arrowW, arrowH,
        aLHover ? 0.15f : 0.08f, aLHover ? 0.12f : 0.06f, aLHover ? 0.06f : 0.03f, 0.9f);
    m_Renderer->DrawRectUI(aLeftX, armorY, arrowW, arrowH, 0.5f, 0.4f, 0.1f, 0.7f);
    m_UI->DrawTextElement(L"<", aLeftX + 12.0f, armorY + 5.0f, 18.0f, 0.9f, 0.8f, 0.4f);

    std::wstring armorLabel = std::to_wstring(m_ArmorIndex + 1) + L"/" + std::to_wstring(ARMOR_SET_COUNT);
    m_UI->DrawTextElement(armorLabel, aLeftX + arrowW + 10.0f, armorY + 5.0f, 16.0f, 0.8f, 0.8f, 0.8f);

    float aRightX = aLeftX + arrowW + 50.0f;
    bool aRHover = (mx >= (int)aRightX && mx < (int)(aRightX + arrowW) &&
                    my >= (int)armorY && my < (int)(armorY + arrowH));
    m_Renderer->DrawFilledRectUI(aRightX, armorY, arrowW, arrowH,
        aRHover ? 0.15f : 0.08f, aRHover ? 0.12f : 0.06f, aRHover ? 0.06f : 0.03f, 0.9f);
    m_Renderer->DrawRectUI(aRightX, armorY, arrowW, arrowH, 0.5f, 0.4f, 0.1f, 0.7f);
    m_UI->DrawTextElement(L">", aRightX + 12.0f, armorY + 5.0f, 18.0f, 0.9f, 0.8f, 0.4f);
}

void CharacterCreationScreen::DrawActionButtons()
{
    float W = (float)m_ViewportW;
    float H = (float)m_ViewportH;
    float panelX = W * 0.60f;

    Input::UpdateMouseDelta(Input::OwnerWindow);
    int mx = Input::MouseScreenX;
    int my = Input::MouseScreenY;

    float btnW = 150.0f;
    float btnH = 42.0f;
    float btnY = H * 0.85f;

    // "Create" button
    {
        float bx = panelX + 20.0f;
        bool hovered = (mx >= (int)bx && mx < (int)(bx + btnW) &&
                        my >= (int)btnY && my < (int)(btnY + btnH));

        m_Renderer->DrawFilledRectUI(bx, btnY, btnW, btnH,
            hovered ? 0.2f : 0.1f, hovered ? 0.35f : 0.2f, hovered ? 0.1f : 0.05f, 0.9f);
        m_Renderer->DrawRectUI(bx, btnY, btnW, btnH, 0.3f, 0.7f, 0.3f, 0.8f);
        m_UI->DrawTextElement(L"Olustur", bx + 35.0f, btnY + 10.0f, 20.0f, 0.3f, 0.95f, 0.3f);
    }

    // "Back" button
    {
        float bx = panelX + 20.0f + btnW + 20.0f;
        bool hovered = (mx >= (int)bx && mx < (int)(bx + btnW) &&
                        my >= (int)btnY && my < (int)(btnY + btnH));

        m_Renderer->DrawFilledRectUI(bx, btnY, btnW, btnH,
            hovered ? 0.2f : 0.1f, hovered ? 0.12f : 0.06f, hovered ? 0.08f : 0.04f, 0.9f);
        m_Renderer->DrawRectUI(bx, btnY, btnW, btnH, 0.6f, 0.35f, 0.1f, 0.8f);
        m_UI->DrawTextElement(L"Geri", bx + 45.0f, btnY + 10.0f, 20.0f, 0.9f, 0.6f, 0.3f);
    }
}
