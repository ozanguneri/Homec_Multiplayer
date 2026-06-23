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
#include "Homec/Engine/MountAttachmentComponent.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/CollisionManager.h"
#include "Homec/Engine/WeaponAttachmentComponent.h"
#include "Homec/Engine/WeaponFlameComponent.h"
#include "Homec/Engine/ModularCharacterComponent.h"
#include "Homec/Engine/DistanceVisibilityManager.h"
#include "Homec/Engine/LoginScreen.h"
#include "Homec/Engine/ServerSelectScreen.h"
#include "Homec/Engine/CharacterSelectScreen.h"
#include "Homec/Engine/CharSelectScene.h"
#include "Homec/Engine/CharacterCreationScreen.h"
#include "Homec/Engine/CharacterData.h"
#include "Homec/Engine/ClientConfig.h"
#include "Homec/Engine/HttpClient.h"
#include "Homec/Engine/NetworkClient.h"
#include "Homec/Engine/RemotePlayerManager.h"
#include "Homec/Engine/PlayerController.h"
#include "Homec/Engine/GameDataManager.h"
#include "Homec/Engine/DisconnectDialog.h"
#include "Homec/Engine/PauseMenu.h"
#include "Homec/Engine/LocalizationManager.h"
#include "Homec/Engine/SettingsMenu.h"
#include "Homec/Engine/SettingsManager.h"
#include "Homec/Engine/GameUIManager.h"
#include "Homec/Engine/LootBoxPanel.h"
#include "Homec/Engine/LootBoxSystem.h"
#include "Homec/Engine/WorldObjectSystem.h"
#include "Homec/Engine/GameUILayoutRuntime.h"
#include "Homec/Engine/MonsterSystem.h"
#include "Homec/Engine/CitizenSystem.h"
#include "Homec/Engine/NpcSystem.h"
#include "Homec/Engine/MonsterSpawner.h"
#include "Homec/Engine/CombatLog.h"
#include "Homec/Engine/GroundDecalSystem.h"
#include "Homec/Engine/SkillSystem.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"
#include "Homec/Renderer/Terrain.h"

#include <DirectXMath.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <functional>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

using namespace Homec::Engine;
using namespace DirectX;
using Microsoft::WRL::ComPtr;

static HWND g_hwnd = nullptr;
static constexpr UINT kHomecAdminOpenSettingsMessage = WM_APP + 73;

template<typename T>
static bool ReadPacketPod(const std::vector<uint8_t>& payload, size_t& offset, T& out)
{
	if (offset + sizeof(T) > payload.size())
		return false;
	std::memcpy(&out, payload.data() + offset, sizeof(T));
	offset += sizeof(T);
	return true;
}

static bool ReadPacketString(const std::vector<uint8_t>& payload, size_t& offset, std::string& out)
{
	uint16_t len = 0;
	if (!ReadPacketPod(payload, offset, len))
		return false;
	if (offset + len > payload.size())
		return false;
	out.assign(reinterpret_cast<const char*>(payload.data() + offset), len);
	offset += len;
	return true;
}

static uint64_t CombineUInt64Parts(uint32_t low, uint32_t high)
{
	return static_cast<uint64_t>(low) | (static_cast<uint64_t>(high) << 32);
}

static std::wstring SurvivalObjectLabel(const WorldObjectSystem::ObjectInfo& info, bool removeIntent)
{
	if (removeIntent)
	{
		if (info.ObjectType == 2)
			return L"Remove Chest";
		if (info.ObjectType == 1)
			return L"Remove Structure";
	}

	if (info.ObjectType == 2)
		return L"Open Chest";
	if (info.ObjectType == 1)
		return L"Built Structure";

	switch (info.TemplateId)
	{
	case 1: return L"Harvest Wood";
	case 2: return L"Break Stone";
	case 3: return L"Gather Fiber";
	default: return L"Harvest Resource";
	}
}

static DirectX::XMFLOAT3 SurvivalObjectAccent(const WorldObjectSystem::ObjectInfo& info)
{
	if (info.ObjectType == 2)
		return { 0.95f, 0.72f, 0.34f };
	if (info.ObjectType == 1)
		return { 0.70f, 0.58f, 0.40f };

	switch (info.TemplateId)
	{
	case 1: return { 0.40f, 0.78f, 0.36f };
	case 2: return { 0.62f, 0.70f, 0.76f };
	case 3: return { 0.50f, 0.86f, 0.48f };
	default: return { 0.72f, 0.78f, 0.86f };
	}
}

namespace
{
    using FrameProfilerClock = std::chrono::steady_clock;

    float FrameProfilerElapsedMs(FrameProfilerClock::time_point begin, FrameProfilerClock::time_point end)
    {
        return std::chrono::duration<float, std::milli>(end - begin).count();
    }
}

static std::wstring Utf8ToWideString(const std::string& value)
{
	if (value.empty()) return L"";

	int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
	if (len <= 0)
		return std::wstring(value.begin(), value.end());

	std::wstring result(static_cast<size_t>(len), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), len);
	return result;
}

static std::string WideStringToUtf8(const std::wstring& value)
{
	if (value.empty()) return "";

	int len = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
	if (len <= 0)
		return std::string(value.begin(), value.end());

	std::string result(static_cast<size_t>(len), '\0');
	WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), len, nullptr, nullptr);
	return result;
}

namespace
{
	static constexpr bool kMinimapBakeMirrorX = true;

	struct BgraImage
	{
		int Width = 0;
		int Height = 0;
		std::vector<unsigned char> Pixels;
	};

	static bool LoadBgraImage(const std::filesystem::path& path, BgraImage& out)
	{
		out = {};
		HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		const bool shouldUninit = SUCCEEDED(co);
		if (co == RPC_E_CHANGED_MODE)
			co = S_OK;
		if (FAILED(co))
			return false;

		ComPtr<IWICImagingFactory> wic;
		HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
			IID_PPV_ARGS(wic.GetAddressOf()));
		if (FAILED(hr))
		{
			if (shouldUninit) CoUninitialize();
			return false;
		}

		ComPtr<IWICBitmapDecoder> decoder;
		hr = wic->CreateDecoderFromFilename(path.wstring().c_str(), nullptr, GENERIC_READ,
			WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf());
		if (FAILED(hr))
		{
			if (shouldUninit) CoUninitialize();
			return false;
		}

		ComPtr<IWICBitmapFrameDecode> frame;
		hr = decoder->GetFrame(0, frame.GetAddressOf());
		if (FAILED(hr))
		{
			if (shouldUninit) CoUninitialize();
			return false;
		}

		UINT w = 0, h = 0;
		frame->GetSize(&w, &h);
		ComPtr<IWICFormatConverter> converter;
		hr = wic->CreateFormatConverter(converter.GetAddressOf());
		if (SUCCEEDED(hr))
		{
			hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA,
				WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
		}
		if (FAILED(hr) || w == 0 || h == 0)
		{
			if (shouldUninit) CoUninitialize();
			return false;
		}

		out.Width = static_cast<int>(w);
		out.Height = static_cast<int>(h);
		out.Pixels.resize(static_cast<size_t>(w) * h * 4);
		hr = converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(out.Pixels.size()), out.Pixels.data());
		if (shouldUninit) CoUninitialize();
		return SUCCEEDED(hr);
	}

	static bool WriteBgraPng(const std::filesystem::path& path, const BgraImage& image)
	{
		if (image.Width <= 0 || image.Height <= 0 || image.Pixels.empty())
			return false;

		std::filesystem::create_directories(path.parent_path());

		HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		const bool shouldUninit = SUCCEEDED(co);
		if (co == RPC_E_CHANGED_MODE)
			co = S_OK;
		if (FAILED(co))
			return false;

		ComPtr<IWICImagingFactory> wic;
		HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
			IID_PPV_ARGS(wic.GetAddressOf()));
		ComPtr<IWICStream> stream;
		if (SUCCEEDED(hr))
			hr = wic->CreateStream(stream.GetAddressOf());
		if (SUCCEEDED(hr))
			hr = stream->InitializeFromFilename(path.wstring().c_str(), GENERIC_WRITE);

		ComPtr<IWICBitmapEncoder> encoder;
		if (SUCCEEDED(hr))
			hr = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf());
		if (SUCCEEDED(hr))
			hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);

		ComPtr<IWICBitmapFrameEncode> frame;
		ComPtr<IPropertyBag2> props;
		if (SUCCEEDED(hr))
			hr = encoder->CreateNewFrame(frame.GetAddressOf(), props.GetAddressOf());
		if (SUCCEEDED(hr))
			hr = frame->Initialize(props.Get());
		if (SUCCEEDED(hr))
			hr = frame->SetSize(static_cast<UINT>(image.Width), static_cast<UINT>(image.Height));
		if (SUCCEEDED(hr))
		{
			WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
			hr = frame->SetPixelFormat(&format);
		}
		if (SUCCEEDED(hr))
			hr = frame->WritePixels(static_cast<UINT>(image.Height),
				static_cast<UINT>(image.Width * 4),
				static_cast<UINT>(image.Pixels.size()),
				const_cast<unsigned char*>(image.Pixels.data()));
		if (SUCCEEDED(hr))
			hr = frame->Commit();
		if (SUCCEEDED(hr))
			hr = encoder->Commit();

		if (shouldUninit) CoUninitialize();
		return SUCCEEDED(hr);
	}

	static void MirrorBgraImageHorizontally(BgraImage& image)
	{
		if (image.Width <= 1 || image.Height <= 0 || image.Pixels.empty())
			return;

		for (int y = 0; y < image.Height; ++y)
		{
			unsigned char* row = image.Pixels.data() + static_cast<size_t>(y) * image.Width * 4;
			for (int x = 0; x < image.Width / 2; ++x)
			{
				unsigned char* left = row + static_cast<size_t>(x) * 4;
				unsigned char* right = row + static_cast<size_t>(image.Width - 1 - x) * 4;
				for (int c = 0; c < 4; ++c)
					std::swap(left[c], right[c]);
			}
		}
	}

	static const unsigned char* SampleTiledBgra(const BgraImage& image, float u, float v)
	{
		if (image.Width <= 0 || image.Height <= 0 || image.Pixels.empty())
			return nullptr;

		u = u - std::floor(u);
		v = v - std::floor(v);
		int x = std::clamp(static_cast<int>(u * image.Width), 0, image.Width - 1);
		int y = std::clamp(static_cast<int>(v * image.Height), 0, image.Height - 1);
		return &image.Pixels[(static_cast<size_t>(y) * image.Width + x) * 4];
	}

	static std::filesystem::path ResolveDecalTexturePath(const std::string& name,
		const std::string& assetsPath,
		const GroundDecalSystem* decalSystem)
	{
		if (name.empty())
			return {};

		if (decalSystem)
		{
			for (int i = 0; i < decalSystem->GetTextureCount(); ++i)
			{
				const auto& tex = decalSystem->GetTexture(i);
				if (tex.name == name && !tex.path.empty())
					return tex.path;
			}
		}

		const std::filesystem::path assets(assetsPath);
		const std::filesystem::path ground = assets / "Textures" / "Ground" / name;
		if (std::filesystem::exists(ground))
			return ground;
		const std::filesystem::path floor = assets / "Textures" / "FloorTiles" / name;
		if (std::filesystem::exists(floor))
			return floor;
		return {};
	}

	static bool RaycastTerrainSurface(
		Homec::Engine::Entity* terrainEntity,
		const Homec::Renderer::Terrain* terrain,
		const DirectX::XMFLOAT3& rayOrigin,
		const DirectX::XMFLOAT3& rayDir,
		DirectX::XMFLOAT3& outPos,
		int steps = 512)
	{
		if (!terrainEntity || !terrain || steps <= 0)
			return false;

		auto* terrainT = terrainEntity->GetComponent<Homec::Engine::TransformComponent>();
		const float offX = terrainT ? terrainT->Position.x : 0.0f;
		const float offY = terrainT ? terrainT->Position.y : 0.0f;
		const float offZ = terrainT ? terrainT->Position.z : 0.0f;

		const float terrainSpanX = (std::max)(1.0f, (terrain->GetWidth() - 1) * terrain->GetWorldScale());
		const float terrainSpanZ = (std::max)(1.0f, (terrain->GetHeight() - 1) * terrain->GetWorldScale());
		const float terrainSpan = (std::max)(terrainSpanX, terrainSpanZ);
		const float verticalReach = std::fabs(rayOrigin.y - offY);
		const float maxDist = (std::max)(terrainSpan * 1.5f, verticalReach + 256.0f);
		const float step = maxDist / static_cast<float>(steps);

		float prevT = 0.0f;
		float prevDelta = 0.0f;
		bool havePrev = false;
		for (int i = 0; i <= steps; ++i)
		{
			const float t = step * static_cast<float>(i);
			const float wx = rayOrigin.x + rayDir.x * t;
			const float wy = rayOrigin.y + rayDir.y * t;
			const float wz = rayOrigin.z + rayDir.z * t;
			const float ty = terrain->GetHeightAtWorld(wx - offX, wz - offZ) + offY;
			const float delta = wy - ty;
			if (delta <= 0.0f)
			{
				float hitT = t;
				if (havePrev && prevDelta > 0.0f)
				{
					float lo = prevT;
					float hi = t;
					for (int refine = 0; refine < 12; ++refine)
					{
						const float mid = (lo + hi) * 0.5f;
						const float mx = rayOrigin.x + rayDir.x * mid;
						const float my = rayOrigin.y + rayDir.y * mid;
						const float mz = rayOrigin.z + rayDir.z * mid;
						const float mty = terrain->GetHeightAtWorld(mx - offX, mz - offZ) + offY;
						if (my <= mty)
							hi = mid;
						else
							lo = mid;
					}
					hitT = hi;
				}

				const float hitX = rayOrigin.x + rayDir.x * hitT;
				const float hitZ = rayOrigin.z + rayDir.z * hitT;
				const float hitY = terrain->GetHeightAtWorld(hitX - offX, hitZ - offZ) + offY;
				outPos = { hitX, hitY, hitZ };
				return true;
			}

			prevT = t;
			prevDelta = delta;
			havePrev = true;
		}

		if (std::fabs(rayDir.y) > 0.0001f)
		{
			const float t = (offY - rayOrigin.y) / rayDir.y;
			if (t >= 0.0f)
			{
				const float wx = rayOrigin.x + rayDir.x * t;
				const float wz = rayOrigin.z + rayDir.z * t;
				const float ty = terrain->GetHeightAtWorld(wx - offX, wz - offZ) + offY;
				outPos = { wx, ty, wz };
				return true;
			}
		}

		return false;
	}

	static bool IsFiniteVec3(const DirectX::XMFLOAT3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	static bool HasValidBounds(const DirectX::XMFLOAT3& minB, const DirectX::XMFLOAT3& maxB)
	{
		return IsFiniteVec3(minB) && IsFiniteVec3(maxB) &&
			minB.x <= maxB.x && minB.y <= maxB.y && minB.z <= maxB.z &&
			minB.x < FLT_MAX && minB.y < FLT_MAX && minB.z < FLT_MAX &&
			maxB.x > -FLT_MAX && maxB.y > -FLT_MAX && maxB.z > -FLT_MAX;
	}

	static bool BuildScreenRay(
		int screenX,
		int screenY,
		int viewportW,
		int viewportH,
		const DirectX::XMMATRIX& viewProjection,
		DirectX::XMFLOAT3& outOrigin,
		DirectX::XMFLOAT3& outDir)
	{
		if (viewportW <= 0 || viewportH <= 0)
			return false;

		const float ndcX = (2.0f * static_cast<float>(screenX) / static_cast<float>(viewportW)) - 1.0f;
		const float ndcY = -(2.0f * static_cast<float>(screenY) / static_cast<float>(viewportH)) + 1.0f;

		const DirectX::XMMATRIX invViewProjection = DirectX::XMMatrixInverse(nullptr, viewProjection);
		const DirectX::XMVECTOR rayNear = DirectX::XMVector3TransformCoord(
			DirectX::XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invViewProjection);
		const DirectX::XMVECTOR rayFar = DirectX::XMVector3TransformCoord(
			DirectX::XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invViewProjection);
		const DirectX::XMVECTOR rayDir = DirectX::XMVector3Normalize(rayFar - rayNear);

		DirectX::XMStoreFloat3(&outOrigin, rayNear);
		DirectX::XMStoreFloat3(&outDir, rayDir);
		return IsFiniteVec3(outOrigin) && IsFiniteVec3(outDir);
	}

	static bool PickModelBounds(
		Homec::Engine::Entity* entity,
		const DirectX::XMFLOAT3& rayOrigin,
		const DirectX::XMFLOAT3& rayDir,
		float& outDistanceSq)
	{
		if (!entity)
			return false;

		auto* transform = entity->GetComponent<Homec::Engine::TransformComponent>();
		auto* render = entity->GetComponent<Homec::Engine::RenderComponent>();
		auto* model = render ? render->GetModel() : nullptr;
		if (!transform || !render || !model)
			return false;

		DirectX::XMFLOAT3 minB = model->GetBoundsMin();
		DirectX::XMFLOAT3 maxB = model->GetBoundsMax();
		if (!HasValidBounds(minB, maxB))
			return false;

		const float extentX = maxB.x - minB.x;
		const float extentY = maxB.y - minB.y;
		const float extentZ = maxB.z - minB.z;
		const float pad = (std::max)({ extentX, extentY, extentZ }) * 0.03f + 0.01f;
		minB.x -= pad; minB.y -= pad; minB.z -= pad;
		maxB.x += pad; maxB.y += pad; maxB.z += pad;

		DirectX::XMMATRIX drawWorld = render->GetDrawWorldMatrix(*transform);
		if (model->MirrorLocalXOnDraw())
			drawWorld = DirectX::XMMatrixScaling(-1.0f, 1.0f, 1.0f) * drawWorld;

		DirectX::XMVECTOR det = DirectX::XMVectorZero();
		const DirectX::XMMATRIX invWorld = DirectX::XMMatrixInverse(&det, drawWorld);
		const float determinant = DirectX::XMVectorGetX(det);
		if (!std::isfinite(determinant) || std::fabs(determinant) <= 1e-20f)
			return false;

		const DirectX::XMVECTOR localOriginV = DirectX::XMVector3TransformCoord(
			DirectX::XMLoadFloat3(&rayOrigin), invWorld);
		DirectX::XMVECTOR localDirV = DirectX::XMVector3TransformNormal(
			DirectX::XMLoadFloat3(&rayDir), invWorld);
		const float localDirLenSq = DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(localDirV));
		if (localDirLenSq <= 0.0000001f)
			return false;
		localDirV = DirectX::XMVector3Normalize(localDirV);

		DirectX::XMFLOAT3 localOrigin{};
		DirectX::XMFLOAT3 localDir{};
		DirectX::XMStoreFloat3(&localOrigin, localOriginV);
		DirectX::XMStoreFloat3(&localDir, localDirV);
		if (!IsFiniteVec3(localOrigin) || !IsFiniteVec3(localDir))
			return false;

		float localT = 0.0f;
		DirectX::XMFLOAT3 localNormal{};
		if (!Homec::Engine::CollisionManager::RayVsAABB(localOrigin, localDir, minB, maxB, localT, localNormal))
			return false;

		const DirectX::XMVECTOR localHit = localOriginV + localDirV * localT;
		const DirectX::XMVECTOR worldHit = DirectX::XMVector3TransformCoord(localHit, drawWorld);
		const DirectX::XMVECTOR delta = worldHit - DirectX::XMLoadFloat3(&rayOrigin);
		outDistanceSq = DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(delta));
		return std::isfinite(outDistanceSq);
	}
}

static float DegToRad(float degrees)
{
	return degrees * (XM_PI / 180.0f);
}

static float RadToDeg(float radians)
{
	return radians * (180.0f / XM_PI);
}

static DirectX::XMFLOAT3 RotateOffsetByTransform(const DirectX::XMFLOAT3& localOffset,
                                                 const DirectX::XMFLOAT3& rotation)
{
	XMMATRIX rot = XMMatrixRotationRollPitchYaw(rotation.x, rotation.y, rotation.z);
	XMVECTOR local = XMLoadFloat3(&localOffset);
	XMVECTOR world = XMVector3TransformNormal(local, rot);
	DirectX::XMFLOAT3 out;
	XMStoreFloat3(&out, world);
	return out;
}

static bool AttachImportedModelCollidersToEntity(Homec::Engine::Entity* entity,
												 const std::string& entName,
												 Homec::Renderer::Model* model,
                                                 float localYawOffsetRadians = 0.0f)
{
	if (!entity || !model || !model->HasColliderNodes())
		return false;

	auto* collider = entity->AddComponent<Homec::Engine::ColliderComponent>();

	for (const auto& cn : model->GetColliderNodes())
	{
		const bool hasMeshGeometry = cn.Vertices.size() >= 3 && cn.Indices.size() >= 3;
		const bool useMeshCollider = hasMeshGeometry && (cn.IsUCX || cn.IsConvex);

		if (useMeshCollider)
		{
			if (cn.IsUCX && !cn.NameMatched)
			{
				OutputDebugStringA(("[HomecEngine][Warning] UCX target did not match a render submesh name; attaching to model entity fallback: " +
					entName + " / " + cn.Name + " -> " + cn.TargetRenderMeshName + "\n").c_str());
			}

			auto& sub = collider->AddConvexMesh(
				cn.Vertices, cn.Indices,
				cn.IsWalkable, cn.BlocksMovement,
				cn.IsUCX, cn.IsConvex);
            sub.LocalRotationOffset.y = localYawOffsetRadians;

			if (cn.IsTrigger)
				sub.LayerMask = Homec::Engine::CollisionLayer::Trigger;
			continue;
		}

		if (cn.HalfExtents.x < 0.001f || cn.HalfExtents.y < 0.001f || cn.HalfExtents.z < 0.001f)
			continue;

		auto& sub = collider->AddBox(cn.HalfExtents, cn.Offset,
			cn.IsWalkable, cn.BlocksMovement);
        sub.LocalRotationOffset.y = localYawOffsetRadians;
		if (cn.IsTrigger)
			sub.LayerMask = Homec::Engine::CollisionLayer::Trigger;
	}

	if (collider->SubColliders.empty())
	{
		entity->RemoveComponent(collider);
		return false;
	}

	if (!entity->HasComponent<Homec::Engine::RigidbodyComponent>())
	{
		auto* rb = entity->AddComponent<Homec::Engine::RigidbodyComponent>();
		rb->IsStatic = true;
		rb->UseGravity = false;
	}

	return true;
}

static std::wstring FormatHorseMountFloat(float value, int decimals = 6)
{
	wchar_t buf[64];
	swprintf_s(buf, L"%.*f", decimals, value);
	std::wstring out = buf;
	while (!out.empty() && out.back() == L'0')
		out.pop_back();
	if (!out.empty() && out.back() == L'.')
		out.pop_back();
	if (out.empty() || out == L"-0")
		out = L"0";
	return out;
}

static bool TryParseHorseMountFloat(std::wstring text, float& outValue)
{
	if (text.empty())
		return false;

	for (wchar_t& ch : text)
	{
		if (ch == L',')
			ch = L'.';
	}

	wchar_t* endPtr = nullptr;
	const float parsed = wcstof(text.c_str(), &endPtr);
	if (endPtr == text.c_str())
		return false;

	while (endPtr && *endPtr != L'\0')
	{
		if (!iswspace(*endPtr))
			return false;
		++endPtr;
	}

	outValue = parsed;
	return true;
}

static bool ReadPacketString(const ServerPacket& pkt, size_t& offset, std::string& out)
{
	if (offset + sizeof(uint16_t) > pkt.Payload.size()) return false;

	uint16_t len = 0;
	std::memcpy(&len, pkt.Payload.data() + offset, sizeof(uint16_t));
	offset += sizeof(uint16_t);
	if (offset + len > pkt.Payload.size()) return false;

	out.assign(reinterpret_cast<const char*>(pkt.Payload.data() + offset), len);
	offset += len;
	return true;
}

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

	const ClientConfig clientConfig = ClientConfig::Load();
	m_ApiBaseUrl = clientConfig.ApiBaseUrl();

	OutputDebugStringA(("[HomecEngine] API URL: " + m_ApiBaseUrl + "\n").c_str());

	m_Renderer = new Renderer::DX11Renderer();
	if (!m_Renderer->Initialize(hwnd, width, height))
		return false;

	// Distance fog defaults: renderer settings (FogSettings) ile baslat.
	// Scene::SetFog* hala calisir ama bu noktadan sonra renderer override
	// olarak kabul edilir; sis runtime'da MutableFogSettings ile degistirilebilir.
	m_Renderer->SetFogSettings(Renderer::FogSettings{});

	m_Scene = new Scene();
	m_Scene->SetViewportSize(width, height);
	m_ViewportW = width;
	m_ViewportH = height;
	m_LastSeenWindowW = width;
	m_LastSeenWindowH = height;

	// Distance visibility manager: kategori bazli mesafe + fade.
	// Settings default'lari (RenderDistanceSettings struct) MMO'su sahnede
	// dengeli baslangic veriyor; runtime'da MutableSettings ile degistirilebilir.
	m_VisibilityMgr = new DistanceVisibilityManager();
	m_Scene->SetVisibilityManager(m_VisibilityMgr);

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

	m_LocalizationManager = new LocalizationManager();
	{
		const std::filesystem::path localizationDir =
			std::filesystem::path(m_Renderer->GetAssetsPath()) / L"Localization";
		if (!m_LocalizationManager->LoadFromDirectory(localizationDir.wstring(), "en"))
		{
			OutputDebugStringA("[HomecEngine] Localization directory could not be loaded, using fallback text.\n");
		}
	}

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

	// ---- Pencere resize tespiti ----
	// WndProc Input::WindowWidth/Height'i WM_SIZE'da gunceller (minimized
	// durumunda dokunmaz). Burada degisikligi yakalayip Renderer'a tek bir
	// OnWindowResize ile bildirelim; iceride backbuffer akisi (host'un
	// sorumlulugu) bozulmadan sadece su RTT'leri yeniden olusur.
	{
		const int w = Input::WindowWidth;
		const int h = Input::WindowHeight;
		if (w > 0 && h > 0 && (w != m_LastSeenWindowW || h != m_LastSeenWindowH))
		{
			m_LastSeenWindowW = w;
			m_LastSeenWindowH = h;
			m_ViewportW = w;
			m_ViewportH = h;
			char buf[96];
			sprintf_s(buf, "[HomecEngine] Host resize detected: %dx%d\n", w, h);
			OutputDebugStringA(buf);
			m_Renderer->OnWindowResize(w, h);
			if (m_Scene)
				m_Scene->SetViewportSize(w, h);
			m_MonsterSelCircle.SetViewport(w, h);
			m_PlayerSelCircle.SetViewport(w, h);
		}
	}

	Input::UpdateMouseDelta(g_hwnd);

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

						if (m_CitizenSystem)
						{
							m_CitizenSystem->Clear();
							m_CitizenSystem->SetRendererAndScene(m_Renderer, m_Scene);
							LoadCitizens();
						}

						if (m_NpcSystem)
						{
							m_NpcSystem->Clear();
							m_NpcSystem->SetRendererAndScene(m_Renderer, m_Scene);
							LoadNpcs();
						}

						// Load decals for this map
						if (m_DecalSystem)
						{
							LoadDecals();
						}

						// CombatSystem: Player entity artik mevcut, InitPlayer cagir
						if (m_CombatSystem)
						{
							Entity* playerEnt = m_Scene ? GetCachedPlayerEntity() : nullptr;
							if (playerEnt)
							{
								auto* rc = playerEnt->GetComponent<RenderComponent>();
								Homec::Renderer::Model* playerModel = rc ? rc->GetModel() : nullptr;
								CharacterClass cls = (m_GameData && m_GameData->IsLoaded())
									? m_GameData->GetClass() : CharacterClass::Hunter;
								m_CombatSystem->InitPlayer(playerEnt, playerModel, cls);
								ApplyLocalPlayerEquipmentVisuals();
								PreloadLocalSkillAnimations();
								if (m_SettingsManager)
									m_SettingsManager->ApplyGameplaySettings();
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

	m_FrameMouseLButtonJustPressed =
		Input::MouseLButtonJustPressed ||
		(Input::IsWindowFocused() && (GetAsyncKeyState(VK_LBUTTON) & 0x0001) != 0);

	const bool profileEnabled = m_FrameProfilerVisible;
	FrameProfilerSnapshot frameProfile{};
	FrameProfilerClock::time_point profileFrameStart{};
	FrameProfilerClock::time_point profileStageStart{};
	if (profileEnabled)
	{
		profileFrameStart = FrameProfilerClock::now();
		profileStageStart = profileFrameStart;
	}
	auto profileMark = [&](float& bucket)
	{
		if (!profileEnabled)
			return;

		auto now = FrameProfilerClock::now();
		bucket += FrameProfilerElapsedMs(profileStageStart, now);
		profileStageStart = now;
	};

	if (m_Scene)
	{
		if (Entity* player = GetCachedPlayerEntity())
		{
			if (auto* pc = player->GetComponent<PlayerController>())
			{
				pc->FlyMode = m_AdminMode;
				pc->TopDownMode = m_AdminTopDownMode;
			}
		}
	}

	const bool adminTopDownHudSuppressed = m_OfflineMode && m_AdminTopDownMode;
	const bool suppressAdminHud = adminTopDownHudSuppressed || !m_GameHudEnabled;
	const bool hudChatActive =
		!suppressAdminHud && m_GameUILayoutRuntime && m_GameUILayoutRuntime->IsChatInputActive();
	const bool hudMouseBlocking =
		!suppressAdminHud && m_GameUILayoutRuntime && m_GameUILayoutRuntime->IsMouseOverVisibleElement();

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
		if (suppressAdminHud)
		{
			if (m_PauseMenu) m_PauseMenu->Hide();
			if (m_SettingsMenu) m_SettingsMenu->Hide();
		}

		bool pauseVisible    = !suppressAdminHud && m_PauseMenu && m_PauseMenu->IsVisible();
		bool settingsVisible = !suppressAdminHud && m_SettingsMenu && m_SettingsMenu->IsVisible();
		menuOpen = pauseVisible || settingsVisible;

		// Use render-scaled mouse coordinates (Input::UpdateMouseDelta already scales)
		float menuMouseX = static_cast<float>(Input::MouseScreenX);
		float menuMouseY = static_cast<float>(Input::MouseScreenY);
		bool  menuLDown  = false;
		if (g_hwnd && GetForegroundWindow() == g_hwnd)
			menuLDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;

		// ESC key logic for menus
		if (!suppressAdminHud && Input::EscJustPressed)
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
		if (!suppressAdminHud && Input::F5JustPressed && Input::IsHotkeyEnabled(VK_F5))
		{
			if (m_PauseMenu)    m_PauseMenu->ReloadLayout();
			if (m_SettingsMenu) m_SettingsMenu->ReloadLayout();
			if (m_GameUILayoutRuntime) m_GameUILayoutRuntime->ReloadLayout();
		}

		// Update menus
		if (!suppressAdminHud && m_SettingsMenu && m_SettingsMenu->IsVisible())
			m_SettingsMenu->Update(menuMouseX, menuMouseY, menuLDown);
		else if (!suppressAdminHud && m_PauseMenu && m_PauseMenu->IsVisible())
			m_PauseMenu->Update(menuMouseX, menuMouseY, menuLDown);
	}

	// Game UI panels (Inventory / Stats) – toggle only when no menu overlay is open
	if (!suppressAdminHud && m_GameUIManager && !menuOpen)
		m_GameUIManager->HandleInput(!hudChatActive);
	if (!suppressAdminHud && m_GameUILayoutRuntime)
		m_GameUILayoutRuntime->HandleInput();
	if (adminTopDownHudSuppressed && m_GameHudEnabled && m_GameUILayoutRuntime)
	{
		const bool extendedMapDown =
			m_GameLayoutHotkeysEnabled &&
			!Input::ConsoleOpen &&
			Input::IsHotkeyEnabled('P') &&
			Input::IsKeyDown('P');
		if (extendedMapDown && !m_AdminExtendedMapKeyWasDown)
			m_GameUILayoutRuntime->ToggleScreen("Extended_Map");
		m_AdminExtendedMapKeyWasDown = extendedMapDown;
	}
	else
	{
		m_AdminExtendedMapKeyWasDown = Input::IsKeyDown('P');
	}

	// --- Monster System Update ---
	if (m_MonsterSystem)
		m_MonsterSystem->Update(deltaTime);
	if (m_LootBoxSystem)
		m_LootBoxSystem->Update(deltaTime);

	// --- R Key Attack (skill-based combat) ---
	if (m_CombatSystem && !menuOpen && !(m_Console && m_Console->IsOpen()) && !hudChatActive)
	{
		bool rDown = Input::IsHotkeyEnabled('R') && Input::IsKeyDown('R');

		if (m_CombatSystem->IsMovingToTarget())
		{
			bool cancelCombatMove = Input::IsKeyDown(VK_RBUTTON);
			for (int vk = 0x08; vk <= 0xFE && !cancelCombatMove; ++vk)
			{
				if (vk == 'R' || vk == VK_LBUTTON || vk == VK_RBUTTON ||
					(vk >= '0' && vk <= '9') ||
					vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU ||
					vk == VK_LSHIFT || vk == VK_RSHIFT ||
					vk == VK_LCONTROL || vk == VK_RCONTROL ||
					vk == VK_LMENU || vk == VK_RMENU)
				{
					continue;
				}

				cancelCombatMove = Input::IsKeyDown(vk);
			}

			if (cancelCombatMove)
				m_CombatSystem->CancelCurrentAction();
		}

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

	if (!m_OfflineMode && m_Network && m_Network->IsConnected() &&
		!menuOpen && !(m_Console && m_Console->IsOpen()) && !hudChatActive)
	{
		const bool foundationDown = Input::IsHotkeyEnabled('V') && Input::IsKeyDown('V');
		const bool chestDown = Input::IsHotkeyEnabled('B') && Input::IsKeyDown('B');
		const bool buildDown = foundationDown || chestDown;
		if (buildDown && !m_SurvivalBuildKeyWasDown)
		{
			Entity* localPlayer = GetCachedPlayerEntity();
			if (localPlayer)
			{
				auto* tf = localPlayer->GetComponent<TransformComponent>();
				if (tf)
				{
					const float yawRad = XMConvertToRadians(tf->Rotation.y);
					const float forwardX = sinf(yawRad);
					const float forwardZ = cosf(yawRad);
					const float placeDistance = 2.5f;
					const float placeX = tf->Position.x + forwardX * placeDistance;
					const float placeY = tf->Position.y;
					const float placeZ = tf->Position.z + forwardZ * placeDistance;
					const uint32_t templateId = chestDown ? 5u : 4u;
					const char* buildName = chestDown ? "chest" : "foundation";
					m_Network->SendBuildPlace(templateId, placeX, placeY, placeZ, tf->Rotation.y);
					OutputDebugStringA(("[Survival] build place " + std::string(buildName) +
						" request x=" +
						std::to_string(placeX) + " y=" + std::to_string(placeY) +
						" z=" + std::to_string(placeZ) + "\n").c_str());
				}
			}
		}
		m_SurvivalBuildKeyWasDown = buildDown;
	}
	else
	{
		m_SurvivalBuildKeyWasDown = false;
	}

	// Lokal oyuncu hareketini sunucuya gonder (50ms arayla = 20 tick/sn)
	m_MoveSendTimer += deltaTime;
	bool disconnected = (m_DisconnectDialog && m_DisconnectDialog->IsVisible());
	bool paused = menuOpen || disconnected;
	if (!m_OfflineMode && m_Network && m_Network->IsConnected() && m_Scene && m_MoveSendTimer >= 0.05f && !paused)
	{
		Entity* localPlayer = GetCachedPlayerEntity();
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
	if (!m_OfflineMode && m_Network && m_Network->IsConnected())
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

		if (Input::EnterJustPressed && m_Console->IsOpen() && !menuOpen)
		{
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
		}

		if (Input::ConsoleToggleJustPressed && !menuOpen && !hudChatActive)
		{
			if (m_Console->IsOpen())
			{
				m_Console->Close();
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

	// --- J tuşu: CharSelect slot editor overlay (offline mod) ---
	if (m_OfflineMode)
	{
		bool jDown = Input::IsHotkeyEnabled('J') && Input::IsKeyDown('J');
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

	CaptureHorseMountEditorTextInput();
	Input::ClearFrameKeys();

	profileMark(frameProfile.PreFrameMs);
	m_Renderer->BeginFrame(0.1f, 0.1f, 0.3f);

	if (auto* cam = m_Scene->GetMainCamera())
		cam->Update(deltaTime);

	UpdateHorseMountEditor(deltaTime);
	HandleTargetSelection();
	UpdateVegetationEditor(deltaTime);
	UpdateMonsterEditor(deltaTime);
	UpdateCitizenEditor(deltaTime);
	UpdateNpcEditor(deltaTime);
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
			RemotePlayerData selectedRemote{};
			if (m_RemotePlayers->TryGetPlayer(m_SelectedEntityId, selectedRemote))
			{
				m_PlayerSelCircle.SetWorldPosition({ selectedRemote.PosX, selectedRemote.PosY, selectedRemote.PosZ });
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

	profileMark(frameProfile.EditorUpdateMs);
	m_Scene->SetConsoleBlocking((m_Console && m_Console->IsOpen()) || hudChatActive || m_GrassPlaceMode || m_MonsterPlaceMode || m_NpcPlaceMode || m_SlotEditorOpen || m_HorseMountEditorOpen || paused);
	m_Scene->SetEditorBlocking(m_EditorOpen || m_MonsterEditorOpen || m_NpcEditorOpen || m_SlotEditorOpen || m_HorseMountEditorOpen || paused);
	m_Scene->SetUIBlocking(hudMouseBlocking);
	m_Scene->SetAdminNavigationOverride(m_OfflineMode && m_AdminTopDownMode && m_DecalPlaceMode);
	const bool combatOwnsMovement =
		m_CombatSystem &&
		(m_CombatSystem->IsMovingToTarget() || m_CombatSystem->IsAttacking());
	const bool selectedMonsterAlive =
		m_SelectedMonsterIdx >= 0 &&
		m_MonsterSystem &&
		m_SelectedMonsterIdx < m_MonsterSystem->GetCount() &&
		m_MonsterSystem->IsAlive(m_SelectedMonsterIdx);
	m_Scene->SetLeftHoldClickMoveActive(
		selectedMonsterAlive &&
		Input::IsKeyDown(VK_LBUTTON) &&
		!paused &&
		!hudChatActive &&
		!hudMouseBlocking &&
		!m_GrassPlaceMode &&
		!m_MonsterPlaceMode &&
		!m_NpcPlaceMode &&
		!m_EditorOpen &&
		!m_MonsterEditorOpen &&
		!m_NpcEditorOpen &&
		!m_SlotEditorOpen &&
		!m_HorseMountEditorOpen &&
		!combatOwnsMovement);
	m_Scene->SetExternalPlayerAnimationActive(
		combatOwnsMovement);
	m_Scene->Update(deltaTime);
	if (m_CitizenSystem)
		m_CitizenSystem->Update(deltaTime);
	if (m_NpcSystem)
		m_NpcSystem->Update(deltaTime);

	profileMark(frameProfile.SceneUpdateMs);
	XMMATRIX view = XMMatrixIdentity();
	XMMATRIX proj = XMMatrixIdentity();
	if (auto* cam = m_Scene->GetMainCamera())
	{
		view = cam->GetView();
		proj = cam->GetProjection();
	}

	// Distance + fade visibility tick: kameraya gore her entity'nin alpha /
	// shouldDraw / LOD durumunu gunceller. Scene::Draw bu state'i okur.
	if (m_VisibilityMgr)
	{
		XMFLOAT3 camPos3 = { 0.0f, 0.0f, 0.0f };
		if (auto* cam = m_Scene->GetMainCamera())
		{
			if (auto* camOwner = cam->GetOwner())
			{
				if (auto* camT = camOwner->GetComponent<TransformComponent>())
					camPos3 = camT->Position;
			}
		}
		m_VisibilityMgr->Update(camPos3, deltaTime, m_Scene);
	}

	profileMark(frameProfile.VisibilityMs);
	m_Scene->Draw(*m_Renderer, view, proj);
	profileMark(frameProfile.SceneDrawMs);

	DrawGhostPreview(view, proj);

	const Homec::Renderer::Terrain* decalTerrain = nullptr;
	DirectX::XMFLOAT3 decalTerrainOff = { 0.0f, 0.0f, 0.0f };
	Entity* decalTerrainEnt = GetCachedTerrainEntity();
	auto* decalTerrainRC = decalTerrainEnt ? decalTerrainEnt->GetComponent<RenderComponent>() : nullptr;
	if (decalTerrainRC)
		decalTerrain = decalTerrainRC->GetTerrain();
	if (decalTerrainEnt)
	{
		auto* terrainT = decalTerrainEnt->GetComponent<TransformComponent>();
		if (terrainT)
			decalTerrainOff = { terrainT->Position.x, terrainT->Position.y, terrainT->Position.z };
	}

	if (m_DecalSystem)
	{
		m_DecalSystem->Render(view, proj, decalTerrain, decalTerrainOff);

		if (m_AdminSettingsInputBlocked && m_CitizenSystem &&
			(m_CitizenAddWaypointMode || m_CitizenRoamPathMode || m_CitizenRoamEraseMode))
		{
			std::vector<DirectX::XMFLOAT4> paintDisks;
			const auto& roamAreas = m_CitizenSystem->GetRoamAreas();
			paintDisks.reserve(roamAreas.size());
			for (const auto& area : roamAreas)
				paintDisks.push_back({ area.Center.x, area.Center.y, area.Center.z, area.Radius });
			m_DecalSystem->RenderEditorPaintDisks(
				paintDisks, view, proj, decalTerrain, decalTerrainOff,
				{ 1.0f, 0.82f, 0.08f, 0.24f });

			if (m_CitizenPreviewHitValid)
			{
				std::vector<DirectX::XMFLOAT4> previewDisk = {{
					m_CitizenPreviewHitPos.x,
					m_CitizenPreviewHitPos.y,
					m_CitizenPreviewHitPos.z,
					m_CitizenRoamBrushRadius
				}};
				m_DecalSystem->RenderEditorPaintDisks(
					previewDisk, view, proj, decalTerrain, decalTerrainOff,
					m_CitizenRoamEraseMode
						? DirectX::XMFLOAT4{ 1.0f, 0.18f, 0.08f, 0.28f }
						: (m_CitizenRoamPathMode
							? DirectX::XMFLOAT4{ 0.18f, 0.92f, 1.0f, 0.28f }
							: DirectX::XMFLOAT4{ 1.0f, 0.88f, 0.08f, 0.34f }));
			}
		}
	}

	profileMark(frameProfile.DecalAndEffectsMs);
	m_UI->Begin();

	if (m_Scene)
		m_Scene->DrawMoveTargetIndicator(*m_Renderer, view * proj, false);

	DrawVegetationEditorUI();
	DrawMonsterEditorUI();
	DrawCitizenEditorUI();
	DrawNpcEditorUI();
	DrawDecalEditorUI();
	DrawSlotEditorUI();
	DrawHorseMountEditorUI();
	if (!suppressAdminHud)
		DrawNameplatesAndSelection();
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

	profileMark(frameProfile.EditorUiMs);

	// Game UI panels (Inventory, Stats)
	if (!suppressAdminHud && m_GameUILayoutRuntime)
	{
		m_GameUILayoutRuntime->SetLocalPlayerNickname(m_LocalPlayerName.empty() ? L"Admin" : m_LocalPlayerName);
		m_GameUILayoutRuntime->SetServerChannelLabel(m_ActiveServerName, m_ActiveChannelName);

		if (m_GameData)
		{
			m_GameUILayoutRuntime->SetPlayerVitals(
				m_GameData->GetCurrentHP(),
				m_GameData->GetTotalHP(),
				m_GameData->GetCurrentMP(),
				m_GameData->GetTotalMP());
		}

		// Hedef bilgisi: secili monster veya remote player varsa Target_Bar gozuksun
		bool targetSet = false;
		if (m_MonsterSystem && m_SelectedMonsterIdx >= 0 &&
			m_SelectedMonsterIdx < m_MonsterSystem->GetCount() &&
			m_MonsterSystem->IsAlive(m_SelectedMonsterIdx))
		{
			const auto& sd = m_MonsterSystem->GetSpawnData(m_SelectedMonsterIdx);
			std::string baseName = sd.ModelDir;
			if (baseName.empty())
			{
				baseName = sd.ModelFile;
				auto dot = baseName.find_last_of('.');
				if (dot != std::string::npos) baseName = baseName.substr(0, dot);
			}
			if (baseName.empty()) baseName = "Monster";
			for (auto& ch : baseName) if (ch == '_') ch = ' ';
			std::wstring wname(baseName.begin(), baseName.end());
			m_GameUILayoutRuntime->SetTargetInfo(
				wname,
				m_MonsterSystem->GetHP(m_SelectedMonsterIdx),
				m_MonsterSystem->GetMaxHP(m_SelectedMonsterIdx));
			targetSet = true;
		}
		else if (m_RemotePlayers && m_SelectedEntityId != 0)
		{
			RemotePlayerData selectedRemote{};
			if (m_RemotePlayers->TryGetPlayer(m_SelectedEntityId, selectedRemote))
			{
				std::wstring wname = selectedRemote.Name.empty()
					? (L"Player " + std::to_wstring(selectedRemote.EntityId))
					: Utf8ToWideString(selectedRemote.Name);
				m_GameUILayoutRuntime->SetTargetInfo(
					wname,
					static_cast<int>(selectedRemote.CurrentHP),
					static_cast<int>(selectedRemote.MaxHP));
				targetSet = true;
			}
		}
		if (!targetSet)
			m_GameUILayoutRuntime->ClearTargetInfo();

		if (m_Scene)
		{
			if (m_MapManager)
			{
				const std::string& mapName = m_MapManager->GetCurrentMapName();
				const std::string& mapDirPath = m_MapManager->GetMapDirPath();
				if (!mapName.empty() && !mapDirPath.empty() &&
					(mapName != m_LastMinimapMapName || mapDirPath != m_LastMinimapMapDirPath))
				{
					m_GameUILayoutRuntime->SetMinimapMap(mapName, mapDirPath);
					m_LastMinimapMapName = mapName;
					m_LastMinimapMapDirPath = mapDirPath;
				}
			}

			Entity* minimapEntity = GetCachedPlayerEntity();
			if (!minimapEntity && m_Scene->GetMainCamera())
				minimapEntity = m_Scene->GetMainCamera()->GetOwner();
			if (minimapEntity)
			{
				auto* minimapTransform = minimapEntity->GetComponent<TransformComponent>();
				if (minimapTransform)
					m_GameUILayoutRuntime->SetMinimapPlayerWorld(minimapTransform->Position, minimapTransform->Rotation.y);
			}

			if (m_MinimapEnabled)
				RefreshMinimapDynamicMarkers(deltaTime);
		}
		m_GameUILayoutRuntime->SetFps(deltaTime);
		m_GameUILayoutRuntime->SetElementVisible("Minimap_10528546", m_MinimapEnabled);
		m_GameUILayoutRuntime->Draw();
	}
	else if (adminTopDownHudSuppressed && m_GameHudEnabled && m_GameUILayoutRuntime &&
		m_GameUILayoutRuntime->IsScreenVisible("Extended_Map"))
	{
		if (m_Scene)
		{
			if (m_MapManager)
			{
				const std::string& mapName = m_MapManager->GetCurrentMapName();
				const std::string& mapDirPath = m_MapManager->GetMapDirPath();
				if (!mapName.empty() && !mapDirPath.empty() &&
					(mapName != m_LastMinimapMapName || mapDirPath != m_LastMinimapMapDirPath))
				{
					m_GameUILayoutRuntime->SetMinimapMap(mapName, mapDirPath);
					m_LastMinimapMapName = mapName;
					m_LastMinimapMapDirPath = mapDirPath;
				}
			}

			Entity* minimapEntity = GetCachedPlayerEntity();
			if (!minimapEntity && m_Scene->GetMainCamera())
				minimapEntity = m_Scene->GetMainCamera()->GetOwner();
			if (minimapEntity)
			{
				auto* minimapTransform = minimapEntity->GetComponent<TransformComponent>();
				if (minimapTransform)
					m_GameUILayoutRuntime->SetMinimapPlayerWorld(minimapTransform->Position, minimapTransform->Rotation.y);
			}

			if (m_MinimapEnabled)
				RefreshMinimapDynamicMarkers(deltaTime);
		}

		m_GameUILayoutRuntime->SetFps(deltaTime);
		m_GameUILayoutRuntime->DrawScreenById("Extended_Map");
	}

	if (!suppressAdminHud)
		DrawSurvivalInteractionPrompt(view * proj);

	if (!suppressAdminHud && m_GameUIManager)
	{
		float uiMouseX = static_cast<float>(Input::MouseScreenX);
		float uiMouseY = static_cast<float>(Input::MouseScreenY);
		bool  uiLDown  = false;
		if (g_hwnd && GetForegroundWindow() == g_hwnd)
			uiLDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
		m_GameUIManager->Update(uiMouseX, uiMouseY, uiLDown);
		m_GameUIManager->Draw();
	}

	profileMark(frameProfile.GameUiMs);

	// Pause menu / Settings menu overlay
	const bool layoutOptionsVisible = !suppressAdminHud && m_GameUILayoutRuntime && m_GameUILayoutRuntime->IsScreenVisible("options");
	if (!suppressAdminHud && !layoutOptionsVisible && m_PauseMenu && m_PauseMenu->IsVisible())
		m_PauseMenu->Draw();
	if (!suppressAdminHud && !layoutOptionsVisible && m_SettingsMenu && m_SettingsMenu->IsVisible())
		m_SettingsMenu->Draw();

	if (m_DisconnectDialog)
		m_DisconnectDialog->Draw();

	DrawFrameProfilerOverlay();
	profileMark(frameProfile.OverlayMs);

	m_UI->End();
	profileMark(frameProfile.OverlayMs);

	if (m_OverlayRenderCallback)
	{
		m_Renderer->SetBackBufferRenderTarget();
		m_OverlayRenderCallback();
	}
	profileMark(frameProfile.OverlayMs);

	m_Renderer->EndFrame();
	profileMark(frameProfile.PresentMs);

	if (profileEnabled)
	{
		const auto profileFrameEnd = FrameProfilerClock::now();
		frameProfile.FrameMs = FrameProfilerElapsedMs(profileFrameStart, profileFrameEnd);
		frameProfile.Fps = frameProfile.FrameMs > 0.0f ? 1000.0f / frameProfile.FrameMs : 0.0f;
		AccumulateFrameProfiler(frameProfile, deltaTime);
	}

	if (m_PendingQuit)
		PostQuitMessage(0);
}

Entity* HomecEngine::GetCachedPlayerEntity()
{
	if (!m_Scene)
	{
		m_CachedPlayerEntity = nullptr;
		return nullptr;
	}

	if (!m_CachedPlayerEntity)
		m_CachedPlayerEntity = m_Scene->FindEntityByName("Player");

	return m_CachedPlayerEntity;
}

Entity* HomecEngine::GetCachedTerrainEntity()
{
	if (!m_Scene)
	{
		m_CachedTerrainEntity = nullptr;
		return nullptr;
	}

	if (!m_CachedTerrainEntity)
		m_CachedTerrainEntity = m_Scene->FindEntityByName("Terrain");

	return m_CachedTerrainEntity;
}

void HomecEngine::PreloadLocalSkillAnimations()
{
	if (!m_GameData || !m_GameData->IsLoaded() || !m_Renderer)
		return;

	Entity* player = GetCachedPlayerEntity();
	if (!player)
		return;

	auto* rc = player->GetComponent<RenderComponent>();
	Homec::Renderer::Model* model = rc ? rc->GetModel() : nullptr;
	if (!model)
		return;

	std::string assetsPath;
	if (m_MapManager)
		assetsPath = m_MapManager->GetAssetsPath();
	if (assetsPath.empty())
		assetsPath = std::filesystem::path(m_Renderer->GetAssetsPath()).string();
	if (assetsPath.empty())
		return;

	int loadedCount = 0;
	const auto& data = m_GameData->GetData();
	for (const auto& skill : data.Skills)
	{
		if (skill.SkillId <= 0 || IsSkillTreePointRequestId(skill.SkillId) ||
			skill.AnimationPath.empty() ||
			skill.ClassType != static_cast<int32_t>(data.Class))
		{
			continue;
		}

		const std::string clipName = "skill_" + std::to_string(skill.SkillId);
		if (model->HasClip(clipName))
			continue;

		std::filesystem::path animPath(skill.AnimationPath);
		if (!animPath.is_absolute())
			animPath = std::filesystem::path(assetsPath) / animPath;

		if (model->LoadAnimFromFile(animPath.string(), clipName))
		{
			++loadedCount;
		}
		else
		{
			OutputDebugStringA(("[SkillPreload] Anim yuklenemedi: " +
				animPath.string() + "\n").c_str());
		}
	}

	if (loadedCount > 0)
	{
		OutputDebugStringA(("[SkillPreload] Loaded " + std::to_string(loadedCount) +
			" skill animation(s).\n").c_str());
	}
}

void HomecEngine::InvalidateSceneEntityCaches()
{
	m_CachedPlayerEntity = nullptr;
	m_CachedTerrainEntity = nullptr;
}

bool HomecEngine::ChangeMap(const std::string& mapName)
{
	if (!m_MapManager || !m_Scene || !m_Renderer)
		return false;

	ClearHorseMountPreview(false);
	InvalidateSceneEntityCaches();

	// scene->Clear() tum entity'leri siler; sahneye ait tum cached pointer'lari temizle
	// yoksa ayni frame veya sonraki frame'de dangling pointer'lara erisim olur (0xFFFFFFFF crash).
	m_RemoteEntities.clear();
	m_MinimapMarkerCache.clear();
	m_MinimapMarkerRefreshTimer = 0.0f;
	m_MinimapMarkerCacheDirty = true;
	if (m_GameUILayoutRuntime)
		m_GameUILayoutRuntime->SetMinimapDynamicMarkers(m_MinimapMarkerCache);

	if (m_LootBoxSystem)
		m_LootBoxSystem->Clear();
	if (m_WorldObjectSystem)
		m_WorldObjectSystem->Clear();
	if (m_CitizenSystem)
		m_CitizenSystem->Clear();
	if (m_NpcSystem)
		m_NpcSystem->Clear();

	// Vegetation placements: entity'ler scene tarafindan silindi, sadece pointer'lari temizle
	m_VegetationPlacements.clear();
	m_SelectedVegIndex = -1;
	m_SelectedVegIndices.clear();
	m_VegCircleSelectActive = false;
	m_VegMoveMode = false;
	m_VegMoveIndex = -1;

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
	m_CitizenEditorOpen  = false;
	m_CitizenPlaceMode   = false;
	m_CitizenAddWaypointMode = false;
	m_CitizenRoamPathMode = false;
	m_CitizenRoamEraseMode = false;
	m_AnimalLocationPlaceMode = false;
	m_CitizenPathStartLocation = -1;
	m_SelectedCitizenIdx = -1;
	m_SelectedCitizenLocationIdx = -1;
	m_SelectedAnimalLocationIdx = -1;
	m_SelectedCitizenPathIdx = -1;
	m_CitizenMoveMode = 0;
	m_CitizenMoveIndex = -1;
	m_NpcEditorOpen    = false;
	m_NpcPlaceMode     = false;
	m_NpcMoveMode      = false;
	m_NpcDeleteConfirm = false;
	m_NpcPreviewHitValid = false;
	m_SelectedNpcIdx   = -1;
	m_DecalPlaceMode     = false;
	m_SlotEditorOpen     = false;
	m_HorseMountEditorOpen = false;
	m_HorseMountConfigLoaded = false;
	m_HorseMountAttached = false;

	return m_MapManager->BeginLoadMap(mapName, m_Scene,
		m_Renderer->GetDevice(), m_Renderer->GetContext());
}

void HomecEngine::RefreshMinimapDynamicMarkers(float deltaTime, bool force)
{
	if (!m_GameUILayoutRuntime || !m_MinimapEnabled)
		return;

	if (deltaTime > 0.0f)
		m_MinimapMarkerRefreshTimer = (std::max)(0.0f, m_MinimapMarkerRefreshTimer - deltaTime);

	if (!force && !m_MinimapMarkerCacheDirty && m_MinimapMarkerRefreshTimer > 0.0f)
		return;

	constexpr float kMinimapMarkerRefreshInterval = 0.20f;
	m_MinimapMarkerRefreshTimer = kMinimapMarkerRefreshInterval;
	m_MinimapMarkerCacheDirty = false;
	m_MinimapMarkerCache.clear();

	if (m_MonsterSystem)
	{
		const int count = m_MonsterSystem->GetCount();
		m_MinimapMarkerCache.reserve(static_cast<size_t>(count));
		for (int i = 0; i < count; ++i)
		{
			if (!m_MonsterSystem->IsAlive(i))
				continue;

			MinimapMarker marker;
			marker.position = m_MonsterSystem->GetPosition(i);
			marker.type = MinimapMarkerType::Monster;
			marker.radius = 1.0f;
			m_MinimapMarkerCache.push_back(marker);
		}
	}

	if (m_NpcSystem)
	{
		const int count = m_NpcSystem->GetCount();
		m_MinimapMarkerCache.reserve(m_MinimapMarkerCache.size() + static_cast<size_t>(count));
		for (int i = 0; i < count; ++i)
		{
			MinimapMarker marker;
			marker.position = m_NpcSystem->GetPosition(i);
			marker.type = MinimapMarkerType::NPC;
			marker.radius = 1.0f;
			m_MinimapMarkerCache.push_back(marker);
		}
	}

	if (m_RemotePlayers)
	{
		m_RemotePlayers->FillSnapshot(m_RemotePlayerSnapshotCache);
		const auto& snapshot = m_RemotePlayerSnapshotCache;
		m_MinimapMarkerCache.reserve(m_MinimapMarkerCache.size() + snapshot.size());
		for (const auto& player : snapshot)
		{
			MinimapMarker marker;
			marker.position = { player.PosX, player.PosY, player.PosZ };
			marker.type = MinimapMarkerType::RemotePlayer;
			marker.radius = 1.0f;
			m_MinimapMarkerCache.push_back(marker);
		}
	}

	m_GameUILayoutRuntime->SetMinimapDynamicMarkers(m_MinimapMarkerCache);
}

void HomecEngine::SetGameHudEnabled(bool enabled)
{
	m_GameHudEnabled = enabled;
	if (enabled)
	{
		m_MinimapMarkerRefreshTimer = 0.0f;
		m_MinimapMarkerCacheDirty = true;
	}
}

void HomecEngine::SetMinimapEnabled(bool enabled)
{
	m_MinimapEnabled = enabled;
	if (enabled)
	{
		m_MinimapMarkerRefreshTimer = 0.0f;
		m_MinimapMarkerCacheDirty = true;
	}
	if (m_GameUILayoutRuntime)
		m_GameUILayoutRuntime->SetElementVisible("Minimap_10528546", enabled);
}

void HomecEngine::SetGameLayoutHotkeysEnabled(bool enabled)
{
	m_GameLayoutHotkeysEnabled = enabled;
	if (m_GameUILayoutRuntime)
		m_GameUILayoutRuntime->SetHotkeysEnabled(enabled);
}

void HomecEngine::SetGameMode(int mode)
{
	mode = std::clamp(mode, 0, 2);
	m_AdminMode = (mode == 1 || mode == 2);
	m_AdminTopDownMode = (mode == 2);

	if (m_Scene)
	{
		if (Entity* pe = GetCachedPlayerEntity())
		{
			if (auto* pc = pe->GetComponent<PlayerController>())
			{
				pc->FlyMode = m_AdminMode;
				pc->TopDownMode = m_AdminTopDownMode;
				if (m_AdminMode)
					pc->Velocity = { 0.0f, 0.0f, 0.0f };
			}
		}
	}

	if (m_AdminTopDownMode)
	{
		if (m_PauseMenu) m_PauseMenu->Hide();
		if (m_SettingsMenu) m_SettingsMenu->Hide();
	}
}

int HomecEngine::GetGameMode() const
{
	if (m_AdminTopDownMode)
		return 2;
	return m_AdminMode ? 1 : 0;
}

void HomecEngine::SetVegetationEditorOpen(bool open)
{
	if (!m_OfflineMode || !m_Scene)
		return;

	if (m_EditorOpen == open)
		return;

	m_EditorOpen = open;
	if (m_EditorOpen)
	{
		m_VegetationSnapshotSize = (int)m_VegetationPlacements.size();
		ScanObjectFolders();
		// If decal textures were not ready during map load, retry when opening the editor.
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
		m_VegDuplicatePlaceMode = false;
		m_DecalPlaceMode = false;
		m_SelectedDecalIdx = -1;
		m_DecalDeleteConfirm = false;
		m_DeleteConfirmPending = false;
		if (m_PreviewModel)
		{
			delete m_PreviewModel;
			m_PreviewModel = nullptr;
			m_PreviewModelPath.clear();
		}
	}
}

void HomecEngine::ReloadObjectCatalog()
{
	ScanObjectFolders();
}

void HomecEngine::SaveObjectsAndScales()
{
	SaveVegetation();
	SaveObjectScales();
}

void HomecEngine::SelectObjectCatalogFile(int catalogIdx, int subCatalogIdx, int fileIdx)
{
	if (!m_OfflineMode || !m_Scene)
		return;

	if (!m_EditorOpen)
		SetVegetationEditorOpen(true);
	m_EditorTab = 0;
	m_DecalPlaceMode = false;
	m_SelectedDecalIdx = -1;
	m_VegDuplicatePlaceMode = false;

	auto* file = GetObjectFileBySelection(catalogIdx, subCatalogIdx, fileIdx);
	if (!file)
		return;

	for (auto& folder : m_ObjectCatalog)
	{
		folder.SelectedFile = -1;
		for (auto& sub : folder.SubFolders)
			sub.SelectedFile = -1;
	}

	m_ActiveCatalogIdx = catalogIdx;
	m_ActiveSubCatalogIdx = subCatalogIdx;
	m_ActiveFileIdx = fileIdx;
	if (catalogIdx >= 0 && catalogIdx < static_cast<int>(m_ObjectCatalog.size()))
	{
		auto& folder = m_ObjectCatalog[catalogIdx];
		folder.Expanded = true;
		if (subCatalogIdx < 0)
			folder.SelectedFile = fileIdx;
		else if (subCatalogIdx < static_cast<int>(folder.SubFolders.size()))
		{
			folder.SubFolders[subCatalogIdx].Expanded = true;
			folder.SubFolders[subCatalogIdx].SelectedFile = fileIdx;
		}
		if (folder.Name == "grasses") m_VegType = VegetationType::Grass;
		else if (folder.Name == "bushes") m_VegType = VegetationType::Bush;
		else if (folder.Name == "trees") m_VegType = VegetationType::Tree;
		else if (folder.Name == "rocks") m_VegType = VegetationType::Rock;
		else m_VegType = VegetationType::Decoration;
	}

	m_GrassPlaceMode = true;
	LoadPreviewModel();
}

void HomecEngine::SetObjectCatalogFileScale(int catalogIdx, int subCatalogIdx, int fileIdx, float scale)
{
	if (auto* file = GetObjectFileBySelection(catalogIdx, subCatalogIdx, fileIdx))
	{
		file->Scale = std::clamp(scale, 0.001f, 10.0f);
		SaveObjectScales();
	}
}

int HomecEngine::GetObjectCategoryCount() const
{
	return static_cast<int>(m_ObjectCatalog.size());
}

std::string HomecEngine::GetObjectCategoryName(int catalogIdx) const
{
	if (catalogIdx < 0 || catalogIdx >= static_cast<int>(m_ObjectCatalog.size()))
		return {};
	return m_ObjectCatalog[catalogIdx].Name;
}

int HomecEngine::GetObjectCategoryFileCount(int catalogIdx) const
{
	if (catalogIdx < 0 || catalogIdx >= static_cast<int>(m_ObjectCatalog.size()))
		return 0;
	return static_cast<int>(m_ObjectCatalog[catalogIdx].Files.size());
}

int HomecEngine::GetObjectCategorySubFolderCount(int catalogIdx) const
{
	if (catalogIdx < 0 || catalogIdx >= static_cast<int>(m_ObjectCatalog.size()))
		return 0;
	return static_cast<int>(m_ObjectCatalog[catalogIdx].SubFolders.size());
}

std::string HomecEngine::GetObjectSubFolderName(int catalogIdx, int subCatalogIdx) const
{
	if (catalogIdx < 0 || catalogIdx >= static_cast<int>(m_ObjectCatalog.size()))
		return {};
	const auto& folder = m_ObjectCatalog[catalogIdx];
	if (subCatalogIdx < 0 || subCatalogIdx >= static_cast<int>(folder.SubFolders.size()))
		return {};
	return folder.SubFolders[subCatalogIdx].Name;
}

int HomecEngine::GetObjectSubFolderFileCount(int catalogIdx, int subCatalogIdx) const
{
	if (catalogIdx < 0 || catalogIdx >= static_cast<int>(m_ObjectCatalog.size()))
		return 0;
	const auto& folder = m_ObjectCatalog[catalogIdx];
	if (subCatalogIdx < 0 || subCatalogIdx >= static_cast<int>(folder.SubFolders.size()))
		return 0;
	return static_cast<int>(folder.SubFolders[subCatalogIdx].Files.size());
}

std::string HomecEngine::GetObjectFileName(int catalogIdx, int subCatalogIdx, int fileIdx) const
{
	if (const auto* file = GetObjectFileBySelection(catalogIdx, subCatalogIdx, fileIdx))
		return file->Stem;
	return {};
}

std::string HomecEngine::GetObjectFilePath(int catalogIdx, int subCatalogIdx, int fileIdx) const
{
	if (const auto* file = GetObjectFileBySelection(catalogIdx, subCatalogIdx, fileIdx))
		return file->RelPath;
	return {};
}

float HomecEngine::GetObjectFileScale(int catalogIdx, int subCatalogIdx, int fileIdx) const
{
	if (const auto* file = GetObjectFileBySelection(catalogIdx, subCatalogIdx, fileIdx))
		return file->Scale;
	return 0.0f;
}

bool HomecEngine::IsObjectFileSelected(int catalogIdx, int subCatalogIdx, int fileIdx) const
{
	return m_GrassPlaceMode &&
		m_ActiveCatalogIdx == catalogIdx &&
		m_ActiveSubCatalogIdx == subCatalogIdx &&
		m_ActiveFileIdx == fileIdx;
}

void HomecEngine::SaveDecalsFromSettings()
{
	SaveDecals();
}

void HomecEngine::ReloadDecalsFromSettings()
{
	LoadDecals();
}

void HomecEngine::SelectDecalTextureByPanelIndex(int panelIndex)
{
	if (!m_DecalSystem)
		return;
	std::vector<int> active = GetActiveDecalTextureIndices();
	if (panelIndex < 0 || panelIndex >= static_cast<int>(active.size()))
		return;

	if (!m_EditorOpen)
		SetVegetationEditorOpen(true);
	m_EditorTab = 1;
	m_GrassPlaceMode = false;
	m_SelectedDecalTexIdx = active[panelIndex];
	m_DecalPlaceMode = true;
}

void HomecEngine::SetDecalBrushShapeFromSettings(int shape)
{
	m_DecalBrushShape = std::clamp(shape, 0, 4);
}

void HomecEngine::SetDecalBrushSprayFromSettings(bool enabled)
{
	m_DecalBrushSpray = enabled;
}

void HomecEngine::SetDecalSizeFromSettings(float size)
{
	m_DecalSize = std::clamp(size, 0.166667f, 24.0f);
}

int HomecEngine::GetActiveDecalTextureCount() const
{
	return static_cast<int>(GetActiveDecalTextureIndices().size());
}

std::string HomecEngine::GetActiveDecalTextureName(int panelIndex) const
{
	if (!m_DecalSystem)
		return {};
	std::vector<int> active = GetActiveDecalTextureIndices();
	if (panelIndex < 0 || panelIndex >= static_cast<int>(active.size()))
		return {};
	const int texIdx = active[panelIndex];
	if (texIdx < 0 || texIdx >= m_DecalSystem->GetTextureCount())
		return {};
	return m_DecalSystem->GetTexture(texIdx).name;
}

bool HomecEngine::IsDecalTextureSelected(int panelIndex) const
{
	std::vector<int> active = GetActiveDecalTextureIndices();
	if (panelIndex < 0 || panelIndex >= static_cast<int>(active.size()))
		return false;
	return m_DecalPlaceMode && active[panelIndex] == m_SelectedDecalTexIdx;
}

int HomecEngine::GetDecalPlacementCount() const
{
	return m_DecalSystem ? m_DecalSystem->GetDecalCount() : 0;
}

void HomecEngine::SetMonsterEditorOpen(bool open)
{
	(void)open;
	m_MonsterEditorOpen = false;
	m_MonsterPlaceMode = false;
	m_SelectedMonsterIdx = -1;
	m_MonsterDeleteConfirm = false;
	m_MonsterPreviewHitValid = false;
}

bool HomecEngine::TryPickTerrainAtScreen(int screenX, int screenY, XMFLOAT3& outPos)
{
	if (m_ViewportW <= 0 || m_ViewportH <= 0 || !m_Scene || !m_Scene->GetMainCamera())
		return false;
	if (screenX < 0 || screenY < 0 || screenX >= m_ViewportW || screenY >= m_ViewportH)
		return false;

	auto* cam = m_Scene->GetMainCamera();
	XMMATRIX invVP = XMMatrixInverse(nullptr, cam->GetView() * cam->GetProjection());
	const float ndcX = (2.0f * static_cast<float>(screenX) / static_cast<float>(m_ViewportW)) - 1.0f;
	const float ndcY = -(2.0f * static_cast<float>(screenY) / static_cast<float>(m_ViewportH)) + 1.0f;
	XMVECTOR rayNear = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invVP);
	XMVECTOR rayFar = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invVP);
	XMVECTOR rayDir = XMVector3Normalize(rayFar - rayNear);

	XMFLOAT3 ro{}, rd{};
	XMStoreFloat3(&ro, rayNear);
	XMStoreFloat3(&rd, rayDir);

	Entity* terrainEntity = GetCachedTerrainEntity();
	auto* terrainRC = terrainEntity ? terrainEntity->GetComponent<RenderComponent>() : nullptr;
	auto* terrain = terrainRC ? terrainRC->GetTerrain() : nullptr;
	if (!terrain)
		return false;

	return RaycastTerrainSurface(terrainEntity, terrain, ro, rd, outPos, 512);
}

bool HomecEngine::TryGetViewReferencePosition(XMFLOAT3& outPos)
{
	if (!m_Scene || !m_Scene->GetMainCamera())
		return false;

	auto* cam = m_Scene->GetMainCamera();
	if (cam->UseOrbitLookAt)
	{
		outPos = cam->OrbitCenter;
		return true;
	}

	auto* owner = cam->GetOwner();
	auto* transform = owner ? owner->GetComponent<TransformComponent>() : nullptr;
	if (!transform)
		return false;

	outPos = transform->Position;
	return true;
}

void HomecEngine::LoadCitizens()
{
	if (!m_CitizenSystem || !m_MapManager)
		return;

	m_CitizenSystem->ScanAssets();
	m_CitizenSystem->Clear();

	const std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty())
		return;

	const std::string jsonPath = mapDir + "/citizens.json";
	if (std::filesystem::exists(jsonPath))
	{
		m_CitizenSystem->LoadFromJSON(jsonPath);
	}
	else
	{
		OutputDebugStringA("[CitizenSystem] citizens.json bulunamadi, citizen yok.\n");
	}

	LoadAnimals();
}

void HomecEngine::LoadAnimals()
{
	if (!m_CitizenSystem || !m_MapManager)
		return;

	const std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty())
		return;

	const std::string jsonPath = mapDir + "/animals.json";
	m_CitizenSystem->LoadAnimalsFromJSON(jsonPath);
}

void HomecEngine::SaveCitizens()
{
	if (!m_CitizenSystem || !m_MapManager)
		return;

	const std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty())
		return;

	m_CitizenSystem->SaveToJSON(mapDir + "/citizens.json");
}

void HomecEngine::SaveAnimals()
{
	if (!m_CitizenSystem || !m_MapManager)
		return;

	const std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty())
		return;

	m_CitizenSystem->SaveAnimalsToJSON(mapDir + "/animals.json");
}

void HomecEngine::ReloadCitizens()
{
	if (!m_CitizenSystem)
		return;
	m_CitizenSystem->Clear();
	LoadCitizens();
}

void HomecEngine::ReloadAnimals()
{
	if (!m_CitizenSystem)
		return;
	LoadAnimals();
}

void HomecEngine::SaveCitizenOrAnimalByIndex(int index)
{
	if (!m_CitizenSystem)
		return;
	const auto* data = m_CitizenSystem->GetData(index);
	if (data && data->IsAnimal)
		SaveAnimals();
	else
		SaveCitizens();
}

void HomecEngine::ReloadCitizenAssets()
{
	if (m_CitizenSystem)
	{
		m_CitizenSystem->ScanAssets();
		if (m_SelectedCitizenModelIdx >= static_cast<int>(m_CitizenSystem->GetModelCatalog().size()))
			m_SelectedCitizenModelIdx = 0;
		if (m_SelectedAnimalModelIdx >= static_cast<int>(m_CitizenSystem->GetAnimalModelCatalog().size()))
			m_SelectedAnimalModelIdx = 0;
	}
}

void HomecEngine::SetCitizenEditorOpen(bool open)
{
	if (!m_OfflineMode || !m_Scene || !m_CitizenSystem)
		return;

	if (m_CitizenEditorOpen == open)
		return;

	m_CitizenEditorOpen = open;
	if (m_CitizenEditorOpen)
	{
		m_CitizenSystem->ScanAssets();
		if (m_SelectedCitizenModelIdx >= static_cast<int>(m_CitizenSystem->GetModelCatalog().size()))
			m_SelectedCitizenModelIdx = 0;
		if (m_SelectedAnimalModelIdx >= static_cast<int>(m_CitizenSystem->GetAnimalModelCatalog().size()))
			m_SelectedAnimalModelIdx = 0;
	}
	else
	{
		m_CitizenPlaceMode = false;
		m_CitizenPlaceAnimal = false;
		m_CitizenAddWaypointMode = false;
		m_CitizenRoamPathMode = false;
		m_CitizenRoamEraseMode = false;
		m_AnimalLocationPlaceMode = false;
		m_CitizenPathStartLocation = -1;
		m_CitizenMoveMode = 0;
		m_CitizenMoveIndex = -1;
		m_SelectedAnimalLocationIdx = -1;
		m_CitizenRoamPaintDirty = false;
		m_CitizenRoamPaintHasLast = false;
		m_CitizenDeleteConfirm = false;
		m_CitizenPreviewHitValid = false;
	}
}

void HomecEngine::SetCitizensSimulationEnabled(bool enabled)
{
	if (m_CitizenSystem)
		m_CitizenSystem->SetSimulationEnabled(enabled);
}

void HomecEngine::SetCitizenRoamPointMode(bool enabled)
{
	SetCitizenRoamPaintMode(enabled);
}

void HomecEngine::SetCitizenRoamPaintMode(bool enabled)
{
	if (!m_CitizenSystem)
		return;
	m_CitizenEditorOpen = true;
	m_CitizenAddWaypointMode = enabled;
	if (enabled)
	{
		m_CitizenRoamEraseMode = false;
		m_CitizenRoamPathMode = false;
		m_AnimalLocationPlaceMode = false;
		m_CitizenPathStartLocation = -1;
	}
	m_CitizenRoamPaintDirty = false;
	m_CitizenRoamPaintHasLast = false;
	if (enabled)
	{
		m_CitizenPlaceMode = false;
		m_CitizenPlaceAnimal = false;
		m_AnimalLocationPlaceMode = false;
	}
}

void HomecEngine::SetCitizenRoamPathMode(bool enabled)
{
	if (!m_CitizenSystem)
		return;
	m_CitizenEditorOpen = true;
	m_CitizenRoamPathMode = enabled;
	m_CitizenPathStartLocation = -1;
	if (enabled)
	{
		m_CitizenAddWaypointMode = false;
		m_CitizenRoamEraseMode = false;
		m_AnimalLocationPlaceMode = false;
		m_CitizenPlaceMode = false;
		m_CitizenPlaceAnimal = false;
	}
	m_CitizenRoamPaintDirty = false;
	m_CitizenRoamPaintHasLast = false;
}

void HomecEngine::SetCitizenRoamEraseMode(bool enabled)
{
	if (!m_CitizenSystem)
		return;
	m_CitizenEditorOpen = true;
	m_CitizenRoamEraseMode = enabled;
	if (enabled)
	{
		m_CitizenAddWaypointMode = false;
		m_CitizenRoamPathMode = false;
		m_AnimalLocationPlaceMode = false;
		m_CitizenPlaceMode = false;
		m_CitizenPlaceAnimal = false;
		m_CitizenPathStartLocation = -1;
	}
	m_CitizenRoamPaintDirty = false;
	m_CitizenRoamPaintHasLast = false;
}

void HomecEngine::SetCitizenRoamBrushRadius(float radius)
{
	m_CitizenRoamBrushRadius = std::clamp(radius, 0.75f, 40.0f);
}

void HomecEngine::SetAnimalLocationPlaceMode(bool enabled)
{
	if (!m_CitizenSystem)
		return;
	m_CitizenEditorOpen = true;
	m_AnimalLocationPlaceMode = enabled;
	if (enabled)
	{
		m_CitizenPlaceMode = false;
		m_CitizenPlaceAnimal = false;
		m_CitizenAddWaypointMode = false;
		m_CitizenRoamPathMode = false;
		m_CitizenRoamEraseMode = false;
		m_CitizenPathStartLocation = -1;
	}
	m_CitizenRoamPaintDirty = false;
	m_CitizenRoamPaintHasLast = false;
}

void HomecEngine::SetAnimalLocationRadius(float radius)
{
	m_AnimalLocationRadius = std::clamp(radius, 0.75f, 40.0f);
}

void HomecEngine::SetCitizenPlaceModelIndex(int modelIndex, bool canMove)
{
	if (!m_CitizenSystem)
		return;
	const auto& models = m_CitizenSystem->GetModelCatalog();
	if (modelIndex < 0 || modelIndex >= static_cast<int>(models.size()))
		return;

	m_CitizenEditorOpen = true;
	m_SelectedCitizenModelIdx = modelIndex;
	m_CitizenPlaceCanMove = canMove;
	m_CitizenPlaceAnimal = false;
	m_CitizenPlaceMode = true;
	m_CitizenAddWaypointMode = false;
	m_CitizenRoamPathMode = false;
	m_CitizenRoamEraseMode = false;
	m_CitizenPathStartLocation = -1;
}

void HomecEngine::SetAnimalPlaceModelIndex(int modelIndex)
{
	if (!m_CitizenSystem)
		return;
	const auto& models = m_CitizenSystem->GetAnimalModelCatalog();
	if (modelIndex < 0 || modelIndex >= static_cast<int>(models.size()))
		return;

	m_CitizenEditorOpen = true;
	m_SelectedAnimalModelIdx = modelIndex;
	m_CitizenPlaceCanMove = true;
	m_CitizenPlaceAnimal = true;
	m_CitizenPlaceMode = true;
	m_CitizenAddWaypointMode = false;
	m_CitizenRoamPathMode = false;
	m_CitizenRoamEraseMode = false;
	m_AnimalLocationPlaceMode = false;
	m_CitizenPathStartLocation = -1;
}

void HomecEngine::RemoveLastCitizenRoamPoint()
{
	if (!m_CitizenSystem)
		return;
	m_CitizenSystem->RemoveLastRoamPoint();
	SaveCitizens();
}

void HomecEngine::ClearCitizenRoamPoints()
{
	if (!m_CitizenSystem)
		return;
	m_CitizenSystem->ClearRoamPoints();
	SaveCitizens();
}

void HomecEngine::RemoveLastCitizenRoamArea()
{
	if (!m_CitizenSystem)
		return;
	m_CitizenSystem->RemoveLastRoamArea();
	m_CitizenPathStartLocation = -1;
	m_SelectedCitizenLocationIdx = -1;
	m_SelectedCitizenPathIdx = -1;
	m_CitizenMoveMode = 0;
	m_CitizenMoveIndex = -1;
	SaveCitizens();
}

void HomecEngine::ClearCitizenRoamAreas()
{
	if (!m_CitizenSystem)
		return;
	m_CitizenSystem->ClearRoamAreas();
	m_CitizenPathStartLocation = -1;
	m_SelectedCitizenLocationIdx = -1;
	m_SelectedCitizenPathIdx = -1;
	m_CitizenMoveMode = 0;
	m_CitizenMoveIndex = -1;
	SaveCitizens();
}

void HomecEngine::RemoveLastCitizenRoamPath()
{
	if (!m_CitizenSystem)
		return;
	m_CitizenSystem->RemoveLastRoamPath();
	m_CitizenPathStartLocation = -1;
	m_SelectedCitizenPathIdx = -1;
	m_CitizenMoveMode = 0;
	m_CitizenMoveIndex = -1;
	SaveCitizens();
}

void HomecEngine::ClearCitizenRoamPaths()
{
	if (!m_CitizenSystem)
		return;
	m_CitizenSystem->ClearRoamPaths();
	m_CitizenPathStartLocation = -1;
	m_SelectedCitizenPathIdx = -1;
	m_CitizenMoveMode = 0;
	m_CitizenMoveIndex = -1;
	SaveCitizens();
}

void HomecEngine::RemoveLastAnimalLocation()
{
	if (!m_CitizenSystem)
		return;
	m_CitizenSystem->RemoveLastAnimalRoamArea();
	m_SelectedAnimalLocationIdx = -1;
	m_CitizenMoveMode = 0;
	m_CitizenMoveIndex = -1;
	SaveAnimals();
}

void HomecEngine::ClearAnimalLocations()
{
	if (!m_CitizenSystem)
		return;
	m_CitizenSystem->ClearAnimalRoamAreas();
	m_SelectedAnimalLocationIdx = -1;
	m_CitizenMoveMode = 0;
	m_CitizenMoveIndex = -1;
	SaveAnimals();
}

void HomecEngine::SetSelectedCitizenIndex(int index)
{
	if (!m_CitizenSystem)
		return;
	m_SelectedCitizenIdx = (index >= 0 && index < m_CitizenSystem->GetCount()) ? index : -1;
	m_SelectedCitizenLocationIdx = -1;
	m_SelectedAnimalLocationIdx = -1;
	m_SelectedCitizenPathIdx = -1;
	m_SelectedVegIndex = -1;
	m_SelectedVegIndices.clear();
	m_SelectedVegTransformDirty = false;
	m_CitizenPlaceMode = false;
	m_CitizenPlaceAnimal = false;
	m_CitizenAddWaypointMode = false;
	m_CitizenRoamPathMode = false;
	m_CitizenRoamEraseMode = false;
	m_AnimalLocationPlaceMode = false;
	m_CitizenPathStartLocation = -1;
	m_CitizenMoveMode = 0;
	m_CitizenMoveIndex = -1;
}

void HomecEngine::RemoveSelectedCitizen()
{
	if (!m_CitizenSystem || m_SelectedCitizenIdx < 0 || m_SelectedCitizenIdx >= m_CitizenSystem->GetCount())
		return;
	const bool wasAnimal = m_CitizenSystem->IsAnimal(m_SelectedCitizenIdx);
	m_CitizenSystem->RemoveCitizen(m_SelectedCitizenIdx);
	m_SelectedCitizenIdx = -1;
	m_CitizenDeleteConfirm = false;
	m_CitizenMoveMode = 0;
	m_CitizenMoveIndex = -1;
	if (wasAnimal)
		SaveAnimals();
	else
		SaveCitizens();
}

void HomecEngine::SetCitizenCanMove(int index, bool enabled)
{
	if (!m_CitizenSystem)
		return;
	if (auto* data = m_CitizenSystem->GetMutableData(index))
	{
		data->CanMove = enabled;
		SaveCitizenOrAnimalByIndex(index);
	}
}

void HomecEngine::SetCitizenAllowSocial(int index, bool enabled)
{
	if (!m_CitizenSystem)
		return;
	if (auto* data = m_CitizenSystem->GetMutableData(index))
	{
		data->AllowSocial = enabled;
		SaveCitizenOrAnimalByIndex(index);
	}
}

void HomecEngine::SetCitizenWalkSpeed(int index, float speed)
{
	if (!m_CitizenSystem)
		return;
	if (auto* data = m_CitizenSystem->GetMutableData(index))
	{
		data->WalkSpeed = std::clamp(speed, 0.2f, 4.0f);
		SaveCitizenOrAnimalByIndex(index);
	}
}

void HomecEngine::SetCitizenScale(int index, float scale)
{
	if (!m_CitizenSystem)
		return;
	if (auto* data = m_CitizenSystem->GetMutableData(index))
	{
		data->Scale = std::clamp(scale, 0.001f, 1.0f);
		m_CitizenSystem->ApplyDataToEntity(index);
		SaveCitizenOrAnimalByIndex(index);
	}
}

bool HomecEngine::AreCitizensSimulationEnabled() const
{
	return m_CitizenSystem ? m_CitizenSystem->IsSimulationEnabled() : false;
}

int HomecEngine::GetCitizenCount() const
{
	return m_CitizenSystem ? m_CitizenSystem->GetCount() : 0;
}

int HomecEngine::GetAnimalCount() const
{
	return m_CitizenSystem ? m_CitizenSystem->GetAnimalCount() : 0;
}

int HomecEngine::GetCitizenModelCount() const
{
	return m_CitizenSystem ? static_cast<int>(m_CitizenSystem->GetModelCatalog().size()) : 0;
}

int HomecEngine::GetAnimalModelCount() const
{
	return m_CitizenSystem ? static_cast<int>(m_CitizenSystem->GetAnimalModelCatalog().size()) : 0;
}

int HomecEngine::GetCitizenRoamAreaCount() const
{
	return m_CitizenSystem ? m_CitizenSystem->GetRoamAreaCount() : 0;
}

int HomecEngine::GetCitizenRoamPointCount() const
{
	return m_CitizenSystem ? m_CitizenSystem->GetRoamPointCount() : 0;
}

int HomecEngine::GetCitizenRoamPathCount() const
{
	return m_CitizenSystem ? m_CitizenSystem->GetRoamPathCount() : 0;
}

int HomecEngine::GetAnimalLocationCount() const
{
	return m_CitizenSystem ? m_CitizenSystem->GetAnimalRoamAreaCount() : 0;
}

std::string HomecEngine::GetCitizenModelName(int index) const
{
	if (!m_CitizenSystem)
		return {};
	const auto& models = m_CitizenSystem->GetModelCatalog();
	if (index < 0 || index >= static_cast<int>(models.size()))
		return {};
	return models[index].DisplayName;
}

std::string HomecEngine::GetAnimalModelName(int index) const
{
	if (!m_CitizenSystem)
		return {};
	const auto& models = m_CitizenSystem->GetAnimalModelCatalog();
	if (index < 0 || index >= static_cast<int>(models.size()))
		return {};
	return models[index].RelativePath.empty() ? models[index].DisplayName : models[index].RelativePath;
}

std::string HomecEngine::GetCitizenName(int index) const
{
	if (!m_CitizenSystem)
		return {};
	const auto* data = m_CitizenSystem->GetData(index);
	return data ? data->Name : std::string();
}

bool HomecEngine::GetCitizenIsAnimal(int index) const
{
	return m_CitizenSystem ? m_CitizenSystem->IsAnimal(index) : false;
}

bool HomecEngine::GetCitizenCanMove(int index) const
{
	if (!m_CitizenSystem)
		return false;
	const auto* data = m_CitizenSystem->GetData(index);
	return data ? data->CanMove : false;
}

bool HomecEngine::GetCitizenAllowSocial(int index) const
{
	if (!m_CitizenSystem)
		return false;
	const auto* data = m_CitizenSystem->GetData(index);
	return data ? data->AllowSocial : false;
}

float HomecEngine::GetCitizenWalkSpeed(int index) const
{
	if (!m_CitizenSystem)
		return 0.0f;
	const auto* data = m_CitizenSystem->GetData(index);
	return data ? data->WalkSpeed : 0.0f;
}

float HomecEngine::GetCitizenScale(int index) const
{
	if (!m_CitizenSystem)
		return 0.0f;
	const auto* data = m_CitizenSystem->GetData(index);
	return data ? data->Scale : 0.0f;
}

std::string HomecEngine::GetCitizenStatusText() const
{
	return m_CitizenSystem ? m_CitizenSystem->GetLastStatus() : std::string("Citizen system is not ready.");
}

std::string HomecEngine::GetAnimalStatusText() const
{
	return m_CitizenSystem ? m_CitizenSystem->GetLastStatus() : std::string("Animal system is not ready.");
}

void HomecEngine::LoadNpcs()
{
	if (!m_NpcSystem || !m_MapManager)
		return;

	m_NpcSystem->ScanAssets();

	const std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty())
		return;

	const std::string jsonPath = mapDir + "/npcs.json";
	if (std::filesystem::exists(jsonPath))
	{
		m_NpcSystem->LoadFromJSON(jsonPath);
	}
	else
	{
		m_NpcSystem->Clear();
		OutputDebugStringA("[NpcSystem] npcs.json bulunamadi, NPC yok.\n");
	}
	m_MinimapMarkerCacheDirty = true;
}

void HomecEngine::SaveNpcs()
{
	if (!m_NpcSystem || !m_MapManager)
		return;

	const std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty())
		return;

	m_NpcSystem->SaveToJSON(mapDir + "/npcs.json");
	m_MinimapMarkerCacheDirty = true;
}

void HomecEngine::ReloadNpcs()
{
	if (!m_NpcSystem)
		return;

	m_NpcSystem->Clear();
	m_SelectedNpcIdx = -1;
	m_NpcMoveMode = false;
	m_NpcPlaceMode = false;
	m_NpcDeleteConfirm = false;
	LoadNpcs();
}

void HomecEngine::ReloadNpcAssets()
{
	if (!m_NpcSystem)
		return;

	m_NpcSystem->ScanAssets();
	if (m_SelectedNpcModelIdx >= static_cast<int>(m_NpcSystem->GetModelCatalog().size()))
		m_SelectedNpcModelIdx = 0;
}

void HomecEngine::SetNpcEditorOpen(bool open)
{
	if (!m_OfflineMode || !m_Scene || !m_NpcSystem)
		return;

	if (m_NpcEditorOpen == open)
		return;

	m_NpcEditorOpen = open;
	if (m_NpcEditorOpen)
	{
		m_NpcSystem->ScanAssets();
		if (m_SelectedNpcModelIdx >= static_cast<int>(m_NpcSystem->GetModelCatalog().size()))
			m_SelectedNpcModelIdx = 0;
	}
	else
	{
		m_NpcPlaceMode = false;
		m_NpcMoveMode = false;
		m_NpcDeleteConfirm = false;
		m_NpcPreviewHitValid = false;
		m_NpcTransformDirty = false;
	}
}

void HomecEngine::SetNpcPlaceModelIndex(int modelIndex)
{
	if (!m_NpcSystem)
		return;

	if (m_NpcSystem->GetModelCatalog().empty())
		m_NpcSystem->ScanAssets();

	const auto& models = m_NpcSystem->GetModelCatalog();
	if (modelIndex < 0 || modelIndex >= static_cast<int>(models.size()))
		return;

	m_NpcEditorOpen = true;
	m_SelectedNpcModelIdx = modelIndex;
	m_NpcPlaceMode = true;
	m_NpcMoveMode = false;
	m_NpcDeleteConfirm = false;

	m_GrassPlaceMode = false;
	m_DecalPlaceMode = false;
	m_MonsterPlaceMode = false;
	m_CitizenPlaceMode = false;
	m_CitizenPlaceAnimal = false;
	m_CitizenAddWaypointMode = false;
	m_CitizenRoamPathMode = false;
	m_CitizenRoamEraseMode = false;
	m_AnimalLocationPlaceMode = false;
	m_CitizenPathStartLocation = -1;
}

void HomecEngine::SetSelectedNpcIndex(int index)
{
	if (!m_NpcSystem)
		return;

	m_SelectedNpcIdx = (index >= 0 && index < m_NpcSystem->GetCount()) ? index : -1;
	m_SelectedCitizenIdx = -1;
	m_SelectedCitizenLocationIdx = -1;
	m_SelectedAnimalLocationIdx = -1;
	m_SelectedCitizenPathIdx = -1;
	m_CitizenPathStartLocation = -1;
	m_SelectedMonsterIdx = -1;
	m_SelectedVegIndex = -1;
	m_SelectedVegIndices.clear();
	m_SelectedVegTransformDirty = false;
	m_NpcPlaceMode = false;
	m_NpcMoveMode = false;
	m_NpcDeleteConfirm = false;
	m_AnimalLocationPlaceMode = false;
}

void HomecEngine::RemoveSelectedNpc()
{
	if (!m_NpcSystem || m_SelectedNpcIdx < 0 || m_SelectedNpcIdx >= m_NpcSystem->GetCount())
		return;

	m_NpcSystem->RemoveNpc(m_SelectedNpcIdx);
	m_SelectedNpcIdx = -1;
	m_NpcMoveMode = false;
	m_NpcDeleteConfirm = false;
	SaveNpcs();
}

void HomecEngine::SetNpcScale(int index, float scale)
{
	if (!m_NpcSystem)
		return;

	if (auto* data = m_NpcSystem->GetMutableData(index))
	{
		data->Scale = std::clamp(scale, 0.001f, 1.0f);
		m_NpcSystem->ApplyDataToEntity(index);
		SaveNpcs();
	}
}

void HomecEngine::SetNpcRotationDegrees(int index, float degrees)
{
	if (!m_NpcSystem)
		return;

	if (!std::isfinite(degrees))
		degrees = 0.0f;
	while (degrees < 0.0f)
		degrees += 360.0f;
	while (degrees >= 360.0f)
		degrees -= 360.0f;

	if (auto* data = m_NpcSystem->GetMutableData(index))
	{
		data->RotationDegrees = degrees;
		m_NpcSystem->ApplyDataToEntity(index);
		SaveNpcs();
	}
}

void HomecEngine::SetNpcModelRotationOffset(int index, const XMFLOAT3& degrees)
{
	if (!m_NpcSystem)
		return;

	const auto sanitize = [](float value)
	{
		if (!std::isfinite(value))
			return 0.0f;
		return std::clamp(value, -360.0f, 360.0f);
	};

	if (auto* data = m_NpcSystem->GetMutableData(index))
	{
		data->ModelRotationOffset = {
			sanitize(degrees.x),
			sanitize(degrees.y),
			sanitize(degrees.z)
		};
		m_NpcSystem->ApplyDataToEntity(index);
		SaveNpcs();
	}
}

int HomecEngine::GetNpcCount() const
{
	return m_NpcSystem ? m_NpcSystem->GetCount() : 0;
}

int HomecEngine::GetNpcModelCount() const
{
	return m_NpcSystem ? static_cast<int>(m_NpcSystem->GetModelCatalog().size()) : 0;
}

std::string HomecEngine::GetNpcModelName(int index) const
{
	if (!m_NpcSystem)
		return {};

	const auto& models = m_NpcSystem->GetModelCatalog();
	if (index < 0 || index >= static_cast<int>(models.size()))
		return {};
	return models[index].DisplayName;
}

std::string HomecEngine::GetNpcName(int index) const
{
	if (!m_NpcSystem)
		return {};

	const auto* data = m_NpcSystem->GetData(index);
	return data ? data->Name : std::string();
}

float HomecEngine::GetNpcScale(int index) const
{
	if (!m_NpcSystem)
		return 0.0f;

	const auto* data = m_NpcSystem->GetData(index);
	return data ? data->Scale : 0.0f;
}

float HomecEngine::GetNpcRotationDegrees(int index) const
{
	if (!m_NpcSystem)
		return 0.0f;

	const auto* data = m_NpcSystem->GetData(index);
	return data ? data->RotationDegrees : 0.0f;
}

XMFLOAT3 HomecEngine::GetNpcModelRotationOffset(int index) const
{
	if (!m_NpcSystem)
		return {};

	const auto* data = m_NpcSystem->GetData(index);
	return data ? data->ModelRotationOffset : XMFLOAT3{};
}

std::string HomecEngine::GetNpcStatusText() const
{
	return m_NpcSystem ? m_NpcSystem->GetLastStatus() : std::string("NPC system is not ready.");
}

void HomecEngine::InjectDebugPrivateMessage(uint32_t senderId, const std::wstring& senderName, const std::wstring& message)
{
	if (!m_GameUILayoutRuntime || message.empty())
		return;

	const uint32_t resolvedSenderId = senderId != 0 ? senderId : 9001;
	const std::wstring resolvedSenderName = senderName.empty()
		? (L"Player " + std::to_wstring(resolvedSenderId))
		: senderName;
	const uint32_t receiverId = m_LocalPlayerId != 0 ? m_LocalPlayerId : 1;
	const std::wstring receiverName = m_LocalPlayerName.empty() ? L"Admin" : m_LocalPlayerName;
	const std::wstring trimmedMessage = message.substr(0, 200);

	m_GameUILayoutRuntime->AddPrivateMessage(
		resolvedSenderId,
		resolvedSenderName,
		receiverId,
		receiverName,
		trimmedMessage,
		false);
	m_GameUILayoutRuntime->ShowScreen("MessageList");
}

bool HomecEngine::ApplyOfflineLevelUpTest(int levels, std::wstring& outMessage)
{
	if (!m_OfflineMode)
	{
		outMessage = L"Offline level test only works in AdminPanel offline mode.";
		return false;
	}

	if (!m_GameData)
		m_GameData = new GameDataManager();

	m_GameData->AddOfflineDebugLevels(levels);
	if (m_GameUIManager)
		m_GameUIManager->SetGameData(m_GameData);
	if (m_GameUILayoutRuntime)
		m_GameUILayoutRuntime->SetGameData(m_GameData);

	const auto& data = m_GameData->GetData();
	outMessage = L"Offline Lv " + std::to_wstring(data.Level) +
		L" | Skill points " + std::to_wstring(data.Stats.SkillPoints) +
		L" | Stat points " + std::to_wstring(data.Stats.StatPoints);
	return true;
}

bool HomecEngine::ApplyOfflineSkillCatalog(const std::vector<SkillData>& skills, std::wstring& outMessage)
{
	if (!m_OfflineMode)
	{
		outMessage = L"Offline skill catalog only works in AdminPanel offline mode.";
		return false;
	}

	if (skills.empty())
	{
		outMessage = L"No skills loaded from DB/API.";
		return false;
	}

	if (!m_GameData)
		m_GameData = new GameDataManager();

	if (!m_GameData->SetOfflineDebugSkills(skills))
	{
		outMessage = L"Could not apply DB skills to offline mode.";
		return false;
	}

	if (m_GameUIManager)
		m_GameUIManager->SetGameData(m_GameData);
	if (m_GameUILayoutRuntime)
		m_GameUILayoutRuntime->SetGameData(m_GameData);

	if (m_CombatSystem)
		m_CombatSystem->SetPlayerClass(m_GameData->GetClass());
	PreloadLocalSkillAnimations();

	outMessage = L"Offline skill catalog loaded: " + std::to_wstring(skills.size()) + L" skills.";
	return true;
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
			std::string ip;
			ip.reserve(customIP.size());
			for (wchar_t ch : customIP)
			{
				if ((ch >= L'0' && ch <= L'9') || ch == L'.' || ch == L':' || ch == L'-' ||
					(ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z'))
				{
					ip.push_back(static_cast<char>(ch));
				}
			}

			if (!ip.empty())
			{
				m_CustomServerIP = ip;
				m_ApiBaseUrl     = "http://" + ip + ":5000";
				m_GameServerHost = ip;
			}
		}

		m_LoginScreen->Shutdown();
		delete m_LoginScreen;
		m_LoginScreen = nullptr;

		Input::LoginScreenActive = false;

		m_ActiveServerName = L"Co-op Island";
		m_ActiveChannelName = L"Local";
		m_ActiveServerId = 0;
		m_ActiveChannelId = 0;
		StartGame();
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
	bool hDown = Input::IsHotkeyEnabled('H') && Input::IsKeyDown('H');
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
		m_LocalPlayerId = static_cast<uint32_t>(selectedChar.characterId);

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

	if (!m_LootBoxSystem)
	{
		m_LootBoxSystem = new LootBoxSystem();
		m_LootBoxSystem->SetRendererAndScene(m_Renderer, m_Scene);
	}

	if (!m_WorldObjectSystem)
	{
		m_WorldObjectSystem = new WorldObjectSystem();
		m_WorldObjectSystem->SetRendererAndScene(m_Renderer, m_Scene);
	}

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
				if (ok)
					m_LocalPlayerId = pid;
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
			{
				gd->ParseInitialData(pkt.Payload.data(), pkt.Payload.size());
				if (m_CombatSystem)
					m_CombatSystem->SetPlayerClass(gd->GetClass());
				ApplyLocalPlayerEquipmentVisuals();
				PreloadLocalSkillAnimations();
			}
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
		case 0x0160: // SMSG_LOOT_BOX_SPAWNED
		{
			if (!m_LootBoxSystem || pkt.Payload.size() < 20) break;
			size_t o = 0;
			uint32_t entityId = 0;
			float x = 0, y = 0, z = 0;
			uint32_t remainingMs = 0;
			std::memcpy(&entityId, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&x, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&y, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&z, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&remainingMs, pkt.Payload.data() + o, 4); o += 4;
			std::string resourceId = "monster_box";
			if (o + 2 <= pkt.Payload.size())
			{
				uint16_t len = 0;
				std::memcpy(&len, pkt.Payload.data() + o, 2); o += 2;
				if (o + len <= pkt.Payload.size())
					resourceId.assign(reinterpret_cast<const char*>(pkt.Payload.data() + o), len);
			}
			m_LootBoxSystem->Spawn(entityId, { x, y, z }, resourceId, remainingMs);
			break;
		}
		case 0x0161: // SMSG_LOOT_BOX_DESPAWNED
		{
			if (pkt.Payload.size() < 5) break;
			uint32_t entityId = 0;
			std::memcpy(&entityId, pkt.Payload.data(), 4);
			if (m_LootBoxSystem) m_LootBoxSystem->Despawn(entityId);
			if (m_GameUIManager && m_GameUIManager->GetLootBoxPanel())
				m_GameUIManager->GetLootBoxPanel()->CloseIfEntity(entityId);
			break;
		}
		case 0x0180: // SMSG_WORLD_OBJECT_SPAWN
		{
			if (!m_WorldObjectSystem || pkt.Payload.size() < 34) break;
			WorldObjectSystem::SpawnPacket spawn;
			size_t o = 0;
			std::memcpy(&spawn.WorldObjectId, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&spawn.TemplateId, pkt.Payload.data() + o, 4); o += 4;
			spawn.ObjectType = pkt.Payload[o++];
			spawn.State = pkt.Payload[o++];
			std::memcpy(&spawn.Position.x, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&spawn.Position.y, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&spawn.Position.z, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&spawn.RotY, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&spawn.CurrentHealth, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&spawn.MaxHealth, pkt.Payload.data() + o, 4);
			m_WorldObjectSystem->SpawnOrUpdate(spawn);
			break;
		}
		case 0x0181: // SMSG_WORLD_OBJECT_DESPAWN
		{
			if (pkt.Payload.size() < 5) break;
			uint32_t worldObjectId = 0;
			std::memcpy(&worldObjectId, pkt.Payload.data(), 4);
			if (m_WorldObjectSystem) m_WorldObjectSystem->Despawn(worldObjectId);
			if (m_PendingContainerObjectId == worldObjectId)
				m_PendingContainerObjectId = 0;
			if (gd)
				gd->ClearActiveContainer(worldObjectId);
			break;
		}
		case 0x0182: // SMSG_WORLD_OBJECT_UPDATE
		{
			if (!m_WorldObjectSystem || pkt.Payload.size() < 25) break;
			WorldObjectSystem::UpdatePacket update;
			size_t o = 0;
			std::memcpy(&update.WorldObjectId, pkt.Payload.data() + o, 4); o += 4;
			update.State = pkt.Payload[o++];
			std::memcpy(&update.CurrentHealth, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&update.Position.x, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&update.Position.y, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&update.Position.z, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&update.RotY, pkt.Payload.data() + o, 4);
			m_WorldObjectSystem->UpdateObject(update);
			if (update.State == 3)
			{
				if (m_PendingContainerObjectId == update.WorldObjectId)
					m_PendingContainerObjectId = 0;
				if (gd)
					gd->ClearActiveContainer(update.WorldObjectId);
			}
			break;
		}
		case 0x0162: // SMSG_LOOT_BOX_CONTENT
		{
			if (!m_GameUIManager || !m_GameUIManager->GetLootBoxPanel() || pkt.Payload.size() < 9) break;
			size_t o = 0;
			uint32_t entityId = 0;
			uint32_t remainingMs = 0;
			std::memcpy(&entityId, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&remainingMs, pkt.Payload.data() + o, 4); o += 4;
			uint8_t count = pkt.Payload[o++];
			std::array<LootBoxUISlot, 6> slots{};
			for (uint8_t i = 0; i < 6; ++i) slots[i].SlotIndex = i;
			for (uint8_t i = 0; i < count && i < 6 && o + 9 <= pkt.Payload.size(); ++i)
			{
				LootBoxUISlot slot;
				slot.SlotIndex = pkt.Payload[o++];
				std::memcpy(&slot.ItemTemplateId, pkt.Payload.data() + o, 4); o += 4;
				std::memcpy(&slot.Quantity, pkt.Payload.data() + o, 2); o += 2;
				slot.Rarity = pkt.Payload[o++];
				slot.IsClaimed = pkt.Payload[o++] != 0;
				if (slot.SlotIndex < 6) slots[slot.SlotIndex] = slot;
			}
			m_GameUIManager->GetLootBoxPanel()->Open(entityId, slots, remainingMs);
			break;
		}
		case 0x0163: // SMSG_LOOT_BOX_SLOT_UPDATED
		{
			if (!m_GameUIManager || !m_GameUIManager->GetLootBoxPanel() || pkt.Payload.size() < 12) break;
			size_t o = 0;
			uint32_t entityId = 0;
			std::memcpy(&entityId, pkt.Payload.data() + o, 4); o += 4;
			LootBoxUISlot slot;
			slot.SlotIndex = pkt.Payload[o++];
			std::memcpy(&slot.ItemTemplateId, pkt.Payload.data() + o, 4); o += 4;
			std::memcpy(&slot.Quantity, pkt.Payload.data() + o, 2); o += 2;
			slot.IsClaimed = pkt.Payload[o++] != 0;
			m_GameUIManager->GetLootBoxPanel()->ApplySlotUpdate(entityId, slot);
			break;
		}
		case 0x0164: // SMSG_LOOT_BOX_CLAIM_RESULT
		{
			if (pkt.Payload.size() >= 6)
			{
				uint32_t entityId = 0;
				std::memcpy(&entityId, pkt.Payload.data(), 4);
				uint8_t ok = pkt.Payload[4];
				uint8_t reason = pkt.Payload[5];
				OutputDebugStringA(("[LootBox] claim result id=" + std::to_string(entityId) +
					" ok=" + std::to_string(ok) + " reason=" + std::to_string(reason) + "\n").c_str());
			}
			break;
		}
		case 0x0120: // SMSG_ATTACK_RESULT
		{
			if (pkt.Payload.size() >= 20)
			{
				uint32_t attackerId = 0;
				uint32_t targetId = 0;
				uint32_t skillId = 0;
				int32_t damage = 0;
				uint32_t remainingHp = 0;
				std::memcpy(&attackerId, pkt.Payload.data(), 4);
				std::memcpy(&targetId, pkt.Payload.data() + 4, 4);
				std::memcpy(&skillId, pkt.Payload.data() + 8, 4);
				std::memcpy(&damage, pkt.Payload.data() + 12, 4);
				std::memcpy(&remainingHp, pkt.Payload.data() + 16, 4);

				auto monsterIt = m_ServerMonsterEntityIndices.find(targetId);
				if (monsterIt != m_ServerMonsterEntityIndices.end() && m_MonsterSystem)
				{
					const int idx = monsterIt->second;
					if (idx >= 0 && idx < m_MonsterSystem->GetCount() && damage > 0)
					{
						m_MonsterSystem->ApplyServerDamage(idx, damage, static_cast<int>(remainingHp));
						OutputDebugStringA(("[Network] monster hit entity=" + std::to_string(targetId) +
							" attacker=" + std::to_string(attackerId) +
							" skill=" + std::to_string(skillId) +
							" dmg=" + std::to_string(damage) +
							" hp=" + std::to_string(remainingHp) + "\n").c_str());
					}
				}
			}
			break;
		}
		case 0x0121: // SMSG_DAMAGE_TAKEN
		{
			if (pkt.Payload.size() >= 12)
			{
				uint32_t attackerId = 0;
				int32_t damage = 0;
				uint32_t currentHp = 0;
				std::memcpy(&attackerId, pkt.Payload.data(), 4);
				std::memcpy(&damage, pkt.Payload.data() + 4, 4);
				std::memcpy(&currentHp, pkt.Payload.data() + 8, 4);
				if (gd)
					gd->ApplyDamageTaken(static_cast<int32_t>(currentHp));
				if (m_CombatLog && damage > 0)
					m_CombatLog->AddMessage(L"Damage taken: " + std::to_wstring(damage), 1.0f, 0.35f, 0.25f);
				OutputDebugStringA(("[Network] damage taken attacker=" + std::to_string(attackerId) +
					" dmg=" + std::to_string(damage) +
					" hp=" + std::to_string(currentHp) + "\n").c_str());
			}
			break;
		}
		case 0x0122: // SMSG_PLAYER_DEAD
		{
			if (pkt.Payload.size() >= 4)
			{
				uint32_t entityId = 0;
				std::memcpy(&entityId, pkt.Payload.data(), 4);
				if (gd && entityId == m_LocalPlayerId)
				{
					gd->MarkDead();
					if (m_CombatLog)
						m_CombatLog->AddMessage(L"You died.", 1.0f, 0.2f, 0.2f);
				}
				else if (rp)
				{
					rp->Despawn(entityId);
				}
			}
			break;
		}
		case 0x0170: // SMSG_MONSTER_SPAWN
		{
			SpawnServerMonsterFromPacket(pkt);
			break;
		}
		case 0x0171: // SMSG_MONSTER_DESPAWN
		{
			if (pkt.Payload.size() >= 4)
			{
				uint32_t entityId = 0;
				std::memcpy(&entityId, pkt.Payload.data(), sizeof(uint32_t));
				RemoveServerMonsterEntity(entityId);
			}
			break;
		}
		case 0x0183: // SMSG_SURVIVAL_STATE_UPDATE
		{
			if (pkt.Payload.size() >= 28)
			{
				uint32_t playerId = 0;
				int32_t currentHP = 0;
				int32_t maxHP = 0;
				int32_t hunger = 0;
				int32_t thirst = 0;
				int32_t stamina = 0;
				int32_t temperature = 0;

				size_t o = 0;
				std::memcpy(&playerId, pkt.Payload.data() + o, sizeof(playerId)); o += sizeof(playerId);
				std::memcpy(&currentHP, pkt.Payload.data() + o, sizeof(currentHP)); o += sizeof(currentHP);
				std::memcpy(&maxHP, pkt.Payload.data() + o, sizeof(maxHP)); o += sizeof(maxHP);
				std::memcpy(&hunger, pkt.Payload.data() + o, sizeof(hunger)); o += sizeof(hunger);
				std::memcpy(&thirst, pkt.Payload.data() + o, sizeof(thirst)); o += sizeof(thirst);
				std::memcpy(&stamina, pkt.Payload.data() + o, sizeof(stamina)); o += sizeof(stamina);
				std::memcpy(&temperature, pkt.Payload.data() + o, sizeof(temperature));

				if (gd)
					gd->ApplySurvivalStateUpdate(playerId, currentHP, maxHP,
						hunger, thirst, stamina, temperature);
			}
			break;
		}
		case 0x0184: // SMSG_CONTAINER_CONTENT
		{
			if (pkt.Payload.size() >= 6)
			{
				size_t o = 0;
				uint32_t worldObjectId = 0;
				uint16_t slotCount = 0;
				std::memcpy(&worldObjectId, pkt.Payload.data() + o, sizeof(worldObjectId)); o += sizeof(worldObjectId);
				std::memcpy(&slotCount, pkt.Payload.data() + o, sizeof(slotCount)); o += sizeof(slotCount);

				std::vector<SurvivalContainerSlotData> slots;
				slots.reserve((std::min<uint16_t>)(slotCount, 64));
				for (uint16_t i = 0; i < slotCount && i < 64 && o + 10 <= pkt.Payload.size(); ++i)
				{
					SurvivalContainerSlotData slot;
					std::memcpy(&slot.SlotIndex, pkt.Payload.data() + o, sizeof(slot.SlotIndex)); o += sizeof(slot.SlotIndex);
					std::memcpy(&slot.ItemTemplateId, pkt.Payload.data() + o, sizeof(slot.ItemTemplateId)); o += sizeof(slot.ItemTemplateId);
					uint16_t quantity = 0;
					std::memcpy(&quantity, pkt.Payload.data() + o, sizeof(quantity)); o += sizeof(quantity);
					slot.Quantity = quantity;
					if (slot.ItemTemplateId != 0 && slot.Quantity != 0)
						slots.push_back(slot);
				}

				if (gd)
				{
					const uint32_t activeContainerId = gd->GetData().ActiveContainer.WorldObjectId;
					if (m_PendingContainerObjectId != 0 &&
						worldObjectId != m_PendingContainerObjectId)
					{
						OutputDebugStringA(("[Survival] ignored container snapshot mismatch objectId=" +
							std::to_string(worldObjectId) +
							" pending=" + std::to_string(m_PendingContainerObjectId) + "\n").c_str());
						break;
					}

					if (m_PendingContainerObjectId == 0 &&
						activeContainerId != 0 &&
						activeContainerId != worldObjectId)
					{
						OutputDebugStringA(("[Survival] ignored unsolicited container snapshot objectId=" +
							std::to_string(worldObjectId) +
							" active=" + std::to_string(activeContainerId) + "\n").c_str());
						break;
					}

					gd->ApplyContainerSnapshot(worldObjectId, slots);
					if (m_PendingContainerObjectId == worldObjectId)
						m_PendingContainerObjectId = 0;
				}
			}
			break;
		}
		case 0x0140: // SMSG_INVENTORY_UPDATE
		{
			if (pkt.Payload.size() >= 10)
			{
				uint32_t slot = 0, item = 0; uint16_t qty = 0;
				std::memcpy(&slot, pkt.Payload.data(), 4);
				std::memcpy(&item, pkt.Payload.data() + 4, 4);
				std::memcpy(&qty, pkt.Payload.data() + 8, 2);
				if (gd)
					gd->ApplyInventoryUpdate(slot, item, qty);
				OutputDebugStringA(("[Inventory] update slot=" + std::to_string(slot) +
					" item=" + std::to_string(item) + " qty=" + std::to_string(qty) + "\n").c_str());
			}
			break;
		}
		case 0x0130: // SMSG_CHAT_MESSAGE
		{
			if (pkt.Payload.size() < 11) break;

			size_t o = 0;
			uint8_t channel = pkt.Payload[o++];
			(void)channel;

			uint32_t senderId = 0;
			std::memcpy(&senderId, pkt.Payload.data() + o, sizeof(uint32_t));
			o += sizeof(uint32_t);

			uint32_t targetId = 0;
			std::memcpy(&targetId, pkt.Payload.data() + o, sizeof(uint32_t));
			o += sizeof(uint32_t);
			(void)targetId;

			uint16_t messageLen = 0;
			std::memcpy(&messageLen, pkt.Payload.data() + o, sizeof(uint16_t));
			o += sizeof(uint16_t);
			if (messageLen == 0 || messageLen > 240 || o + messageLen > pkt.Payload.size()) break;

			std::string message(reinterpret_cast<const char*>(pkt.Payload.data() + o), messageLen);
			std::wstring sender = L"Player " + std::to_wstring(senderId);
			if (senderId == m_LocalPlayerId && !m_LocalPlayerName.empty())
				sender = m_LocalPlayerName;
			else if (m_RemotePlayers)
			{
				RemotePlayerData senderData{};
				if (m_RemotePlayers->TryGetPlayer(senderId, senderData) && !senderData.Name.empty())
					sender = Utf8ToWideString(senderData.Name);
			}

			if (channel == 3)
			{
				if (senderId == m_LocalPlayerId)
					break;

				if (m_GameUILayoutRuntime)
				{
					m_GameUILayoutRuntime->AddPrivateMessage(
						senderId,
						sender,
						targetId,
						m_LocalPlayerName.empty() ? L"Admin" : m_LocalPlayerName,
						Utf8ToWideString(message),
						false);
				}
				break;
			}

			if (m_GameUILayoutRuntime)
				m_GameUILayoutRuntime->AddChatMessage(sender, Utf8ToWideString(message));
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

	if (m_OfflineMode && !m_GameData)
	{
		m_GameData = new GameDataManager();
		m_GameData->EnsureOfflineDebugData();
	}

	m_MapManager = new MapManager();
	// MapManager harita yuklerken map.json'daki water settings'i (RTT quality
	// + RefRefrParams) dogrudan renderer'a uygulayabilsin diye renderer
	// pointer'i veriyoruz. nullptr verilirse pass tamamen atlanir (gri-bilim
	// tarafi etkilenmez).
	m_MapManager->SetRenderer(m_Renderer);
	m_Console = new GameConsole();

	if (!m_OfflineMode)
	{
		m_DisconnectDialog = new DisconnectDialog();
		m_DisconnectDialog->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);
	}

	// SettingsManager
	m_SettingsManager = new SettingsManager();
	m_SettingsManager->SetRenderer(m_Renderer);
	m_SettingsManager->SetHwnd(g_hwnd);
	m_SettingsManager->SetScene(m_Scene);
	m_SettingsManager->SetLanguageApplyCallback([this](const std::string& languageCode) {
		if (!m_LocalizationManager)
			return;

		m_LocalizationManager->SetLanguage(languageCode);
		if (m_PauseMenu)
			m_PauseMenu->RefreshLocalizedText();
		if (m_SettingsMenu)
			m_SettingsMenu->RefreshLocalizedText();
	});
	m_SettingsManager->LoadSettings(m_SettingsManager->GetDefaultConfigPath());
	m_SettingsManager->ApplySettings();

	// Pause menu & settings menu
	m_PauseMenu = new PauseMenu();
	m_PauseMenu->SetLocalizationManager(m_LocalizationManager);
	m_PauseMenu->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);

	m_SettingsMenu = new SettingsMenu();
	m_SettingsMenu->SetLocalizationManager(m_LocalizationManager);
	m_SettingsMenu->SetSettingsManager(m_SettingsManager);
	m_SettingsMenu->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);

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
	m_GameUILayoutRuntime->SetLocalizationManager(m_LocalizationManager);
	m_GameUILayoutRuntime->SetHotkeysEnabled(m_GameLayoutHotkeysEnabled);
	m_GameUILayoutRuntime->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);
	if (m_GameData)
		m_GameUILayoutRuntime->SetGameData(m_GameData);
	m_GameUILayoutRuntime->SetChatSubmitCallback([this](const std::wstring& message)
	{
		if (message.empty() || !m_GameUILayoutRuntime)
			return;

		if (!m_OfflineMode && m_Network && m_Network->IsConnected())
		{
			m_Network->SendChatMessage(0, WideStringToUtf8(message));
			return;
		}

		m_GameUILayoutRuntime->AddChatMessage(m_LocalPlayerName.empty() ? L"Admin" : m_LocalPlayerName, message);
	});
	m_GameUILayoutRuntime->SetPrivateMessageSubmitCallback([this](uint32_t targetPlayerId, const std::wstring& message)
	{
		if (targetPlayerId == 0 || message.empty())
			return;

		if (!m_OfflineMode && m_Network && m_Network->IsConnected())
			m_Network->SendPrivateMessage(targetPlayerId, WideStringToUtf8(message));
	});
	m_GameUILayoutRuntime->SetSkillPointAllocateCallback([this](uint32_t skillId)
	{
		if (skillId == 0)
			return;

		if (m_OfflineMode)
		{
			if (!m_GameData)
			{
				m_GameData = new GameDataManager();
				m_GameData->EnsureOfflineDebugData();
				if (m_GameUIManager)
					m_GameUIManager->SetGameData(m_GameData);
				if (m_GameUILayoutRuntime)
					m_GameUILayoutRuntime->SetGameData(m_GameData);
			}
			m_GameData->AllocateOfflineSkillPoint(skillId);
			return;
		}

		if (!m_Network || !m_Network->IsConnected())
			return;

		m_Network->SendAllocateSkillPoint(skillId);
	});
	m_GameUILayoutRuntime->SetSkillSlotAssignCallback([this](uint32_t skillId, int32_t pageIndex, int32_t slotIndex)
	{
		if (skillId == 0)
			return;

		if (!m_GameData)
		{
			m_GameData = new GameDataManager();
			m_GameData->EnsureOfflineDebugData();
			if (m_GameUIManager)
				m_GameUIManager->SetGameData(m_GameData);
			if (m_GameUILayoutRuntime)
				m_GameUILayoutRuntime->SetGameData(m_GameData);
		}

		m_GameData->AssignSkillToHotbar(skillId, pageIndex, slotIndex);

		if (!m_OfflineMode && m_Network && m_Network->IsConnected())
		{
			m_Network->SendAssignSkillSlot(
				skillId,
				static_cast<uint8_t>((std::clamp)(pageIndex, 0, 7)),
				static_cast<uint8_t>((std::clamp)(slotIndex, 0, 9)));
		}
	});
	m_GameUILayoutRuntime->SetSkillUseCallback([this](uint32_t skillId)
	{
		if (skillId == 0 || !m_CombatSystem)
			return;

		m_CombatSystem->SetSelectedTarget(m_SelectedMonsterIdx);
		m_CombatSystem->HandleSkill(skillId);
	});

	// Combat log
	m_CombatLog = new CombatLog();
	m_CombatLog->Initialize(m_Renderer, m_UI, m_ViewportW, m_ViewportH);
	if (m_GameUILayoutRuntime)
		m_GameUILayoutRuntime->SetCombatLog(m_CombatLog);

	OutputDebugStringA("[HomecEngine] MapManager ile OakHollow yukleniyor...\n");
	if (!m_MapManager->BeginLoadMap("OakHollow", m_Scene,
		m_Renderer->GetDevice(), m_Renderer->GetContext()))
	{
		OutputDebugStringA("[HomecEngine] MapManager basarisiz, fallback LoadDefaultScene\n");
		m_Scene->LoadDefaultScene(m_Renderer->GetDevice(), m_Renderer->GetContext());
	}

	// Monster system - JSON'dan yukle
	m_MonsterSystem = new MonsterSystem();
	m_MonsterSystem->SetRendererAndScene(m_Renderer, m_Scene);
	m_ServerMonsterEntityIndices.clear();
	LoadMonsters();
	if (m_MonsterSystem->GetCount() > 0)
	{
		// HP = player attack * 2 (2 vurusluk)
		if (m_GameData && m_GameData->IsLoaded() && m_GameData->GetAttack() > 0)
			m_MonsterSystem->SetAllMaxHP(m_GameData->GetAttack() * 2);
	}

	m_CitizenSystem = new CitizenSystem();
	m_CitizenSystem->SetRendererAndScene(m_Renderer, m_Scene);
	LoadCitizens();

	m_NpcSystem = new NpcSystem();
	m_NpcSystem->SetRendererAndScene(m_Renderer, m_Scene);
	LoadNpcs();

	// Combat system (skill animations)
	m_CombatSystem = new CombatSystem();
	m_CombatSystem->SetRendererAndScene(m_Renderer, m_Scene);
	m_CombatSystem->SetMonsterSystem(m_MonsterSystem);
	m_CombatSystem->SetCombatLog(m_CombatLog);
	m_CombatSystem->SetGameData(m_GameData);
	m_CombatSystem->SetServerAttackFunc([this](int monsterIdx, uint32_t skillId) -> bool
	{
		if (m_OfflineMode || !m_Network || !m_Network->IsConnected())
			return false;

		for (const auto& [entityId, index] : m_ServerMonsterEntityIndices)
		{
			if (index == monsterIdx)
			{
				m_Network->SendAttack(entityId, skillId);
				return true;
			}
		}

		return false;
	});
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
		// any non-ASCII char which could break the decal texture enumeration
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
	ClearHorseMountPreview(false);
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

	if (m_LocalizationManager)
	{
		delete m_LocalizationManager;
		m_LocalizationManager = nullptr;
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

	if (m_LootBoxSystem)
	{
		delete m_LootBoxSystem;
		m_LootBoxSystem = nullptr;
	}

	if (m_WorldObjectSystem)
	{
		delete m_WorldObjectSystem;
		m_WorldObjectSystem = nullptr;
	}

	if (m_MonsterSystem)
	{
		delete m_MonsterSystem;
		m_MonsterSystem = nullptr;
	}

	if (m_CitizenSystem)
	{
		delete m_CitizenSystem;
		m_CitizenSystem = nullptr;
	}

	if (m_NpcSystem)
	{
		delete m_NpcSystem;
		m_NpcSystem = nullptr;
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
		InvalidateSceneEntityCaches();
		delete m_Scene;
		m_Scene = nullptr;
	}

	if (m_VisibilityMgr)
	{
		delete m_VisibilityMgr;
		m_VisibilityMgr = nullptr;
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
	while (!s.empty() && (s.front() == '"' || s.front() == '\'' || s.front() == '`' || std::isspace(static_cast<unsigned char>(s.front()))))
		s.erase(s.begin());
	while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
		s.pop_back();
	std::transform(s.begin(), s.end(), s.begin(),
		[](unsigned char c) { return (char)std::tolower(c); });
	return s;
}

static std::string ToLowerAscii(std::string value)
{
	std::transform(value.begin(), value.end(), value.begin(),
		[](unsigned char c) { return (char)std::tolower(c); });
	return value;
}

static bool ResolveWeaponAssetPath(const std::string& assetsPath,
	const std::string& weaponName,
	std::filesystem::path& outPath)
{
	outPath.clear();
	if (assetsPath.empty() || weaponName.empty())
	{
		return false;
	}

	const std::filesystem::path weaponsRoot = std::filesystem::path(assetsPath) / "Weapons";
	if (!std::filesystem::exists(weaponsRoot))
	{
		return false;
	}

	std::string lookupName = ToLowerAscii(weaponName);
	const std::string fbxSuffix = ".fbx";
	if (lookupName.size() > fbxSuffix.size() &&
		lookupName.substr(lookupName.size() - fbxSuffix.size()) == fbxSuffix)
	{
		lookupName.erase(lookupName.size() - fbxSuffix.size());
	}

	for (const auto& entry : std::filesystem::recursive_directory_iterator(weaponsRoot))
	{
		if (!entry.is_directory())
		{
			continue;
		}

		const std::filesystem::path folderPath = entry.path();
		if (ToLowerAscii(folderPath.filename().string()) != lookupName)
		{
			continue;
		}

		const std::filesystem::path exactFile = folderPath / (folderPath.filename().string() + ".fbx");
		if (std::filesystem::exists(exactFile))
		{
			outPath = exactFile;
			return true;
		}
	}

	for (const auto& entry : std::filesystem::recursive_directory_iterator(weaponsRoot))
	{
		if (!entry.is_regular_file() || entry.path().extension() != ".fbx")
		{
			continue;
		}

		if (ToLowerAscii(entry.path().stem().string()) == lookupName)
		{
			outPath = entry.path();
			return true;
		}
	}

	return false;
}

static std::string CharacterAssetFolderName(const std::string& charName)
{
	const std::string lower = ToLowerAscii(charName);
	if (lower == "warrior") return "Warrior";
	if (lower == "hunter") return "Hunter";
	if (lower == "mage") return "Mage";
	if (lower == "priest") return "Priest";
	if (lower.empty()) return "Hunter";

	std::string result = lower;
	result[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(result[0])));
	return result;
}

static std::filesystem::path FirstExistingPath(const std::vector<std::filesystem::path>& candidates)
{
	for (const auto& candidate : candidates)
	{
		if (!candidate.empty() && std::filesystem::exists(candidate))
			return candidate;
	}

	return {};
}

static bool ResolveEquipmentVisualAssetPath(const std::string& assetsPath,
	const std::string& visualModelPath,
	std::filesystem::path& outPath)
{
	outPath.clear();
	if (assetsPath.empty() || visualModelPath.empty())
		return false;

	std::filesystem::path candidate = std::filesystem::path(visualModelPath);
	if (candidate.is_absolute())
	{
		if (std::filesystem::exists(candidate))
		{
			outPath = candidate;
			return true;
		}
		return false;
	}

	candidate = std::filesystem::path(assetsPath) / candidate;
	if (std::filesystem::exists(candidate))
	{
		outPath = candidate;
		return true;
	}

	std::string normalized = visualModelPath;
	std::replace(normalized.begin(), normalized.end(), '\\', '/');
	const std::string legacyEquipmentPrefix = "Equipment/";
	if (normalized.rfind(legacyEquipmentPrefix, 0) == 0)
	{
		const std::string rest = normalized.substr(legacyEquipmentPrefix.size());
		const size_t slash = rest.find('/');
		if (slash != std::string::npos)
		{
			const std::string jobFolder = CharacterAssetFolderName(rest.substr(0, slash));
			const std::string slotAndFile = rest.substr(slash + 1);
			const std::filesystem::path migrated =
				std::filesystem::path(assetsPath) / "Characters" / jobFolder / "Equipment" / std::filesystem::path(slotAndFile);
			if (std::filesystem::exists(migrated))
			{
				outPath = migrated;
				return true;
			}
		}
	}

	return false;
}

static bool ResolveCharacterBaseAssetPaths(const std::string& assetsPath,
	const std::string& charName,
	std::string& outBasePath,
	std::string& outIdlePath,
	std::string& outRunPath,
	std::string& outBackwardPath)
{
	outBasePath.clear();
	outIdlePath.clear();
	outRunPath.clear();
	outBackwardPath.clear();

	if (assetsPath.empty())
		return false;

	const std::string jobFolder = CharacterAssetFolderName(charName);
	const std::string legacyFolder = ToLowerAscii(charName.empty() ? std::string("hunter") : charName);
	const std::filesystem::path assetsRoot = std::filesystem::path(assetsPath);
	const std::filesystem::path baseDir = assetsRoot / "Characters" / jobFolder / "Base";
	const std::filesystem::path legacyDir = assetsRoot / "Models" / legacyFolder;

	const std::filesystem::path basePath = FirstExistingPath({
		baseDir / "T-Pose.fbx",
		baseDir / (jobFolder + ".fbx"),
		baseDir / "hunter.fbx",
		legacyDir / "T-Pose.fbx",
		legacyDir / (legacyFolder + ".fbx"),
		legacyDir / "hunter.fbx",
	});

	if (basePath.empty())
		return false;

	std::filesystem::path idlePath = FirstExistingPath({
		baseDir / "Idle.fbx",
		legacyDir / "Idle.fbx",
	});

	std::filesystem::path runPath = FirstExistingPath({
		baseDir / "Walking_forward.fbx",
		baseDir / "run.fbx",
		legacyDir / "Walking_forward.fbx",
		legacyDir / "run.fbx",
	});

	std::filesystem::path backPath = FirstExistingPath({
		baseDir / "Walking_back.fbx",
		legacyDir / "Walking_back.fbx",
	});

	if (idlePath.empty()) idlePath = basePath;
	if (runPath.empty()) runPath = idlePath;
	if (backPath.empty()) backPath = runPath;

	outBasePath = basePath.string();
	outIdlePath = idlePath.string();
	outRunPath = runPath.string();
	outBackwardPath = backPath.string();
	return true;
}

static const std::vector<std::pair<EquipmentSlot, std::string>>& OfflineEquipmentSlotFolders()
{
	static const std::vector<std::pair<EquipmentSlot, std::string>> slots = {
		{ EquipmentSlot::Head,  "Head" },
		{ EquipmentSlot::Chest, "Chest" },
		{ EquipmentSlot::Legs,  "Legs" },
		{ EquipmentSlot::Hands, "Hands" },
		{ EquipmentSlot::Feet,  "Feet" },
	};
	return slots;
}

static bool ResolveOfflineEquipmentSlot(const std::string& slotName,
	EquipmentSlot& outSlot,
	std::string& outFolderName)
{
	const std::string lower = ToLowerAscii(slotName);
	for (const auto& [slot, folder] : OfflineEquipmentSlotFolders())
	{
		if (ToLowerAscii(folder) == lower)
		{
			outSlot = slot;
			outFolderName = folder;
			return true;
		}
	}

	if (lower == "helmet") { outSlot = EquipmentSlot::Head; outFolderName = "Head"; return true; }
	if (lower == "armor" || lower == "body") { outSlot = EquipmentSlot::Chest; outFolderName = "Chest"; return true; }
	if (lower == "pants" || lower == "pads") { outSlot = EquipmentSlot::Legs; outFolderName = "Legs"; return true; }
	if (lower == "gloves" || lower == "gauntlets") { outSlot = EquipmentSlot::Hands; outFolderName = "Hands"; return true; }
	if (lower == "boots") { outSlot = EquipmentSlot::Feet; outFolderName = "Feet"; return true; }
	return false;
}

static std::filesystem::path FindFirstFbxFile(const std::filesystem::path& dir)
{
	if (!std::filesystem::exists(dir))
		return {};

	std::vector<std::filesystem::path> candidates;
	for (const auto& entry : std::filesystem::directory_iterator(dir))
	{
		if (!entry.is_regular_file())
			continue;
		if (ToLowerAscii(entry.path().extension().string()) == ".fbx")
			candidates.push_back(entry.path());
	}

	std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
		return ToLowerAscii(a.filename().string()) < ToLowerAscii(b.filename().string());
	});

	return candidates.empty() ? std::filesystem::path{} : candidates.front();
}

static const wchar_t* ApplyWeaponEffectPreset(WeaponFlameComponent& weaponFlame, int mode)
{
	mode = WeaponFlameComponent::ClampWeaponEffectPreset(mode);
	weaponFlame.ApplyWeaponEffectPreset(mode);
	return WeaponFlameComponent::GetWeaponEffectPresetName(mode);
}

static int ParseWeaponEffectMode(const std::string& value)
{
	if (value == "off" || value == "kapali" || value == "none")
		return WeaponFlameComponent::WeaponEffectPresetNone;
	if (value == "fire" || value == "ates")
		return WeaponFlameComponent::WeaponEffectPresetFire;
	if (value == "test" || value == "testflame" || value == "test_flame" || value == "flame" || value == "alev")
		return WeaponFlameComponent::WeaponEffectPresetTestFlame;
	if (value == "ice" || value == "glacier" || value == "buz" || value == "frost")
		return WeaponFlameComponent::WeaponEffectPresetGlacier;
	if (value == "lightning" || value == "electric" || value == "simsek")
		return WeaponFlameComponent::WeaponEffectPresetLightning;
	if (value == "1")
		return 1;
	if (value == "2")
		return 2;
	if (value == "3")
		return 3;
	if (value == "4")
		return 4;
	return std::atoi(value.c_str());
}

bool HomecEngine::SetWeaponEffectPreset(int preset)
{
	const int clampedPreset = WeaponFlameComponent::ClampWeaponEffectPreset(preset);
	if (m_SettingsManager)
		m_SettingsManager->Gameplay().WeaponEffect.Index = clampedPreset;

	Entity* player = m_Scene ? GetCachedPlayerEntity() : nullptr;
	auto* weaponFlame = player ? player->GetComponent<WeaponFlameComponent>() : nullptr;
	if (!weaponFlame)
	{
		if (m_SettingsManager)
			m_SettingsManager->ApplyGameplaySettings();
		return false;
	}

	ApplyWeaponEffectPreset(*weaponFlame, clampedPreset);
	return true;
}

int HomecEngine::GetWeaponEffectPreset() const
{
	if (!m_SettingsManager)
		return WeaponFlameComponent::WeaponEffectPresetNone;

	return WeaponFlameComponent::ClampWeaponEffectPreset(
		m_SettingsManager->Gameplay().WeaponEffect.Index);
}

bool HomecEngine::ReloadPlayerCharacterModel(const std::string& charName, std::wstring& outError)
{
	outError.clear();

	if (!m_Scene)
	{
		outError = L"Scene bulunamadi!";
		return false;
	}
	if (!m_Renderer)
	{
		outError = L"Renderer bulunamadi!";
		return false;
	}
	if (!m_MapManager)
	{
		outError = L"MapManager bulunamadi!";
		return false;
	}

	Entity* player = GetCachedPlayerEntity();
	if (!player)
	{
		outError = L"Player entity bulunamadi!";
		return false;
	}

	auto* animator = player->GetComponent<CharacterAnimatorComponent>();
	if (!animator)
	{
		outError = L"CharacterAnimator bulunamadi!";
		return false;
	}

	std::string assetsPath = m_MapManager->GetAssetsPath();
	if (assetsPath.empty())
	{
		outError = L"Assets path bulunamadi!";
		return false;
	}

	std::string basePath;
	std::string idlePath;
	std::string runPath;
	std::string backPath;
	if (!ResolveCharacterBaseAssetPaths(assetsPath, charName, basePath, idlePath, runPath, backPath))
	{
		outError = L"Karakter base modeli bulunamadi: " + std::wstring(charName.begin(), charName.end());
		return false;
	}

	auto* device = m_Renderer->GetDevice();
	auto* newModel = new Homec::Renderer::Model();
	if (!newModel->LoadFromFile(basePath, device))
	{
		delete newModel;
		outError = L"Model yuklenemedi: " + std::wstring(charName.begin(), charName.end());
		return false;
	}

	newModel->LoadAnimFromFile(idlePath, "idle");
	newModel->LoadAnimFromFile(runPath, "run");
	newModel->LoadAnimFromFile(backPath, "backward");
	newModel->SetActiveClip("idle");
	animator->SwapModel(newModel, "idle", "run", "backward");

	if (auto* modular = player->GetComponent<ModularCharacterComponent>())
	{
		modular->SetBaseModelReference(newModel);
		modular->SetAnimationSources(idlePath, runPath, backPath);
		ApplyLocalPlayerEquipmentVisuals();
	}

	if (auto* tf = player->GetComponent<TransformComponent>())
	{
		const float restoreScale = (m_PlayerOriginalScale > 0.0f) ? m_PlayerOriginalScale : 0.02f;
		tf->Scale = { restoreScale, restoreScale, restoreScale };
	}

	if (auto* rc = player->GetComponent<RenderComponent>())
	{
		rc->SetVisualYOffset(0.0f);
		rc->ClearVisualBob();
	}

	if (auto* weaponAttachment = player->GetComponent<WeaponAttachmentComponent>())
	{
		const std::string weaponPath = weaponAttachment->GetWeaponPath();
		if (!weaponPath.empty() && !weaponAttachment->LoadWeaponModel(weaponPath, device))
		{
			outError = L"Silah modeli yeniden yuklenemedi!";
			return false;
		}
	}

	if (m_SettingsManager)
		m_SettingsManager->ApplyGameplaySettings();

	PreloadLocalSkillAnimations();

	m_PlayerOriginalCharFolder = charName;
	m_PlayerInHorseForm = false;
	return true;
}

bool HomecEngine::ReloadPlayerWeaponModel(const std::string& weaponName, std::wstring& outError)
{
	outError.clear();

	if (!m_Scene)
	{
		outError = L"Scene bulunamadi!";
		return false;
	}
	if (!m_Renderer)
	{
		outError = L"Renderer bulunamadi!";
		return false;
	}
	if (!m_MapManager)
	{
		outError = L"MapManager bulunamadi!";
		return false;
	}

	Entity* player = GetCachedPlayerEntity();
	if (!player)
	{
		outError = L"Player entity bulunamadi!";
		return false;
	}

	auto* weaponAttachment = player->GetComponent<WeaponAttachmentComponent>();
	if (!weaponAttachment)
	{
		outError = L"WeaponAttachment bulunamadi!";
		return false;
	}

	const std::string assetsPath = m_MapManager->GetAssetsPath();
	std::filesystem::path weaponPath;
	if (!ResolveWeaponAssetPath(assetsPath, weaponName, weaponPath))
	{
		outError = L"Silah bulunamadi: " + std::wstring(weaponName.begin(), weaponName.end());
		return false;
	}

	auto* device = m_Renderer->GetDevice();
	if (!weaponAttachment->LoadWeaponModel(weaponPath.string(), device))
	{
		outError = L"Silah yuklenemedi: " + std::wstring(weaponPath.stem().wstring());
		return false;
	}

	if (m_SettingsManager)
		m_SettingsManager->ApplyGameplaySettings();

	return true;
}

bool HomecEngine::ApplyLocalPlayerEquipmentVisuals()
{
	if (!m_Scene || !m_Renderer || !m_MapManager || !m_GameData || !m_GameData->IsLoaded())
		return false;

	Entity* player = GetCachedPlayerEntity();
	if (!player)
		return false;

	auto* modular = player->GetComponent<ModularCharacterComponent>();
	auto* weaponAttachment = player->GetComponent<WeaponAttachmentComponent>();
	const std::string assetsPath = m_MapManager->GetAssetsPath();
	auto* device = m_Renderer->GetDevice();
	if (assetsPath.empty() || !device)
		return false;

	if (modular)
	{
		if (auto* rc = player->GetComponent<RenderComponent>())
			modular->SetBaseModelReference(rc->GetModel());

		modular->ClearSlot(EquipmentSlot::Head);
		modular->ClearSlot(EquipmentSlot::Chest);
		modular->ClearSlot(EquipmentSlot::Legs);
		modular->ClearSlot(EquipmentSlot::Hands);
		modular->ClearSlot(EquipmentSlot::Feet);
	}

	bool appliedAny = false;
	for (const auto& item : m_GameData->GetData().Equipment)
	{
		const EquipmentSlot slot = static_cast<EquipmentSlot>(item.SlotType);
		if (item.VisualModelPath.empty())
			continue;

		std::filesystem::path modelPath;
		if (!ResolveEquipmentVisualAssetPath(assetsPath, item.VisualModelPath, modelPath))
		{
			OutputDebugStringA(("[EquipmentVisual] Model bulunamadi: " + item.VisualModelPath + "\n").c_str());
			continue;
		}

		if (IsVisibleCharacterSlot(slot))
		{
			if (modular && modular->LoadSlotModel(slot, modelPath.string(), device))
				appliedAny = true;
			continue;
		}

		if (slot == EquipmentSlot::MainHand)
		{
			if (weaponAttachment && weaponAttachment->LoadWeaponModel(modelPath.string(), device))
				appliedAny = true;
		}
	}

	if (m_SettingsManager)
		m_SettingsManager->ApplyGameplaySettings();

	return appliedAny;
}

bool HomecEngine::ApplyOfflineEquipmentPreview(const std::string& jobName, std::wstring& outMessage)
{
	outMessage.clear();

	if (!m_Scene || !m_Renderer || !m_MapManager)
	{
		outMessage = L"Offline equipment preview icin scene/renderer/map hazir degil.";
		return false;
	}

	Entity* player = GetCachedPlayerEntity();
	if (!player)
	{
		outMessage = L"Player entity bulunamadi.";
		return false;
	}

	auto* modular = player->GetComponent<ModularCharacterComponent>();
	if (!modular)
		modular = player->AddComponent<ModularCharacterComponent>();

	if (!modular)
	{
		outMessage = L"ModularCharacterComponent olusturulamadi.";
		return false;
	}
	if (auto* rc = player->GetComponent<RenderComponent>())
		modular->SetBaseModelReference(rc->GetModel());

	const std::string lowerJob = ToLowerAscii(jobName.empty() ? std::string("hunter") : jobName);
	const auto& slotFolders = OfflineEquipmentSlotFolders();

	for (const auto& slot : slotFolders)
		modular->ClearSlot(slot.first);

	if (lowerJob == "clear" || lowerJob == "off")
	{
		outMessage = L"Offline equipment preview temizlendi.";
		return true;
	}

	std::wstring reloadError;
	if (!ReloadPlayerCharacterModel(lowerJob, reloadError))
	{
		outMessage = reloadError.empty() ? L"Karakter base modeli yuklenemedi." : reloadError;
		return false;
	}

	player = GetCachedPlayerEntity();
	modular = player ? player->GetComponent<ModularCharacterComponent>() : nullptr;
	if (!player || !modular)
	{
		outMessage = L"Karakter yeniden yuklendikten sonra modular component bulunamadi.";
		return false;
	}

	const std::string assetsPath = m_MapManager->GetAssetsPath();
	const std::string jobFolder = CharacterAssetFolderName(lowerJob);
	const std::filesystem::path equipmentRoot =
		std::filesystem::path(assetsPath) / "Characters" / jobFolder / "Equipment";

	if (!std::filesystem::exists(equipmentRoot))
	{
		outMessage = L"Equipment klasoru bulunamadi: " + equipmentRoot.wstring();
		return false;
	}

	auto* device = m_Renderer->GetDevice();
	int loadedCount = 0;
	int missingCount = 0;
	int failedCount = 0;

	for (const auto& [slot, folderName] : slotFolders)
	{
		const std::filesystem::path slotDir = equipmentRoot / folderName;
		if (!std::filesystem::exists(slotDir))
		{
			++missingCount;
			continue;
		}

		const std::filesystem::path fbxPath = FindFirstFbxFile(slotDir);
		if (fbxPath.empty())
		{
			++missingCount;
			continue;
		}

		if (modular->LoadSlotModel(slot, fbxPath.string(), device))
			++loadedCount;
		else
			++failedCount;
	}

	outMessage =
		L"Offline equipment preview: " + std::wstring(jobFolder.begin(), jobFolder.end()) +
		L" loaded=" + std::to_wstring(loadedCount) +
		L" missing=" + std::to_wstring(missingCount) +
		L" failed=" + std::to_wstring(failedCount);

	return loadedCount > 0 && failedCount == 0;
}

bool HomecEngine::ApplyOfflineEquipmentPartPreview(const std::string& jobName,
	const std::string& slotName,
	bool equip,
	std::wstring& outMessage)
{
	outMessage.clear();

	if (!m_Scene || !m_Renderer || !m_MapManager)
	{
		outMessage = L"Offline equipment preview icin scene/renderer/map hazir degil.";
		return false;
	}

	Entity* player = GetCachedPlayerEntity();
	if (!player)
	{
		outMessage = L"Player entity bulunamadi.";
		return false;
	}

	auto* modular = player->GetComponent<ModularCharacterComponent>();
	if (!modular)
		modular = player->AddComponent<ModularCharacterComponent>();

	if (!modular)
	{
		outMessage = L"ModularCharacterComponent olusturulamadi.";
		return false;
	}
	if (auto* rc = player->GetComponent<RenderComponent>())
		modular->SetBaseModelReference(rc->GetModel());

	EquipmentSlot slot = EquipmentSlot::Head;
	std::string folderName;
	if (!ResolveOfflineEquipmentSlot(slotName, slot, folderName))
	{
		outMessage = L"Bilinmeyen slot: " + std::wstring(slotName.begin(), slotName.end());
		return false;
	}

	if (!equip)
	{
		modular->ClearSlot(slot);
		outMessage = std::wstring(folderName.begin(), folderName.end()) + L" cikarildi.";
		return true;
	}

	const std::string assetsPath = m_MapManager->GetAssetsPath();
	const std::string jobFolder = CharacterAssetFolderName(jobName.empty() ? std::string("hunter") : jobName);
	const std::filesystem::path slotDir =
		std::filesystem::path(assetsPath) / "Characters" / jobFolder / "Equipment" / folderName;
	const std::filesystem::path fbxPath = FindFirstFbxFile(slotDir);
	if (fbxPath.empty())
	{
		outMessage =
			std::wstring(folderName.begin(), folderName.end()) +
			L" icin FBX bulunamadi: " + slotDir.wstring();
		return false;
	}

	if (!modular->LoadSlotModel(slot, fbxPath.string(), m_Renderer->GetDevice()))
	{
		outMessage = L"Slot modeli yuklenemedi: " + fbxPath.wstring();
		return false;
	}

	outMessage =
		std::wstring(folderName.begin(), folderName.end()) +
		L" giyildi: " + fbxPath.filename().wstring();
	return true;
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
		std::wstring error;
		if (!ReloadPlayerCharacterModel(charName, error))
		{
			m_Console->SetResult(error, true);
			return;
		}

		m_Console->SetResult(L"Character: " + std::wstring(charName.begin(), charName.end()));
		return;
	}

	// ==================== /charReset ====================
	if (tokens[0] == "/charreset")
	{
		const std::string charName = m_PlayerOriginalCharFolder.empty()
			? std::string("hunter")
			: m_PlayerOriginalCharFolder;

		std::wstring error;
		if (!ReloadPlayerCharacterModel(charName, error))
		{
			m_Console->SetResult(error, true);
			return;
		}

		m_Console->SetResult(L"Character reset: " + std::wstring(charName.begin(), charName.end()));
		return;
	}

	// ==================== /weaponSwap ====================
	if (tokens[0] == "/weaponswap" && tokens.size() >= 2)
	{
		const std::string& weaponName = tokens[1];
		std::wstring error;
		if (!ReloadPlayerWeaponModel(weaponName, error))
		{
			m_Console->SetResult(error, true);
			return;
		}

		m_Console->SetResult(L"Weapon: " + std::wstring(weaponName.begin(), weaponName.end()));
		return;
	}

	// ==================== /weaponEffect ====================
	if (tokens[0] == "/weaponeffect")
	{
		Entity* player = GetCachedPlayerEntity();
		if (!player)
		{
			m_Console->SetResult(L"Player entity bulunamadi!", true);
			return;
		}

		auto* weaponFlame = player->GetComponent<WeaponFlameComponent>();
		if (!weaponFlame)
		{
			m_Console->SetResult(L"WeaponFlame bulunamadi!", true);
			return;
		}

		if (tokens.size() < 2)
		{
			m_Console->SetResult(L"/weaponEffect 0=none, 1=fire, 2=test_flame, 3=glacier, 4=lightning", true);
			return;
		}

		int mode = ParseWeaponEffectMode(tokens[1]);
		mode = WeaponFlameComponent::ClampWeaponEffectPreset(mode);
		const wchar_t* name = ApplyWeaponEffectPreset(*weaponFlame, mode);
		if (m_SettingsManager)
			m_SettingsManager->Gameplay().WeaponEffect.Index = mode;
		m_Console->SetResult(std::wstring(L"Weapon effect: ") + name);
		return;
	}

	// ==================== /weaponFlame ====================
	if (tokens[0] == "/weaponflame")
	{
		Entity* player = GetCachedPlayerEntity();
		if (!player)
		{
			m_Console->SetResult(L"Player entity bulunamadi!", true);
			return;
		}

		auto* weaponFlame = player->GetComponent<WeaponFlameComponent>();
		if (!weaponFlame)
		{
			m_Console->SetResult(L"WeaponFlame bulunamadi!", true);
			return;
		}

		const bool enable = tokens.size() >= 2
			? (tokens[1] == "1" || tokens[1] == "on" || tokens[1] == "true")
			: !weaponFlame->IsEnabled();
		if (enable)
			ApplyWeaponEffectPreset(*weaponFlame, WeaponFlameComponent::WeaponEffectPresetTestFlame);
		else
			weaponFlame->SetEnabled(false);
		if (m_SettingsManager)
		{
			m_SettingsManager->Gameplay().WeaponEffect.Index = enable
				? WeaponFlameComponent::WeaponEffectPresetTestFlame
				: WeaponFlameComponent::WeaponEffectPresetNone;
		}
		m_Console->SetResult(enable ? L"Weapon flame: ON (test_flame)" : L"Weapon flame: OFF");
		return;
	}

	// ==================== /horse ====================
	// /horse 1 -> oyuncu modelini ata cevir, /horse 0 -> karaktere geri don.
	if (tokens[0] == "/horse" && tokens.size() >= 2)
	{
		const int mode = std::atoi(tokens[1].c_str());
		const bool enable = (mode != 0);

		Entity* player = GetCachedPlayerEntity();
		if (!player)
		{
			m_Console->SetResult(L"Player entity bulunamadi!", true);
			return;
		}

		SetPlayerHorseForm(enable);

		m_Console->SetResult(enable ? L"Horse: ON (idle/run aktif)" : L"Horse: OFF");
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
		mode = std::clamp(mode, 0, 2);
		SetGameMode(mode);
		if (mode == 2)
			m_Console->SetResult(L"Gamemode 2: top-down admin (Arrow/WASD pan, scroll/Space/Ctrl/PgUp/PgDn altitude, HUD hidden)");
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

	// ==================== /speed ====================
	// /speed <multiplier>  -> oyuncunun hareket hizini gecici olarak <multiplier>
	//                         ile carpar (orn. /speed 3). 0.1 - 20.0 araligina
	//                         clamp edilir.
	// /speed reset (veya /speed 1) -> hizi varsayilana dondurur.
	if (tokens[0] == "/speed")
	{
		Entity* player = GetCachedPlayerEntity();
		PlayerController* pc = player ? player->GetComponent<PlayerController>() : nullptr;
		if (!pc)
		{
			m_Console->SetResult(L"Player controller bulunamadi!", true);
			return;
		}

		if (tokens.size() < 2)
		{
			wchar_t buf[64];
			swprintf_s(buf, L"Mevcut hiz carpani: %.2fx (kullanim: /speed <carpan>)", pc->SpeedMultiplier);
			m_Console->SetResult(buf);
			return;
		}

		if (tokens[1] == "reset" || tokens[1] == "default")
		{
			pc->SpeedMultiplier = 1.0f;
			m_Console->SetResult(L"Speed: 1.00x (varsayilan)");
			return;
		}

		float mul = static_cast<float>(std::atof(tokens[1].c_str()));
		if (mul <= 0.0f)
		{
			m_Console->SetResult(L"Gecersiz hiz carpani. Ornek: /speed 3", true);
			return;
		}
		if (mul < 0.1f)  mul = 0.1f;
		if (mul > 20.0f) mul = 20.0f;
		pc->SpeedMultiplier = mul;

		wchar_t buf[64];
		swprintf_s(buf, L"Speed: %.2fx (gecici)", mul);
		m_Console->SetResult(buf);
		return;
	}

	// ==================== /veg ====================
	// Vegetation runtime tuning:
	//   /veg alpha 0.15
	//   /veg doublesided on|off|auto
	//   /veg reset
	if (tokens[0] == "/veg" && tokens.size() >= 2)
	{
		auto* dx = dynamic_cast<Renderer::DX11Renderer*>(m_Renderer);
		if (!dx)
		{
			m_Console->SetResult(L"/veg: renderer DX11 degil", true);
			return;
		}

		const std::string& sub = tokens[1];
		if (sub == "alpha" && tokens.size() >= 3)
		{
			float v = (float)atof(tokens[2].c_str());
			if (v < 0.0f) v = 0.0f;
			if (v > 1.0f) v = 1.0f;
			dx->SetVegetationAlphaCutoff(v);
			wchar_t buf[96];
			swprintf_s(buf, L"Vegetation alpha cutoff = %.3f", v);
			m_Console->SetResult(buf);
			return;
		}
		if (sub == "doublesided" && tokens.size() >= 3)
		{
			const std::string& mode = tokens[2];
			if (mode == "on" || mode == "1" || mode == "true")
			{
				dx->SetVegetationForceDoubleSided(1);
				m_Console->SetResult(L"Vegetation double-sided = ON (forced)");
			}
			else if (mode == "off" || mode == "0" || mode == "false")
			{
				dx->SetVegetationForceDoubleSided(0);
				m_Console->SetResult(L"Vegetation double-sided = OFF (forced)");
			}
			else
			{
				dx->SetVegetationForceDoubleSided(-1);
				m_Console->SetResult(L"Vegetation double-sided = AUTO");
			}
			return;
		}
		if (sub == "reset")
		{
			dx->SetVegetationAlphaCutoff(-1.0f);
			dx->SetVegetationForceDoubleSided(-1);
			m_Console->SetResult(L"Vegetation overrides reset");
			return;
		}
		m_Console->SetResult(L"/veg alpha <0..1> | /veg doublesided on|off|auto | /veg reset", true);
		return;
	}

	// ==================== /settings ====================
	if (tokens[0] == "/settings")
	{
		if (g_hwnd)
			PostMessageW(g_hwnd, kHomecAdminOpenSettingsMessage, 0, 0);
		m_Console->SetResult(L"Admin settings");
		return;
	}

	// ==================== /help ====================
	if (tokens[0] == "/help")
	{
		m_Console->SetResult(L"Commands: /settings, /weather, /charSwap, /charReset, /weaponSwap [weapon_name], /weaponEffect 0|1|2|3|4, /weaponFlame [0|1], /horse 0|1, /map, /gamemode 0|1|2, /paint [layer] [radius] [shape], /speed <carpan>|reset, /veg alpha|doublesided|reset");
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

namespace
{
	bool IsObjectModelFile(const std::filesystem::path& path)
	{
		std::string ext = path.extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
		return ext == ".fbx" || ext == ".obj";
	}

	bool HasDirectFbxFiles(const std::filesystem::path& dirPath)
	{
		for (const auto& entry : std::filesystem::directory_iterator(dirPath))
		{
			if (!entry.is_regular_file()) continue;

			std::string ext = entry.path().extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
			if (ext == ".fbx") return true;
		}

		return false;
	}

	std::vector<ObjectFileInfo> CollectDirectObjectFiles(const std::filesystem::path& dirPath,
		const std::filesystem::path& rootPath)
	{
		std::vector<ObjectFileInfo> files;
		for (const auto& entry : std::filesystem::directory_iterator(dirPath))
		{
			if (!entry.is_regular_file() || !IsObjectModelFile(entry.path())) continue;

			ObjectFileInfo info;
			info.Stem = entry.path().stem().string();
			info.RelPath = std::filesystem::relative(entry.path(), rootPath).string();
			std::replace(info.RelPath.begin(), info.RelPath.end(), '\\', '/');
			info.Scale = 0.02f;
			files.push_back(std::move(info));
		}

		std::sort(files.begin(), files.end(),
			[](const ObjectFileInfo& a, const ObjectFileInfo& b) { return a.Stem < b.Stem; });
		return files;
	}
}

ObjectFileInfo* HomecEngine::GetObjectFileBySelection(int catalogIdx, int subCatalogIdx, int fileIdx)
{
	if (catalogIdx < 0 || catalogIdx >= (int)m_ObjectCatalog.size()) return nullptr;

	auto& folder = m_ObjectCatalog[catalogIdx];
	if (subCatalogIdx < 0)
	{
		if (fileIdx < 0 || fileIdx >= (int)folder.Files.size()) return nullptr;
		return &folder.Files[fileIdx];
	}

	if (subCatalogIdx >= (int)folder.SubFolders.size()) return nullptr;
	auto& subFolder = folder.SubFolders[subCatalogIdx];
	if (fileIdx < 0 || fileIdx >= (int)subFolder.Files.size()) return nullptr;
	return &subFolder.Files[fileIdx];
}

const ObjectFileInfo* HomecEngine::GetObjectFileBySelection(int catalogIdx, int subCatalogIdx, int fileIdx) const
{
	if (catalogIdx < 0 || catalogIdx >= (int)m_ObjectCatalog.size()) return nullptr;

	const auto& folder = m_ObjectCatalog[catalogIdx];
	if (subCatalogIdx < 0)
	{
		if (fileIdx < 0 || fileIdx >= (int)folder.Files.size()) return nullptr;
		return &folder.Files[fileIdx];
	}

	if (subCatalogIdx >= (int)folder.SubFolders.size()) return nullptr;
	const auto& subFolder = folder.SubFolders[subCatalogIdx];
	if (fileIdx < 0 || fileIdx >= (int)subFolder.Files.size()) return nullptr;
	return &subFolder.Files[fileIdx];
}

ObjectFileInfo* HomecEngine::GetActiveObjectFile()
{
	return GetObjectFileBySelection(m_ActiveCatalogIdx, m_ActiveSubCatalogIdx, m_ActiveFileIdx);
}

const ObjectFileInfo* HomecEngine::GetActiveObjectFile() const
{
	return GetObjectFileBySelection(m_ActiveCatalogIdx, m_ActiveSubCatalogIdx, m_ActiveFileIdx);
}

void HomecEngine::ScanObjectFolders()
{
	m_ObjectCatalog.clear();
	m_ActiveCatalogIdx = -1;
	m_ActiveSubCatalogIdx = -1;
	m_ActiveFileIdx = -1;
	m_CatalogScrollY = 0.0f;
	if (!m_Renderer) return;

	std::wstring wObjDir = m_Renderer->GetAssetsPath() + L"/Objects/";
	std::filesystem::path objDir = std::filesystem::path(std::string(wObjDir.begin(), wObjDir.end()));

	if (!std::filesystem::exists(objDir)) return;

	for (auto& dirEntry : std::filesystem::directory_iterator(objDir))
	{
		if (!dirEntry.is_directory()) continue;

		ObjectFolder folder;
		folder.Name = dirEntry.path().filename().string();
		folder.Files = CollectDirectObjectFiles(dirEntry.path(), objDir);

		for (auto& childEntry : std::filesystem::directory_iterator(dirEntry.path()))
		{
			if (!childEntry.is_directory()) continue;
			if (!HasDirectFbxFiles(childEntry.path())) continue;

			ObjectSubFolder subFolder;
			subFolder.Name = childEntry.path().filename().string();
			subFolder.Files = CollectDirectObjectFiles(childEntry.path(), objDir);
			if (!subFolder.Files.empty())
				folder.SubFolders.push_back(std::move(subFolder));
		}

		std::sort(folder.SubFolders.begin(), folder.SubFolders.end(),
			[](const ObjectSubFolder& a, const ObjectSubFolder& b) { return a.Name < b.Name; });

		if (!folder.Files.empty() || !folder.SubFolders.empty())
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

			for (auto& subFolder : folder.SubFolders)
			{
				for (auto& file : subFolder.Files)
				{
					if (j.contains(file.RelPath))
						file.Scale = j[file.RelPath].get<float>();
				}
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

		for (auto& subFolder : folder.SubFolders)
		{
			for (auto& file : subFolder.Files)
				j[file.RelPath] = file.Scale;
		}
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
			if (m_VegDuplicatePlaceMode)
			{
				newPath = m_VegDuplicateTemplate.ModelFile;
			}
			else if (const auto* activeFile = GetActiveObjectFile())
			{
				newPath = activeFile->RelPath;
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
			if (m_VegDuplicatePlaceMode)
				placeScale = m_VegDuplicateTemplate.Scale;
			else if (const auto* activeFile = GetActiveObjectFile())
				placeScale = activeFile->Scale;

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
	const bool mouseOverAdminSettings =
		m_AdminSettingsInputBlocked &&
		m_AdminSettingsPanelWidth > 0.0f &&
		Input::MouseScreenX < static_cast<int>(m_AdminSettingsPanelWidth);
	const bool selectedVegHotkeyTarget =
		m_SelectedVegIndex >= 0 &&
		m_SelectedVegIndex < (int)m_VegetationPlacements.size() &&
		m_SelectedVegIndices.size() <= 1;
	if (mouseOverAdminSettings && Input::ScrollDelta != 0)
		Input::ScrollDelta = 0;
	if (mouseOverAdminSettings && !m_GrassPlaceMode && !selectedVegHotkeyTarget && !m_VegMoveMode)
	{
		m_PreviewHitValid = false;
		m_LClickWasDown = Input::IsKeyDown(VK_LBUTTON);
		m_Key1WasDown = Input::IsKeyDown('1');
		m_Key2WasDown = Input::IsKeyDown('2');
		m_DelKeyWasDown = Input::IsKeyDown(VK_DELETE);
		m_VegMoveKeyWasDown = Input::IsKeyDown('M');
		m_VegDuplicateKeyWasDown = Input::IsKeyDown(VK_SHIFT) && Input::IsKeyDown('D');
		return;
	}

	// H is owned by the Admin Settings modal; object/decal editor modes are
	// opened from its tabs so one key does not toggle two UIs at once.
	m_HKeyWasDown = Input::IsKeyDown('H');

	// --- TAB tuşu: editör tablari arasi geçiş ---
	if (m_EditorOpen && Input::TabJustPressed && !consoleOpen)
	{
		if (m_EditorTab == 0)
		{
			m_EditorTab = 1;
			m_GrassPlaceMode = false;
			m_VegDuplicatePlaceMode = false;
		}
		else
		{
			m_EditorTab = 0;
			m_DecalPlaceMode = false;
			m_SelectedDecalIdx = -1;
		}
	}

	// --- Tuş takibi (her zaman güncellenir) ---
	bool key1Down = Input::IsHotkeyEnabled('1') && Input::IsKeyDown('1');
	bool key1Just = key1Down && !m_Key1WasDown;
	m_Key1WasDown = key1Down;

	bool key2Down = Input::IsHotkeyEnabled('2') && Input::IsKeyDown('2');
	bool key2Just = key2Down && !m_Key2WasDown;
	m_Key2WasDown = key2Down;

	bool delDown = Input::IsHotkeyEnabled(VK_DELETE) && Input::IsKeyDown(VK_DELETE);
	bool delJust = delDown && !m_DelKeyWasDown;
	m_DelKeyWasDown = delDown;

	bool lDown = Input::IsKeyDown(VK_LBUTTON);
	bool lJust = m_FrameMouseLButtonJustPressed || (lDown && !m_LClickWasDown);
	bool rDown = Input::IsKeyDown(VK_RBUTTON);
 bool altGrDown = Input::IsKeyDown(VK_RMENU);
	bool moveKeyDown = Input::IsHotkeyEnabled('M') && Input::IsKeyDown('M');
	bool moveKeyJust = moveKeyDown && !m_VegMoveKeyWasDown;
	m_VegMoveKeyWasDown = moveKeyDown;
	bool duplicateKeyDown = Input::IsHotkeyEnabled('D') && Input::IsKeyDown(VK_SHIFT) && Input::IsKeyDown('D');
	bool duplicateKeyJust = duplicateKeyDown && !m_VegDuplicateKeyWasDown;
	m_VegDuplicateKeyWasDown = duplicateKeyDown;
	bool escDown = Input::IsKeyDown(VK_ESCAPE);
	auto plusHotkeyDown = []() -> bool
	{
		return (Input::IsHotkeyEnabled(VK_ADD) && Input::IsKeyDown(VK_ADD)) ||
			(Input::IsHotkeyEnabled(VK_OEM_PLUS) && Input::IsKeyDown(VK_OEM_PLUS));
	};
	auto minusHotkeyDown = []() -> bool
	{
		return (Input::IsHotkeyEnabled(VK_SUBTRACT) && Input::IsKeyDown(VK_SUBTRACT)) ||
			(Input::IsHotkeyEnabled(VK_OEM_MINUS) && Input::IsKeyDown(VK_OEM_MINUS));
	};

	auto pickTerrainAtMouse = [&](XMFLOAT3& outPos) -> bool
	{
		if (m_ViewportW <= 0 || !m_Scene || !m_Scene->GetMainCamera()) return false;
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;
		if (m_AdminSettingsInputBlocked)
		{
			if (m_AdminSettingsPanelWidth > 0.0f && mx < static_cast<int>(m_AdminSettingsPanelWidth))
				return false;
		}
		else if (mx >= 1370)
		{
			return false;
		}

		auto* cam = m_Scene->GetMainCamera();
		XMMATRIX invVP = XMMatrixInverse(nullptr, cam->GetView() * cam->GetProjection());
		float ndcX =  (2.0f * mx / (float)m_ViewportW) - 1.0f;
		float ndcY = -(2.0f * my / (float)m_ViewportH) + 1.0f;
		XMVECTOR rayNear = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invVP);
		XMVECTOR rayFar  = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invVP);
		XMVECTOR rayDir  = XMVector3Normalize(rayFar - rayNear);
		XMFLOAT3 ro, rd;
		XMStoreFloat3(&ro, rayNear);
		XMStoreFloat3(&rd, rayDir);

		Entity* terrainEntity = GetCachedTerrainEntity();
		auto* terrainRC = terrainEntity ? terrainEntity->GetComponent<RenderComponent>() : nullptr;
		auto* terrain = terrainRC ? terrainRC->GetTerrain() : nullptr;
		if (!terrain) return false;

		return RaycastTerrainSurface(terrainEntity, terrain, ro, rd, outPos, 512);
	};

	auto projectWorldToScreen = [&](XMVECTOR worldPos, const XMMATRIX& vp, float& outX, float& outY, float& outW) -> bool
	{
		XMVECTOR clip = XMVector4Transform(worldPos, vp);
		outW = XMVectorGetW(clip);
		if (outW <= 0.0f)
			return false;

		outX = (XMVectorGetX(clip) / outW + 1.0f) * 0.5f * (float)m_ViewportW;
		outY = (1.0f - XMVectorGetY(clip) / outW) * 0.5f * (float)m_ViewportH;
		return true;
	};

	auto getPlacementScreenRect = [&](int idx, const XMMATRIX& vp,
		float& minX, float& minY, float& maxX, float& maxY,
		float& centerX, float& centerY) -> bool
	{
		if (idx < 0 || idx >= (int)m_VegetationPlacements.size())
			return false;

		minX = minY = FLT_MAX;
		maxX = maxY = -FLT_MAX;
		bool anyPoint = false;

		auto expand = [&](float x, float y)
		{
			minX = (std::min)(minX, x);
			minY = (std::min)(minY, y);
			maxX = (std::max)(maxX, x);
			maxY = (std::max)(maxY, y);
			anyPoint = true;
		};

		auto* entity = m_VegetationPlacements[idx].second;
		auto* transform = entity ? entity->GetComponent<TransformComponent>() : nullptr;
		auto* render = entity ? entity->GetComponent<RenderComponent>() : nullptr;
		auto* model = render ? render->GetModel() : nullptr;

		if (transform && model)
		{
			const XMFLOAT3 bMin = model->GetBoundsMin();
			const XMFLOAT3 bMax = model->GetBoundsMax();
			const bool validBounds =
				std::isfinite(bMin.x) && std::isfinite(bMin.y) && std::isfinite(bMin.z) &&
				std::isfinite(bMax.x) && std::isfinite(bMax.y) && std::isfinite(bMax.z) &&
				bMin.x <= bMax.x && bMin.y <= bMax.y && bMin.z <= bMax.z;

			if (validBounds)
			{
				XMMATRIX world = transform->GetWorldMatrix();
				if (fabsf(render->GetVisualYOffset()) > 0.0001f)
					world = world * XMMatrixTranslation(0.0f, render->GetVisualYOffset(), 0.0f);

				const XMFLOAT3 corners[8] = {
					{ bMin.x, bMin.y, bMin.z }, { bMax.x, bMin.y, bMin.z },
					{ bMin.x, bMax.y, bMin.z }, { bMax.x, bMax.y, bMin.z },
					{ bMin.x, bMin.y, bMax.z }, { bMax.x, bMin.y, bMax.z },
					{ bMin.x, bMax.y, bMax.z }, { bMax.x, bMax.y, bMax.z }
				};

				for (const auto& corner : corners)
				{
					float sx = 0.0f, sy = 0.0f, sw = 0.0f;
					XMVECTOR worldCorner = XMVector3TransformCoord(
						XMVectorSet(corner.x, corner.y, corner.z, 1.0f), world);
					if (projectWorldToScreen(worldCorner, vp, sx, sy, sw))
						expand(sx, sy);
				}
			}
		}

		const auto& placement = m_VegetationPlacements[idx].first;
		float px = 0.0f, py = 0.0f, pw = 0.0f;
		if (projectWorldToScreen(
			XMVectorSet(placement.Position.x, placement.Position.y, placement.Position.z, 1.0f),
			vp, px, py, pw))
		{
			expand(px, py);
		}

		if (!anyPoint)
			return false;

		centerX = (minX + maxX) * 0.5f;
		centerY = (minY + maxY) * 0.5f;
		return true;
	};

	auto applyVegetationPosition = [&](int idx, const XMFLOAT3& pos)
	{
		if (idx < 0 || idx >= (int)m_VegetationPlacements.size()) return;
		m_VegetationPlacements[idx].first.Position = pos;
		auto& vp = m_VegetationPlacements[idx].first;
		if (auto* ent = m_VegetationPlacements[idx].second)
		{
			if (auto* tf = ent->GetComponent<TransformComponent>())
			{
				tf->Position = vp.Position;
				tf->Rotation.y = vp.Rotation * (XM_PI / 180.0f);
				tf->Scale = { vp.Scale, vp.Scale, vp.Scale };
			}
		}
	};

	if (moveKeyJust && !consoleOpen && !m_GrassPlaceMode && !m_SelectedVegIndices.empty())
	{
		m_VegMoveIndex = m_SelectedVegIndex;
		if (m_VegMoveIndex < 0 || m_VegMoveIndex >= (int)m_VegetationPlacements.size())
			m_VegMoveIndex = m_SelectedVegIndices.back();
		if (m_VegMoveIndex >= 0 && m_VegMoveIndex < (int)m_VegetationPlacements.size())
		{
			m_VegMoveMode = true;
			m_VegMoveOriginalPos = m_VegetationPlacements[m_VegMoveIndex].first.Position;
			m_GrassPlaceMode = false;
		}
	}

	if (m_VegMoveMode)
	{
		if (escDown || rDown || consoleOpen)
		{
			applyVegetationPosition(m_VegMoveIndex, m_VegMoveOriginalPos);
			m_VegMoveMode = false;
			m_VegMoveIndex = -1;
			m_LClickWasDown = lDown;
			return;
		}

		XMFLOAT3 movePos;
		if (pickTerrainAtMouse(movePos))
			applyVegetationPosition(m_VegMoveIndex, movePos);

		if (lJust)
		{
			SaveVegetation();
			m_VegMoveMode = false;
			m_VegMoveIndex = -1;
			m_LClickWasDown = lDown;
			return;
		}
	}

	// --- Onay diyaloğu (editör kapalıyken de çalışır) ---
	if (m_DeleteConfirmPending && !consoleOpen)
	{
		if (key2Just) // 2 = Hayır / İptal
		{
			m_DeleteConfirmPending = false;
		}
		else if (key1Just) // 1 = Evet / Sil
		{
         if (!m_SelectedVegIndices.empty())
			{
               std::sort(m_SelectedVegIndices.begin(), m_SelectedVegIndices.end(), std::greater<int>());
				m_SelectedVegIndices.erase(std::unique(m_SelectedVegIndices.begin(), m_SelectedVegIndices.end()), m_SelectedVegIndices.end());
				for (int idx : m_SelectedVegIndices)
				{
					if (idx >= 0 && idx < (int)m_VegetationPlacements.size())
					{
						m_Scene->RemoveEntity(m_VegetationPlacements[idx].second);
						m_VegetationPlacements.erase(m_VegetationPlacements.begin() + idx);
					}
				}
				m_SelectedVegIndices.clear();
				m_SelectedVegIndex = -1;
				SaveVegetation();
			}
         else if (m_SelectedVegIndex >= 0 && m_SelectedVegIndex < (int)m_VegetationPlacements.size())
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

	// --- Delete tuşu: onay diyaloğunu aç (editör kapalıyken de çalışır) ---
 if (delJust && (m_SelectedVegIndex >= 0 || !m_SelectedVegIndices.empty()) && !consoleOpen)
	{
		m_DeleteConfirmPending = true;
		m_LClickWasDown = lDown;
		return;
	}

   if (!lDown && m_VegCircleSelectActive)
	{
		m_VegCircleSelectActive = false;
		m_SelectedVegIndices.clear();

		if (!consoleOpen && !m_GrassPlaceMode && m_ViewportW > 0 && m_Scene->GetMainCamera())
		{
			auto* cam = m_Scene->GetMainCamera();
			XMMATRIX vp = cam->GetView() * cam->GetProjection();
			float cx = (float)m_VegCircleSelectStartX;
			float cy = (float)m_VegCircleSelectStartY;
			float rx = (float)(m_VegCircleSelectCurrentX - m_VegCircleSelectStartX);
			float ry = (float)(m_VegCircleSelectCurrentY - m_VegCircleSelectStartY);
			float radiusSq = rx * rx + ry * ry;

			if (radiusSq < 64.0f) radiusSq = 28.0f * 28.0f;
			for (int i = 0; i < (int)m_VegetationPlacements.size(); i++)
			{
				float minX = 0.0f, minY = 0.0f, maxX = 0.0f, maxY = 0.0f;
				float sx = 0.0f, sy = 0.0f;
				if (!getPlacementScreenRect(i, vp, minX, minY, maxX, maxY, sx, sy))
					continue;

				const float nearestX = std::clamp(cx, minX, maxX);
				const float nearestY = std::clamp(cy, minY, maxY);
				float dx = nearestX - cx;
				float dy = nearestY - cy;
				if (dx * dx + dy * dy <= radiusSq)
					m_SelectedVegIndices.push_back(i);
			}

			m_SelectedVegIndex = m_SelectedVegIndices.empty() ? -1 : m_SelectedVegIndices.back();
			char msg[96];
			sprintf_s(msg, "[VegEditor] %d nesne secildi\n", (int)m_SelectedVegIndices.size());
			OutputDebugStringA(msg);
		}
	}

	// --- Sol tık: nesne seçimi (place mode kapalıyken)
	if (lJust && !consoleOpen && !m_GrassPlaceMode && m_ViewportW > 0 && m_Scene->GetMainCamera())
	{
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;

		const bool selectionPointerInViewport = m_AdminSettingsInputBlocked
			? !mouseOverAdminSettings
			: mx < 1370;
		if (selectionPointerInViewport)
		{
            if (altGrDown)
			{
				m_VegCircleSelectActive = true;
				m_VegCircleSelectStartX = mx;
				m_VegCircleSelectStartY = my;
				m_VegCircleSelectCurrentX = mx;
				m_VegCircleSelectCurrentY = my;
				m_SelectedVegIndex = -1;
				m_SelectedVegIndices.clear();
				m_LClickWasDown = lDown;
				return;
			}

			auto* cam = m_Scene->GetMainCamera();
			XMMATRIX vp = cam->GetView() * cam->GetProjection();

			float closestScore = FLT_MAX;
			int   closestIdx    = -1;

			for (int i = 0; i < (int)m_VegetationPlacements.size(); i++)
			{
				float minX = 0.0f, minY = 0.0f, maxX = 0.0f, maxY = 0.0f;
				float centerX = 0.0f, centerY = 0.0f;
				if (!getPlacementScreenRect(i, vp, minX, minY, maxX, maxY, centerX, centerY))
					continue;

				const float pickPadding = 12.0f;
				minX -= pickPadding;
				minY -= pickPadding;
				maxX += pickPadding;
				maxY += pickPadding;

				const float nearestX = std::clamp((float)mx, minX, maxX);
				const float nearestY = std::clamp((float)my, minY, maxY);
				const float outsideDx = nearestX - (float)mx;
				const float outsideDy = nearestY - (float)my;
				const float outsideDist = sqrtf(outsideDx * outsideDx + outsideDy * outsideDy);
				if (outsideDist > 28.0f)
					continue;

				const float centerDx = centerX - (float)mx;
				const float centerDy = centerY - (float)my;
				const float centerDist = sqrtf(centerDx * centerDx + centerDy * centerDy);
				const float score = outsideDist * 1000.0f + centerDist;
				if (score < closestScore)
				{
					closestScore = score;
					closestIdx = i;
				}
			}

			if (closestIdx >= 0)
			{
				m_SelectedVegIndex = closestIdx;
				m_SelectedVegIndices.clear();
				m_SelectedVegIndices.push_back(closestIdx);
				OutputDebugStringA(("[VegEditor] Secildi: " + m_VegetationPlacements[closestIdx].first.ModelFile + "\n").c_str());
			}
			else
			{
				m_SelectedVegIndex = -1;
				m_SelectedVegIndices.clear();
				OutputDebugStringA("[VegEditor] Secim yok.\n");
			}
		}
	}

	if (m_VegCircleSelectActive && lDown)
	{
		m_VegCircleSelectCurrentX = Input::MouseScreenX;
		m_VegCircleSelectCurrentY = Input::MouseScreenY;
	}

	bool selectedRotateOrScaleDown = false;
	bool singleSelectedVeg =
		!m_GrassPlaceMode &&
		!m_VegMoveMode &&
		m_SelectedVegIndex >= 0 &&
		m_SelectedVegIndex < (int)m_VegetationPlacements.size() &&
		m_SelectedVegIndices.size() <= 1;

	if (duplicateKeyJust && singleSelectedVeg && !consoleOpen)
	{
		if (!m_EditorOpen)
			SetVegetationEditorOpen(true);

		m_VegDuplicateTemplate = m_VegetationPlacements[m_SelectedVegIndex].first;
		m_VegDuplicateTemplate.Scale = std::clamp(m_VegDuplicateTemplate.Scale, 0.001f, 10.0f);
		m_PlaceRotation = m_VegDuplicateTemplate.Rotation;
		if (m_PlaceRotation < 0.0f) m_PlaceRotation += 360.0f;
		if (m_PlaceRotation >= 360.0f) m_PlaceRotation -= 360.0f;

		m_GrassPlaceMode = true;
		m_VegDuplicatePlaceMode = true;
		m_EditorTab = 0;
		m_VegMoveMode = false;
		m_VegMoveIndex = -1;
		m_DeleteConfirmPending = false;
		m_DecalPlaceMode = false;
		m_SelectedDecalIdx = -1;

		for (auto& folder : m_ObjectCatalog)
		{
			folder.SelectedFile = -1;
			for (auto& sub : folder.SubFolders)
				sub.SelectedFile = -1;
		}
		m_ActiveCatalogIdx = -1;
		m_ActiveSubCatalogIdx = -1;
		m_ActiveFileIdx = -1;
		LoadPreviewModel();
		OutputDebugStringA(("[VegEditor] Duplicate preview: " + m_VegDuplicateTemplate.ModelFile + "\n").c_str());
	}

	if (singleSelectedVeg && !consoleOpen)
	{
		auto& selVP = m_VegetationPlacements[m_SelectedVegIndex].first;
		bool transformChanged = false;

		if (Input::IsHotkeyEnabled('Q') && Input::IsKeyDown('Q'))
		{
			selVP.Rotation -= deltaTime * 120.0f;
			transformChanged = true;
			selectedRotateOrScaleDown = true;
		}
		if (Input::IsHotkeyEnabled('E') && Input::IsKeyDown('E'))
		{
			selVP.Rotation += deltaTime * 120.0f;
			transformChanged = true;
			selectedRotateOrScaleDown = true;
		}
		if (selVP.Rotation < 0.0f) selVP.Rotation += 360.0f;
		if (selVP.Rotation >= 360.0f) selVP.Rotation -= 360.0f;

		bool plusDown = plusHotkeyDown();
		bool minusDown = minusHotkeyDown();
		if (plusDown || minusDown)
		{
			float scaleDelta = (std::max)(0.00025f, selVP.Scale * 1.5f * deltaTime);
			if (plusDown)  selVP.Scale += scaleDelta;
			if (minusDown) selVP.Scale -= scaleDelta;
			if (selVP.Scale < 0.001f) selVP.Scale = 0.001f;
			if (selVP.Scale > 10.0f)  selVP.Scale = 10.0f;
			transformChanged = true;
			selectedRotateOrScaleDown = true;
		}

		if (transformChanged)
		{
			applyVegetationPosition(m_SelectedVegIndex, selVP.Position);
			m_SelectedVegTransformDirty = true;
		}
	}

	if (m_SelectedVegTransformDirty && !consoleOpen && !selectedRotateOrScaleDown)
	{
		SaveVegetation();
		m_SelectedVegTransformDirty = false;
	}

	// --- Editör kapalıysa geri kalan her şeyi atla ---
	if (!m_EditorOpen)
	{
		m_LClickWasDown = lDown;
		return;
	}

	// Scroll: panel üzerinde ise kaydırma, viewport üzerinde ise scale ayarla
	if (Input::ScrollDelta != 0)
	{
		int smx = Input::MouseScreenX;
		if (!m_AdminSettingsInputBlocked && m_EditorOpen && smx >= 1370)
		{
			m_CatalogScrollY -= (Input::ScrollDelta / 120.0f) * 30.0f;
			if (m_CatalogScrollY < 0.0f) m_CatalogScrollY = 0.0f;
			Input::ScrollDelta = 0;
		}
		else if (m_GrassPlaceMode && !mouseOverAdminSettings)
		{
			if (m_VegDuplicatePlaceMode)
			{
				m_VegDuplicateTemplate.Scale += (Input::ScrollDelta / 120.0f) * 0.001f;
				m_VegDuplicateTemplate.Scale = std::clamp(m_VegDuplicateTemplate.Scale, 0.001f, 10.0f);
				Input::ScrollDelta = 0;
			}
			else if (auto* activeFile = GetActiveObjectFile())
			{
				activeFile->Scale += (Input::ScrollDelta / 120.0f) * 0.001f;
				if (activeFile->Scale < 0.001f) activeFile->Scale = 0.001f;
				if (activeFile->Scale > 10.0f)  activeFile->Scale = 10.0f;
				Input::ScrollDelta = 0;
				SaveObjectScales();
			}
		}
	}

	// --- Q/E tuslari: koyma modunda rotasyon ayarla ---
	if (m_GrassPlaceMode && !consoleOpen)
	{
		if (Input::IsHotkeyEnabled('Q') && Input::IsKeyDown('Q')) m_PlaceRotation -= deltaTime * 120.0f;
		if (Input::IsHotkeyEnabled('E') && Input::IsKeyDown('E')) m_PlaceRotation += deltaTime * 120.0f;
		if (m_PlaceRotation < 0.0f) m_PlaceRotation += 360.0f;
		if (m_PlaceRotation >= 360.0f) m_PlaceRotation -= 360.0f;

		if (m_VegDuplicatePlaceMode)
		{
			m_VegDuplicateTemplate.Rotation = m_PlaceRotation;
			const bool plusDown = plusHotkeyDown();
			const bool minusDown = minusHotkeyDown();
			if (plusDown || minusDown)
			{
				const float scaleDelta = (std::max)(0.00025f, m_VegDuplicateTemplate.Scale * 1.5f * deltaTime);
				if (plusDown) m_VegDuplicateTemplate.Scale += scaleDelta;
				if (minusDown) m_VegDuplicateTemplate.Scale -= scaleDelta;
				m_VegDuplicateTemplate.Scale = std::clamp(m_VegDuplicateTemplate.Scale, 0.001f, 10.0f);
			}
		}
		else if (auto* activeFile = GetActiveObjectFile())
		{
			const bool plusDown = plusHotkeyDown();
			const bool minusDown = minusHotkeyDown();
			if (plusDown || minusDown)
			{
				const float scaleDelta = (std::max)(0.00025f, activeFile->Scale * 1.5f * deltaTime);
				if (plusDown) activeFile->Scale += scaleDelta;
				if (minusDown) activeFile->Scale -= scaleDelta;
				activeFile->Scale = std::clamp(activeFile->Scale, 0.001f, 10.0f);
				SaveObjectScales();
			}
		}
	}

	// --- Koyma modu: terrain ön izleme (her frame) ---
	m_PreviewHitValid = false;
	if ((m_GrassPlaceMode || (m_AdminMode && m_PaintModeActive)) && !consoleOpen && m_ViewportW > 0 && m_Scene->GetMainCamera())
	{
		int pmx = Input::MouseScreenX;
		int pmy = Input::MouseScreenY;
		const bool pointerInViewport = m_AdminSettingsInputBlocked
			? !(m_AdminSettingsPanelWidth > 0.0f && pmx < static_cast<int>(m_AdminSettingsPanelWidth))
			: pmx < 1380;
		if (pointerInViewport)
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
			Entity* pTerEnt = GetCachedTerrainEntity();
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
		Entity* paintTerEnt = GetCachedTerrainEntity();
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

	if (m_GrassPlaceMode && m_VegDuplicatePlaceMode && (escDown || rDown || consoleOpen))
	{
		m_GrassPlaceMode = false;
		m_VegDuplicatePlaceMode = false;
		LoadPreviewModel();
		m_LClickWasDown = lDown;
		return;
	}

	if (lJust && !consoleOpen)
	{
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;

		if (!m_AdminSettingsInputBlocked && mx >= 1380 && mx <= 1580)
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
					if (m_EditorTab != 1) { m_EditorTab = 1; m_GrassPlaceMode = false; m_VegDuplicatePlaceMode = false; }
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
						if (cat.Expanded)
						{
							cat.Expanded = false;
							for (auto& sub : cat.SubFolders) sub.Expanded = false;
							if (m_ActiveCatalogIdx == ci) { m_GrassPlaceMode = false; m_VegDuplicatePlaceMode = false; }
						}
						else
						{
							for (auto& c : m_ObjectCatalog)
							{
								c.Expanded = false;
								for (auto& sub : c.SubFolders) sub.Expanded = false;
							}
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
								if (auto* file = GetObjectFileBySelection(ci, -1, fi))
								{
									if (mx >= 1555 && mx <= 1575)
									{
										file->Scale += 0.001f;
										if (file->Scale > 10.0f) file->Scale = 10.0f;
										m_DecScaleHoldBtn = 1;
										m_CatScaleHoldCat = ci;
										m_CatScaleHoldSubCat = -1;
										m_CatScaleHoldFile = fi;
										m_DecScaleHoldTime = 0.0f;
									}
									else if (mx >= 1480 && mx <= 1500)
									{
										file->Scale -= 0.001f;
										if (file->Scale < 0.001f) file->Scale = 0.001f;
										m_DecScaleHoldBtn = -1;
										m_CatScaleHoldCat = ci;
										m_CatScaleHoldSubCat = -1;
										m_CatScaleHoldFile = fi;
										m_DecScaleHoldTime = 0.0f;
									}
									else
									{
										m_ActiveCatalogIdx = ci;
										m_ActiveSubCatalogIdx = -1;
										m_ActiveFileIdx = fi;
										cat.SelectedFile = fi;
										m_VegType = FolderToVegType(cat.Name);
										m_VegDuplicatePlaceMode = false;
										m_GrassPlaceMode = true;
										LoadPreviewModel();
									}
								}
								clickHandled = true;
							}
							cy += 23.0f;
						}

						for (int si = 0; si < (int)cat.SubFolders.size() && !clickHandled; si++)
						{
							auto& sub = cat.SubFolders[si];
							float subBtnY = cy;
							if (my >= (int)subBtnY && my < (int)(subBtnY + 24))
							{
								if (sub.Expanded)
								{
									sub.Expanded = false;
									if (m_ActiveCatalogIdx == ci && m_ActiveSubCatalogIdx == si)
									{
										m_GrassPlaceMode = false;
										m_VegDuplicatePlaceMode = false;
									}
								}
								else
								{
									for (auto& other : cat.SubFolders) other.Expanded = false;
									sub.Expanded = true;
									m_ActiveCatalogIdx = ci;
								}
								clickHandled = true;
							}
							cy += 28.0f;

							if (sub.Expanded)
							{
								for (int fi = 0; fi < (int)sub.Files.size() && !clickHandled; fi++)
								{
									float fileRowY = cy;
									if (my >= (int)fileRowY && my < (int)(fileRowY + 21))
									{
										if (auto* file = GetObjectFileBySelection(ci, si, fi))
										{
											if (mx >= 1555 && mx <= 1575)
											{
												file->Scale += 0.001f;
												if (file->Scale > 10.0f) file->Scale = 10.0f;
												m_DecScaleHoldBtn = 1;
												m_CatScaleHoldCat = ci;
												m_CatScaleHoldSubCat = si;
												m_CatScaleHoldFile = fi;
												m_DecScaleHoldTime = 0.0f;
											}
											else if (mx >= 1480 && mx <= 1500)
											{
												file->Scale -= 0.001f;
												if (file->Scale < 0.001f) file->Scale = 0.001f;
												m_DecScaleHoldBtn = -1;
												m_CatScaleHoldCat = ci;
												m_CatScaleHoldSubCat = si;
												m_CatScaleHoldFile = fi;
												m_DecScaleHoldTime = 0.0f;
											}
											else
											{
												m_ActiveCatalogIdx = ci;
												m_ActiveSubCatalogIdx = si;
												m_ActiveFileIdx = fi;
												sub.SelectedFile = fi;
												m_VegType = FolderToVegType(cat.Name);
												m_VegDuplicatePlaceMode = false;
												m_GrassPlaceMode = true;
												LoadPreviewModel();
											}
										}
										clickHandled = true;
									}
									cy += 23.0f;
								}
							}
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
		else if (m_GrassPlaceMode && !rDown && !mouseOverAdminSettings && m_ViewportW > 0 && m_Scene->GetMainCamera())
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

			Entity* terrainEntity = GetCachedTerrainEntity();
			auto* terrainRC = terrainEntity ? terrainEntity->GetComponent<RenderComponent>() : nullptr;
			auto* terrain   = terrainRC ? terrainRC->GetTerrain() : nullptr;

			if (terrain)
			{
				XMFLOAT3 hitPos{};
				if (RaycastTerrainSurface(terrainEntity, terrain, ro, rd, hitPos, 512))
				{
					float wx = hitPos.x;
					float wz = hitPos.z;

						std::wstring wObjDir = m_Renderer->GetAssetsPath() + L"/Objects/";
						std::string objDir = std::string(wObjDir.begin(), wObjDir.end());
						std::string modelRelPath;
						std::string modelFullPath;
						VegetationType placeType = m_VegType;
						float placeScale = 0.02f;

						if (m_VegDuplicatePlaceMode)
						{
							modelRelPath = m_VegDuplicateTemplate.ModelFile;
							if (!modelRelPath.empty())
								modelFullPath = objDir + modelRelPath;
							placeType = m_VegDuplicateTemplate.Type;
							placeScale = m_VegDuplicateTemplate.Scale;
						}
						else if (const auto* catEntry = GetActiveObjectFile())
						{
							modelRelPath = catEntry->RelPath;
							modelFullPath = objDir + modelRelPath;
							placeScale = catEntry->Scale;
						}
						if (!modelFullPath.empty())
						{
							auto* model = new Homec::Renderer::Model();
							if (model->LoadFromFile(modelFullPath, m_Renderer->GetDevice(), true))
							{
								float rotation = m_PlaceRotation;
								std::string entName = "Veg_" + std::to_string(m_VegetationPlacements.size());
								auto* entity = new Entity(entName, "Vegetation");

								auto* tf = entity->AddComponent<TransformComponent>();
								tf->Position = hitPos;
								tf->Rotation.y = rotation * (XM_PI / 180.0f);
								tf->Scale = { placeScale, placeScale, placeScale };

								auto* rc = entity->AddComponent<RenderComponent>();
								rc->SetModel(model);
								rc->SetNoCull(true);

								// Sadece FBX icindeki UCX_/col_ prefixli collider meshlerini kullan
								if (placeType != VegetationType::Grass &&
									AttachImportedModelCollidersToEntity(entity, "veg_place_preview", model, XM_PI))
								{
									auto* col = entity->GetComponent<ColliderComponent>();
									OutputDebugStringA(("[HomecEngine] Placement UCX collider attached: " +
										std::to_string(col ? col->SubColliders.size() : 0) + " sub-colliders\n").c_str());
								}

								m_Scene->AddEntity(entity);

								VegetationPlacement vp;
								vp.Type = placeType;
								vp.Position = hitPos;
								vp.Rotation = rotation;
								vp.Scale = placeScale;
								vp.ModelFile = modelRelPath;
								const int newIndex = static_cast<int>(m_VegetationPlacements.size());
								m_VegetationPlacements.push_back({ vp, entity });

								std::string typeStr;
								if      (placeType == VegetationType::Grass)       typeStr = "Grass";
								else if (placeType == VegetationType::Bush)        typeStr = "Bush";
								else if (placeType == VegetationType::Tree)        typeStr = "Tree";
								else if (placeType == VegetationType::Rock)        typeStr = "Rock";
								else                                               typeStr = "Decoration";
								OutputDebugStringA(("[VegEditor] " + typeStr + ": " + modelRelPath +
									" at (" + std::to_string((int)wx) + ", " + std::to_string((int)wz) + ")\n").c_str());

								m_GrassPlaceMode = false;
								m_VegDuplicatePlaceMode = false;
								m_SelectedVegIndex = newIndex;
								m_SelectedVegIndices.clear();
								m_SelectedVegIndices.push_back(newIndex);
								for (auto& folder : m_ObjectCatalog)
								{
									folder.SelectedFile = -1;
									for (auto& sub : folder.SubFolders)
										sub.SelectedFile = -1;
								}
								m_ActiveCatalogIdx = -1;
								m_ActiveSubCatalogIdx = -1;
								m_ActiveFileIdx = -1;
								LoadPreviewModel();
							}
							else
							{
								delete model;
								OutputDebugStringA(("[VegEditor] Model yuklenemedi: " + modelFullPath + "\n").c_str());
							}
						}
				}
			}
		}
	}

	// --- Catalog scale: basılı tut › parabolik hızlanma ---
	if (lDown && m_DecScaleHoldBtn != 0 &&
		GetObjectFileBySelection(m_CatScaleHoldCat, m_CatScaleHoldSubCat, m_CatScaleHoldFile) != nullptr)
	{
		m_DecScaleHoldTime += deltaTime;
		const float base  = 0.05f;
		const float ivme  = 3.0f;
		float rate = base * (1.0f + m_DecScaleHoldTime * m_DecScaleHoldTime * ivme);
		float delta = rate * deltaTime * (float)m_DecScaleHoldBtn;
		if (auto* holdFile = GetObjectFileBySelection(m_CatScaleHoldCat, m_CatScaleHoldSubCat, m_CatScaleHoldFile))
		{
			holdFile->Scale += delta;
			if (holdFile->Scale < 0.001f) holdFile->Scale = 0.001f;
			if (holdFile->Scale > 10.0f)  holdFile->Scale = 10.0f;
		}
	}
	else if (!lDown)
	{
		if (m_DecScaleHoldBtn != 0) SaveObjectScales();
		m_DecScaleHoldBtn  = 0;
		m_CatScaleHoldCat  = -1;
		m_CatScaleHoldSubCat = -1;
		m_CatScaleHoldFile = -1;
		m_DecScaleHoldTime = 0.0f;
	}

	m_LClickWasDown = lDown;
}

void HomecEngine::DrawVegetationEditorUI()
{
	if (!m_Renderer) return;

	// =========================================================
	// Her zaman görünür: seçili nesne göstergesi + onay diyaloğu
	// (editör H ile kapalı olsa bile)
	// =========================================================

	auto* cam = m_Scene ? m_Scene->GetMainCamera() : nullptr;
	if (cam && m_ViewportW > 0 && m_ViewportH > 0)
	{
		XMMATRIX vpMat = cam->GetView() * cam->GetProjection();
		const bool drawAllPlacementMarkers = m_EditorOpen && m_EditorTab == 0 && !m_GrassPlaceMode;
		const bool drawSelectedMarkers =
			m_SelectedVegIndex >= 0 || !m_SelectedVegIndices.empty() || m_VegMoveMode;

		// Render mesafesi ile ayni mesafeyi kullan: uzaktaki nesne render
		// edilmiyorsa secim karesi/etiketi de gozukmesin.
		XMFLOAT3 camPos = { 0.0f, 0.0f, 0.0f };
		if (auto* camOwner = cam->GetOwner())
		{
			if (auto* camT = camOwner->GetComponent<TransformComponent>())
				camPos = camT->Position;
		}
		float viewDist = m_Scene ? m_Scene->GetViewDistance() : 300.0f;
		const float viewDistSq = viewDist * viewDist;

		if (drawAllPlacementMarkers || drawSelectedMarkers)
		{
			for (int i = 0; i < (int)m_VegetationPlacements.size(); i++)
			{
				auto& placement = m_VegetationPlacements[i].first;
				bool isSel = (i == m_SelectedVegIndex) ||
					(std::find(m_SelectedVegIndices.begin(), m_SelectedVegIndices.end(), i) != m_SelectedVegIndices.end());
				if (!drawAllPlacementMarkers && !isSel)
					continue;

				// Kameradan XZ duzleminde mesafe (Scene render culling ile birebir ayni mantik).
				float ddx = placement.Position.x - camPos.x;
				float ddz = placement.Position.z - camPos.z;
				// Secili nesne istisna degil: secili olsa da view distance disindaysa gizle
				// (zaten model render edilmiyor).
				if (ddx * ddx + ddz * ddz > viewDistSq) continue;

				XMVECTOR clip = XMVector4Transform(
					XMVectorSet(placement.Position.x, placement.Position.y, placement.Position.z, 1.0f), vpMat);
				float w = XMVectorGetW(clip);
				if (w <= 0.0f) continue;

				float sx = (XMVectorGetX(clip) / w + 1.0f) * 0.5f * (float)m_ViewportW;
				float sy = (1.0f - XMVectorGetY(clip) / w) * 0.5f * (float)m_ViewportH;

				if (sx < 4.0f || sx > m_ViewportW - 4.0f || sy < 4.0f || sy > m_ViewportH - 4.0f) continue;

				if (isSel)
				{
					// --- Sarı elips (nesnenin altında) ---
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

					// --- İsim + koordinat etiketi (nesnenin üstünde) ---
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
				else if (drawAllPlacementMarkers)
				{
					// Küçük sarı nokta — seçim modundaki tüm nesneler
					m_Renderer->DrawFilledRectUI(sx - 3.0f, sy - 3.0f, 6.0f, 6.0f, 1.0f, 1.0f, 0.2f, 0.72f);
				}
			}
		}

		if (m_VegCircleSelectActive)
		{
			float cx = (float)m_VegCircleSelectStartX;
			float cy = (float)m_VegCircleSelectStartY;
			float dx = (float)(m_VegCircleSelectCurrentX - m_VegCircleSelectStartX);
			float dy = (float)(m_VegCircleSelectCurrentY - m_VegCircleSelectStartY);
			float radius = sqrtf(dx * dx + dy * dy);
			if (radius < 8.0f) radius = 28.0f;
			const int segments = 96;
			for (int s = 0; s < segments; ++s)
			{
				float a0 = (float)s * XM_2PI / (float)segments;
				float a1 = (float)(s + 1) * XM_2PI / (float)segments;
				float x0 = cx + cosf(a0) * radius;
				float y0 = cy + sinf(a0) * radius;
				float x1 = cx + cosf(a1) * radius;
				float y1 = cy + sinf(a1) * radius;
				float lx = (x0 < x1) ? x0 : x1;
				float ly = (y0 < y1) ? y0 : y1;
				float lw = fabsf(x1 - x0);
				float lh = fabsf(y1 - y0);
				if (lw < 1.5f) lw = 1.5f;
				if (lh < 1.5f) lh = 1.5f;
				m_Renderer->DrawFilledRectUI(lx, ly, lw, lh, 0.2f, 0.75f, 1.0f, 0.9f);
			}
			m_Renderer->DrawFilledRectUI(cx - 3.0f, cy - 3.0f, 6.0f, 6.0f, 0.2f, 0.75f, 1.0f, 1.0f);
		}
	}

	// --- Onay diyaloğu (her zaman görünür) ---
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
 bool moveHudVisible = m_VegMoveMode && m_VegMoveIndex >= 0 && m_VegMoveIndex < (int)m_VegetationPlacements.size();
	bool multiSelHudVisible = !m_GrassPlaceMode && !moveHudVisible && m_SelectedVegIndices.size() > 1;
	bool selHudVisible = !m_GrassPlaceMode && !moveHudVisible && !multiSelHudVisible && m_SelectedVegIndex >= 0 && m_SelectedVegIndex < (int)m_VegetationPlacements.size();
	if (selHudVisible && cam)
	{
		// Secili nesne view distance disindaysa HUD'u gizle (model de render edilmiyor).
		auto& sv = m_VegetationPlacements[m_SelectedVegIndex].first;
		XMFLOAT3 camPos2 = { 0.0f, 0.0f, 0.0f };
		if (auto* camOwner2 = cam->GetOwner())
		{
			if (auto* camT2 = camOwner2->GetComponent<TransformComponent>())
				camPos2 = camT2->Position;
		}
		float vDist = m_Scene ? m_Scene->GetViewDistance() : 300.0f;
		float ddx = sv.Position.x - camPos2.x;
		float ddz = sv.Position.z - camPos2.z;
		if (ddx * ddx + ddz * ddz > vDist * vDist)
			selHudVisible = false;
	}
	if (selHudVisible)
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
		const float hudW = 920.0f, hudH = 32.0f;
		const float hudX = (1600.0f - hudW) * 0.5f, hudY = 8.0f;
		m_Renderer->DrawFilledRectUI(hudX, hudY, hudW, hudH, 0.04f, 0.05f, 0.08f, 0.92f);
		m_Renderer->DrawRectUI      (hudX, hudY, hudW, hudH, 0.35f, 0.28f, 0.08f, 0.70f);
		m_Renderer->DrawFilledRectUI(hudX, hudY, hudW, 1.5f,  1.0f,  0.82f, 0.2f,  0.90f);
		std::wstring rotStr = std::to_wstring((int)selVP.Rotation) + L"\x00B0";
		std::wstring scaleStr = std::to_wstring(selVP.Scale).substr(0, 6);
		std::wstring selLine =
			L"\x25CF  " + selName + L"   " + selPos +
			L"   R:" + rotStr +
			L"   S:" + scaleStr +
			L"   [Q/E]=Dondur   [M]=Tasi   [Shift+D]=Kopyala   [Del]=Sil";
		m_UI->DrawTextElement(selLine, hudX + 12.0f, hudY + 9.0f, 12.5f, 1.0f, 0.88f, 0.25f);
	}
    else if (moveHudVisible)
	{
		auto& moveVP = m_VegetationPlacements[m_VegMoveIndex].first;
		std::string sn = moveVP.ModelFile;
		auto sl2 = sn.rfind('/');  if (sl2 != std::string::npos) sn = sn.substr(sl2 + 1);
		auto sdot = sn.rfind('.'); if (sdot != std::string::npos) sn = sn.substr(0, sdot);
		std::wstring selName(sn.begin(), sn.end());
		const float hudW = 520.0f, hudH = 32.0f;
		const float hudX = (1600.0f - hudW) * 0.5f, hudY = 8.0f;
		m_Renderer->DrawFilledRectUI(hudX, hudY, hudW, hudH, 0.03f, 0.07f, 0.08f, 0.93f);
		m_Renderer->DrawRectUI      (hudX, hudY, hudW, hudH, 0.10f, 0.55f, 0.50f, 0.70f);
		m_Renderer->DrawFilledRectUI(hudX, hudY, hudW, 1.5f, 0.15f, 0.95f, 0.80f, 0.85f);
		std::wstring moveLine = L"TASI: " + selName + L"   Mouse=konum   Sol tik=kaydet   Sag/Esc=iptal";
		m_UI->DrawTextElement(moveLine, hudX + 10.0f, hudY + 10.0f, 12.0f, 0.2f, 1.0f, 0.88f);
	}
	else if (multiSelHudVisible)
	{
		const float hudW = 400.0f, hudH = 32.0f;
		const float hudX = (1600.0f - hudW) * 0.5f, hudY = 8.0f;
		m_Renderer->DrawFilledRectUI(hudX, hudY, hudW, hudH, 0.04f, 0.05f, 0.08f, 0.92f);
		m_Renderer->DrawRectUI      (hudX, hudY, hudW, hudH, 0.10f, 0.45f, 0.75f, 0.80f);
		m_Renderer->DrawFilledRectUI(hudX, hudY, hudW, 1.5f,  0.2f,  0.75f, 1.0f,  0.90f);
		std::wstring selLine = std::to_wstring((int)m_SelectedVegIndices.size()) + L" nesne secili   [Del]=Sil";
		m_UI->DrawTextElement(selLine, hudX + 12.0f, hudY + 9.0f, 12.5f, 0.45f, 0.85f, 1.0f);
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
		if (m_VegDuplicatePlaceMode)
		{
			pvName = std::filesystem::path(m_VegDuplicateTemplate.ModelFile).stem().string();
			pvScale = m_VegDuplicateTemplate.Scale;
		}
		else if (const auto* activeFile = GetActiveObjectFile())
		{
			pvName = activeFile->Stem;
			pvScale = activeFile->Scale;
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

	return;

	// =========================================================
	// Editör paneli — sadece H ile açıkken
	// =========================================================
	if (!m_EditorOpen) return;
	if (m_EditorTab != 0) return; // Decal tab is drawn separately

	// Compute dynamic content height for catalog
	auto getFolderFileCount = [](const ObjectFolder& folder)
	{
		int total = (int)folder.Files.size();
		for (const auto& subFolder : folder.SubFolders)
			total += (int)subFolder.Files.size();
		return total;
	};

	float contentH = 65.0f; // start offset
	for (auto& cat : m_ObjectCatalog)
	{
		contentH += 35.0f;
		if (cat.Expanded)
		{
			contentH += (float)cat.Files.size() * 23.0f;
			contentH += (float)cat.SubFolders.size() * 28.0f;
			for (auto& sub : cat.SubFolders)
			{
				if (sub.Expanded) contentH += (float)sub.Files.size() * 23.0f;
			}
		}
	}
	contentH += 10.0f + 35.0f + 35.0f;
	contentH += 30.0f; // hints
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
		bool isActiveCat = (m_ActiveCatalogIdx == ci);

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
			int fileCnt = getFolderFileCount(cat);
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
					bool isSel = (m_GrassPlaceMode && isActiveCat && m_ActiveSubCatalogIdx < 0 && m_ActiveFileIdx == fi);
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

			for (int si = 0; si < (int)cat.SubFolders.size(); si++)
			{
				auto& sub = cat.SubFolders[si];
				bool isActiveSub = (isActiveCat && m_ActiveSubCatalogIdx == si);
				if (curY + 24.0f >= panelTop && curY < panelBot)
				{
					float subX = BX + 10.0f;
					float subW = BW - 10.0f;
					float sr = cat.Expanded ? cr * 0.22f : 0.08f;
					float sg = cat.Expanded ? cg * 0.22f : 0.09f;
					float sb = cat.Expanded ? cb * 0.22f : 0.13f;

					if (sub.Expanded)
					{
						m_Renderer->DrawFilledRectUI(subX, curY, subW, 24.0f, sr, sg, sb, 0.95f);
						m_Renderer->DrawFilledRectUI(subX, curY, 2.0f, 24.0f, cr, cg, cb, 1.0f);
						m_Renderer->DrawRectUI(subX, curY, subW, 24.0f, cr * 0.55f, cg * 0.55f, cb * 0.55f, 0.45f);
					}
					else
					{
						m_Renderer->DrawFilledRectUI(subX, curY, subW, 24.0f, 0.065f, 0.07f, 0.10f, 0.82f);
						m_Renderer->DrawRectUI(subX, curY, subW, 24.0f, 0.12f, 0.14f, 0.20f, 0.35f);
					}

					std::wstring subName(sub.Name.begin(), sub.Name.end());
					std::wstring subLabel = (sub.Expanded ? L"\x25BC  " : L"\x25B6  ") + subName;
					float tr = sub.Expanded ? (cr + (1.0f - cr) * 0.38f) : 0.48f;
					float tg = sub.Expanded ? (cg + (1.0f - cg) * 0.38f) : 0.50f;
					float tb = sub.Expanded ? (cb + (1.0f - cb) * 0.38f) : 0.58f;
					if (isActiveSub && !sub.Expanded && m_GrassPlaceMode)
					{
						tr = 0.78f;
						tg = 0.84f;
						tb = 1.0f;
					}
					m_UI->DrawTextElement(subLabel, subX + 8.0f, curY + 5.0f, 11.5f, tr, tg, tb);

					std::wstring subCnt = std::to_wstring((int)sub.Files.size());
					float subBadgeW = (float)subCnt.size() * 7.0f + 10.0f;
					float subBadgeX = subX + subW - subBadgeW - 4.0f;
					m_Renderer->DrawFilledRectUI(subBadgeX, curY + 5.0f, subBadgeW, 13.0f,
						sub.Expanded ? cr * 0.38f : 0.12f,
						sub.Expanded ? cg * 0.38f : 0.13f,
						sub.Expanded ? cb * 0.38f : 0.18f,
						0.92f);
					m_UI->DrawTextElement(subCnt, subBadgeX + 5.0f, curY + 7.0f, 9.8f,
						sub.Expanded ? 0.95f : 0.55f,
						sub.Expanded ? 0.95f : 0.57f,
						sub.Expanded ? 0.95f : 0.62f);
				}
				curY += 28.0f;

				if (sub.Expanded)
				{
					for (int fi = 0; fi < (int)sub.Files.size(); fi++)
					{
						if (curY + 21.0f >= panelTop && curY < panelBot)
						{
							auto& file = sub.Files[fi];
							bool isSel = (m_GrassPlaceMode && isActiveSub && m_ActiveFileIdx == fi);
							float sbX = BX + 24.0f, sbW = BW - 24.0f;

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
	if (m_GrassPlaceMode)
	{
		if (const auto* activeFile = GetActiveObjectFile())
		{
			if (curY + 17.0f >= panelTop && curY < panelBot)
			{
				m_Renderer->DrawFilledRectUI(BX, curY, BW, 17.0f, 0.06f, 0.07f, 0.11f, 0.8f);
				std::wstring scaleText = L"Olcek: " + std::to_wstring(activeFile->Scale).substr(0, 5) + L"   [Scroll]";
				m_UI->DrawTextElement(scaleText, BX + 6.0f, curY + 2.0f, 11.0f, 0.55f, 0.68f, 0.88f);
			}
			curY += 20.0f;
		}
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
			m_UI->DrawTextElement(L"Sol tik=sec | Q/E=dondur | AltGr+surukle=toplu", BX + 6.0f, curY + 4.5f, 10.5f, 0.38f, 0.48f, 0.58f);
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

std::vector<int> HomecEngine::GetActiveDecalTextureIndices() const
{
	std::vector<int> result;
	if (!m_Scene || !m_DecalSystem) return result;

	Entity* terEnt = m_Scene->FindEntityByName("Terrain");
	auto* terRC = terEnt ? terEnt->GetComponent<RenderComponent>() : nullptr;
	auto* terObj = terRC ? terRC->GetTerrain() : nullptr;
	if (!terObj) return result;

	for (int L = 0; L < Homec::Renderer::Terrain::kSplatLayers; ++L)
	{
		const std::string& layerName = terObj->GetLayerTextureName(L);
		if (layerName.empty()) continue;

		for (int t = 0; t < m_DecalSystem->GetTextureCount(); ++t)
		{
			if (m_DecalSystem->GetTexture(t).name != layerName) continue;
			if (std::find(result.begin(), result.end(), t) == result.end())
				result.push_back(t);
			break;
		}
	}
	return result;
}

int HomecEngine::ResolveDecalPanelTextureIndex(int panelIndex) const
{
	std::vector<int> active = GetActiveDecalTextureIndices();
	if (panelIndex < 0 || panelIndex >= (int)active.size()) return -1;
	return active[panelIndex];
}

void HomecEngine::UpdateDecalEditor(float deltaTime)
{
	if (!m_OfflineMode || !m_Scene || !m_DecalSystem) return;

	bool consoleOpen = m_Console && m_Console->IsOpen();
	if (m_AdminSettingsInputBlocked)
	{
		m_DecalPreviewHitValid = false;
		m_DecalPaintStrokeActive = false;
		m_DecalPaintActiveLayer = -1;
		m_DecalLClickWasDown = Input::IsKeyDown(VK_LBUTTON);
		m_DecalDelKeyWasDown = Input::IsKeyDown(VK_DELETE);
		m_DecalKey1WasDown = Input::IsKeyDown('1');
		m_DecalKey2WasDown = Input::IsKeyDown('2');
		return;
	}

	bool key1Down = Input::IsHotkeyEnabled('1') && Input::IsKeyDown('1');
	bool key1Just = key1Down && !m_DecalKey1WasDown;
	bool key2Down = Input::IsHotkeyEnabled('2') && Input::IsKeyDown('2');
	bool key2Just = key2Down && !m_DecalKey2WasDown;
	bool delDown  = Input::IsHotkeyEnabled(VK_DELETE) && Input::IsKeyDown(VK_DELETE);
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
	std::vector<int> activeDecalTextures = GetActiveDecalTextureIndices();
	if (m_SelectedDecalTexIdx >= 0 &&
		std::find(activeDecalTextures.begin(), activeDecalTextures.end(), m_SelectedDecalTexIdx) == activeDecalTextures.end())
	{
		m_SelectedDecalTexIdx = -1;
		m_DecalPlaceMode = false;
		m_DecalPaintStrokeActive = false;
		m_DecalPaintActiveLayer = -1;
	}

	// --- Scroll: decal size ---
	if (m_DecalPlaceMode && Input::ScrollDelta != 0)
	{
		const float decalStep = 0.166667f;
		const float decalMinSize = 0.166667f;
		m_DecalSize += (Input::ScrollDelta / 120.0f) * decalStep;
		if (m_DecalSize < decalMinSize)  m_DecalSize = decalMinSize;
		Input::ScrollDelta = 0;
	}

	// --- R key: rotate ---
	if (m_DecalPlaceMode && Input::IsHotkeyEnabled('R') && Input::IsKeyDown('R') && !consoleOpen)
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
			Entity* terrainEnt = GetCachedTerrainEntity();
			auto* terrainRC = terrainEnt ? terrainEnt->GetComponent<RenderComponent>() : nullptr;
			auto* terrain   = terrainRC ? terrainRC->GetTerrain() : nullptr;
			if (terrain)
			{
				XMFLOAT3 hitPos{};
				if (RaycastTerrainSurface(terrainEnt, terrain, ro, rd, hitPos, 512))
				{
					m_DecalPreviewHitValid = true;
					m_DecalPreviewHitPos   = hitPos;
				}
			}
		}
	}

	// --- Ctrl+Z: undo last splat-paint stroke ---
	{
		bool ctrlDown  = Input::IsKeyDown(VK_CONTROL);
		bool zDown     = Input::IsHotkeyEnabled('Z') && Input::IsKeyDown('Z');
		bool ctrlZ     = ctrlDown && zDown;
		bool ctrlZJust = ctrlZ && !m_DecalCtrlZWasDown;
		m_DecalCtrlZWasDown = ctrlZ;
		if (ctrlZJust && !consoleOpen && !m_SplatUndoStack.empty())
		{
			Entity* uTerEnt = GetCachedTerrainEntity();
			auto* uTerRC   = uTerEnt ? uTerEnt->GetComponent<RenderComponent>() : nullptr;
			auto* uTerObj  = uTerRC  ? uTerRC->GetTerrain() : nullptr;
			if (uTerObj && m_Renderer)
			{
				SplatUndoEntry entry = std::move(m_SplatUndoStack.back());
				m_SplatUndoStack.pop_back();
				int W = uTerObj->GetWidth();
				int H = uTerObj->GetHeight();
				if ((int)entry.data.size() == W * H * Homec::Renderer::Terrain::kSplatLayers)
				{
					uTerObj->LoadSplat(W, H, entry.data.data(), m_Renderer->GetDevice());
					for (int L = 0; L < Homec::Renderer::Terrain::kSplatLayers; ++L)
					{
						const std::string layerName =
							(L < (int)entry.names.size()) ? entry.names[L] : std::string();
						uTerObj->SetLayerTextureName(L, layerName);
						ID3D11ShaderResourceView* srv = nullptr;
						if (!layerName.empty())
						{
							for (int t = 0; t < m_DecalSystem->GetTextureCount(); ++t)
							{
								if (m_DecalSystem->GetTexture(t).name == layerName)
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
	// terrain'e spray'liyor (her view-mode'da çalışır, top-down zorunlu değil).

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
		Entity* terEnt = GetCachedTerrainEntity();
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

			// --- Stroke start: resolve splat layer once, then snapshot for undo. ---
			if (!m_DecalPaintStrokeActive)
			{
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
								if (sd[i * kN + L] != 0) { any = true; break; }
							if (!any) chosen = L;
						}
					}
				}
				// 4) No safe slot left: keep this stroke inert instead of
				// hijacking an already-painted layer and recolouring old decals.
				if (chosen < 0)
				{
					if (m_Console)
						m_Console->SetResult(L"Tum splat katmanlari dolu - yeni decal icin bos layer yok");

					m_DecalPaintActiveLayer = -1;
					m_DecalPaintStrokeActive = true;
				}
				else
				{
					// Snapshot current splat + layer-name bindings so Ctrl+Z can
					// restore exactly this state.
					SplatUndoEntry snap;
					snap.data = terObj->GetSplatData();
					snap.names.resize(Homec::Renderer::Terrain::kSplatLayers);
					for (int L = 0; L < Homec::Renderer::Terrain::kSplatLayers; ++L)
						snap.names[L] = terObj->GetLayerTextureName(L);
					if (!snap.data.empty())
					{
						m_SplatUndoStack.push_back(std::move(snap));
						if (m_SplatUndoStack.size() > kSplatUndoMax)
							m_SplatUndoStack.erase(m_SplatUndoStack.begin());
					}

					m_DecalPaintActiveLayer = chosen;
					// Per-stroke seed: stays stable while LMB is held so the spray
					// pattern doesn't "march" frame-to-frame (karincalanma fix).
					++m_DecalSpraySeed;
					m_DecalPaintStrokeActive = true;
				}
			}

			int layer  = m_DecalPaintActiveLayer;
			if (layer >= 0 && layer < Homec::Renderer::Terrain::kSplatLayers)
			{
				// Boyutu world-unit'tan splat-pixel'e çevir (yoksa 4-piksel görünmez fırça olur)
				int radius = (int)((std::max)(1.0f, m_DecalSize / ws));
				// Bind the user's selected ground pattern SRV to this splat layer so
				// the painted area immediately shows the actual pattern, not a flat
				// weight-tinted color band.
				if (terObj->GetLayerTextureName(layer) != m_DecalSystem->GetTexture(m_SelectedDecalTexIdx).name)
				{
					terObj->SetLayerTexture(layer, m_DecalSystem->GetTexture(m_SelectedDecalTexIdx).srv);
					// Remember which texture is bound to this layer so SaveDecals can
					// persist it and the next map load can re-bind the same pattern.
					terObj->SetLayerTextureName(layer, m_DecalSystem->GetTexture(m_SelectedDecalTexIdx).name);
				}
				terObj->PaintSplat(px, py, radius, layer,
					(Homec::Renderer::Terrain::BrushShape)m_DecalBrushShape,
					m_DecalBrushStrength, m_DecalBrushSpray, m_DecalSpraySeed);
				terObj->UploadSplatDirty(m_Renderer->GetContext());
			}
		}
	}

	// --- Left click ---
	if (lJust && !consoleOpen)
	{
		int mx = Input::MouseScreenX;
		int my = Input::MouseScreenY;

		if (mx >= 1370 && mx <= 1595 && my >= 46)
		{
			int texCount = (int)activeDecalTextures.size();
			float cy = 65.0f;
			float texListEndY = cy + texCount * 25.0f;
			float shapeRowY = texListEndY + 18.0f;       // shape buttons row
			const float shapeBtnW = 31.0f;
			const float shapeGap = 2.0f;
			const float sprayBtnW = 50.0f;
			const float rowH = 30.0f;
			float saveY = shapeRowY + rowH + 10.0f;      // KAYDET button moves down

			if (my >= (int)cy && my < (int)texListEndY)
			{
				int idx = (int)((my - (int)cy) / 25);
				if (idx >= 0 && idx < texCount)
				{
					int texIdx = activeDecalTextures[idx];
					if (m_SelectedDecalTexIdx == texIdx && m_DecalPlaceMode)
					{
						m_DecalPlaceMode = false;
						m_SelectedDecalTexIdx = -1;
					}
					else
					{
						m_SelectedDecalTexIdx = texIdx;
						m_DecalPlaceMode = true;
					}
				}
			}
			else if (my >= (int)shapeRowY && my < (int)(shapeRowY + 24))
			{
				// 5 fırça şekli butonu + spray toggle
				const float bx0 = 1375.0f;
				const float sprayX = bx0 + 5.0f * (shapeBtnW + shapeGap) + 6.0f;
				int sb = (int)((mx - bx0) / (shapeBtnW + shapeGap));
				if (sb >= 0 && sb <= 4 && mx < (int)(sprayX - 2.0f))
					m_DecalBrushShape = sb;
				else if (mx >= (int)sprayX && mx < (int)(sprayX + sprayBtnW))
					m_DecalBrushSpray = !m_DecalBrushSpray;
			}
			else if (my >= (int)saveY && my < (int)(saveY + 30))
			{
				SaveDecals();
			}
		}
		else if (m_DecalPlaceMode && mx < 1370)
		{
			// Tek-tıklama spray: held-LMB döngüsü ile aynı kod yolu (anlık tek leke).
			// Buradan AddDecal çağırmıyoruz — patternler artık splat-map'e boyanıyor.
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
		std::wstring paintMode = m_DecalBrushSpray ? L"SPRAY 50%" : L"SOLID";
		int texIdx = m_SelectedDecalTexIdx;
		std::string texName = (texIdx >= 0 && texIdx < m_DecalSystem->GetTextureCount())
			? m_DecalSystem->GetTexture(texIdx).name : "?";
		std::wstring texNameW(texName.begin(), texName.end());
		std::wstring pvInfo = L"\x25A3  " + texNameW + L"   mod:" + paintMode +
			L"   boyut:" + sizeStr + L"   " + pvPos + L"   [Sol tik=koy | Sag tik=iptal]";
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

	return;

	// === Panel ===
	std::vector<int> activeDecalTextures = GetActiveDecalTextureIndices();
	int texCount   = (int)activeDecalTextures.size();
	float curY = 65.0f;
	float texListH = (std::max)(1, texCount) * 25.0f;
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
	// TAB kısayol ipucu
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
	if (texCount == 0)
	{
		float btnY = PY + curY;
		m_Renderer->DrawFilledRectUI(BX, btnY, BW, 23.0f, 0.12f, 0.10f, 0.08f, 0.82f);
		m_Renderer->DrawRectUI      (BX, btnY, BW, 23.0f, 0.45f, 0.32f, 0.16f, 0.65f);
		m_UI->DrawTextElement(L"F6 ile layer sec", BX + 6.0f, btnY + 5.0f, 11.0f, 1.0f, 0.72f, 0.35f);
	}
	for (int i = 0; i < texCount; i++)
	{
		float btnY = PY + curY + i * 25.0f;
		int texIdx = activeDecalTextures[i];
		bool sel = (texIdx == m_SelectedDecalTexIdx);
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
		std::string name = m_DecalSystem->GetTexture(texIdx).name;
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
		float btnW = 31.0f;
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
		float sprayX = bx0 + 5.0f * (btnW + gap) + 6.0f;
		float sprayW = BW - (sprayX - BX);
		if (m_DecalBrushSpray)
		{
			m_Renderer->DrawFilledRectUI(sprayX, shapeY, sprayW, 24.0f, 0.22f, 0.36f, 0.16f, 0.95f);
			m_Renderer->DrawRectUI      (sprayX, shapeY, sprayW, 24.0f, 0.45f, 0.80f, 0.30f, 0.9f);
		}
		else
		{
			m_Renderer->DrawFilledRectUI(sprayX, shapeY, sprayW, 24.0f, 0.10f, 0.11f, 0.16f, 0.85f);
			m_Renderer->DrawRectUI      (sprayX, shapeY, sprayW, 24.0f, 0.20f, 0.24f, 0.30f, 0.5f);
		}
		m_UI->DrawTextElement(L"SPRAY",
			sprayX + sprayW * 0.5f - 17.0f, shapeY + 5.0f, 11.5f,
			m_DecalBrushSpray ? 0.45f : 0.6f,
			m_DecalBrushSpray ? 1.0f : 0.72f,
			m_DecalBrushSpray ? 0.45f : 0.78f);

		// Active shape + mode under buttons
		std::wstring nm = std::wstring(L"Sekil: ") + names[m_DecalBrushShape] +
			L"  |  Mod: " + (m_DecalBrushSpray ? std::wstring(L"Spray 50%") : std::wstring(L"Solid"));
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

bool HomecEngine::BakeMinimap(bool force)
{
	if (!m_MapManager)
		return false;

	const std::string mapName = m_MapManager->GetCurrentMapName();
	const std::string mapDirStr = m_MapManager->GetMapDirPath();
	const std::string assetsPath = m_MapManager->GetAssetsPath();
	if (mapName.empty() || mapDirStr.empty())
		return false;

	const std::filesystem::path mapDir(mapDirStr);
	const std::filesystem::path mapJsonPath = mapDir / "map.json";
	const std::filesystem::path layersPath = mapDir / "decals_layers.json";
	const std::filesystem::path splatPath = mapDir / "decals_splat.bin";
	const std::filesystem::path outDir = mapDir / "minimap";
	const std::filesystem::path outPng = outDir / "minimap_baked.png";
	const std::filesystem::path outExtendedPng = outDir / "extended_map.png";
	const std::filesystem::path outMeta = outDir / "minimap_meta.json";
	if (!std::filesystem::exists(mapJsonPath))
		return false;

	try
	{
		if (!force && std::filesystem::exists(outPng) && std::filesystem::exists(outMeta))
		{
			const auto outTime = (std::min)(std::filesystem::last_write_time(outPng),
				std::filesystem::last_write_time(outMeta));
			bool stale = std::filesystem::last_write_time(mapJsonPath) > outTime;
			if (!stale && std::filesystem::exists(layersPath))
				stale = std::filesystem::last_write_time(layersPath) > outTime;
			if (!stale && std::filesystem::exists(splatPath))
				stale = std::filesystem::last_write_time(splatPath) > outTime;
			if (!stale)
			{
				std::ifstream metaStream(outMeta);
				try
				{
					nlohmann::json metaRoot;
					metaStream >> metaRoot;
					stale = metaRoot.value("bakeMirrorXApplied", false) != kMinimapBakeMirrorX;
				}
				catch (...)
				{
					stale = true;
				}
			}
			if (!stale)
			{
				if (!std::filesystem::exists(outExtendedPng))
				{
					try
					{
						std::filesystem::copy_file(outPng, outExtendedPng, std::filesystem::copy_options::none);
						if (m_GameUILayoutRuntime)
							m_GameUILayoutRuntime->ReloadMinimapMap(mapName, mapDirStr);
					}
					catch (...) {}
				}
				return true;
			}
		}

		std::ifstream mf(mapJsonPath);
		nlohmann::json mapRoot;
		mf >> mapRoot;
		if (!mapRoot.contains("terrain") || !mapRoot["terrain"].is_object())
			return false;

		const auto& terrain = mapRoot["terrain"];
		std::string baseRel = terrain.value("colormap", "");
		if (baseRel.empty())
			baseRel = terrain.value("texture", "");
		if (baseRel.empty())
			return false;

		BgraImage base;
		if (!LoadBgraImage(mapDir / baseRel, base))
			return false;

        float worldMinX = EngineRuntimeConfig::DefaultMinimapWorldLeft;
        float worldMaxX = worldMinX + EngineRuntimeConfig::DefaultMinimapWorldWidth;
        float worldMinZ = EngineRuntimeConfig::DefaultMinimapWorldTop;
        float worldMaxZ = worldMinZ + EngineRuntimeConfig::DefaultMinimapWorldHeight;
        bool hasTerrainBounds = false;
        if (terrain.contains("worldScale"))
        {
            const float worldScale = (std::max)(0.0001f, terrain.value("worldScale", 1.0f));
            float terrainCenterX = 0.0f;
            float terrainCenterZ = 0.0f;
            if (terrain.contains("position") && terrain["position"].is_array() && terrain["position"].size() >= 3)
            {
                terrainCenterX = terrain["position"][0].get<float>();
                terrainCenterZ = terrain["position"][2].get<float>();
            }

            const float halfX = (std::max)(0.5f, (base.Width - 1) * worldScale * 0.5f);
            const float halfZ = (std::max)(0.5f, (base.Height - 1) * worldScale * 0.5f);
            worldMinX = terrainCenterX - halfX;
            worldMaxX = terrainCenterX + halfX;
            worldMinZ = terrainCenterZ - halfZ;
            worldMaxZ = terrainCenterZ + halfZ;
            hasTerrainBounds = true;
        }

        if (!hasTerrainBounds && mapRoot.contains("groundCollider") && mapRoot["groundCollider"].is_object())
        {
            const auto& ground = mapRoot["groundCollider"];
            if (ground.contains("position") && ground.contains("halfExtents") &&
                ground["position"].is_array() && ground["halfExtents"].is_array() &&
                ground["position"].size() >= 3 && ground["halfExtents"].size() >= 3)
            {
                const float centerX = ground["position"][0].get<float>();
                const float centerZ = ground["position"][2].get<float>();
                const float halfX = (std::max)(1.0f, ground["halfExtents"][0].get<float>());
                const float halfZ = (std::max)(1.0f, ground["halfExtents"][2].get<float>());
                worldMinX = centerX - halfX;
                worldMaxX = centerX + halfX;
                worldMinZ = centerZ - halfZ;
                worldMaxZ = centerZ + halfZ;
            }
        }

		std::vector<std::string> layerNames(Homec::Renderer::Terrain::kSplatLayers);
		if (std::filesystem::exists(layersPath))
		{
			std::ifstream lf(layersPath);
			nlohmann::json layersRoot;
			lf >> layersRoot;
			if (layersRoot.contains("layers") && layersRoot["layers"].is_array())
			{
				const int n = (std::min)((int)layersRoot["layers"].size(),
					Homec::Renderer::Terrain::kSplatLayers);
				for (int i = 0; i < n; ++i)
					layerNames[i] = layersRoot["layers"][i].get<std::string>();
			}
		}

		std::vector<BgraImage> layerImages(Homec::Renderer::Terrain::kSplatLayers);
		for (int i = 0; i < Homec::Renderer::Terrain::kSplatLayers; ++i)
		{
			const auto texPath = ResolveDecalTexturePath(layerNames[i], assetsPath, m_DecalSystem);
			if (!texPath.empty())
				LoadBgraImage(texPath, layerImages[i]);
		}

		int splatW = 0;
		int splatH = 0;
		size_t channels = 0;
		std::vector<unsigned char> splat;
		if (std::filesystem::exists(splatPath))
		{
			std::ifstream sf(splatPath, std::ios::binary);
			int32_t w32 = 0, h32 = 0;
			sf.read(reinterpret_cast<char*>(&w32), sizeof(int32_t));
			sf.read(reinterpret_cast<char*>(&h32), sizeof(int32_t));
			const uintmax_t fileSize = std::filesystem::file_size(splatPath);
			const size_t headerSize = sizeof(int32_t) * 2;
			const size_t payloadSize = fileSize > headerSize ? static_cast<size_t>(fileSize - headerSize) : 0;
			const size_t pixelCount = (w32 > 0 && h32 > 0) ? static_cast<size_t>(w32) * h32 : 0;
			if (sf && pixelCount > 0 && payloadSize >= pixelCount && (payloadSize % pixelCount) == 0)
			{
				splatW = w32;
				splatH = h32;
				channels = payloadSize / pixelCount;
				splat.resize(payloadSize);
				sf.read(reinterpret_cast<char*>(splat.data()), static_cast<std::streamsize>(splat.size()));
			}
		}

		if (!splat.empty() && splatW > 0 && splatH > 0 && channels > 0)
		{
			for (int y = 0; y < base.Height; ++y)
			{
				const int sy = std::clamp(static_cast<int>((static_cast<float>(y) / base.Height) * splatH), 0, splatH - 1);
				for (int x = 0; x < base.Width; ++x)
				{
					const int sx = std::clamp(static_cast<int>((static_cast<float>(x) / base.Width) * splatW), 0, splatW - 1);
					const size_t splatOffset = (static_cast<size_t>(sy) * splatW + sx) * channels;
					float weightedB = 0.0f, weightedG = 0.0f, weightedR = 0.0f;
					float weightSum = 0.0f;
					const float u = static_cast<float>(x) / (std::max)(1, base.Width - 1);
					const float v = static_cast<float>(y) / (std::max)(1, base.Height - 1);
					const int maxLayers = (std::min)((int)channels, Homec::Renderer::Terrain::kSplatLayers);

					for (int layer = 0; layer < maxLayers; ++layer)
					{
						if (layerImages[layer].Pixels.empty())
							continue;
						float weight = splat[splatOffset + layer] / 255.0f;
						if (weight <= 0.001f)
							continue;
						const unsigned char* sample = SampleTiledBgra(layerImages[layer], u * 32.0f, v * 32.0f);
						if (!sample)
							continue;
						weight *= sample[3] / 255.0f;
						weightedB += sample[0] * weight;
						weightedG += sample[1] * weight;
						weightedR += sample[2] * weight;
						weightSum += weight;
					}

					if (weightSum <= 0.001f)
						continue;

					const float coverage = std::clamp(weightSum, 0.0f, 1.0f);
					unsigned char* dst = &base.Pixels[(static_cast<size_t>(y) * base.Width + x) * 4];
					const float layerB = weightedB / weightSum;
					const float layerG = weightedG / weightSum;
					const float layerR = weightedR / weightSum;
					dst[0] = static_cast<unsigned char>(std::clamp(dst[0] * (1.0f - coverage) + layerB * coverage, 0.0f, 255.0f));
					dst[1] = static_cast<unsigned char>(std::clamp(dst[1] * (1.0f - coverage) + layerG * coverage, 0.0f, 255.0f));
					dst[2] = static_cast<unsigned char>(std::clamp(dst[2] * (1.0f - coverage) + layerR * coverage, 0.0f, 255.0f));
					dst[3] = 255;
				}
			}
		}

		if (kMinimapBakeMirrorX)
			MirrorBgraImageHorizontally(base);

		if (!WriteBgraPng(outPng, base))
			return false;
		if (!std::filesystem::exists(outExtendedPng))
			WriteBgraPng(outExtendedPng, base);

		nlohmann::json meta;
		meta["mapName"] = mapName;
		meta["bakeMirrorXApplied"] = kMinimapBakeMirrorX;
		meta["worldMinX"] = worldMinX;
		meta["worldMaxX"] = worldMaxX;
		meta["worldMinZ"] = worldMinZ;
		meta["worldMaxZ"] = worldMaxZ;
		meta["textureWidth"] = base.Width;
		meta["textureHeight"] = base.Height;
		std::filesystem::create_directories(outDir);
		std::ofstream out(outMeta);
		out << meta.dump(2);
		out.close();

		if (m_GameUILayoutRuntime)
			m_GameUILayoutRuntime->ReloadMinimapMap(mapName, mapDirStr);

		OutputDebugStringA(("[MinimapBake] Baked minimap: " + outPng.string() + "\n").c_str());
		return true;
	}
	catch (const std::exception& e)
	{
		OutputDebugStringA(("[MinimapBake] Bake failed: " + std::string(e.what()) + "\n").c_str());
		return false;
	}
	catch (...)
	{
		OutputDebugStringA("[MinimapBake] Bake failed.\n");
		return false;
	}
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
		Entity* terEnt = GetCachedTerrainEntity();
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

	BakeMinimap(true);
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

	if (!m_Scene)
	{
		BakeMinimap(false);
		return;
	}
	Entity* terEnt = GetCachedTerrainEntity();
	auto* terRC = terEnt ? terEnt->GetComponent<RenderComponent>() : nullptr;
	auto* terObj = terRC ? terRC->GetTerrain() : nullptr;
	if (!terObj)
	{
		BakeMinimap(false);
		return;
	}
	for (int i = 0; i < Homec::Renderer::Terrain::kSplatLayers; ++i)
	{
		terObj->SetLayerTextureName(i, "");
		terObj->SetLayerTexture(i, nullptr);
	}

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
			const uintmax_t fileSize = std::filesystem::file_size(binFile);
			bf.read(reinterpret_cast<char*>(&w32), sizeof(int32_t));
			bf.read(reinterpret_cast<char*>(&h32), sizeof(int32_t));
			if (bf && w32 == terObj->GetWidth() && h32 == terObj->GetHeight() &&
				w32 > 0 && h32 > 0)
			{
				const size_t pixelCount = static_cast<size_t>(w32) * h32;
				const size_t headerSize = sizeof(int32_t) * 2;
				const size_t payloadSize = (fileSize >= headerSize)
					? static_cast<size_t>(fileSize - headerSize)
					: 0;
				if (pixelCount > 0 && payloadSize > 0 && (payloadSize % pixelCount) == 0)
				{
					const size_t bytesPerPixel = payloadSize / pixelCount;
					std::vector<unsigned char> raw(payloadSize);
					bf.read(reinterpret_cast<char*>(raw.data()),
						static_cast<std::streamsize>(raw.size()));
					if (bf.gcount() == static_cast<std::streamsize>(raw.size()))
					{
						std::vector<unsigned char> expanded(pixelCount * Homec::Renderer::Terrain::kSplatLayers, 0);
						const size_t copyChannels = (std::min)(bytesPerPixel,
							static_cast<size_t>(Homec::Renderer::Terrain::kSplatLayers));
						for (size_t p = 0; p < pixelCount; ++p)
						{
							std::memcpy(expanded.data() + p * Homec::Renderer::Terrain::kSplatLayers,
								raw.data() + p * bytesPerPixel,
								copyChannels);
						}
						terObj->LoadSplat(w32, h32, expanded.data(), m_Renderer->GetDevice());
						OutputDebugStringA("[DecalEditor] Splat yuklendi.\n");
					}
				}
			}
			bf.close();
		}
	}

	BakeMinimap(false);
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
	if (!m_OfflineMode)
	{
		OutputDebugStringA("[HomecEngine] Online mode: monsters are loaded from game server DB packets.\n");
		return;
	}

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

void HomecEngine::RecreateMonsterSystem(bool loadOfflineMonsters)
{
	if (m_MonsterSystem)
	{
		delete m_MonsterSystem;
		m_MonsterSystem = nullptr;
	}

	m_MonsterSystem = new MonsterSystem();
	m_MonsterSystem->SetRendererAndScene(m_Renderer, m_Scene);
	m_AdminDbSpawnMonsterIndices.clear();
	m_ServerMonsterEntityIndices.clear();
	m_SelectedMonsterIdx = -1;

	if (loadOfflineMonsters)
		LoadMonsters();

	if (m_CombatSystem)
		m_CombatSystem->SetMonsterSystem(m_MonsterSystem);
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
		obj["texture_path"]  = mi.Data.TexturePath;
		obj["model_rotation_x"] = mi.Data.ModelRotationOffset.x;
		obj["model_rotation_y"] = mi.Data.ModelRotationOffset.y;
		obj["model_rotation_z"] = mi.Data.ModelRotationOffset.z;
		obj["idle_anim"]     = mi.Data.IdleAnim;
		obj["run_anim"]      = mi.Data.RunAnim;
		obj["attack1_anim"]  = mi.Data.Attack1Anim;
		obj["attack2_anim"]  = mi.Data.Attack2Anim;
		obj["death_anim"]    = mi.Data.DeathAnim;
		obj["position"]      = { mi.Data.Position.x, mi.Data.Position.y, mi.Data.Position.z };
		obj["rotation_y"]    = mi.Data.RotationY;
		obj["scale"]         = mi.Data.Scale;
		obj["max_hp"]        = mi.Data.MaxHP;
		obj["attack_damage"] = mi.Data.AttackDamage;
		obj["defense"]       = mi.Data.Defense;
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

bool HomecEngine::ConnectAdminMonsterSync(
	const std::string& jwtToken,
	const std::string& host,
	uint16_t port,
	std::string& outMessage)
{
	if (!m_OfflineMode || !m_Scene || !m_Renderer)
	{
		outMessage = "Admin monster sync is only available in AdminPanel offline mode.";
		return false;
	}
	if (jwtToken.empty())
	{
		outMessage = "JWT token is empty.";
		return false;
	}
	if (host.empty() || port == 0)
	{
		outMessage = "Game server endpoint is empty.";
		return false;
	}

	DisconnectAdminMonsterSync(false);
	RecreateMonsterSystem(false);

	m_GameServerHost = host;
	m_GameServerPort = port;
	m_JwtToken = jwtToken;

	m_Network = new NetworkClient();
	m_Network->SetOnConnect([](bool success)
	{
		OutputDebugStringA(success
			? "[AdminOnline] Game server connected.\n"
			: "[AdminOnline] Game server connection failed.\n");
	});
	m_Network->SetOnDisconnect([this]()
	{
		m_AdminMonsterSyncOnline = false;
		OutputDebugStringA("[AdminOnline] Game server disconnected.\n");
	});
	m_Network->SetOnPacket([this](const ServerPacket& pkt)
	{
		switch (pkt.Opcode)
		{
		case 0x0100: // SMSG_AUTH_RESULT
		{
			if (pkt.Payload.size() >= 5)
			{
				uint8_t ok = pkt.Payload[0];
				uint32_t pid = 0;
				std::memcpy(&pid, pkt.Payload.data() + 1, sizeof(uint32_t));
				if (ok)
				{
					m_LocalPlayerId = pid;
					OutputDebugStringA(("[AdminOnline] Auth OK pid=" + std::to_string(pid) + "\n").c_str());
				}
				else
				{
					OutputDebugStringA("[AdminOnline] Auth failed.\n");
				}
			}
			break;
		}
		case 0x0170: // SMSG_MONSTER_SPAWN
			SpawnServerMonsterFromPacket(pkt);
			break;
		case 0x0171: // SMSG_MONSTER_DESPAWN
		{
			if (pkt.Payload.size() >= sizeof(uint32_t))
			{
				uint32_t entityId = 0;
				std::memcpy(&entityId, pkt.Payload.data(), sizeof(uint32_t));
				RemoveServerMonsterEntity(entityId);
			}
			break;
		}
		case 0xFFFF:
			m_AdminMonsterSyncOnline = false;
			break;
		default:
			break;
		}
	});

	if (!m_Network->Connect(host, port))
	{
		delete m_Network;
		m_Network = nullptr;
		m_AdminMonsterSyncOnline = false;
		RecreateMonsterSystem(true);
		outMessage = "Could not connect to game server " + host + ":" + std::to_string(port) + ".";
		return false;
	}

	m_AdminMonsterSyncOnline = true;
	m_Network->SendAuthToken(jwtToken);
	outMessage = "Online monster sync connected to " + host + ":" + std::to_string(port) + ".";
	return true;
}

void HomecEngine::DisconnectAdminMonsterSync(bool restoreOfflineMonsters)
{
	if (!m_OfflineMode)
		return;

	if (m_Network)
	{
		m_Network->Disconnect();
		delete m_Network;
		m_Network = nullptr;
	}

	m_AdminMonsterSyncOnline = false;
	m_ServerMonsterEntityIndices.clear();

	if (restoreOfflineMonsters && m_Scene && m_Renderer)
		RecreateMonsterSystem(true);
}

bool HomecEngine::IsAdminMonsterSyncConnected() const
{
	return m_AdminMonsterSyncOnline && m_Network && m_Network->IsConnected();
}

bool HomecEngine::SpawnServerMonsterFromPacket(const ServerPacket& pkt)
{
	if (!m_MonsterSystem)
		return false;

	size_t o = 0;
	uint32_t entityId = 0;
	uint32_t spawnIdLow = 0;
	uint32_t spawnIdHigh = 0;
	uint32_t typeIdLow = 0;
	uint32_t typeIdHigh = 0;
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
	float rotationY = 0.0f;
	float scale = 0.02f;
	float modelRotationX = 0.0f;
	float modelRotationY = 0.0f;
	float modelRotationZ = 0.0f;
	uint32_t currentHp = 0;
	uint32_t maxHp = 100;
	int32_t attackDamage = 10;
	int32_t defense = 0;
	int32_t expReward = 1000;
	float respawnSeconds = 5.0f;

	if (!ReadPacketPod(pkt.Payload, o, entityId) ||
		!ReadPacketPod(pkt.Payload, o, spawnIdLow) ||
		!ReadPacketPod(pkt.Payload, o, spawnIdHigh) ||
		!ReadPacketPod(pkt.Payload, o, typeIdLow) ||
		!ReadPacketPod(pkt.Payload, o, typeIdHigh) ||
		!ReadPacketPod(pkt.Payload, o, x) ||
		!ReadPacketPod(pkt.Payload, o, y) ||
		!ReadPacketPod(pkt.Payload, o, z) ||
		!ReadPacketPod(pkt.Payload, o, rotationY) ||
		!ReadPacketPod(pkt.Payload, o, scale) ||
		!ReadPacketPod(pkt.Payload, o, modelRotationX) ||
		!ReadPacketPod(pkt.Payload, o, modelRotationY) ||
		!ReadPacketPod(pkt.Payload, o, modelRotationZ) ||
		!ReadPacketPod(pkt.Payload, o, currentHp) ||
		!ReadPacketPod(pkt.Payload, o, maxHp) ||
		!ReadPacketPod(pkt.Payload, o, attackDamage) ||
		!ReadPacketPod(pkt.Payload, o, defense) ||
		!ReadPacketPod(pkt.Payload, o, expReward) ||
		!ReadPacketPod(pkt.Payload, o, respawnSeconds))
	{
		OutputDebugStringA("[Network] Monster spawn packet truncated.\n");
		return false;
	}

	std::string monsterCode;
	std::string displayName;
	std::string modelDir;
	std::string modelFile;
	std::string texturePath;
	std::string idleAnim;
	std::string runAnim;
	std::string attack1Anim;
	std::string attack2Anim;
	std::string deathAnim;
	std::string mapName;

	if (!ReadPacketString(pkt.Payload, o, monsterCode) ||
		!ReadPacketString(pkt.Payload, o, displayName) ||
		!ReadPacketString(pkt.Payload, o, modelDir) ||
		!ReadPacketString(pkt.Payload, o, modelFile) ||
		!ReadPacketString(pkt.Payload, o, texturePath) ||
		!ReadPacketString(pkt.Payload, o, idleAnim) ||
		!ReadPacketString(pkt.Payload, o, runAnim) ||
		!ReadPacketString(pkt.Payload, o, attack1Anim) ||
		!ReadPacketString(pkt.Payload, o, attack2Anim) ||
		!ReadPacketString(pkt.Payload, o, deathAnim) ||
		!ReadPacketString(pkt.Payload, o, mapName))
	{
		OutputDebugStringA("[Network] Monster spawn string payload truncated.\n");
		return false;
	}

	(void)CombineUInt64Parts(spawnIdLow, spawnIdHigh);
	(void)CombineUInt64Parts(typeIdLow, typeIdHigh);
	(void)currentHp;
	(void)monsterCode;
	(void)displayName;
	(void)mapName;

	RemoveServerMonsterEntity(entityId);

	MonsterSpawnData data;
	data.ModelDir = modelDir;
	data.ModelFile = modelFile;
	data.TexturePath = texturePath;
	data.IdleAnim = idleAnim.empty() ? modelFile : idleAnim;
	data.RunAnim = runAnim;
	data.Attack1Anim = attack1Anim;
	data.Attack2Anim = attack2Anim;
	data.DeathAnim = deathAnim;
	data.Position = { x, y, z };
	data.ModelRotationOffset = { modelRotationX, modelRotationY, modelRotationZ };
	data.RotationY = rotationY;
	data.Scale = (std::max)(0.001f, scale);
	data.MaxHP = static_cast<int>((std::max)(1u, maxHp));
	data.AttackDamage = (std::max)(0, attackDamage);
	data.Defense = (std::max)(0, defense);
	data.ExpReward = (std::max)(0, expReward);
	data.RespawnTime = (std::max)(0.0f, respawnSeconds);
	data.ServerAuthoritative = true;

	const int idx = m_MonsterSystem->AddMonster(data);
	if (idx < 0)
	{
		OutputDebugStringA(("[Network] DB monster model yuklenemedi: " +
			modelDir + "/" + modelFile + "\n").c_str());
		return false;
	}

	m_ServerMonsterEntityIndices[entityId] = idx;
	OutputDebugStringA(("[Network] DB monster spawn id=" + std::to_string(entityId) +
		" model=" + modelDir + "/" + modelFile + "\n").c_str());
	return true;
}

void HomecEngine::RemoveServerMonsterEntity(uint32_t entityId)
{
	if (!m_MonsterSystem)
		return;

	auto it = m_ServerMonsterEntityIndices.find(entityId);
	if (it == m_ServerMonsterEntityIndices.end())
		return;

	const int idx = it->second;
	if (idx >= 0 && idx < m_MonsterSystem->GetCount())
	{
		m_MonsterSystem->RemoveMonster(idx);
		if (m_SelectedMonsterIdx == idx)
			m_SelectedMonsterIdx = -1;
		else if (m_SelectedMonsterIdx > idx)
			--m_SelectedMonsterIdx;
		AdjustServerMonsterIndexMap(idx);
	}
	else
	{
		m_ServerMonsterEntityIndices.erase(it);
	}
}

void HomecEngine::AdjustServerMonsterIndexMap(int removedIndex)
{
	for (auto it = m_ServerMonsterEntityIndices.begin(); it != m_ServerMonsterEntityIndices.end(); )
	{
		if (it->second == removedIndex)
			it = m_ServerMonsterEntityIndices.erase(it);
		else
		{
			if (it->second > removedIndex)
				--it->second;
			++it;
		}
	}
}

namespace
{
	void AdjustAdminSpawnIndexMap(std::unordered_map<long long, int>& map, int removedIndex)
	{
		for (auto it = map.begin(); it != map.end(); )
		{
			if (it->second == removedIndex)
				it = map.erase(it);
			else
			{
				if (it->second > removedIndex)
					--it->second;
				++it;
			}
		}
	}
}

bool HomecEngine::SpawnMonsterPreviewFromSettings(
	long long spawnId,
	const std::string& modelDir,
	const std::string& modelFile,
	const std::string& texturePath,
	const std::string& idleAnim,
	const std::string& runAnim,
	const std::string& attack1Anim,
	const std::string& attack2Anim,
	const std::string& deathAnim,
	const XMFLOAT3& position,
	const XMFLOAT3& modelRotationOffset,
	float rotationY,
	float scale,
	int maxHp,
	int attackDamage,
	int defense,
	int expReward,
	float respawnSeconds,
	std::string& outMessage)
{
	if (!m_OfflineMode || !m_Scene || !m_MonsterSystem)
	{
		outMessage = "Monster system is not ready.";
		return false;
	}
	if (modelDir.empty() || modelFile.empty())
	{
		outMessage = "Monster model dir/file is empty.";
		return false;
	}

	if (spawnId > 0)
	{
		auto it = m_AdminDbSpawnMonsterIndices.find(spawnId);
		if (it != m_AdminDbSpawnMonsterIndices.end())
		{
			const int existingIdx = it->second;
			if (existingIdx >= 0 && existingIdx < m_MonsterSystem->GetCount())
			{
				m_MonsterSystem->RemoveMonster(existingIdx);
				if (m_SelectedMonsterIdx == existingIdx)
					m_SelectedMonsterIdx = -1;
				else if (m_SelectedMonsterIdx > existingIdx)
					--m_SelectedMonsterIdx;
				AdjustAdminSpawnIndexMap(m_AdminDbSpawnMonsterIndices, existingIdx);
			}
			else
			{
				m_AdminDbSpawnMonsterIndices.erase(it);
			}
		}
	}

	MonsterSpawnData data;
	data.ModelDir = modelDir;
	data.ModelFile = modelFile;
	data.TexturePath = texturePath;
	data.IdleAnim = idleAnim.empty() ? modelFile : idleAnim;
	data.RunAnim = runAnim;
	data.Attack1Anim = attack1Anim;
	data.Attack2Anim = attack2Anim;
	data.DeathAnim = deathAnim;
	data.Position = position;
	data.ModelRotationOffset = modelRotationOffset;
	data.RotationY = rotationY;
	data.Scale = (std::max)(0.001f, scale);
	data.MaxHP = (std::max)(1, maxHp);
	data.AttackDamage = (std::max)(0, attackDamage);
	data.Defense = (std::max)(0, defense);
	data.ExpReward = (std::max)(0, expReward);
	data.RespawnTime = (std::max)(0.0f, respawnSeconds);

	const int idx = m_MonsterSystem->AddMonster(data);
	if (idx < 0)
	{
		outMessage = "Monster saved, but model could not be loaded from assets/Monsters/" + modelDir + "/" + modelFile;
		return false;
	}

	if (spawnId > 0)
		m_AdminDbSpawnMonsterIndices[spawnId] = idx;
	m_SelectedMonsterIdx = idx;
	outMessage = "Monster spawned in scene.";
	return true;
}

bool HomecEngine::RemoveMonsterPreviewSpawnFromSettings(long long spawnId, std::string& outMessage)
{
	if (!m_MonsterSystem)
	{
		outMessage = "Monster system is not ready.";
		return false;
	}
	if (spawnId <= 0)
	{
		outMessage = "Spawn id is missing.";
		return false;
	}

	auto it = m_AdminDbSpawnMonsterIndices.find(spawnId);
	if (it == m_AdminDbSpawnMonsterIndices.end())
	{
		outMessage = "No scene monster was tracked for this spawn.";
		return true;
	}

	const int idx = it->second;
	if (idx >= 0 && idx < m_MonsterSystem->GetCount())
	{
		m_MonsterSystem->RemoveMonster(idx);
		if (m_SelectedMonsterIdx == idx)
			m_SelectedMonsterIdx = -1;
		else if (m_SelectedMonsterIdx > idx)
			--m_SelectedMonsterIdx;
		AdjustAdminSpawnIndexMap(m_AdminDbSpawnMonsterIndices, idx);
		outMessage = "Scene monster removed.";
		return true;
	}

	m_AdminDbSpawnMonsterIndices.erase(it);
	outMessage = "Tracked scene monster was already gone.";
	return true;
}

void HomecEngine::UpdateMonsterEditor(float deltaTime)
{
	(void)deltaTime;
	m_MonsterEditorOpen = false;
	m_MonsterPlaceMode = false;
	m_MonsterPreviewHitValid = false;
	m_MonsterDeleteConfirm = false;
	return;

	if (!m_OfflineMode || !m_Scene || !m_MonsterSystem) return;

	bool consoleOpen = m_Console && m_Console->IsOpen();

    // --- G tusu: editor ac/kapat ---
	bool mDown = Input::IsHotkeyEnabled('G') && Input::IsKeyDown('G');
	if (mDown && !m_MKeyWasDown && !consoleOpen)
	{
		SetMonsterEditorOpen(!m_MonsterEditorOpen);
	}
	m_MKeyWasDown = mDown;

	// --- DEL tusu: silme onay diyalogu ---
	bool delDown = Input::IsHotkeyEnabled(VK_DELETE) && Input::IsKeyDown(VK_DELETE);
	bool delJust = delDown && !m_DelKeyWasDownM;
	m_DelKeyWasDownM = delDown;

	bool key1Down = Input::IsHotkeyEnabled('1') && Input::IsKeyDown('1');
	bool key2Down = Input::IsHotkeyEnabled('2') && Input::IsKeyDown('2');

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
				const int removedIdx = m_SelectedMonsterIdx;
				m_MonsterSystem->RemoveMonster(removedIdx);
				AdjustAdminSpawnIndexMap(m_AdminDbSpawnMonsterIndices, removedIdx);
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
			Entity* pTerEnt = GetCachedTerrainEntity();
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

			auto handleIntStatRow = [&](int& value, int step, int minValue, int maxValue)
			{
				float statBtnY = cy + 2.0f;
				if (my >= (int)statBtnY && my < (int)(statBtnY + 22))
				{
					if (mx >= 1390 && mx < 1415)
					{
						value -= step;
						if (value < minValue) value = minValue;
					}
					else if (mx >= 1565 && mx < 1590)
					{
						value += step;
						if (value > maxValue) value = maxValue;
					}
				}
				cy += 26.0f;
			};

			handleIntStatRow(m_MonsterMaxHP, 50, 10, 100000);
			handleIntStatRow(m_MonsterAttackDamage, 5, 0, 100000);
			handleIntStatRow(m_MonsterDefense, 5, 0, 100000);
			handleIntStatRow(m_MonsterExpReward, 100, 0, 1000000);

			// --- Respawn: [-] [+] butonlari ---
			float statBtnY = cy + 2.0f;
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
				std::string attack1File;
				std::string attack2File;
				std::string deathFile;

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
					if (slow.find("attack") != std::string::npos)
					{
						const bool preferredAttack1 =
							slow.find("attack1") != std::string::npos ||
							slow.find("attack_1") != std::string::npos ||
							slow.find("attack-1") != std::string::npos;
						const bool preferredAttack2 =
							slow.find("attack2") != std::string::npos ||
							slow.find("attack_2") != std::string::npos ||
							slow.find("attack-2") != std::string::npos;

						if ((preferredAttack1 || attack1File.empty()) && !preferredAttack2)
							attack1File = fname;
						else if (preferredAttack2 || attack2File.empty())
							attack2File = fname;
						continue;
					}
					if (slow.find("death") != std::string::npos ||
						slow.find("die")   != std::string::npos ||
						slow.find("dead")  != std::string::npos)
					{
						if (deathFile.empty()) deathFile = fname;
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
					data.Attack1Anim = attack1File;
					data.Attack2Anim = attack2File;
					data.DeathAnim   = deathFile;
					data.Position    = m_MonsterPreviewHitPos;
					data.Scale       = m_MonsterScale;
					data.MaxHP       = m_MonsterMaxHP;
					data.AttackDamage = m_MonsterAttackDamage;
					data.Defense     = m_MonsterDefense;
					data.ExpReward   = m_MonsterExpReward;
					data.RespawnTime = m_MonsterRespawnTime;

					int idx = m_MonsterSystem->AddMonster(data);
					if (idx >= 0)
					{
						OutputDebugStringA(("[MonsterEditor] Monster yerlestirildi: " + dir + "/" + modelFile +
							" idle=" + idleFile + " run=" + runFile +
							" attack1=" + attack1File + " attack2=" + attack2File +
							" death=" + deathFile +
							" pos=(" + std::to_string(data.Position.x) + "," +
							std::to_string(data.Position.y) + "," +
							std::to_string(data.Position.z) + ")" +
							" HP=" + std::to_string(data.MaxHP) +
							" ATK=" + std::to_string(data.AttackDamage) +
							" DEF=" + std::to_string(data.Defense) +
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
	return;

	if (!m_Renderer || !m_MonsterEditorOpen) return;

	float panelX = 1380.0f;
	float panelW = 220.0f;
	float panelH = (float)m_ViewportH;

	// Panel arka plan
	m_Renderer->DrawFilledRectUI(panelX, 0.0f, panelW, panelH, 0.05f, 0.02f, 0.02f, 0.85f);
	m_Renderer->DrawRectUI(panelX, 0.0f, panelW, panelH, 0.8f, 0.2f, 0.2f, 0.8f);

   // Baslik
	m_UI->DrawTextElement(L"Monster Editor [G]", panelX + 10.0f, 10.0f, 16.0f, 1.0f, 0.4f, 0.4f);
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

	float btnW = 24.0f;
	float btnH = 20.0f;
	auto drawIntStatRow = [&](const std::wstring& label, int value, float r, float g, float b)
	{
		m_Renderer->DrawFilledRectUI(panelX + 10.0f, cy + 2.0f, btnW, btnH, 0.35f, 0.1f, 0.1f, 0.8f);
		m_UI->DrawTextElement(L"-", panelX + 17.0f, cy + 3.0f, 13.0f, 1.0f, 1.0f, 1.0f);
		m_Renderer->DrawFilledRectUI(panelX + panelW - 35.0f, cy + 2.0f, btnW, btnH, 0.1f, 0.35f, 0.1f, 0.8f);
		m_UI->DrawTextElement(L"+", panelX + panelW - 28.0f, cy + 3.0f, 13.0f, 1.0f, 1.0f, 1.0f);
		m_UI->DrawTextElement(label + L": " + std::to_wstring(value), panelX + 42.0f, cy + 3.0f, 12.0f, r, g, b);
		cy += 26.0f;
	};

	drawIntStatRow(L"HP", m_MonsterMaxHP, 1.0f, 0.6f, 0.6f);
	drawIntStatRow(L"ATK", m_MonsterAttackDamage, 1.0f, 0.75f, 0.45f);
	drawIntStatRow(L"DEF", m_MonsterDefense, 0.55f, 0.8f, 1.0f);
	drawIntStatRow(L"EXP", m_MonsterExpReward, 0.6f, 1.0f, 0.6f);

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
			L" ATK:" + std::to_wstring(sd.AttackDamage) +
			L" DEF:" + std::to_wstring(sd.Defense);
		m_UI->DrawTextElement(selInfo, panelX + 10.0f, cy, 10.0f, 0.8f, 0.8f, 0.5f);
		cy += 14.0f;
		std::wstring selReward =
			L"EXP:" + std::to_wstring(sd.ExpReward) +
			L" R:" + std::to_wstring((int)sd.RespawnTime) + L"s";
		m_UI->DrawTextElement(selReward, panelX + 10.0f, cy, 10.0f, 0.8f, 0.8f, 0.5f);
		cy += 14.0f;
		std::wstring attack1(sd.Attack1Anim.begin(), sd.Attack1Anim.end());
		std::wstring attack2(sd.Attack2Anim.begin(), sd.Attack2Anim.end());
		if (!attack1.empty() || !attack2.empty())
		{
			std::wstring animInfo = L"A1:" + (attack1.empty() ? L"-" : attack1) +
				L" A2:" + (attack2.empty() ? L"-" : attack2);
			m_UI->DrawTextElement(animInfo, panelX + 10.0f, cy, 9.0f, 0.55f, 0.75f, 1.0f);
			cy += 13.0f;
		}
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

void HomecEngine::UpdateCitizenEditor(float deltaTime)
{
	if (!m_OfflineMode || !m_Scene || !m_CitizenSystem)
		return;

	bool lDown = Input::IsKeyDown(VK_LBUTTON);
	bool lJust = lDown && !m_CitizenLClickWasDown;
	bool lReleased = !lDown && m_CitizenLClickWasDown;
	bool rDown = Input::IsKeyDown(VK_RBUTTON);
	bool escDown = Input::IsKeyDown(VK_ESCAPE);
	bool moveKeyDown = Input::IsHotkeyEnabled('M') && Input::IsKeyDown('M');
	bool moveKeyJust = moveKeyDown && !m_CitizenMoveKeyWasDown;
	m_CitizenMoveKeyWasDown = moveKeyDown;
	const bool settingsOpen = m_AdminSettingsInputBlocked;
	const bool mouseOverSettingsPanel =
		settingsOpen && m_AdminSettingsPanelWidth > 0.0f &&
		Input::MouseScreenX < static_cast<int>(m_AdminSettingsPanelWidth);
	const bool locationToolActive = settingsOpen && m_CitizenAddWaypointMode;
	const bool pathToolActive = settingsOpen && m_CitizenRoamPathMode;
	const bool eraseToolActive = settingsOpen && m_CitizenRoamEraseMode;
	const bool animalLocationToolActive = settingsOpen && m_AnimalLocationPlaceMode;
	const bool areaToolActive = locationToolActive || pathToolActive || eraseToolActive || animalLocationToolActive;
	const bool citizenSceneClickAllowed =
		!m_GrassPlaceMode &&
		!m_DecalPlaceMode &&
		!m_MonsterPlaceMode &&
		!m_SlotEditorOpen &&
		!m_HorseMountEditorOpen;

	auto finishRoamPaintStroke = [&]()
	{
		if (m_CitizenRoamPaintDirty)
			SaveCitizens();
		m_CitizenRoamPaintDirty = false;
		m_CitizenRoamPaintHasLast = false;
	};

	const bool consoleOpen = m_Console && m_Console->IsOpen();
	if (m_CitizenEditorInputBlocked || consoleOpen)
	{
		finishRoamPaintStroke();
		m_CitizenPreviewHitValid = false;
		m_CitizenLClickWasDown = lDown;
		return;
	}

	if (!settingsOpen && m_CitizenRoamPaintDirty)
		finishRoamPaintStroke();

	const float panelW = 0.0f;
	const float panelX = static_cast<float>(m_ViewportW) + 1.0f;

	auto inRect = [](int mx, int my, float x, float y, float w, float h) -> bool
	{
		return mx >= static_cast<int>(x) && mx < static_cast<int>(x + w) &&
			   my >= static_cast<int>(y) && my < static_cast<int>(y + h);
	};

	auto pickTerrainAtMouse = [&](XMFLOAT3& outPos) -> bool
	{
		if (m_ViewportW <= 0 || !m_Scene || !m_Scene->GetMainCamera())
			return false;
		const int mx = Input::MouseScreenX;
		const int my = Input::MouseScreenY;
		if (mouseOverSettingsPanel)
			return false;
		if (mx >= static_cast<int>(panelX))
			return false;

		auto* cam = m_Scene->GetMainCamera();
		XMMATRIX invVP = XMMatrixInverse(nullptr, cam->GetView() * cam->GetProjection());
		float ndcX = (2.0f * mx / static_cast<float>(m_ViewportW)) - 1.0f;
		float ndcY = -(2.0f * my / static_cast<float>(m_ViewportH)) + 1.0f;
		XMVECTOR rayNear = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invVP);
		XMVECTOR rayFar = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invVP);
		XMVECTOR rayDir = XMVector3Normalize(rayFar - rayNear);
		XMFLOAT3 ro, rd;
		XMStoreFloat3(&ro, rayNear);
		XMStoreFloat3(&rd, rayDir);

		Entity* terrainEntity = GetCachedTerrainEntity();
		auto* terrainRC = terrainEntity ? terrainEntity->GetComponent<RenderComponent>() : nullptr;
		auto* terrain = terrainRC ? terrainRC->GetTerrain() : nullptr;
		if (!terrain)
			return false;

		return RaycastTerrainSurface(terrainEntity, terrain, ro, rd, outPos, 512);
	};

	m_CitizenPreviewHitValid = false;
	if ((m_CitizenPlaceMode || areaToolActive || m_CitizenMoveMode != 0) && !consoleOpen)
		m_CitizenPreviewHitValid = pickTerrainAtMouse(m_CitizenPreviewHitPos);

	auto clearVegetationSelection = [&]()
	{
		m_SelectedVegIndex = -1;
		m_SelectedVegIndices.clear();
		m_SelectedVegTransformDirty = false;
	};

	auto selectCitizenOnly = [&](int index)
	{
		m_SelectedCitizenIdx = index;
		m_SelectedCitizenLocationIdx = -1;
		m_SelectedAnimalLocationIdx = -1;
		m_SelectedCitizenPathIdx = -1;
		m_CitizenPathStartLocation = -1;
		clearVegetationSelection();
	};

	auto selectLocationOnly = [&](int index)
	{
		m_SelectedCitizenIdx = -1;
		m_SelectedCitizenLocationIdx = index;
		m_SelectedAnimalLocationIdx = -1;
		m_SelectedCitizenPathIdx = -1;
		m_CitizenPathStartLocation = index;
		m_CitizenPlaceMode = false;
		m_CitizenPlaceAnimal = false;
		m_CitizenAddWaypointMode = false;
		m_CitizenRoamPathMode = false;
		m_CitizenRoamEraseMode = false;
		m_AnimalLocationPlaceMode = false;
		clearVegetationSelection();
	};

	auto selectPathOnly = [&](int index)
	{
		m_SelectedCitizenIdx = -1;
		m_SelectedCitizenLocationIdx = -1;
		m_SelectedAnimalLocationIdx = -1;
		m_SelectedCitizenPathIdx = index;
		m_CitizenPathStartLocation = -1;
		m_CitizenPlaceMode = false;
		m_CitizenPlaceAnimal = false;
		m_CitizenAddWaypointMode = false;
		m_CitizenRoamPathMode = false;
		m_CitizenRoamEraseMode = false;
		m_AnimalLocationPlaceMode = false;
		clearVegetationSelection();
	};

	auto selectAnimalLocationOnly = [&](int index)
	{
		m_SelectedCitizenIdx = -1;
		m_SelectedCitizenLocationIdx = -1;
		m_SelectedAnimalLocationIdx = index;
		m_SelectedCitizenPathIdx = -1;
		m_CitizenPathStartLocation = -1;
		m_CitizenPlaceMode = false;
		m_CitizenPlaceAnimal = false;
		m_CitizenAddWaypointMode = false;
		m_CitizenRoamPathMode = false;
		m_CitizenRoamEraseMode = false;
		clearVegetationSelection();
	};

	auto applyCitizenMove = [&](const XMFLOAT3& pos)
	{
		if (!m_CitizenSystem)
			return;

		if (m_CitizenMoveMode == 1)
		{
			m_CitizenSystem->SetCitizenPosition(m_CitizenMoveIndex, pos);
		}
		else if (m_CitizenMoveMode == 2)
		{
			m_CitizenSystem->MoveRoamLocation(m_CitizenMoveIndex, pos);
		}
		else if (m_CitizenMoveMode == 3)
		{
			m_CitizenSystem->MoveRoamPath(m_CitizenMoveIndex, pos);
		}
		else if (m_CitizenMoveMode == 4)
		{
			m_CitizenSystem->MoveAnimalRoamLocation(m_CitizenMoveIndex, pos);
		}
	};

	auto cancelCitizenMove = [&]()
	{
		if (!m_CitizenSystem)
			return;

		if (m_CitizenMoveMode == 1)
		{
			m_CitizenSystem->SetCitizenPosition(m_CitizenMoveIndex, m_CitizenMoveOriginalPos);
		}
		else if (m_CitizenMoveMode == 2)
		{
			m_CitizenSystem->MoveRoamLocation(m_CitizenMoveIndex, m_CitizenMoveOriginalPos);
		}
		else if (m_CitizenMoveMode == 3)
		{
			const auto& paths = m_CitizenSystem->GetRoamPaths();
			if (m_CitizenMoveIndex >= 0 && m_CitizenMoveIndex < static_cast<int>(paths.size()))
			{
				const auto& path = paths[m_CitizenMoveIndex];
				m_CitizenSystem->MoveRoamLocation(path.From, m_CitizenMoveOriginalPathA);
				m_CitizenSystem->MoveRoamLocation(path.To, m_CitizenMoveOriginalPathB);
			}
		}
		else if (m_CitizenMoveMode == 4)
		{
			m_CitizenSystem->MoveAnimalRoamLocation(m_CitizenMoveIndex, m_CitizenMoveOriginalPos);
		}
	};

	if (moveKeyJust && !consoleOpen && m_CitizenMoveMode == 0)
	{
		if (m_SelectedCitizenIdx >= 0 && m_SelectedCitizenIdx < m_CitizenSystem->GetCount())
		{
			m_CitizenMoveMode = 1;
			m_CitizenMoveIndex = m_SelectedCitizenIdx;
			m_CitizenMoveOriginalPos = m_CitizenSystem->GetPosition(m_SelectedCitizenIdx);
		}
		else if (m_SelectedCitizenLocationIdx >= 0 &&
			m_SelectedCitizenLocationIdx < static_cast<int>(m_CitizenSystem->GetRoamAreas().size()))
		{
			m_CitizenMoveMode = 2;
			m_CitizenMoveIndex = m_SelectedCitizenLocationIdx;
			m_CitizenMoveOriginalPos = m_CitizenSystem->GetRoamAreas()[m_SelectedCitizenLocationIdx].Center;
		}
		else if (m_SelectedCitizenPathIdx >= 0 &&
			m_SelectedCitizenPathIdx < static_cast<int>(m_CitizenSystem->GetRoamPaths().size()))
		{
			const auto& path = m_CitizenSystem->GetRoamPaths()[m_SelectedCitizenPathIdx];
			const auto& areas = m_CitizenSystem->GetRoamAreas();
			if (path.From >= 0 && path.To >= 0 &&
				path.From < static_cast<int>(areas.size()) &&
				path.To < static_cast<int>(areas.size()))
			{
				m_CitizenMoveMode = 3;
				m_CitizenMoveIndex = m_SelectedCitizenPathIdx;
				m_CitizenMoveOriginalPathA = areas[path.From].Center;
				m_CitizenMoveOriginalPathB = areas[path.To].Center;
			}
		}
		else if (m_SelectedAnimalLocationIdx >= 0 &&
			m_SelectedAnimalLocationIdx < static_cast<int>(m_CitizenSystem->GetAnimalRoamAreas().size()))
		{
			m_CitizenMoveMode = 4;
			m_CitizenMoveIndex = m_SelectedAnimalLocationIdx;
			m_CitizenMoveOriginalPos = m_CitizenSystem->GetAnimalRoamAreas()[m_SelectedAnimalLocationIdx].Center;
		}

		if (m_CitizenMoveMode != 0)
		{
			m_CitizenPlaceMode = false;
			m_CitizenAddWaypointMode = false;
			m_CitizenRoamPathMode = false;
			m_CitizenRoamEraseMode = false;
			m_AnimalLocationPlaceMode = false;
			m_CitizenPathStartLocation = -1;
		}
	}

	if (m_CitizenMoveMode != 0)
	{
		if (escDown || rDown || consoleOpen)
		{
			cancelCitizenMove();
			m_CitizenMoveMode = 0;
			m_CitizenMoveIndex = -1;
			m_CitizenLClickWasDown = lDown;
			return;
		}

		if (m_CitizenPreviewHitValid)
			applyCitizenMove(m_CitizenPreviewHitPos);

		if (lJust)
		{
			if (m_CitizenMoveMode == 1)
				SaveCitizenOrAnimalByIndex(m_CitizenMoveIndex);
			else if (m_CitizenMoveMode == 4)
				SaveAnimals();
			else
				SaveCitizens();
			m_CitizenMoveMode = 0;
			m_CitizenMoveIndex = -1;
			m_CitizenLClickWasDown = lDown;
			return;
		}
	}

	bool citizenRotateDown = false;
	if (citizenSceneClickAllowed &&
		m_CitizenMoveMode == 0 &&
		!m_CitizenPlaceMode &&
		!areaToolActive &&
		m_SelectedCitizenIdx >= 0 &&
		m_SelectedCitizenIdx < m_CitizenSystem->GetCount() &&
		!consoleOpen)
	{
		if (auto* data = m_CitizenSystem->GetMutableData(m_SelectedCitizenIdx))
		{
			const bool stationary = !data->CanMove || !m_CitizenSystem->IsSimulationEnabled();
			if (stationary)
			{
				bool changed = false;
				if (Input::IsHotkeyEnabled('Q') && Input::IsKeyDown('Q'))
				{
					data->RotationDegrees -= deltaTime * 120.0f;
					changed = true;
					citizenRotateDown = true;
				}
				if (Input::IsHotkeyEnabled('E') && Input::IsKeyDown('E'))
				{
					data->RotationDegrees += deltaTime * 120.0f;
					changed = true;
					citizenRotateDown = true;
				}
				if (data->RotationDegrees < 0.0f) data->RotationDegrees += 360.0f;
				if (data->RotationDegrees >= 360.0f) data->RotationDegrees -= 360.0f;
				if (changed)
				{
					m_CitizenSystem->ApplyDataToEntity(m_SelectedCitizenIdx);
					m_CitizenTransformDirty = true;
				}
			}
		}
	}

	if (m_CitizenTransformDirty && !consoleOpen && !citizenRotateDown)
	{
		SaveCitizenOrAnimalByIndex(m_SelectedCitizenIdx);
		m_CitizenTransformDirty = false;
	}

	if (lReleased)
	{
		finishRoamPaintStroke();
	}

	if (mouseOverSettingsPanel)
	{
		m_CitizenLClickWasDown = lDown;
		return;
	}

	if (Input::ScrollDelta != 0 && Input::MouseScreenX >= static_cast<int>(panelX))
	{
		m_CitizenPanelScrollY -= (Input::ScrollDelta / 120.0f) * 28.0f;
		if (m_CitizenPanelScrollY < 0.0f)
			m_CitizenPanelScrollY = 0.0f;
		Input::ScrollDelta = 0;
	}

	const bool key1Down = Input::IsHotkeyEnabled('1') && Input::IsKeyDown('1');
	const bool key2Down = Input::IsHotkeyEnabled('2') && Input::IsKeyDown('2');
	if (m_CitizenDeleteConfirm && !consoleOpen)
	{
		if (key2Down)
		{
			m_CitizenDeleteConfirm = false;
		}
		else if (key1Down)
		{
			const bool wasAnimal = m_CitizenSystem->IsAnimal(m_SelectedCitizenIdx);
			m_CitizenSystem->RemoveCitizen(m_SelectedCitizenIdx);
			m_SelectedCitizenIdx = -1;
			m_CitizenDeleteConfirm = false;
			m_CitizenMoveMode = 0;
			m_CitizenMoveIndex = -1;
			if (wasAnimal)
				SaveAnimals();
			else
				SaveCitizens();
		}
		m_CitizenLClickWasDown = lDown;
		return;
	}

	if (lJust && !consoleOpen && citizenSceneClickAllowed)
	{
		const int mx = Input::MouseScreenX;
		const int my = Input::MouseScreenY;

		if (mx >= static_cast<int>(panelX))
		{
			bool handled = false;

			if (inRect(mx, my, panelX + 10.0f, 52.0f, 82.0f, 24.0f))
			{
				m_CitizenSystem->SetSimulationEnabled(!m_CitizenSystem->IsSimulationEnabled());
				SaveCitizens();
				handled = true;
			}
			else if (inRect(mx, my, panelX + 98.0f, 52.0f, 76.0f, 24.0f))
			{
				SaveCitizens();
				handled = true;
			}
			else if (inRect(mx, my, panelX + 182.0f, 52.0f, 86.0f, 24.0f))
			{
				ReloadCitizenAssets();
				handled = true;
			}
			else if (inRect(mx, my, panelX + 10.0f, 80.0f, 122.0f, 22.0f))
			{
				m_CitizenAddWaypointMode = !m_CitizenAddWaypointMode;
				if (m_CitizenAddWaypointMode)
				{
					m_CitizenRoamEraseMode = false;
					m_CitizenRoamPathMode = false;
					m_AnimalLocationPlaceMode = false;
					m_CitizenPathStartLocation = -1;
				}
				m_CitizenPlaceMode = false;
				m_CitizenPlaceAnimal = false;
				handled = true;
			}
			else if (inRect(mx, my, panelX + 140.0f, 80.0f, 128.0f, 22.0f))
			{
				m_CitizenSystem->RemoveLastRoamPoint();
				SaveCitizens();
				handled = true;
			}
			else if (inRect(mx, my, panelX + 10.0f, 106.0f, 258.0f, 22.0f))
			{
				ReloadCitizens();
				handled = true;
			}

			float selectedY = 154.0f;
			if (!handled && m_SelectedCitizenIdx >= 0 && m_SelectedCitizenIdx < m_CitizenSystem->GetCount())
			{
				auto* data = m_CitizenSystem->GetMutableData(m_SelectedCitizenIdx);
				if (data)
				{
					if (inRect(mx, my, panelX + 10.0f, selectedY + 40.0f, 76.0f, 22.0f))
					{
						m_CitizenDeleteConfirm = true;
						handled = true;
					}
					else if (inRect(mx, my, panelX + 94.0f, selectedY + 40.0f, 80.0f, 22.0f))
					{
						data->CanMove = !data->CanMove;
						SaveCitizenOrAnimalByIndex(m_SelectedCitizenIdx);
						handled = true;
					}
					else if (inRect(mx, my, panelX + 184.0f, selectedY + 40.0f, 84.0f, 22.0f))
					{
						data->AllowSocial = !data->AllowSocial;
						SaveCitizenOrAnimalByIndex(m_SelectedCitizenIdx);
						handled = true;
					}
					else if (inRect(mx, my, panelX + 10.0f, selectedY + 70.0f, 24.0f, 20.0f))
					{
						data->WalkSpeed = (std::max)(0.2f, data->WalkSpeed - 0.1f);
						SaveCitizenOrAnimalByIndex(m_SelectedCitizenIdx);
						handled = true;
					}
					else if (inRect(mx, my, panelX + 112.0f, selectedY + 70.0f, 24.0f, 20.0f))
					{
						data->WalkSpeed = (std::min)(4.0f, data->WalkSpeed + 0.1f);
						SaveCitizenOrAnimalByIndex(m_SelectedCitizenIdx);
						handled = true;
					}
					else if (inRect(mx, my, panelX + 142.0f, selectedY + 70.0f, 24.0f, 20.0f))
					{
						data->Scale = (std::max)(0.001f, data->Scale - 0.001f);
						m_CitizenSystem->ApplyDataToEntity(m_SelectedCitizenIdx);
						SaveCitizenOrAnimalByIndex(m_SelectedCitizenIdx);
						handled = true;
					}
					else if (inRect(mx, my, panelX + 244.0f, selectedY + 70.0f, 24.0f, 20.0f))
					{
						data->Scale = (std::min)(1.0f, data->Scale + 0.001f);
						m_CitizenSystem->ApplyDataToEntity(m_SelectedCitizenIdx);
						SaveCitizenOrAnimalByIndex(m_SelectedCitizenIdx);
						handled = true;
					}
				}
			}

			const float modelListY = (m_SelectedCitizenIdx >= 0) ? 280.0f : 166.0f;
			float rowY = modelListY - m_CitizenPanelScrollY;
			const auto& models = m_CitizenSystem->GetModelCatalog();
			for (int i = 0; !handled && i < static_cast<int>(models.size()); ++i)
			{
				if (rowY >= 104.0f && rowY <= static_cast<float>(m_ViewportH) - 26.0f &&
					inRect(mx, my, panelX + 10.0f, rowY, panelW - 20.0f, 24.0f))
				{
					m_SelectedCitizenModelIdx = i;
					m_CitizenPlaceCanMove = true;
					m_CitizenPlaceAnimal = false;
					m_CitizenPlaceMode = true;
					m_CitizenAddWaypointMode = false;
					m_CitizenRoamPathMode = false;
					m_CitizenRoamEraseMode = false;
					m_AnimalLocationPlaceMode = false;
					m_CitizenPathStartLocation = -1;
					handled = true;
				}
				rowY += 27.0f;
			}

			m_CitizenLClickWasDown = lDown;
			return;
		}

		if (m_CitizenPlaceMode && m_CitizenPreviewHitValid)
		{
			if (m_CitizenPlaceAnimal)
			{
				const auto& models = m_CitizenSystem->GetAnimalModelCatalog();
				if (!models.empty())
				{
					int modelIdx = std::clamp(m_SelectedAnimalModelIdx, 0, static_cast<int>(models.size()) - 1);
					CitizenData data = m_CitizenSystem->MakeDefaultAnimal(models[modelIdx].RelativePath, m_CitizenPreviewHitPos);
					const int idx = m_CitizenSystem->AddCitizen(data);
					if (idx >= 0)
					{
						selectCitizenOnly(idx);
						m_CitizenPlaceMode = false;
						m_CitizenPlaceAnimal = false;
						SaveAnimals();
					}
				}
			}
			else
			{
				const auto& models = m_CitizenSystem->GetModelCatalog();
				if (!models.empty())
				{
					int modelIdx = std::clamp(m_SelectedCitizenModelIdx, 0, static_cast<int>(models.size()) - 1);
					CitizenData data = m_CitizenSystem->MakeDefaultCitizen(models[modelIdx].RelativePath, m_CitizenPreviewHitPos);
					data.CanMove = m_CitizenPlaceCanMove;
					if (!m_CitizenPlaceCanMove)
						data.AllowSocial = false;
					const int idx = m_CitizenSystem->AddCitizen(data);
					if (idx >= 0)
					{
						selectCitizenOnly(idx);
						m_CitizenPlaceMode = false;
						SaveCitizens();
					}
				}
			}
		}
		else if (m_CitizenAddWaypointMode && m_CitizenPreviewHitValid)
		{
			const int locationIndex = m_CitizenSystem->AddRoamLocation(m_CitizenPreviewHitPos, m_CitizenRoamBrushRadius);
			selectLocationOnly(locationIndex);
			m_CitizenPathStartLocation = -1;
			SaveCitizens();
		}
		else if (m_AnimalLocationPlaceMode && m_CitizenPreviewHitValid)
		{
			const int locationIndex = m_CitizenSystem->AddAnimalRoamLocation(m_CitizenPreviewHitPos, m_AnimalLocationRadius);
			selectAnimalLocationOnly(locationIndex);
			SaveAnimals();
		}
		else if (m_CitizenRoamPathMode && m_CitizenPreviewHitValid)
		{
			bool changed = false;
			int locationIndex = m_CitizenSystem->FindRoamLocationAt(m_CitizenPreviewHitPos);
			if (locationIndex < 0)
			{
				locationIndex = m_CitizenSystem->AddRoamLocation(m_CitizenPreviewHitPos, m_CitizenRoamBrushRadius);
				changed = locationIndex >= 0;
			}

			if (m_CitizenPathStartLocation < 0)
			{
				m_CitizenPathStartLocation = locationIndex;
			}
			else
			{
				if (m_CitizenSystem->AddRoamPath(m_CitizenPathStartLocation, locationIndex))
					changed = true;
				m_CitizenPathStartLocation = locationIndex;
			}
			if (changed)
				SaveCitizens();
		}
		else if (m_CitizenRoamEraseMode && m_CitizenPreviewHitValid)
		{
			if (m_CitizenSystem->RemoveRoamAreasInBrush(m_CitizenPreviewHitPos, m_CitizenRoamBrushRadius) > 0)
			{
				m_CitizenPathStartLocation = -1;
				SaveCitizens();
			}
		}
		else if (m_Scene->GetMainCamera())
		{
			auto* cam = m_Scene->GetMainCamera();
			XMMATRIX vp = cam->GetView() * cam->GetProjection();
			auto projectForPick = [&](const XMFLOAT3& pos, float yOffset, float& sx, float& sy) -> bool
			{
				XMVECTOR clip = XMVector4Transform(XMVectorSet(pos.x, pos.y + yOffset, pos.z, 1.0f), vp);
				float cw = XMVectorGetW(clip);
				if (cw <= 0.01f)
					return false;
				sx = (XMVectorGetX(clip) / cw + 1.0f) * 0.5f * static_cast<float>(m_ViewportW);
				sy = (1.0f - XMVectorGetY(clip) / cw) * 0.5f * static_cast<float>(m_ViewportH);
				return true;
			};
			auto distanceToSegment = [](float px, float py, float ax, float ay, float bx, float by) -> float
			{
				const float abx = bx - ax;
				const float aby = by - ay;
				const float lenSq = abx * abx + aby * aby;
				float t = 0.0f;
				if (lenSq > 0.0001f)
					t = std::clamp(((px - ax) * abx + (py - ay) * aby) / lenSq, 0.0f, 1.0f);
				const float cx = ax + abx * t;
				const float cy = ay + aby * t;
				const float dx = px - cx;
				const float dy = py - cy;
				return std::sqrt(dx * dx + dy * dy);
			};

			float bestCitizen = 32.0f;
			int bestCitizenIdx = -1;
			for (int i = 0; i < m_CitizenSystem->GetCount(); ++i)
			{
				XMFLOAT3 pos = m_CitizenSystem->GetPosition(i);
				float sx = 0.0f;
				float sy = 0.0f;
				if (!projectForPick(pos, 1.0f, sx, sy))
					continue;
				float dx = sx - static_cast<float>(mx);
				float dy = sy - static_cast<float>(my);
				float d = sqrtf(dx * dx + dy * dy);
				if (d < bestCitizen)
				{
					bestCitizen = d;
					bestCitizenIdx = i;
				}
			}

			int bestLocationIdx = -1;
			float bestLocation = 24.0f;
			const auto& areas = m_CitizenSystem->GetRoamAreas();
			for (int i = 0; i < static_cast<int>(areas.size()); ++i)
			{
				float sx = 0.0f;
				float sy = 0.0f;
				if (!projectForPick(areas[i].Center, 0.1f, sx, sy))
					continue;
				const float dx = sx - static_cast<float>(mx);
				const float dy = sy - static_cast<float>(my);
				const float d = std::sqrt(dx * dx + dy * dy);
				if (d < bestLocation)
				{
					bestLocation = d;
					bestLocationIdx = i;
				}
			}

			int bestAnimalLocationIdx = -1;
			float bestAnimalLocation = 24.0f;
			const auto& animalAreas = m_CitizenSystem->GetAnimalRoamAreas();
			for (int i = 0; i < static_cast<int>(animalAreas.size()); ++i)
			{
				float sx = 0.0f;
				float sy = 0.0f;
				if (!projectForPick(animalAreas[i].Center, 0.1f, sx, sy))
					continue;
				const float dx = sx - static_cast<float>(mx);
				const float dy = sy - static_cast<float>(my);
				const float d = std::sqrt(dx * dx + dy * dy);
				if (d < bestAnimalLocation)
				{
					bestAnimalLocation = d;
					bestAnimalLocationIdx = i;
				}
			}

			XMFLOAT3 terrainPick{};
			if (pickTerrainAtMouse(terrainPick))
			{
				const int terrainLocation = m_CitizenSystem->FindRoamLocationAt(terrainPick);
				if (terrainLocation >= 0)
					bestLocationIdx = terrainLocation;

				const int terrainAnimalLocation = m_CitizenSystem->FindAnimalRoamLocationAt(terrainPick);
				if (terrainAnimalLocation >= 0)
					bestAnimalLocationIdx = terrainAnimalLocation;
			}

			int bestPathIdx = -1;
			float bestPath = 11.0f;
			const auto& paths = m_CitizenSystem->GetRoamPaths();
			for (int i = 0; i < static_cast<int>(paths.size()); ++i)
			{
				const auto& path = paths[i];
				if (path.From < 0 || path.To < 0 ||
					path.From >= static_cast<int>(areas.size()) ||
					path.To >= static_cast<int>(areas.size()))
				{
					continue;
				}

				float ax = 0.0f, ay = 0.0f;
				float bx = 0.0f, by = 0.0f;
				if (!projectForPick(areas[path.From].Center, 0.1f, ax, ay) ||
					!projectForPick(areas[path.To].Center, 0.1f, bx, by))
				{
					continue;
				}

				const float d = distanceToSegment(
					static_cast<float>(mx), static_cast<float>(my), ax, ay, bx, by);
				if (d < bestPath)
				{
					bestPath = d;
					bestPathIdx = i;
				}
			}

			if (bestCitizenIdx >= 0)
				selectCitizenOnly(bestCitizenIdx);
			else if (bestAnimalLocationIdx >= 0)
				selectAnimalLocationOnly(bestAnimalLocationIdx);
			else if (bestLocationIdx >= 0)
				selectLocationOnly(bestLocationIdx);
			else if (bestPathIdx >= 0)
				selectPathOnly(bestPathIdx);
			else
			{
				m_SelectedCitizenIdx = -1;
				m_SelectedCitizenLocationIdx = -1;
				m_SelectedAnimalLocationIdx = -1;
				m_SelectedCitizenPathIdx = -1;
				m_CitizenPathStartLocation = -1;
			}
			m_CitizenPlaceMode = false;
			m_CitizenPlaceAnimal = false;
			m_CitizenAddWaypointMode = false;
			m_CitizenRoamPathMode = false;
			m_CitizenRoamEraseMode = false;
			m_AnimalLocationPlaceMode = false;
			m_CitizenPathStartLocation = -1;
		}
	}

	m_CitizenLClickWasDown = lDown;
}

void HomecEngine::DrawCitizenEditorUI()
{
	const bool citizenRoamToolActive = m_AdminSettingsInputBlocked &&
		(m_CitizenAddWaypointMode || m_CitizenRoamPathMode || m_CitizenRoamEraseMode);
	const bool animalLocationToolActive = m_AdminSettingsInputBlocked && m_AnimalLocationPlaceMode;
	const bool drawCitizenEditor =
		m_CitizenEditorOpen ||
		citizenRoamToolActive ||
		animalLocationToolActive ||
		m_SelectedCitizenIdx >= 0 ||
		m_SelectedCitizenLocationIdx >= 0 ||
		m_SelectedAnimalLocationIdx >= 0 ||
		m_SelectedCitizenPathIdx >= 0 ||
		m_CitizenPlaceMode ||
		m_CitizenMoveMode != 0;
	if (!m_Renderer || !m_UI || !drawCitizenEditor || !m_CitizenSystem)
		return;
	const bool drawAllCitizenMarkers = m_CitizenEditorOpen || citizenRoamToolActive || animalLocationToolActive;

	auto* cam = m_Scene ? m_Scene->GetMainCamera() : nullptr;
	XMMATRIX vp = cam ? (cam->GetView() * cam->GetProjection()) : XMMatrixIdentity();

	auto project = [&](const XMFLOAT3& p, float& sx, float& sy) -> bool
	{
		if (!cam)
			return false;
		XMVECTOR clip = XMVector4Transform(XMVectorSet(p.x, p.y + 0.08f, p.z, 1.0f), vp);
		float cw = XMVectorGetW(clip);
		if (cw <= 0.01f)
			return false;
		sx = (XMVectorGetX(clip) / cw + 1.0f) * 0.5f * static_cast<float>(m_ViewportW);
		sy = (1.0f - XMVectorGetY(clip) / cw) * 0.5f * static_cast<float>(m_ViewportH);
		return true;
	};

	auto drawWorldCircle = [&](const XMFLOAT3& center, float radius, float r, float g, float b, float a, float thickness)
	{
		const int segments = 40;
		float prevX = 0.0f;
		float prevY = 0.0f;
		bool hasPrev = false;
		for (int i = 0; i <= segments; ++i)
		{
			const float angle = (XM_PI * 2.0f) * (static_cast<float>(i) / static_cast<float>(segments));
			XMFLOAT3 p = {
				center.x + static_cast<float>(std::cos(angle)) * radius,
				center.y,
				center.z + static_cast<float>(std::sin(angle)) * radius
			};

			float sx = 0.0f;
			float sy = 0.0f;
			const bool visible = project(p, sx, sy);
			if (visible && hasPrev)
				m_Renderer->DrawLineUI(prevX, prevY, sx, sy, r, g, b, a, thickness);

			hasPrev = visible;
			prevX = sx;
			prevY = sy;
		}
	};

	const auto& roamAreas = m_CitizenSystem->GetRoamAreas();
	const auto& roamPaths = m_CitizenSystem->GetRoamPaths();
	const auto& animalRoamAreas = m_CitizenSystem->GetAnimalRoamAreas();
	const bool showRoamPaintTool = citizenRoamToolActive;
	const bool showAnimalLocationTool = animalLocationToolActive;
	const bool drawAnimalLocationMarkers = m_AdminSettingsInputBlocked &&
		(m_CitizenEditorOpen || animalLocationToolActive || m_SelectedAnimalLocationIdx >= 0);

	if (drawAllCitizenMarkers && !roamAreas.empty())
	{
		for (int pi = 0; pi < static_cast<int>(roamPaths.size()); ++pi)
		{
			const auto& path = roamPaths[pi];
			if (path.From < 0 || path.To < 0 ||
				path.From >= static_cast<int>(roamAreas.size()) ||
				path.To >= static_cast<int>(roamAreas.size()))
			{
				continue;
			}

			float ax = 0.0f, ay = 0.0f;
			float bx = 0.0f, by = 0.0f;
			if (project(roamAreas[path.From].Center, ax, ay) && project(roamAreas[path.To].Center, bx, by))
			{
				const bool selectedPath = pi == m_SelectedCitizenPathIdx;
				m_Renderer->DrawLineUI(ax, ay, bx, by,
					selectedPath ? 1.0f : 0.18f,
					selectedPath ? 0.52f : 0.82f,
					selectedPath ? 0.18f : 1.0f,
					selectedPath ? 0.96f : 0.78f,
					selectedPath ? 4.4f : 3.2f);
			}
		}

		for (int ai = 0; ai < static_cast<int>(roamAreas.size()); ++ai)
		{
			const auto& area = roamAreas[ai];
			const bool pathStart = ai == m_CitizenPathStartLocation;
			const bool selectedLocation = ai == m_SelectedCitizenLocationIdx;
			drawWorldCircle(area.Center, area.Radius,
				selectedLocation ? 1.0f : (pathStart ? 0.18f : 1.0f),
				selectedLocation ? 0.52f : (pathStart ? 0.92f : 0.84f),
				selectedLocation ? 0.18f : (pathStart ? 1.0f : 0.12f),
				selectedLocation ? 0.98f : (pathStart ? 0.98f : 0.86f),
				selectedLocation ? 3.8f : (pathStart ? 3.2f : 2.4f));

			float sx = 0.0f, sy = 0.0f;
			if (project(area.Center, sx, sy))
			{
				const float size = selectedLocation ? 10.0f : (pathStart ? 9.0f : 6.0f);
				m_Renderer->DrawFilledRectUI(sx - size * 0.5f, sy - size * 0.5f, size, size,
					selectedLocation ? 1.0f : (pathStart ? 0.18f : 1.0f),
					selectedLocation ? 0.52f : (pathStart ? 0.92f : 0.84f),
					selectedLocation ? 0.18f : (pathStart ? 1.0f : 0.12f),
					0.92f);
			}
		}
	}

	if (drawAnimalLocationMarkers && !animalRoamAreas.empty())
	{
		for (int ai = 0; ai < static_cast<int>(animalRoamAreas.size()); ++ai)
		{
			const auto& area = animalRoamAreas[ai];
			const bool selectedLocation = ai == m_SelectedAnimalLocationIdx;
			drawWorldCircle(area.Center, area.Radius,
				1.0f,
				selectedLocation ? 0.62f : 0.84f,
				selectedLocation ? 0.16f : 0.12f,
				selectedLocation ? 0.98f : 0.86f,
				selectedLocation ? 3.8f : 2.4f);

			float sx = 0.0f;
			float sy = 0.0f;
			if (project(area.Center, sx, sy))
			{
				const float size = selectedLocation ? 10.0f : 6.0f;
				m_Renderer->DrawFilledRectUI(sx - size * 0.5f, sy - size * 0.5f, size, size,
					1.0f,
					selectedLocation ? 0.62f : 0.84f,
					selectedLocation ? 0.16f : 0.12f,
					0.92f);
			}
		}
	}

	const auto& roamPoints = m_CitizenSystem->GetRoamPoints();
	float prevRoamX = 0.0f, prevRoamY = 0.0f;
	bool hasPrevRoam = false;
	for (int wi = 0; roamAreas.empty() && wi < static_cast<int>(roamPoints.size()); ++wi)
	{
		float sx = 0.0f, sy = 0.0f;
		if (!project(roamPoints[wi], sx, sy))
			continue;

		if (hasPrevRoam)
		{
			m_Renderer->DrawLineUI(prevRoamX, prevRoamY, sx, sy,
				0.22f, 0.90f, 0.70f, 0.78f, 3.0f);
		}

		m_Renderer->DrawFilledRectUI(sx - 5.5f, sy - 5.5f, 11.0f, 11.0f,
			0.18f, 0.92f, 0.68f, 0.88f);
		m_Renderer->DrawRectUI(sx - 8.0f, sy - 8.0f, 16.0f, 16.0f,
			0.78f, 1.0f, 0.86f, 0.75f);
		hasPrevRoam = true;
		prevRoamX = sx;
		prevRoamY = sy;
	}

	for (int ci = 0; ci < m_CitizenSystem->GetCount(); ++ci)
	{
		const CitizenData* data = m_CitizenSystem->GetData(ci);
		if (!data)
			continue;

		const bool selected = ci == m_SelectedCitizenIdx;
		if (!drawAllCitizenMarkers && !selected)
			continue;
		if (!data->IsAnimal && roamAreas.empty() && roamPoints.empty() && data->Waypoints.size() > 1)
		{
			float prevX = 0.0f, prevY = 0.0f;
			bool hasPrev = false;
			for (int wi = 0; wi < static_cast<int>(data->Waypoints.size()); ++wi)
			{
				float sx = 0.0f, sy = 0.0f;
				if (!project(data->Waypoints[wi], sx, sy))
					continue;

				if (hasPrev)
				{
					m_Renderer->DrawLineUI(prevX, prevY, sx, sy,
						selected ? 0.95f : 0.25f,
						selected ? 0.75f : 0.65f,
						selected ? 0.20f : 0.90f,
						selected ? 0.95f : 0.45f,
						selected ? 3.0f : 2.0f);
				}

				const float r = selected ? 6.0f : 4.0f;
				m_Renderer->DrawFilledRectUI(sx - r, sy - r, r * 2.0f, r * 2.0f,
					selected ? 0.95f : 0.30f,
					selected ? 0.70f : 0.80f,
					selected ? 0.20f : 1.0f,
					selected ? 0.95f : 0.65f);
				hasPrev = true;
				prevX = sx;
				prevY = sy;
			}
		}

		XMFLOAT3 pos = m_CitizenSystem->GetPosition(ci);
		float cx = 0.0f, cy = 0.0f;
		if (project(pos, cx, cy))
		{
			const float s = selected ? 18.0f : 14.0f;
			m_Renderer->DrawRectUI(cx - s, cy - s, s * 2.0f, s * 2.0f,
				selected ? 1.0f : 0.4f,
				selected ? 0.85f : 0.8f,
				selected ? 0.20f : 1.0f,
				selected ? 1.0f : 0.5f);
		}
	}

	if (m_SelectedCitizenIdx >= 0 && m_SelectedCitizenIdx < m_CitizenSystem->GetCount())
	{
		auto drawPathLine = [&](const XMFLOAT3& a, const XMFLOAT3& b, float r, float g, float bl, float alpha, float thickness)
		{
			float ax = 0.0f, ay = 0.0f;
			float bx = 0.0f, by = 0.0f;
			if (project(a, ax, ay) && project(b, bx, by))
				m_Renderer->DrawLineUI(ax, ay, bx, by, r, g, bl, alpha, thickness);
		};

		auto drawPathMarker = [&](const XMFLOAT3& p, float r, float g, float bl, float alpha, float size)
		{
			float sx = 0.0f, sy = 0.0f;
			if (!project(p, sx, sy))
				return;
			m_Renderer->DrawFilledRectUI(sx - size * 0.5f, sy - size * 0.5f, size, size, r, g, bl, alpha);
			m_Renderer->DrawRectUI(sx - size, sy - size, size * 2.0f, size * 2.0f, r, g, bl, alpha * 0.85f);
		};

		const XMFLOAT3 pos = m_CitizenSystem->GetPosition(m_SelectedCitizenIdx);
		XMFLOAT3 target{};
		XMFLOAT3 goal{};
		std::vector<XMFLOAT3> route;
		const bool hasTarget = m_CitizenSystem->GetDebugTargetPoint(m_SelectedCitizenIdx, target);
		const bool hasGoal = m_CitizenSystem->GetDebugRoamGoalPoint(m_SelectedCitizenIdx, goal);
		const bool hasRoute = m_CitizenSystem->GetDebugRoamRoute(m_SelectedCitizenIdx, route);
		const int socialTarget = m_CitizenSystem->GetDebugSocialTargetIndex(m_SelectedCitizenIdx);

		if (hasTarget)
		{
			drawPathLine(pos, target, 0.18f, 0.62f, 1.0f, 0.95f, 3.2f);
			drawPathMarker(target, 0.18f, 0.62f, 1.0f, 0.9f, 8.0f);
		}
		if (hasRoute)
		{
			XMFLOAT3 previous = hasTarget ? target : pos;
			for (size_t ri = 0; ri < route.size(); ++ri)
			{
				const bool isGoal = ri + 1 == route.size();
				drawPathLine(previous, route[ri],
					isGoal ? 0.12f : 0.16f,
					isGoal ? 0.42f : 0.55f,
					1.0f,
					isGoal ? 0.62f : 0.72f,
					isGoal ? 2.2f : 2.6f);
				drawPathMarker(route[ri],
					isGoal ? 0.12f : 0.16f,
					isGoal ? 0.42f : 0.55f,
					1.0f,
					isGoal ? 0.72f : 0.62f,
					isGoal ? 11.0f : 7.0f);
				previous = route[ri];
			}
		}
		else if (hasTarget && hasGoal)
		{
			drawPathLine(target, goal, 0.12f, 0.42f, 1.0f, 0.58f, 2.2f);
			drawPathMarker(goal, 0.12f, 0.42f, 1.0f, 0.72f, 11.0f);
		}
		else if (!hasTarget && hasGoal)
		{
			drawPathLine(pos, goal, 0.12f, 0.42f, 1.0f, 0.72f, 2.4f);
			drawPathMarker(goal, 0.12f, 0.42f, 1.0f, 0.72f, 11.0f);
		}

		if (socialTarget >= 0 && socialTarget < m_CitizenSystem->GetCount())
		{
			const XMFLOAT3 other = m_CitizenSystem->GetPosition(socialTarget);
			drawPathLine(pos, other, 0.18f, 0.95f, 1.0f, 0.75f, 2.8f);
			drawPathMarker(other, 0.18f, 0.95f, 1.0f, 0.78f, 9.0f);
		}
	}

	if ((m_CitizenPlaceMode || showRoamPaintTool || showAnimalLocationTool) && m_CitizenPreviewHitValid)
	{
		float sx = 0.0f, sy = 0.0f;
		if (showRoamPaintTool)
		{
			if (m_CitizenRoamPathMode &&
				m_CitizenPathStartLocation >= 0 &&
				m_CitizenPathStartLocation < static_cast<int>(roamAreas.size()))
			{
				float ax = 0.0f, ay = 0.0f;
				float bx = 0.0f, by = 0.0f;
				if (project(roamAreas[m_CitizenPathStartLocation].Center, ax, ay) &&
					project(m_CitizenPreviewHitPos, bx, by))
				{
					m_Renderer->DrawLineUI(ax, ay, bx, by, 0.18f, 0.92f, 1.0f, 0.78f, 2.6f);
				}
			}

			drawWorldCircle(m_CitizenPreviewHitPos, m_CitizenRoamBrushRadius,
				m_CitizenRoamEraseMode ? 1.0f : (m_CitizenRoamPathMode ? 0.18f : 1.0f),
				m_CitizenRoamEraseMode ? 0.18f : (m_CitizenRoamPathMode ? 0.92f : 0.84f),
				m_CitizenRoamEraseMode ? 0.08f : (m_CitizenRoamPathMode ? 1.0f : 0.12f),
				0.96f,
				2.8f);
			if (project(m_CitizenPreviewHitPos, sx, sy))
			{
				m_Renderer->DrawFilledRectUI(sx - 3.0f, sy - 3.0f, 6.0f, 6.0f,
					m_CitizenRoamPathMode ? 0.18f : 1.0f,
					m_CitizenRoamEraseMode ? 0.18f : (m_CitizenRoamPathMode ? 0.92f : 0.84f),
					m_CitizenRoamEraseMode ? 0.08f : (m_CitizenRoamPathMode ? 1.0f : 0.12f),
					0.9f);
			}
		}
		else if (showAnimalLocationTool)
		{
			drawWorldCircle(m_CitizenPreviewHitPos, m_AnimalLocationRadius,
				1.0f, 0.84f, 0.12f, 0.96f, 2.8f);
			if (project(m_CitizenPreviewHitPos, sx, sy))
			{
				m_Renderer->DrawFilledRectUI(sx - 3.0f, sy - 3.0f, 6.0f, 6.0f,
					1.0f, 0.84f, 0.12f, 0.9f);
			}
		}
		else if (project(m_CitizenPreviewHitPos, sx, sy))
		{
			m_Renderer->DrawFilledRectUI(sx - 7.0f, sy - 7.0f, 14.0f, 14.0f,
				m_CitizenPlaceMode ? 0.2f : 0.95f,
				m_CitizenPlaceMode ? 0.95f : 0.55f,
				m_CitizenPlaceMode ? 0.65f : 0.2f,
				0.85f);
			m_Renderer->DrawRectUI(sx - 10.0f, sy - 10.0f, 20.0f, 20.0f,
				1.0f, 1.0f, 1.0f, 0.7f);
		}
	}

}

void HomecEngine::UpdateNpcEditor(float deltaTime)
{
	if (!m_OfflineMode || !m_Scene || !m_NpcSystem)
		return;

	bool lDown = Input::IsKeyDown(VK_LBUTTON);
	bool lJust = lDown && !m_NpcLClickWasDown;
	bool rDown = Input::IsKeyDown(VK_RBUTTON);
	bool escDown = Input::IsKeyDown(VK_ESCAPE);
	bool moveKeyDown = Input::IsHotkeyEnabled('M') && Input::IsKeyDown('M');
	bool moveKeyJust = moveKeyDown && !m_NpcMoveKeyWasDown;
	bool deleteKeyDown = Input::IsKeyDown(VK_DELETE);
	bool deleteKeyJust = deleteKeyDown && !m_NpcDeleteKeyWasDown;
	m_NpcMoveKeyWasDown = moveKeyDown;
	m_NpcDeleteKeyWasDown = deleteKeyDown;

	const bool consoleOpen = m_Console && m_Console->IsOpen();
	const bool settingsOpen = m_AdminSettingsInputBlocked;
	const bool mouseOverSettingsPanel =
		settingsOpen && m_AdminSettingsPanelWidth > 0.0f &&
		Input::MouseScreenX < static_cast<int>(m_AdminSettingsPanelWidth);
	const bool npcSceneClickAllowed =
		!m_GrassPlaceMode &&
		!m_DecalPlaceMode &&
		!m_MonsterPlaceMode &&
		!m_CitizenPlaceMode &&
		!m_CitizenAddWaypointMode &&
		!m_CitizenRoamPathMode &&
		!m_CitizenRoamEraseMode &&
		!m_AnimalLocationPlaceMode &&
		!m_SlotEditorOpen &&
		!m_HorseMountEditorOpen;

	auto pickTerrainAtMouse = [&](XMFLOAT3& outPos) -> bool
	{
		if (m_ViewportW <= 0 || m_ViewportH <= 0 || !m_Scene || !m_Scene->GetMainCamera())
			return false;
		if (mouseOverSettingsPanel)
			return false;

		const int mx = Input::MouseScreenX;
		const int my = Input::MouseScreenY;
		auto* cam = m_Scene->GetMainCamera();
		XMMATRIX invVP = XMMatrixInverse(nullptr, cam->GetView() * cam->GetProjection());
		float ndcX = (2.0f * mx / static_cast<float>(m_ViewportW)) - 1.0f;
		float ndcY = -(2.0f * my / static_cast<float>(m_ViewportH)) + 1.0f;
		XMVECTOR rayNear = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invVP);
		XMVECTOR rayFar = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invVP);
		XMVECTOR rayDir = XMVector3Normalize(rayFar - rayNear);
		XMFLOAT3 ro, rd;
		XMStoreFloat3(&ro, rayNear);
		XMStoreFloat3(&rd, rayDir);

		Entity* terrainEntity = GetCachedTerrainEntity();
		auto* terrainRC = terrainEntity ? terrainEntity->GetComponent<RenderComponent>() : nullptr;
		auto* terrain = terrainRC ? terrainRC->GetTerrain() : nullptr;
		if (!terrain)
			return false;

		return RaycastTerrainSurface(terrainEntity, terrain, ro, rd, outPos, 512);
	};

	m_NpcPreviewHitValid = false;
	if ((m_NpcPlaceMode || m_NpcMoveMode) && !consoleOpen)
		m_NpcPreviewHitValid = pickTerrainAtMouse(m_NpcPreviewHitPos);

	if (moveKeyJust && !consoleOpen && !mouseOverSettingsPanel && !m_NpcMoveMode &&
		m_SelectedNpcIdx >= 0 && m_SelectedNpcIdx < m_NpcSystem->GetCount())
	{
		m_NpcMoveMode = true;
		m_NpcPlaceMode = false;
		m_NpcMoveOriginalPos = m_NpcSystem->GetPosition(m_SelectedNpcIdx);
	}

	if (m_NpcMoveMode)
	{
		if (escDown || rDown || consoleOpen)
		{
			if (m_SelectedNpcIdx >= 0 && m_SelectedNpcIdx < m_NpcSystem->GetCount())
				m_NpcSystem->SetNpcPosition(m_SelectedNpcIdx, m_NpcMoveOriginalPos);
			m_NpcMoveMode = false;
			m_NpcLClickWasDown = lDown;
			return;
		}

		if (m_NpcPreviewHitValid && m_SelectedNpcIdx >= 0 && m_SelectedNpcIdx < m_NpcSystem->GetCount())
			m_NpcSystem->SetNpcPosition(m_SelectedNpcIdx, m_NpcPreviewHitPos);

		if (lJust)
		{
			SaveNpcs();
			m_NpcMoveMode = false;
			m_NpcLClickWasDown = lDown;
			return;
		}
	}

	bool npcRotateDown = false;
	if (npcSceneClickAllowed &&
		!m_NpcMoveMode &&
		!m_NpcPlaceMode &&
		m_SelectedNpcIdx >= 0 &&
		m_SelectedNpcIdx < m_NpcSystem->GetCount() &&
		!consoleOpen)
	{
		if (auto* data = m_NpcSystem->GetMutableData(m_SelectedNpcIdx))
		{
			bool changed = false;
			if (Input::IsHotkeyEnabled('Q') && Input::IsKeyDown('Q'))
			{
				data->RotationDegrees -= deltaTime * 120.0f;
				changed = true;
				npcRotateDown = true;
			}
			if (Input::IsHotkeyEnabled('E') && Input::IsKeyDown('E'))
			{
				data->RotationDegrees += deltaTime * 120.0f;
				changed = true;
				npcRotateDown = true;
			}
			while (data->RotationDegrees < 0.0f)
				data->RotationDegrees += 360.0f;
			while (data->RotationDegrees >= 360.0f)
				data->RotationDegrees -= 360.0f;
			if (changed)
			{
				m_NpcSystem->ApplyDataToEntity(m_SelectedNpcIdx);
				m_NpcTransformDirty = true;
			}
		}
	}

	if (m_NpcTransformDirty && !consoleOpen && !npcRotateDown)
	{
		SaveNpcs();
		m_NpcTransformDirty = false;
	}

	if (mouseOverSettingsPanel)
	{
		m_NpcLClickWasDown = lDown;
		return;
	}

	const bool key1Down = Input::IsHotkeyEnabled('1') && Input::IsKeyDown('1');
	const bool key2Down = Input::IsHotkeyEnabled('2') && Input::IsKeyDown('2');
	if (m_NpcDeleteConfirm && !consoleOpen)
	{
		if (key2Down)
		{
			m_NpcDeleteConfirm = false;
		}
		else if (key1Down)
		{
			RemoveSelectedNpc();
		}
		m_NpcLClickWasDown = lDown;
		return;
	}

	if (deleteKeyJust && !consoleOpen &&
		m_SelectedNpcIdx >= 0 && m_SelectedNpcIdx < m_NpcSystem->GetCount())
	{
		m_NpcDeleteConfirm = true;
		m_NpcLClickWasDown = lDown;
		return;
	}

	if (lJust && !consoleOpen && npcSceneClickAllowed)
	{
		if (m_NpcPlaceMode && m_NpcPreviewHitValid)
		{
			if (m_NpcSystem->GetModelCatalog().empty())
				m_NpcSystem->ScanAssets();

			const auto& models = m_NpcSystem->GetModelCatalog();
			if (!models.empty())
			{
				int modelIdx = std::clamp(m_SelectedNpcModelIdx, 0, static_cast<int>(models.size()) - 1);
				NpcData data = m_NpcSystem->MakeDefaultNpc(models[modelIdx], m_NpcPreviewHitPos);
				const int idx = m_NpcSystem->AddNpc(data);
				if (idx >= 0)
				{
					SetSelectedNpcIndex(idx);
					m_NpcPlaceMode = false;
					SaveNpcs();
				}
			}
		}
		else if (!m_NpcPlaceMode && m_Scene->GetMainCamera())
		{
			auto* cam = m_Scene->GetMainCamera();
			XMMATRIX vp = cam->GetView() * cam->GetProjection();
			auto projectForPick = [&](const XMFLOAT3& pos, float& sx, float& sy) -> bool
			{
				XMVECTOR clip = XMVector4Transform(XMVectorSet(pos.x, pos.y + 1.0f, pos.z, 1.0f), vp);
				float cw = XMVectorGetW(clip);
				if (cw <= 0.01f)
					return false;
				sx = (XMVectorGetX(clip) / cw + 1.0f) * 0.5f * static_cast<float>(m_ViewportW);
				sy = (1.0f - XMVectorGetY(clip) / cw) * 0.5f * static_cast<float>(m_ViewportH);
				return true;
			};

			const int mx = Input::MouseScreenX;
			const int my = Input::MouseScreenY;
			float best = 34.0f;
			int bestIdx = -1;
			for (int i = 0; i < m_NpcSystem->GetCount(); ++i)
			{
				float sx = 0.0f;
				float sy = 0.0f;
				if (!projectForPick(m_NpcSystem->GetPosition(i), sx, sy))
					continue;

				const float dx = sx - static_cast<float>(mx);
				const float dy = sy - static_cast<float>(my);
				const float dist = std::sqrt(dx * dx + dy * dy);
				if (dist < best)
				{
					best = dist;
					bestIdx = i;
				}
			}

			SetSelectedNpcIndex(bestIdx);
		}
	}

	m_NpcLClickWasDown = lDown;
}

void HomecEngine::DrawNpcEditorUI()
{
	const bool drawNpcEditor =
		m_NpcEditorOpen ||
		m_SelectedNpcIdx >= 0 ||
		m_NpcPlaceMode ||
		m_NpcMoveMode;
	if (!m_Renderer || !m_UI || !drawNpcEditor || !m_NpcSystem)
		return;

	auto* cam = m_Scene ? m_Scene->GetMainCamera() : nullptr;
	XMMATRIX vp = cam ? (cam->GetView() * cam->GetProjection()) : XMMatrixIdentity();

	auto project = [&](const XMFLOAT3& p, float& sx, float& sy) -> bool
	{
		if (!cam)
			return false;
		XMVECTOR clip = XMVector4Transform(XMVectorSet(p.x, p.y + 1.0f, p.z, 1.0f), vp);
		float cw = XMVectorGetW(clip);
		if (cw <= 0.01f)
			return false;
		sx = (XMVectorGetX(clip) / cw + 1.0f) * 0.5f * static_cast<float>(m_ViewportW);
		sy = (1.0f - XMVectorGetY(clip) / cw) * 0.5f * static_cast<float>(m_ViewportH);
		return true;
	};

	const bool drawAll = m_NpcEditorOpen;
	for (int i = 0; i < m_NpcSystem->GetCount(); ++i)
	{
		if (!drawAll && i != m_SelectedNpcIdx)
			continue;

		float sx = 0.0f;
		float sy = 0.0f;
		if (!project(m_NpcSystem->GetPosition(i), sx, sy))
			continue;

		const bool selected = i == m_SelectedNpcIdx;
		const float size = selected ? 22.0f : 16.0f;
		const float r = selected ? 0.12f : 0.08f;
		const float g = selected ? 1.0f : 0.78f;
		const float b = selected ? 0.72f : 1.0f;
		m_Renderer->DrawFilledRectUI(sx - size * 0.5f, sy - size * 0.5f, size, size, r, g, b, 0.28f);
		m_Renderer->DrawRectUI(sx - size * 0.5f, sy - size * 0.5f, size, size, r, g, b, selected ? 1.0f : 0.78f);
		m_Renderer->DrawLineUI(sx - size * 0.5f, sy, sx + size * 0.5f, sy, r, g, b, 0.92f, 1.6f);
		m_Renderer->DrawLineUI(sx, sy - size * 0.5f, sx, sy + size * 0.5f, r, g, b, 0.92f, 1.6f);
	}

	if ((m_NpcPlaceMode || m_NpcMoveMode) && m_NpcPreviewHitValid)
	{
		float sx = 0.0f;
		float sy = 0.0f;
		if (project(m_NpcPreviewHitPos, sx, sy))
		{
			const float size = 26.0f;
			m_Renderer->DrawRectUI(sx - size * 0.5f, sy - size * 0.5f, size, size,
				m_NpcPlaceMode ? 0.08f : 0.95f,
				m_NpcPlaceMode ? 0.95f : 0.72f,
				m_NpcPlaceMode ? 0.75f : 0.15f,
				0.96f);
			m_Renderer->DrawLineUI(sx - 16.0f, sy, sx + 16.0f, sy, 0.95f, 0.95f, 0.2f, 0.92f, 2.0f);
			m_Renderer->DrawLineUI(sx, sy - 16.0f, sx, sy + 16.0f, 0.95f, 0.95f, 0.2f, 0.92f, 2.0f);
		}
	}

	if (m_NpcDeleteConfirm)
	{
		const float dW = 360.0f;
		const float dH = 92.0f;
		const float dX = (static_cast<float>(m_ViewportW) - dW) * 0.5f;
		const float dY = static_cast<float>(m_ViewportH) * 0.42f;
		m_Renderer->DrawFilledRectUI(dX, dY, dW, dH, 0.1f, 0.0f, 0.0f, 0.92f);
		m_Renderer->DrawRectUI(dX, dY, dW, dH, 1.0f, 0.3f, 0.3f, 1.0f);
		m_UI->DrawTextElement(L"NPC'yi silmek istiyor musun?", dX + 28.0f, dY + 14.0f, 15.0f, 1.0f, 0.8f, 0.8f);
		m_UI->DrawTextElement(L"[1] Evet    [2] Hayir", dX + 88.0f, dY + 48.0f, 14.0f, 1.0f, 1.0f, 0.5f);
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

	m_RemotePlayers->FillSnapshot(m_RemotePlayerSnapshotCache);
	const auto& snapshot = m_RemotePlayerSnapshotCache;

	auto& visibleRemoteIds = m_RemoteVisibleIdCache;
	visibleRemoteIds.clear();
	const int maxVisiblePlayers = m_Scene->GetMaxVisiblePlayers();
	if (maxVisiblePlayers > 0 && snapshot.size() > static_cast<size_t>(maxVisiblePlayers))
	{
		XMFLOAT3 localPos = { 0.0f, 0.0f, 0.0f };
		bool hasLocalPos = false;
		if (auto* player = GetCachedPlayerEntity())
		{
			if (auto* tf = player->GetComponent<TransformComponent>())
			{
				localPos = tf->Position;
				hasLocalPos = true;
			}
		}

		auto& candidates = m_RemoteVisibilityCandidates;
		candidates.clear();
		candidates.reserve(snapshot.size());
		for (const auto& data : snapshot)
		{
			float distSq = 0.0f;
			if (hasLocalPos)
			{
				const float dx = data.PosX - localPos.x;
				const float dz = data.PosZ - localPos.z;
				distSq = dx * dx + dz * dz;
			}
			candidates.push_back({ data.EntityId, distSq });
		}

		auto nearerFirst = [](const RemoteVisibilityCandidate& a, const RemoteVisibilityCandidate& b)
		{
			if (a.DistSq != b.DistSq)
				return a.DistSq < b.DistSq;
			return a.EntityId < b.EntityId;
		};

		const int visibleCount = (std::min)(maxVisiblePlayers, static_cast<int>(candidates.size()));
		if (visibleCount < static_cast<int>(candidates.size()))
			std::nth_element(candidates.begin(), candidates.begin() + visibleCount, candidates.end(), nearerFirst);
		visibleRemoteIds.reserve(static_cast<size_t>(visibleCount));
		for (int i = 0; i < visibleCount; ++i)
			visibleRemoteIds.insert(candidates[i].EntityId);
	}
	else
	{
		visibleRemoteIds.reserve(snapshot.size());
		for (const auto& data : snapshot)
			visibleRemoteIds.insert(data.EntityId);
	}

	// 1) Despawn: entity var ama snapshot'ta yok -> sil
	auto& toRemove = m_RemoteEntitiesToRemove;
	toRemove.clear();
	for (auto& [eid, entity] : m_RemoteEntities)
	{
		if (visibleRemoteIds.find(eid) == visibleRemoteIds.end())
			toRemove.push_back(eid);
	}
	for (auto eid : toRemove)
	{
		auto it = m_RemoteEntities.find(eid);
		if (it != m_RemoteEntities.end())
		{
			m_Scene->RemoveEntity(it->second);
			m_RemoteEntities.erase(it);
			if (m_SelectedEntityId == eid)
				m_SelectedEntityId = 0;
		}
	}

	// Assets path bul (MapManager uzerinden)
	std::string assetsPath;
	if (m_MapManager)
		assetsPath = m_MapManager->GetAssetsPath();

	// 2) Spawn + pozisyon guncelle
	for (const auto& data : snapshot)
	{
		const uint32_t eid = data.EntityId;
		if (visibleRemoteIds.find(eid) == visibleRemoteIds.end())
			continue;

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
				std::string basePath;
				std::string idlePath;
				std::string runPath;
				std::string backPath;
				if (ResolveCharacterBaseAssetPaths(assetsPath, "hunter", basePath, idlePath, runPath, backPath))
				{
					auto* playerModel = new Homec::Renderer::Model();
					if (playerModel->LoadFromFile(basePath, m_Renderer->GetDevice()))
					{
						playerModel->LoadAnimFromFile(idlePath, "idle");
						playerModel->LoadAnimFromFile(runPath,  "run");
						playerModel->LoadAnimFromFile(backPath, "backward");
						playerModel->SetActiveClip("idle");

						auto* rc = entity->AddComponent<RenderComponent>();
						rc->SetModel(playerModel);

						auto* animator = entity->AddComponent<CharacterAnimatorComponent>();
						animator->SetModel(playerModel, "idle", "run", "backward");
					}
					else
					{
						delete playerModel;
					}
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
	if (m_NpcEditorOpen || m_NpcPlaceMode || m_NpcMoveMode) return;
	if (m_HorseMountEditorOpen) return;
	if (m_AdminSettingsInputBlocked &&
		m_AdminSettingsPanelWidth > 0.0f &&
		Input::MouseScreenX < static_cast<int>(m_AdminSettingsPanelWidth))
		return;

	// ESC ile secimi kaldir
	if (Input::EscJustPressed && (m_SelectedEntityId != 0 || m_SelectedMonsterIdx >= 0))
	{
		m_SelectedEntityId = 0;
		m_SelectedMonsterIdx = -1;
		return;
	}

	bool lDown = Input::IsKeyDown(VK_LBUTTON);
	bool lJust = m_FrameMouseLButtonJustPressed || (lDown && !m_TargetSelectClickWasDown);
	m_TargetSelectClickWasDown = lDown;

	static bool s_TargetSelectRightWasDown = false;
	bool rDown = Input::IsKeyDown(VK_RBUTTON);
	bool rJust = rDown && !s_TargetSelectRightWasDown;
	s_TargetSelectRightWasDown = rDown;
	if (!lJust && !rJust) return;

	// UI uzerinde tiklama olduysa secimi degistirme.
	// Admin top-down modda HUD gizli oldugu icin secimi bloklamasin.
	if (!(m_OfflineMode && m_AdminTopDownMode) &&
		m_GameUILayoutRuntime && m_GameUILayoutRuntime->IsMouseOverVisibleElement())
		return;

	auto* cam = m_Scene->GetMainCamera();
	if (!cam) return;

	XMMATRIX vp = cam->GetView() * cam->GetProjection();
	float mx = (float)Input::MouseScreenX;
	float my = (float)Input::MouseScreenY;
	XMFLOAT3 clickRayOrigin{};
	XMFLOAT3 clickRayDir{};
	const bool hasClickRay = BuildScreenRay(
		Input::MouseScreenX,
		Input::MouseScreenY,
		m_ViewportW,
		m_ViewportH,
		vp,
		clickRayOrigin,
		clickRayDir);

	if (!m_OfflineMode && lJust && m_LootBoxSystem && m_Network && m_Network->IsConnected())
	{
		uint32_t lootBoxEntityId = 0;
		if (m_LootBoxSystem->HitTestScreen(mx, my, vp, m_ViewportW, m_ViewportH, lootBoxEntityId))
		{
			m_Network->SendOpenLootBox(lootBoxEntityId);
			return;
		}
	}

	if (!m_OfflineMode && lJust && m_WorldObjectSystem && m_Network && m_Network->IsConnected())
	{
		uint32_t worldObjectId = 0;
		if (m_WorldObjectSystem->HitTestHarvestableScreen(mx, my, vp, m_ViewportW, m_ViewportH, worldObjectId))
		{
			m_Network->SendHarvest(worldObjectId, 0);
			return;
		}
	}

	if (!m_OfflineMode && rJust && Input::IsKeyDown(VK_SHIFT) &&
		m_WorldObjectSystem && m_Network && m_Network->IsConnected())
	{
		uint32_t worldObjectId = 0;
		if (m_WorldObjectSystem->HitTestRemovableScreen(mx, my, vp, m_ViewportW, m_ViewportH, worldObjectId))
		{
			m_Network->SendBuildRemove(worldObjectId);
			OutputDebugStringA(("[Survival] build remove request objectId=" +
				std::to_string(worldObjectId) + "\n").c_str());
			return;
		}
	}

	if (!m_OfflineMode && rJust && !Input::IsKeyDown(VK_SHIFT) &&
		m_WorldObjectSystem && m_Network && m_Network->IsConnected())
	{
		uint32_t worldObjectId = 0;
		if (m_WorldObjectSystem->HitTestContainerScreen(mx, my, vp, m_ViewportW, m_ViewportH, worldObjectId))
		{
			m_PendingContainerObjectId = worldObjectId;
			m_Network->SendInteract(worldObjectId, 1);
			OutputDebugStringA(("[Survival] container interact request objectId=" +
				std::to_string(worldObjectId) + "\n").c_str());
			return;
		}
	}

	uint32_t newTarget = 0;
	std::wstring newTargetName;
	int newMonsterTarget = -1;
	float bestDist = FLT_MAX;

	// --- Remote player click detection ---
	if (m_RemotePlayers)
	{
		m_RemotePlayers->FillSnapshot(m_RemotePlayerSnapshotCache);
		for (const auto& data : m_RemotePlayerSnapshotCache)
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
				if (d2 < bestDist)
				{
					bestDist = d2;
					newTarget = data.EntityId;
					newTargetName = data.Name.empty() ? (L"Player " + std::to_wstring(data.EntityId)) : Utf8ToWideString(data.Name);
				}
			}
		}
	}

	if (rJust)
	{
		if (newTarget != 0 && m_GameUILayoutRuntime)
		{
			m_SelectedEntityId = newTarget;
			m_SelectedMonsterIdx = -1;
			m_GameUILayoutRuntime->OpenPlayerContextMenu(newTarget, newTargetName, mx, my);
		}
		else if (m_GameUILayoutRuntime)
		{
			m_GameUILayoutRuntime->ClosePlayerContextMenu();
		}
		return;
	}

	// --- Monster click detection (model bounds ray-pick, screen box fallback) ---
	if (m_MonsterSystem && m_MonsterSystem->GetCount() > 0)
	{
		float bestMonsterRayDistSq = FLT_MAX;
		for (int mi = 0; mi < m_MonsterSystem->GetCount(); mi++)
		{
			if (!m_MonsterSystem->IsAlive(mi) || !m_MonsterSystem->GetEntity(mi)) continue;

			float rayDistSq = 0.0f;
			if (hasClickRay &&
				PickModelBounds(m_MonsterSystem->GetEntity(mi), clickRayOrigin, clickRayDir, rayDistSq) &&
				rayDistSq < bestMonsterRayDistSq)
			{
				bestMonsterRayDistSq = rayDistSq;
				newMonsterTarget = mi;
				newTarget = 0;
			}
		}

		if (newMonsterTarget < 0)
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

				float hitTop = (std::min)(hsy, fsy) - 42.0f;
				float hitBot = (std::max)(hsy, fsy) + 36.0f;
				if (hitBot - hitTop < 96.0f)
				{
					const float centerY = (hitTop + hitBot) * 0.5f;
					hitTop = centerY - 48.0f;
					hitBot = centerY + 48.0f;
				}
				float hitW = (std::max)(150.0f, (hitBot - hitTop) * 0.85f);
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
		// Bos alana tiklandiysa (ne monster ne de remote player) tum secimi kaldir
		m_SelectedMonsterIdx = -1;
	}
}

void HomecEngine::DrawSurvivalInteractionPrompt(const XMMATRIX& viewProjection)
{
	if (!m_Renderer || !m_UI || !m_WorldObjectSystem)
		return;
	if (m_OfflineMode || !m_Network || !m_Network->IsConnected())
		return;
	if (m_GameUIManager && m_GameUIManager->IsAnyPanelOpen())
		return;
	if (m_GameUILayoutRuntime &&
		(m_GameUILayoutRuntime->IsScreenVisible("options") ||
		 m_GameUILayoutRuntime->IsScreenVisible("Extended_Map") ||
		 m_GameUILayoutRuntime->IsScreenVisible("MessageList") ||
		 m_GameUILayoutRuntime->IsScreenVisible("PrivateMessage")))
	{
		return;
	}
	if ((m_Console && m_Console->IsOpen()) ||
		(m_PauseMenu && m_PauseMenu->IsVisible()) ||
		(m_SettingsMenu && m_SettingsMenu->IsVisible()) ||
		(m_DisconnectDialog && m_DisconnectDialog->IsVisible()))
	{
		return;
	}

	const float mx = static_cast<float>(Input::MouseScreenX);
	const float my = static_cast<float>(Input::MouseScreenY);
	const bool removeIntent = Input::IsKeyDown(VK_SHIFT);

	uint32_t worldObjectId = 0;
	bool hit = false;
	if (removeIntent)
	{
		hit = m_WorldObjectSystem->HitTestRemovableScreen(
			mx, my, viewProjection, m_ViewportW, m_ViewportH, worldObjectId);
	}
	if (!hit)
	{
		hit = m_WorldObjectSystem->HitTestContainerScreen(
			mx, my, viewProjection, m_ViewportW, m_ViewportH, worldObjectId);
	}
	if (!hit)
	{
		hit = m_WorldObjectSystem->HitTestHarvestableScreen(
			mx, my, viewProjection, m_ViewportW, m_ViewportH, worldObjectId);
	}
	if (!hit)
	{
		hit = m_WorldObjectSystem->HitTestRemovableScreen(
			mx, my, viewProjection, m_ViewportW, m_ViewportH, worldObjectId);
	}
	if (!hit)
		return;

	WorldObjectSystem::ObjectInfo info{};
	if (!m_WorldObjectSystem->TryGetObjectInfo(worldObjectId, info))
		return;

	const std::wstring label = SurvivalObjectLabel(info, removeIntent);
	const XMFLOAT3 accent = SurvivalObjectAccent(info);
	const float panelW = 286.0f;
	const float panelH = 48.0f;
	const float panelX = (static_cast<float>(m_ViewportW) - panelW) * 0.5f;
	const float panelY = static_cast<float>(m_ViewportH) * 0.68f;

	m_Renderer->DrawFilledRectUI(panelX, panelY, panelW, panelH,
		0.025f, 0.033f, 0.030f, 0.86f);
	m_Renderer->DrawFilledRectUI(panelX, panelY, 4.0f, panelH,
		accent.x, accent.y, accent.z, 0.94f);
	m_Renderer->DrawRectUI(panelX, panelY, panelW, panelH,
		0.18f, 0.22f, 0.18f, 0.84f);
	m_UI->DrawTextElement(label, panelX + 16.0f, panelY + 8.0f, 15.0f,
		0.88f, 0.90f, 0.78f, 0.98f);

	if (info.MaxHealth > 0)
	{
		const float pct = (std::max)(0.0f, (std::min)(1.0f,
			static_cast<float>(info.CurrentHealth) / static_cast<float>(info.MaxHealth)));
		const float barX = panelX + 16.0f;
		const float barY = panelY + 31.0f;
		const float barW = panelW - 32.0f;
		m_Renderer->DrawFilledRectUI(barX, barY, barW, 7.0f,
			0.06f, 0.075f, 0.065f, 0.92f);
		m_Renderer->DrawFilledRectUI(barX, barY, barW * pct, 7.0f,
			accent.x, accent.y, accent.z, 0.88f);
		m_Renderer->DrawRectUI(barX, barY, barW, 7.0f,
			0.24f, 0.28f, 0.22f, 0.75f);

		std::wstringstream health;
		health << info.CurrentHealth << L"/" << info.MaxHealth;
		m_UI->DrawTextElement(health.str(), panelX + panelW - 62.0f, panelY + 8.0f, 12.0f,
			0.66f, 0.74f, 0.66f, 0.90f);
	}
}

// ==================== Nameplates & Selection Indicator ====================

void HomecEngine::DrawNameplatesAndSelection()
{
    if (!m_Scene || !m_Renderer) return;
    auto* cam = m_Scene->GetMainCamera();
    if (!cam) return;

    XMMATRIX vp = cam->GetView() * cam->GetProjection();
    m_MonsterSelCircle.Draw(vp, false);
    m_PlayerSelCircle.Draw(vp, false);
}

void HomecEngine::AccumulateFrameProfiler(const FrameProfilerSnapshot& frame, float deltaTime)
{
    m_FrameProfilerAccumulator.Fps += frame.Fps;
    m_FrameProfilerAccumulator.FrameMs += frame.FrameMs;
    m_FrameProfilerAccumulator.PreFrameMs += frame.PreFrameMs;
    m_FrameProfilerAccumulator.EditorUpdateMs += frame.EditorUpdateMs;
    m_FrameProfilerAccumulator.SceneUpdateMs += frame.SceneUpdateMs;
    m_FrameProfilerAccumulator.VisibilityMs += frame.VisibilityMs;
    m_FrameProfilerAccumulator.SceneDrawMs += frame.SceneDrawMs;
    m_FrameProfilerAccumulator.DecalAndEffectsMs += frame.DecalAndEffectsMs;
    m_FrameProfilerAccumulator.EditorUiMs += frame.EditorUiMs;
    m_FrameProfilerAccumulator.GameUiMs += frame.GameUiMs;
    m_FrameProfilerAccumulator.OverlayMs += frame.OverlayMs;
    m_FrameProfilerAccumulator.PresentMs += frame.PresentMs;
    ++m_FrameProfilerSampleCount;
    m_FrameProfilerAccumSec += (std::max)(0.0f, deltaTime);

    if (m_FrameProfilerAccumSec < 0.25f && m_FrameProfilerSampleCount < 30)
        return;

    const float invSamples = 1.0f / static_cast<float>((std::max)(1, m_FrameProfilerSampleCount));
    m_FrameProfilerSnapshot.Fps = m_FrameProfilerAccumulator.Fps * invSamples;
    m_FrameProfilerSnapshot.FrameMs = m_FrameProfilerAccumulator.FrameMs * invSamples;
    m_FrameProfilerSnapshot.PreFrameMs = m_FrameProfilerAccumulator.PreFrameMs * invSamples;
    m_FrameProfilerSnapshot.EditorUpdateMs = m_FrameProfilerAccumulator.EditorUpdateMs * invSamples;
    m_FrameProfilerSnapshot.SceneUpdateMs = m_FrameProfilerAccumulator.SceneUpdateMs * invSamples;
    m_FrameProfilerSnapshot.VisibilityMs = m_FrameProfilerAccumulator.VisibilityMs * invSamples;
    m_FrameProfilerSnapshot.SceneDrawMs = m_FrameProfilerAccumulator.SceneDrawMs * invSamples;
    m_FrameProfilerSnapshot.DecalAndEffectsMs = m_FrameProfilerAccumulator.DecalAndEffectsMs * invSamples;
    m_FrameProfilerSnapshot.EditorUiMs = m_FrameProfilerAccumulator.EditorUiMs * invSamples;
    m_FrameProfilerSnapshot.GameUiMs = m_FrameProfilerAccumulator.GameUiMs * invSamples;
    m_FrameProfilerSnapshot.OverlayMs = m_FrameProfilerAccumulator.OverlayMs * invSamples;
    m_FrameProfilerSnapshot.PresentMs = m_FrameProfilerAccumulator.PresentMs * invSamples;
    m_FrameProfilerSnapshot.Samples = m_FrameProfilerSampleCount;

    m_FrameProfilerAccumulator = FrameProfilerSnapshot{};
    m_FrameProfilerAccumSec = 0.0f;
    m_FrameProfilerSampleCount = 0;
}

void HomecEngine::DrawFrameProfilerOverlay()
{
    if (!m_FrameProfilerVisible || !m_Renderer || !m_UI)
        return;

    const auto& p = m_FrameProfilerSnapshot;
    const float panelW = 330.0f;
    const float panelH = 226.0f;
    const float panelX = (std::max)(12.0f, static_cast<float>((std::max)(m_ViewportW, Input::WindowWidth)) - panelW - 16.0f);
    const float panelY = 18.0f;

    m_Renderer->DrawFilledRectUI(panelX, panelY, panelW, panelH, 0.02f, 0.025f, 0.03f, 0.86f);
    m_Renderer->DrawRectUI(panelX, panelY, panelW, panelH, 0.18f, 0.78f, 0.68f, 0.75f);

    auto drawLine = [&](int row, const std::wstring& text, float r = 0.82f, float g = 0.92f, float b = 0.88f)
    {
        m_UI->DrawTextElement(text, panelX + 12.0f, panelY + 10.0f + static_cast<float>(row) * 17.0f, 12.0f, r, g, b, 1.0f);
    };

    auto msLine = [](const wchar_t* label, float ms)
    {
        std::wstringstream ss;
        ss << label << L": " << std::fixed << std::setprecision(2) << ms << L" ms";
        return ss.str();
    };

    std::wstringstream header;
    header << L"Frame: " << std::fixed << std::setprecision(2) << p.FrameMs
        << L" ms  FPS: " << std::setprecision(0) << p.Fps
        << L"  samples: " << p.Samples;

    drawLine(0, L"Frame profiler", 0.62f, 1.0f, 0.88f);
    drawLine(1, header.str(), 0.94f, 0.96f, 0.92f);
    drawLine(2, msLine(L"Pre-frame", p.PreFrameMs));
    drawLine(3, msLine(L"Editor update", p.EditorUpdateMs));
    drawLine(4, msLine(L"Scene update", p.SceneUpdateMs));
    drawLine(5, msLine(L"Visibility", p.VisibilityMs));
    drawLine(6, msLine(L"Scene draw", p.SceneDrawMs));
    drawLine(7, msLine(L"Decals/effects", p.DecalAndEffectsMs));
    drawLine(8, msLine(L"Editor UI", p.EditorUiMs));
    drawLine(9, msLine(L"Game UI", p.GameUiMs));
    drawLine(10, msLine(L"Overlay", p.OverlayMs));
    drawLine(11, msLine(L"Present", p.PresentMs));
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
	// Edge detection: her zaman güncelle (editör kapalıyken de)
	bool lDown = Input::IsKeyDown(VK_LBUTTON);
	bool lJust = lDown && !m_SlotLClickWas;
	m_SlotLClickWas = lDown;

	bool tabDown = Input::IsHotkeyEnabled(VK_TAB) && Input::IsKeyDown(VK_TAB);
	bool tabJust = tabDown && !m_SlotTabKeyWas;
	m_SlotTabKeyWas = tabDown;

	bool np2Down = Input::IsHotkeyEnabled(VK_NUMPAD2) && Input::IsKeyDown(VK_NUMPAD2);
	bool np2Just = np2Down && !m_SlotNumPad2Was;
	m_SlotNumPad2Was = np2Down;

	bool np8Down = Input::IsHotkeyEnabled(VK_NUMPAD8) && Input::IsKeyDown(VK_NUMPAD8);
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
					Entity* player = m_Scene ? GetCachedPlayerEntity() : nullptr;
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
	std::string modelPath;
	std::string idlePath;
	std::string runPath;
	std::string backPath;
	if (!ResolveCharacterBaseAssetPaths(assetsPath, "hunter", modelPath, idlePath, runPath, backPath))
		return;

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

// ==================== Horse Mount Editor (B key) ====================

void HomecEngine::UpdateHorseMountEditor(float /*deltaTime*/)
{
	if (!m_OfflineMode || !m_Scene || !m_MapManager || !m_Renderer)
		return;

	const bool consoleOpen = m_Console && m_Console->IsOpen();
	const bool bDown = Input::IsHotkeyEnabled('B') && Input::IsKeyDown('B');
	if (bDown && !m_BKeyWasDown && !consoleOpen)
	{
		m_HorseMountEditorOpen = !m_HorseMountEditorOpen;
		if (m_HorseMountEditorOpen)
		{
			m_HorseMountActiveInputField = -1;
			m_HorseMountInputBuffer.clear();
			m_HorseMountPendingChars.clear();
			m_HorseMountPendingBackspace = false;
			m_HorseMountPendingEnter = false;
			m_HorseMountPendingEscape = false;
			EnsureHorseMountPreview();
			AttachPlayerToHorsePreview();
		}
		else
		{
			m_HorseMountActiveInputField = -1;
			m_HorseMountInputBuffer.clear();
			m_HorseMountPendingChars.clear();
			m_HorseMountPendingBackspace = false;
			m_HorseMountPendingEnter = false;
			m_HorseMountPendingEscape = false;
			ClearHorseMountPreview(true);
		}
	}
	m_BKeyWasDown = bDown;

	if (!m_HorseMountEditorOpen)
		return;

	EnsureHorseMountPreview();

	if (Entity* player = GetCachedPlayerEntity())
	{
		if (auto* animator = player->GetComponent<CharacterAnimatorComponent>())
			animator->IsMoving = false;
		if (auto* playerCtrl = player->GetComponent<PlayerController>())
			playerCtrl->Velocity = { 0.0f, 0.0f, 0.0f };
	}
}

void HomecEngine::CaptureHorseMountEditorTextInput()
{
	if (!m_HorseMountEditorOpen)
	{
		m_HorseMountPendingChars.clear();
		m_HorseMountPendingBackspace = false;
		m_HorseMountPendingEnter = false;
		m_HorseMountPendingEscape = false;
		return;
	}

	m_HorseMountPendingChars.clear();
	for (int i = 0; i < Input::CharBufferCount; i++)
	{
		const wchar_t ch = Input::CharBuffer[i];
		if ((ch >= L'0' && ch <= L'9') || ch == L'-' || ch == L'.' || ch == L',')
			m_HorseMountPendingChars.push_back(ch);
	}

	m_HorseMountPendingBackspace = Input::BackspaceJustPressed;
	m_HorseMountPendingEnter = Input::EnterJustPressed;
	m_HorseMountPendingEscape = Input::EscJustPressed;
}

bool HomecEngine::TryGetTerrainHeightAtWorld(float worldX, float worldZ, float& outY) const
{
	if (!m_Scene)
		return false;

	Entity* terrainEntity = m_Scene->FindEntityByName("Terrain");
	auto* terrainRC = terrainEntity ? terrainEntity->GetComponent<RenderComponent>() : nullptr;
	auto* terrain = terrainRC ? terrainRC->GetTerrain() : nullptr;
	if (!terrain)
		return false;

	auto* terrainT = terrainEntity->GetComponent<TransformComponent>();
	const float offX = terrainT ? terrainT->Position.x : 0.0f;
	const float offY = terrainT ? terrainT->Position.y : 0.0f;
	const float offZ = terrainT ? terrainT->Position.z : 0.0f;

	outY = terrain->GetHeightAtWorld(worldX - offX, worldZ - offZ) + offY;
	return true;
}

void HomecEngine::SnapHorseMountToTerrain()
{
	float terrainY = 0.0f;
	if (!TryGetTerrainHeightAtWorld(m_HorseMountPosition.x, m_HorseMountPosition.z, terrainY))
		return;

	const float targetY = terrainY + m_HorseMountPosition.y;
	float previousY = m_HorseMountPosition.y;
	if (m_HorseMountEntity)
	{
		if (auto* tf = m_HorseMountEntity->GetComponent<TransformComponent>())
			previousY = tf->Position.y;
	}

	if (fabsf(previousY - targetY) > 0.001f)
	{
		char dbg[192];
		std::snprintf(dbg, sizeof(dbg),
			"[HorseMount] Terrain snap: y %.3f -> %.3f terrainY=%.3f offsetY=%.3f at x=%.3f z=%.3f\n",
			previousY, targetY, terrainY, m_HorseMountPosition.y,
			m_HorseMountPosition.x, m_HorseMountPosition.z);
		OutputDebugStringA(dbg);
	}

	if (m_HorseMountEntity)
	{
		if (auto* tf = m_HorseMountEntity->GetComponent<TransformComponent>())
			tf->Position.y = targetY;
	}
}

void HomecEngine::ApplyHorseMountRenderOffset()
{
	if (!m_HorseMountEntity || !m_HorseMountModel)
		return;

	auto* rc = m_HorseMountEntity->GetComponent<RenderComponent>();
	if (!rc)
		return;

	const float groundContactY = m_HorseMountModel->GetGroundContactY();
	rc->SetVisualYOffset(-groundContactY * m_HorseMountScale);
}

bool HomecEngine::LoadHorseMountConfig()
{
	m_HorseMountConfigLoaded = true;
	m_HorseMountModelAsset = "Models/horse/horse_white_embeded.fbx";
	m_HorseMountIdleAsset  = "Animations/Horse/horse_idle.fbx";
	m_HorseMountWalkAsset  = "Animations/Horse/horse_walk.fbx";
	m_HorseMountRunAsset   = "Animations/Horse/horse_run.fbx";
	m_HorseMountActiveClip = "idle";
	m_HorseMountPosition   = { 0.0f, 0.0f, 0.0f };
	m_HorseMountRotation   = { 0.0f, 0.0f, 0.0f };
	m_HorseMountScale      = 0.13f;
	m_HorseMountSeatOffset = { 0.0f, 1.1f, -0.1f };
	m_HorseMountSeatRotation = { 0.0f, 0.0f, 0.0f };

	if (!m_MapManager)
		return false;

	const std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty())
		return false;

	const std::filesystem::path path = std::filesystem::path(mapDir) / "horseMount.json";
	std::ifstream in(path);
	if (!in.is_open())
		return false;

	try
	{
		nlohmann::json j;
		in >> j;

		m_HorseMountModelAsset = j.value("horseModel", m_HorseMountModelAsset);
		m_HorseMountIdleAsset  = j.value("idleClip", m_HorseMountIdleAsset);
		m_HorseMountWalkAsset  = j.value("walkClip", m_HorseMountWalkAsset);
		m_HorseMountRunAsset   = j.value("runClip", m_HorseMountRunAsset);
		m_HorseMountActiveClip = j.value("activeClip", m_HorseMountActiveClip);

		if (j.contains("horse"))
		{
			const auto& horse = j["horse"];
			if (horse.contains("position") && horse["position"].is_array() && horse["position"].size() >= 3)
			{
				m_HorseMountPosition = {
					horse["position"][0].get<float>(),
					horse["position"][1].get<float>(),
					horse["position"][2].get<float>()
				};
			}
			if (horse.contains("rotationDeg") && horse["rotationDeg"].is_array() && horse["rotationDeg"].size() >= 3)
			{
				m_HorseMountRotation = {
					DegToRad(horse["rotationDeg"][0].get<float>()),
					DegToRad(horse["rotationDeg"][1].get<float>()),
					DegToRad(horse["rotationDeg"][2].get<float>())
				};
			}
			m_HorseMountScale = horse.value("scale", m_HorseMountScale);
		}

		if (j.contains("rider"))
		{
			const auto& rider = j["rider"];
			if (rider.contains("offset") && rider["offset"].is_array() && rider["offset"].size() >= 3)
			{
				m_HorseMountSeatOffset = {
					rider["offset"][0].get<float>(),
					rider["offset"][1].get<float>(),
					rider["offset"][2].get<float>()
				};
			}
			if (rider.contains("rotationDeg") && rider["rotationDeg"].is_array() && rider["rotationDeg"].size() >= 3)
			{
				m_HorseMountSeatRotation = {
					DegToRad(rider["rotationDeg"][0].get<float>()),
					DegToRad(rider["rotationDeg"][1].get<float>()),
					DegToRad(rider["rotationDeg"][2].get<float>())
				};
			}
		}
	}
	catch (...)
	{
		OutputDebugStringA("[HorseMountEditor] horseMount.json parse hatasi.\n");
		return false;
	}

	OutputDebugStringA(("[HorseMountEditor] Yuklendi: " + path.string() + "\n").c_str());
	return true;
}

void HomecEngine::SaveHorseMountConfig()
{
	if (!m_MapManager)
		return;

	if (m_HorseMountEntity)
	{
		if (auto* tf = m_HorseMountEntity->GetComponent<TransformComponent>())
		{
			m_HorseMountPosition.x = tf->Position.x;
			m_HorseMountPosition.z = tf->Position.z;
			m_HorseMountRotation = tf->Rotation;
			m_HorseMountScale = tf->Scale.x;
		}
	}

	const std::string mapDir = m_MapManager->GetMapDirPath();
	if (mapDir.empty())
		return;

	const std::filesystem::path path = std::filesystem::path(mapDir) / "horseMount.json";
	nlohmann::json j = {
		{"horseModel", m_HorseMountModelAsset},
		{"idleClip", m_HorseMountIdleAsset},
		{"walkClip", m_HorseMountWalkAsset},
		{"runClip", m_HorseMountRunAsset},
		{"activeClip", m_HorseMountActiveClip},
		{"horse", {
			{"position", { m_HorseMountPosition.x, m_HorseMountPosition.y, m_HorseMountPosition.z }},
			{"rotationDeg", { RadToDeg(m_HorseMountRotation.x), RadToDeg(m_HorseMountRotation.y), RadToDeg(m_HorseMountRotation.z) }},
			{"scale", m_HorseMountScale}
		}},
		{"rider", {
			{"offset", { m_HorseMountSeatOffset.x, m_HorseMountSeatOffset.y, m_HorseMountSeatOffset.z }},
			{"rotationDeg", { RadToDeg(m_HorseMountSeatRotation.x), RadToDeg(m_HorseMountSeatRotation.y), RadToDeg(m_HorseMountSeatRotation.z) }}
		}}
	};

	std::ofstream out(path);
	if (!out.is_open())
		return;

	out << j.dump(2);
	OutputDebugStringA(("[HorseMountEditor] Kaydedildi: " + path.string() + "\n").c_str());
}

void HomecEngine::EnsureHorseMountPreview()
{
	if (!m_Scene || !m_Renderer || !m_MapManager)
		return;

	const bool bootstrapState = !m_HorseMountConfigLoaded;
	const bool loadedFromFile = bootstrapState ? LoadHorseMountConfig() : true;

	if (!m_HorseMountModel)
	{
		const std::string assetsPath = m_MapManager->GetAssetsPath();
		if (assetsPath.empty())
			return;

		auto* model = new Renderer::Model();
		if (!model->LoadFromFile(assetsPath + "/" + m_HorseMountModelAsset, m_Renderer->GetDevice()))
		{
			delete model;
			OutputDebugStringA("[HorseMountEditor] Horse modeli yuklenemedi.\n");
			return;
		}

		model->LoadAnimFromFile(assetsPath + "/" + m_HorseMountIdleAsset, "idle");
		model->LoadAnimFromFile(assetsPath + "/" + m_HorseMountWalkAsset, "walk");
		model->LoadAnimFromFile(assetsPath + "/" + m_HorseMountRunAsset,  "run");
		if (!model->HasClip(m_HorseMountActiveClip))
			m_HorseMountActiveClip = "idle";
		model->SetActiveClip(m_HorseMountActiveClip);
		m_HorseMountModel = model;

		if (!loadedFromFile)
		{
			const auto boundsMin = model->GetBoundsMin();
			const auto boundsMax = model->GetBoundsMax();
			const float modelHeight = (boundsMax.y - boundsMin.y) * m_HorseMountScale;
			const float modelDepth  = (boundsMax.z - boundsMin.z) * m_HorseMountScale;
			m_HorseMountSeatOffset = {
				0.0f,
				boundsMin.y * m_HorseMountScale + modelHeight * 0.78f,
				boundsMin.z * m_HorseMountScale + modelDepth * 0.10f
			};
		}
	}

	SnapHorseMountToTerrain();

	if (!m_HorseMountEntity)
	{
		m_HorseMountEntity = new Entity("HorseMountPreview", "EditorMount");
		auto* tf = m_HorseMountEntity->AddComponent<TransformComponent>();
		tf->Position = m_HorseMountPosition;
		tf->Rotation = m_HorseMountRotation;
		tf->Scale    = { m_HorseMountScale, m_HorseMountScale, m_HorseMountScale };

		auto* rc = m_HorseMountEntity->AddComponent<RenderComponent>();
		rc->SetModel(m_HorseMountModel);
		rc->SetNoCull(true);
		ApplyHorseMountRenderOffset();

		m_Scene->AddEntity(m_HorseMountEntity);

		if (!loadedFromFile)
			SnapHorseToPlayer();
	}

	if (m_HorseMountEntity)
	{
		if (auto* tf = m_HorseMountEntity->GetComponent<TransformComponent>())
		{
			tf->Position = m_HorseMountPosition;
			tf->Rotation = m_HorseMountRotation;
			tf->Scale    = { m_HorseMountScale, m_HorseMountScale, m_HorseMountScale };
			ApplyHorseMountRenderOffset();
		}
	}

	SnapHorseMountToTerrain();

	if (m_HorseMountModel)
	{
		if (!m_HorseMountModel->HasClip(m_HorseMountActiveClip))
			m_HorseMountActiveClip = "idle";
		m_HorseMountModel->SetActiveClip(m_HorseMountActiveClip);
	}
}

void HomecEngine::AttachPlayerToHorsePreview()
{
	if (!m_Scene || !m_HorseMountEntity)
		return;

	Entity* player = GetCachedPlayerEntity();
	if (!player)
		return;

	auto* mount = player->GetComponent<MountAttachmentComponent>();
	if (!mount)
		mount = player->AddComponent<MountAttachmentComponent>();

	mount->SetLocalOffset(m_HorseMountSeatOffset);
	mount->SetLocalRotationOffset(m_HorseMountSeatRotation);
	mount->AttachTo(m_HorseMountEntity);
	mount->Update(0.0f);

	if (auto* playerCtrl = player->GetComponent<PlayerController>())
		playerCtrl->Velocity = { 0.0f, 0.0f, 0.0f };
	if (auto* animator = player->GetComponent<CharacterAnimatorComponent>())
		animator->IsMoving = false;

	m_HorseMountAttached = true;
}

void HomecEngine::DetachPlayerFromHorsePreview(bool placePlayerNearHorse)
{
	if (!m_Scene)
	{
		m_HorseMountAttached = false;
		return;
	}

	Entity* player = GetCachedPlayerEntity();
	if (!player)
	{
		m_HorseMountAttached = false;
		return;
	}

	if (auto* mount = player->GetComponent<MountAttachmentComponent>())
		mount->Detach();

	if (placePlayerNearHorse && m_HorseMountEntity)
	{
		auto* horseTf = m_HorseMountEntity->GetComponent<TransformComponent>();
		auto* playerTf = player->GetComponent<TransformComponent>();
		if (horseTf && playerTf)
		{
			const DirectX::XMFLOAT3 dismountOffset = RotateOffsetByTransform(
				{ -0.65f, 0.0f, -1.35f }, horseTf->Rotation);
			playerTf->Position = {
				horseTf->Position.x + dismountOffset.x,
				horseTf->Position.y + 0.15f + dismountOffset.y,
				horseTf->Position.z + dismountOffset.z
			};
			playerTf->Rotation = horseTf->Rotation;
		}
	}

	if (auto* playerCtrl = player->GetComponent<PlayerController>())
		playerCtrl->Velocity = { 0.0f, 0.0f, 0.0f };
	if (auto* animator = player->GetComponent<CharacterAnimatorComponent>())
		animator->IsMoving = false;

	m_HorseMountAttached = false;
}

void HomecEngine::ClearHorseMountPreview(bool placePlayerNearHorse)
{
	m_HorseMountActiveInputField = -1;
	m_HorseMountInputBuffer.clear();
	m_HorseMountPendingChars.clear();
	m_HorseMountPendingBackspace = false;
	m_HorseMountPendingEnter = false;
	m_HorseMountPendingEscape = false;

	DetachPlayerFromHorsePreview(placePlayerNearHorse);

	if (m_HorseMountEntity)
	{
		if (auto* tf = m_HorseMountEntity->GetComponent<TransformComponent>())
		{
			m_HorseMountPosition.x = tf->Position.x;
			m_HorseMountPosition.z = tf->Position.z;
			m_HorseMountRotation = tf->Rotation;
			m_HorseMountScale    = tf->Scale.x;
		}
	}

	if (m_HorseMountEntity && m_Scene)
		m_Scene->RemoveEntity(m_HorseMountEntity);
	m_HorseMountEntity = nullptr;

	if (m_HorseMountModel)
	{
		delete m_HorseMountModel;
		m_HorseMountModel = nullptr;
	}
}

void HomecEngine::SnapHorseToPlayer()
{
	if (!m_Scene || !m_HorseMountEntity)
		return;

	Entity* player = GetCachedPlayerEntity();
	if (!player)
		return;

	auto* playerTf = player->GetComponent<TransformComponent>();
	auto* horseTf = m_HorseMountEntity->GetComponent<TransformComponent>();
	if (!playerTf || !horseTf)
		return;

	m_HorseMountRotation = { 0.0f, playerTf->Rotation.y, 0.0f };
	horseTf->Rotation = m_HorseMountRotation;

	if (m_HorseMountAttached)
	{
		const DirectX::XMFLOAT3 seatWorld = RotateOffsetByTransform(m_HorseMountSeatOffset, horseTf->Rotation);
		horseTf->Position = {
			playerTf->Position.x - seatWorld.x,
			playerTf->Position.y - seatWorld.y,
			playerTf->Position.z - seatWorld.z
		};
	}
	else
	{
		horseTf->Position = playerTf->Position;
	}

	m_HorseMountPosition.x = horseTf->Position.x;
	m_HorseMountPosition.z = horseTf->Position.z;
	SnapHorseMountToTerrain();
}

void HomecEngine::SetPlayerHorseForm(bool enable)
{
	if (!m_Scene || !m_Renderer || !m_MapManager)
		return;

	Entity* player = GetCachedPlayerEntity();
	if (!player)
		return;

	auto* animator = player->GetComponent<CharacterAnimatorComponent>();
	auto* tf       = player->GetComponent<TransformComponent>();
	if (!animator || !tf)
		return;

	const std::string assetsPath = m_MapManager->GetAssetsPath();
	if (assetsPath.empty())
		return;

	auto* device = m_Renderer->GetDevice();

	if (enable)
	{
		if (m_PlayerInHorseForm)
			return;

		// Mevcut karakter olcegini sakla (geri donerken kullanilacak).
		m_PlayerOriginalScale = tf->Scale.x;

		// (c) Gecici horse asseti: Models/horse/horse_white.fbx
		// Tekstürler Models/horse/Textures/ altinda (Horse_White.tif vs.).
		// Animasyonlar henuz mesh skinned olmadigi icin pozu degistirmez;
		// dogru skinned FBX gelene kadar mesh statik kalir.
		const std::string horseModel = assetsPath + "/Models/horse/horse_white_embeded.fbx";
		const std::string horseIdle  = assetsPath + "/Animations/Horse/horse_idle.fbx";
		const std::string horseRun   = assetsPath + "/Animations/Horse/horse_run.fbx";

		auto* model = new Homec::Renderer::Model();
		if (!model->LoadFromFile(horseModel, device))
		{
			delete model;
			OutputDebugStringA("[/horse] Horse modeli yuklenemedi.\n");
			return;
		}

		// Animasyon klipleri: yalnizca horse_1.fbx skinned ise mesh'e etki eder.
		// Mevcut asset'lerle (skinli olmayan mesh) klipler yuklense bile mesh
		// statik kalir. Bu BILINCLI bir geçici durum; dogru skinned FBX
		// eklendigi anda kosma/idle animasyonu otomatik calisir.
		model->LoadAnimFromFile(horseIdle, "idle");
		model->LoadAnimFromFile(horseRun,  "run");
		model->SetActiveClip("idle");

		// horse_white.fbx'in bazi submesh'leri (eyer, gem, vs.) yanlislikla
		// AlphaClip moduna dusebiliyor (texture'da premultiplied alpha vs.).
		// Bu durumda govdenin parcalari yari seffaf gorunur. Tum submesh'leri
		// opaque'a zorlayarak "seffaf at" hatasini engelliyoruz.
		model->ForceAllOpaque(true);

		animator->SwapModel(model, "idle", "run");
		if (auto* modular = player->GetComponent<ModularCharacterComponent>())
			modular->SetBaseModelReference(model);

		// Scale: once horseMount.json'dan oku; bulunamazsa bounds'tan hesapla.
		float horseScale = 0.0f;
		if (m_HorseMountConfigLoaded && m_HorseMountScale > 0.0001f)
		{
			horseScale = m_HorseMountScale;
		}
		else
		{
			// horseMount.json henuz yuklenmemisse okumaya calis
			LoadHorseMountConfig();
			if (m_HorseMountScale > 0.0001f)
				horseScale = m_HorseMountScale;
		}

		// JSON'da gecerli scale bulunamazsa bounds'tan otomatik hesapla
		if (horseScale <= 0.0001f)
		{
			const auto bMin = model->GetBoundsMin();
			const auto bMax = model->GetBoundsMax();
			const float modelHeight = bMax.y - bMin.y;
			const float desiredHeight = 2.4f;
			horseScale = (modelHeight > 0.0001f) ? (desiredHeight / modelHeight) : 0.02f;
			if (horseScale < 0.0001f) horseScale = 0.0001f;
			if (horseScale > 50.0f)   horseScale = 50.0f;
		}

		const auto bMin = model->GetBoundsMin();
		const auto bMax = model->GetBoundsMax();
		const float modelHeight = bMax.y - bMin.y;
		tf->Scale = { horseScale, horseScale, horseScale };

		char dbg[160];
		std::snprintf(dbg, sizeof(dbg),
			"[/horse] modelHeight=%.3f scale=%.6f boundsMin.y=%.3f groundY=%.3f\n",
			modelHeight, horseScale, bMin.y, model->GetGroundContactY());
		OutputDebugStringA(dbg);

		// Modelin pivot'u govdesinde olabilir (FBX'ler sirt/gobek noktasina
		// sabitlenmis olabilir). Bu durumda mesh terrain'in icine gomulur.
		// Visual Y ofseti ile mesh'i yukari kaydirip "ayaklar" zemin
		// seviyesine gelsin — collider/transform etkilenmez, sadece cizim.
		auto* rc = player->GetComponent<RenderComponent>();
		if (rc)
		{
			// horse_white_embeded.fbx pivot'u zaten ayaklarda; ayrica son
			// model loader'da kemiksiz submesh'ler de bone uzayina cekildigi
			// icin GetGroundContactY artik dogru "ayak" Y'sini her zaman
			// veremiyor (kuyruk/yele transformlari outlier yaratabiliyor).
			// Bu durumda eskiden uygulanan -groundContactY * scale ofseti
			// ati havada birakiyor. Visual ofseti sifirlayip ati terrain
			// seviyesinde tutuyoruz.
			rc->SetVisualYOffset(0.0f);
		}

		float terrainY = 0.0f;
		if (TryGetTerrainHeightAtWorld(tf->Position.x, tf->Position.z, terrainY))
		{
			tf->Position.y = terrainY;
			if (auto* playerCtrl = player->GetComponent<PlayerController>())
				playerCtrl->Velocity = { 0.0f, 0.0f, 0.0f };
		}

		m_PlayerInHorseForm = true;
	}
	else
	{
		if (!m_PlayerInHorseForm)
			return;

		const std::string& charName = m_PlayerOriginalCharFolder.empty()
			? std::string("hunter") : m_PlayerOriginalCharFolder;

		std::string basePath;
		std::string idlePath;
		std::string runPath;
		std::string backPath;
		if (!ResolveCharacterBaseAssetPaths(assetsPath, charName, basePath, idlePath, runPath, backPath))
		{
			OutputDebugStringA("[/horse] Karakter base modeli bulunamadi.\n");
			return;
		}

		auto* model = new Homec::Renderer::Model();
		if (!model->LoadFromFile(basePath, device))
		{
			delete model;
			OutputDebugStringA("[/horse] Karakter modeli yuklenemedi.\n");
			return;
		}

		model->LoadAnimFromFile(idlePath, "idle");
		model->LoadAnimFromFile(runPath,  "run");
		model->LoadAnimFromFile(backPath, "backward");
		model->SetActiveClip("idle");

		animator->SwapModel(model, "idle", "run", "backward");
		if (auto* modular = player->GetComponent<ModularCharacterComponent>())
		{
			modular->SetBaseModelReference(model);
			modular->SetAnimationSources(idlePath, runPath, backPath);
		}

		const float restoreScale = (m_PlayerOriginalScale > 0.0f) ? m_PlayerOriginalScale : 0.02f;
		tf->Scale = { restoreScale, restoreScale, restoreScale };

		// Karakter modelinin pivot'u zaten ayak seviyesinde -> ofseti sifirla.
		if (auto* rc = player->GetComponent<RenderComponent>())
			rc->SetVisualYOffset(0.0f);

		m_PlayerInHorseForm = false;
	}
}

void HomecEngine::DrawHorseMountEditorUI()
{
	if (!m_HorseMountEditorOpen || !m_Renderer || !m_UI)
		return;

	static bool s_LClickWasDown = false;
	static bool s_DraggingPanel = false;
	static float s_DragOffsetX = 0.0f;
	static float s_DragOffsetY = 0.0f;

	const bool lDown = Input::IsKeyDown(VK_LBUTTON);
	const bool lJust = lDown && !s_LClickWasDown;
	s_LClickWasDown = lDown;

	const ULONGLONG nowMs = GetTickCount64();
	if (!lDown)
		s_DraggingPanel = false;

	const int mx = Input::MouseScreenX;
	const int my = Input::MouseScreenY;

	const float PW = 472.0f;
	const float PH = 552.0f;
	if (m_HorseMountPanelX < 0.0f || m_HorseMountPanelY < 0.0f)
	{
		m_HorseMountPanelX = m_ViewportW > 0 ? ((float)m_ViewportW - PW) * 0.5f : 560.0f;
		m_HorseMountPanelY = m_ViewportH > 0 ? ((float)m_ViewportH - PH) * 0.5f : 120.0f;
	}

	auto clampPanelPosition = [&]()
	{
		const float minX = 16.0f;
		const float minY = 54.0f;
		float maxX = minX;
		float maxY = minY;
		if (m_ViewportW > 0)
		{
			maxX = (float)m_ViewportW - PW - 16.0f;
			if (maxX < minX)
				maxX = minX;
		}
		if (m_ViewportH > 0)
		{
			maxY = (float)m_ViewportH - PH - 16.0f;
			if (maxY < minY)
				maxY = minY;
		}

		if (m_HorseMountPanelX < minX) m_HorseMountPanelX = minX;
		if (m_HorseMountPanelX > maxX) m_HorseMountPanelX = maxX;
		if (m_HorseMountPanelY < minY) m_HorseMountPanelY = minY;
		if (m_HorseMountPanelY > maxY) m_HorseMountPanelY = maxY;
	};

	clampPanelPosition();

	float PX = m_HorseMountPanelX;
	float PY = m_HorseMountPanelY;

	auto hitRect = [&](float x, float y, float w, float h) -> bool
	{
		return mx >= (int)x && mx < (int)(x + w) && my >= (int)y && my < (int)(y + h);
	};

	enum HorseMountFieldId
	{
		FieldHorsePosX = 0,
		FieldHorsePosY,
		FieldHorsePosZ,
		FieldHorseYaw,
		FieldHorseScale,
		FieldSeatX,
		FieldSeatY,
		FieldSeatZ,
		FieldSeatYaw
	};

	auto clearPendingInput = [&]()
	{
		m_HorseMountPendingChars.clear();
		m_HorseMountPendingBackspace = false;
		m_HorseMountPendingEnter = false;
		m_HorseMountPendingEscape = false;
	};

	auto cancelActiveField = [&]()
	{
		m_HorseMountActiveInputField = -1;
		m_HorseMountInputBuffer.clear();
		clearPendingInput();
	};

	auto commitActiveField = [&]()
	{
		if (m_HorseMountActiveInputField < 0)
		{
			clearPendingInput();
			return;
		}

		float parsedValue = 0.0f;
		if (TryParseHorseMountFloat(m_HorseMountInputBuffer, parsedValue))
		{
			switch (m_HorseMountActiveInputField)
			{
			case FieldHorsePosX: m_HorseMountPosition.x = parsedValue; break;
			case FieldHorsePosY: m_HorseMountPosition.y = parsedValue; break;
			case FieldHorsePosZ: m_HorseMountPosition.z = parsedValue; break;
			case FieldHorseYaw:  m_HorseMountRotation.y = DegToRad(parsedValue); break;
			case FieldHorseScale:
				m_HorseMountScale = std::clamp(parsedValue, 0.00001f, 10.0f);
				break;
			case FieldSeatX:     m_HorseMountSeatOffset.x = parsedValue; break;
			case FieldSeatY:     m_HorseMountSeatOffset.y = parsedValue; break;
			case FieldSeatZ:     m_HorseMountSeatOffset.z = parsedValue; break;
			case FieldSeatYaw:   m_HorseMountSeatRotation.y = DegToRad(parsedValue); break;
			default: break;
			}
		}

		m_HorseMountActiveInputField = -1;
		m_HorseMountInputBuffer.clear();
		clearPendingInput();
	};

	auto beginEditingField = [&](int fieldId, float currentValue, int decimals = 6)
	{
		if (m_HorseMountActiveInputField != fieldId)
		{
			commitActiveField();
			m_HorseMountActiveInputField = fieldId;
			m_HorseMountInputBuffer = FormatHorseMountFloat(currentValue, decimals);
		}
	};

	if (m_HorseMountPendingEscape && m_HorseMountActiveInputField >= 0)
	{
		cancelActiveField();
	}
	else if (m_HorseMountActiveInputField >= 0)
	{
		if (m_HorseMountPendingBackspace && !m_HorseMountInputBuffer.empty())
			m_HorseMountInputBuffer.pop_back();

		for (wchar_t ch : m_HorseMountPendingChars)
		{
			if (ch == L',')
				ch = L'.';

			if (ch >= L'0' && ch <= L'9')
			{
				m_HorseMountInputBuffer.push_back(ch);
				continue;
			}

			if (ch == L'-')
			{
				if (m_HorseMountInputBuffer.empty())
					m_HorseMountInputBuffer.push_back(ch);
				continue;
			}

			if (ch == L'.')
			{
				if (m_HorseMountInputBuffer.find(L'.') == std::wstring::npos)
				{
					if (m_HorseMountInputBuffer.empty() || m_HorseMountInputBuffer == L"-")
						m_HorseMountInputBuffer += L"0";
					m_HorseMountInputBuffer.push_back(L'.');
				}
			}
		}

		if (m_HorseMountPendingEnter)
			commitActiveField();
		else
			clearPendingInput();
	}
	else
	{
		clearPendingInput();
	}

	if (lJust && hitRect(PX + 4.0f, PY, PW - 4.0f, 42.0f))
	{
		s_DraggingPanel = true;
		s_DragOffsetX = (float)mx - PX;
		s_DragOffsetY = (float)my - PY;
	}

	if (s_DraggingPanel && lDown)
	{
		m_HorseMountPanelX = (float)mx - s_DragOffsetX;
		m_HorseMountPanelY = (float)my - s_DragOffsetY;
		clampPanelPosition();
		PX = m_HorseMountPanelX;
		PY = m_HorseMountPanelY;
	}

	m_Renderer->DrawFilledRectUI(PX, PY, PW, PH, 0.045f, 0.038f, 0.026f, 0.96f);
	m_Renderer->DrawRectUI(PX, PY, PW, PH, 0.78f, 0.60f, 0.26f, 0.82f);
	m_Renderer->DrawFilledRectUI(PX, PY, 4.0f, PH, 0.92f, 0.68f, 0.18f, 1.0f);
	m_Renderer->DrawFilledRectUI(PX + 4.0f, PY, PW - 4.0f, 42.0f, 0.10f, 0.08f, 0.04f, 0.98f);
	m_UI->DrawTextElement(L"At Bindirme Editoru", PX + 14.0f, PY + 7.0f, 14.0f, 1.0f, 0.88f, 0.45f);
	m_UI->DrawTextElement(L"Amac: karakteri egerin ustune oturtup dogru offseti kaydetmek.", PX + 14.0f, PY + 23.0f, 10.0f, 0.76f, 0.70f, 0.52f);

	auto drawButton = [&](float x, float y, float w, float h,
	                      const wchar_t* label,
	                      float br, float bg, float bb,
	                      float tr, float tg, float tb,
	                      bool active = false) -> bool
	{
		const bool hovered = hitRect(x, y, w, h);
		const float lift = active ? 0.08f : (hovered ? 0.04f : 0.0f);
		m_Renderer->DrawFilledRectUI(x, y, w, h, br + lift, bg + lift, bb + lift, 0.96f);
		m_Renderer->DrawRectUI(x, y, w, h, tr * 0.9f, tg * 0.9f, tb * 0.9f, active ? 0.95f : 0.72f);
		m_UI->DrawTextElement(label, x + 8.0f, y + 4.0f, 11.0f, tr, tg, tb);
		if (lJust && hovered)
		{
			commitActiveField();
			return true;
		}
		return false;
	};

	bool clickedAnyInput = false;
	auto drawFloatInput = [&](const wchar_t* label, int fieldId, float currentValue,
	                          float rowY, const wchar_t* hint = nullptr, int decimals = 6)
	{
		const float labelX = PX + 18.0f;
		const float boxX = PX + 220.0f;
		const float boxY = rowY - 2.0f;
		const float boxW = 126.0f;
		const float boxH = 22.0f;
		const bool hovered = hitRect(boxX, boxY, boxW, boxH);
		const bool active = m_HorseMountActiveInputField == fieldId;
		if (lJust && hovered)
		{
			beginEditingField(fieldId, currentValue, decimals);
			clickedAnyInput = true;
		}

		const float fillLift = active ? 0.08f : (hovered ? 0.04f : 0.0f);
		m_UI->DrawTextElement(label, labelX, rowY + 1.5f, 11.0f, 0.92f, 0.88f, 0.80f);
		m_Renderer->DrawFilledRectUI(boxX, boxY, boxW, boxH, 0.08f + fillLift, 0.09f + fillLift, 0.11f + fillLift, 0.94f);
		m_Renderer->DrawRectUI(boxX, boxY, boxW, boxH,
			active ? 0.96f : 0.48f,
			active ? 0.78f : 0.44f,
			active ? 0.34f : 0.40f,
			active ? 0.96f : 0.72f);

		std::wstring displayText = active
			? m_HorseMountInputBuffer
			: FormatHorseMountFloat(currentValue, decimals);
		if (displayText.empty())
			displayText = L" ";

		m_UI->DrawTextElement(displayText.c_str(), boxX + 8.0f, rowY + 1.5f, 11.0f, 0.92f, 0.90f, 1.0f);
		if (active && ((nowMs / 450ULL) % 2ULL) == 0ULL)
		{
			const float caretX = boxX + 8.0f + (float)m_HorseMountInputBuffer.size() * 6.0f;
			m_Renderer->DrawFilledRectUI(caretX, boxY + 4.0f, 1.6f, boxH - 8.0f, 1.0f, 0.88f, 0.44f, 0.92f);
		}

		if (hint && hint[0] != L'\0')
			m_UI->DrawTextElement(hint, boxX + boxW + 10.0f, rowY + 2.0f, 9.0f, 0.56f, 0.58f, 0.62f);
	};

	m_Renderer->DrawFilledRectUI(PX + 14.0f, PY + 52.0f, PW - 28.0f, 38.0f, 0.07f, 0.07f, 0.08f, 0.72f);
	m_UI->DrawTextElement(L"1) Ati oyuncuya hizala   2) Koltuk offsetini ayarla   3) Kaydet", PX + 24.0f, PY + 63.0f, 11.0f, 0.90f, 0.84f, 0.72f);

	const float buttonY = PY + 102.0f;
	if (drawButton(PX + 18.0f, buttonY, 116.0f, 24.0f,
		m_HorseMountAttached ? L"Biniciyi Indir" : L"Biniciyi Bagla",
		0.12f, 0.25f, 0.40f, 0.45f, 0.88f, 1.0f))
	{
		if (m_HorseMountAttached)
			DetachPlayerFromHorsePreview(true);
		else
			AttachPlayerToHorsePreview();
	}
	if (drawButton(PX + 144.0f, buttonY, 148.0f, 24.0f,
		L"Ati Oyuncuya Hizala",
		0.22f, 0.18f, 0.08f, 1.0f, 0.86f, 0.45f))
	{
		SnapHorseToPlayer();
	}
	if (drawButton(PX + 302.0f, buttonY, 152.0f, 24.0f,
		L"horseMount.json Kaydet",
		0.08f, 0.22f, 0.08f, 0.45f, 1.0f, 0.45f))
	{
		SaveHorseMountConfig();
	}

	m_UI->DrawTextElement(L"At Animasyonu", PX + 18.0f, PY + 142.0f, 11.0f, 0.94f, 0.84f, 0.60f);
	if (drawButton(PX + 122.0f, PY + 138.0f, 76.0f, 24.0f, L"Idle", 0.10f, 0.10f, 0.16f, 0.9f, 0.9f, m_HorseMountActiveClip == "idle" ? 0.45f : 0.75f, m_HorseMountActiveClip == "idle"))
		m_HorseMountActiveClip = "idle";
	if (drawButton(PX + 208.0f, PY + 138.0f, 76.0f, 24.0f, L"Walk", 0.10f, 0.10f, 0.16f, 0.9f, 0.9f, m_HorseMountActiveClip == "walk" ? 0.45f : 0.75f, m_HorseMountActiveClip == "walk"))
		m_HorseMountActiveClip = "walk";
	if (drawButton(PX + 294.0f, PY + 138.0f, 76.0f, 24.0f, L"Run", 0.10f, 0.10f, 0.16f, 0.9f, 0.9f, m_HorseMountActiveClip == "run" ? 0.45f : 0.75f, m_HorseMountActiveClip == "run"))
		m_HorseMountActiveClip = "run";

	float y = PY + 186.0f;
	m_Renderer->DrawFilledRectUI(PX + 14.0f, y - 8.0f, PW - 28.0f, 148.0f, 0.07f, 0.065f, 0.06f, 0.62f);
	m_UI->DrawTextElement(L"At Ayari", PX + 18.0f, y, 12.0f, 1.0f, 0.88f, 0.55f);
	y += 24.0f;
	drawFloatInput(L"At Konum X", FieldHorsePosX, m_HorseMountPosition.x, y, L"direct"); y += 24.0f;
	drawFloatInput(L"At Y Offset", FieldHorsePosY, m_HorseMountPosition.y, y, L"terrain"); y += 24.0f;
	drawFloatInput(L"At Konum Z", FieldHorsePosZ, m_HorseMountPosition.z, y, L"direct"); y += 24.0f;
	drawFloatInput(L"At Yaw", FieldHorseYaw, RadToDeg(m_HorseMountRotation.y), y, L"deg", 4);
	y += 24.0f;
	drawFloatInput(L"At Scale", FieldHorseScale, m_HorseMountScale, y, L"min 0.00001", 6);

	y += 42.0f;
	m_Renderer->DrawFilledRectUI(PX + 14.0f, y - 8.0f, PW - 28.0f, 148.0f, 0.065f, 0.06f, 0.055f, 0.62f);
	m_UI->DrawTextElement(L"Binici Koltugu", PX + 18.0f, y, 12.0f, 1.0f, 0.88f, 0.55f);
	y += 24.0f;
	drawFloatInput(L"Koltuk X", FieldSeatX, m_HorseMountSeatOffset.x, y, L"direct"); y += 24.0f;
	drawFloatInput(L"Koltuk Y", FieldSeatY, m_HorseMountSeatOffset.y, y, L"direct"); y += 24.0f;
	drawFloatInput(L"Koltuk Z", FieldSeatZ, m_HorseMountSeatOffset.z, y, L"direct"); y += 24.0f;
	drawFloatInput(L"Binici Yaw Ofs", FieldSeatYaw, RadToDeg(m_HorseMountSeatRotation.y), y, L"deg", 4);

	y += 38.0f;

	if (lJust && !clickedAnyInput && m_HorseMountActiveInputField >= 0)
		commitActiveField();

	const wchar_t* status = m_HorseMountAttached
		? L"Durum: canli oyuncu su anda ata bagli"
		: L"Durum: sadece at preview acik";
	m_Renderer->DrawFilledRectUI(PX + 14.0f, y - 4.0f, PW - 28.0f, 44.0f, 0.06f, 0.07f, 0.09f, 0.70f);
	m_UI->DrawTextElement(status, PX + 18.0f, y + 4.0f, 10.8f, 0.72f, 0.86f, 1.0f);
	m_UI->DrawTextElement(L"Basliktan tutup surukleyebilirsin. Kutulara direkt sayi yaz, ENTER ile uygula.", PX + 18.0f, y + 20.0f, 9.8f, 0.68f, 0.66f, 0.58f);

	if (m_HorseMountEntity)
	{
		if (auto* tf = m_HorseMountEntity->GetComponent<TransformComponent>())
		{
			tf->Position = m_HorseMountPosition;
			tf->Rotation = m_HorseMountRotation;
			tf->Scale    = { m_HorseMountScale, m_HorseMountScale, m_HorseMountScale };
			ApplyHorseMountRenderOffset();
		}
	}
	SnapHorseMountToTerrain();
	if (m_HorseMountModel)
		m_HorseMountModel->SetActiveClip(m_HorseMountActiveClip);

	if (Entity* player = m_Scene ? GetCachedPlayerEntity() : nullptr)
	{
		if (auto* mount = player->GetComponent<MountAttachmentComponent>())
		{
			mount->SetLocalOffset(m_HorseMountSeatOffset);
			mount->SetLocalRotationOffset(m_HorseMountSeatRotation);
			if (m_HorseMountAttached)
				mount->Update(0.0f);
		}
	}
}
