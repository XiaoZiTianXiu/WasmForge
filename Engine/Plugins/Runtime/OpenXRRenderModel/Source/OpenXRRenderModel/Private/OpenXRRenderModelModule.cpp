// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRRenderModelModule.h"
#include "Modules/ModuleManager.h"
#include "OpenXRCore.h"
#include "OpenXRRenderModelExt.h"
#include "OpenXRRenderModelCache.h"
#include "OpenXRRenderModelLoader.h"
#include "OpenXRRenderModelGltfToMesh.h"
#include "Async/Async.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "IMotionController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MotionControllerComponent.h"
#include "PixelFormat.h"
#include "UObject/Package.h"
#include "XRMotionControllerBase.h"
#include "XRTrackingSystemBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenXRRenderModel, Log, All);

// EFlags::RegisterLater: module loads at PostConfigInit, before the UObject system is ready.
// RegisterGCObject manually in PostCreateInstance once it is.
FOpenXRRenderModelModule::FOpenXRRenderModelModule()
	: FGCObject(FGCObject::EFlags::RegisterLater)
{
}
FOpenXRRenderModelModule::~FOpenXRRenderModelModule() = default;

FOpenXRRenderModelModule* FOpenXRRenderModelModule::Get()
{
	return static_cast<FOpenXRRenderModelModule*>(
		FModuleManager::Get().GetModule(FName(TEXT("OpenXRRenderModel"))));
}

void FOpenXRRenderModelModule::UpdateDeviceLocations(XrSession /*InSession*/, XrTime DisplayTime, XrSpace TrackingSpace)
{
	LastDisplayTime   = DisplayTime;
	LastTrackingSpace = TrackingSpace;

	if (DeferredDeviceSpaces.Num() == 0 || TrackingSpace == XR_NULL_HANDLE || DisplayTime == 0)
	{
		return;
	}
	constexpr XrSpaceLocationFlags Required =
		XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
	bool bAnyResolved = false;
	for (auto It = DeferredDeviceSpaces.CreateIterator(); It; ++It)
	{
		const XrSpace DeviceSpace = It.Value();
		if (DeviceSpace == XR_NULL_HANDLE)
		{
			It.RemoveCurrent();
			continue;
		}
		XrSpaceLocation Loc{};
		Loc.type = XR_TYPE_SPACE_LOCATION;
		if (XR_FAILED(xrLocateSpace(DeviceSpace, TrackingSpace, DisplayTime, &Loc)))
		{
			continue;
		}
		if ((Loc.locationFlags & Required) == Required)
		{
			AlreadyBroadcastForKey.Add(It.Key());
			It.RemoveCurrent();
			bAnyResolved = true;
		}
	}
	if (bAnyResolved)
	{
		// Broadcast async: synchronous re-entry into CreateRenderComponent from here would call
		// xrGetActionStatePose while the HMD holds its frame-update lock and deadlock SteamVR.
		AsyncTask(ENamedThreads::GameThread, []()
		{
			FXRTrackingSystemDelegates::OnXRInteractionProfileChanged.Broadcast();
		});
	}
}

void FOpenXRRenderModelModule::EnsureParentMaterialLoaded()
{
	if (ParentPbrMaterial != nullptr)
	{
		return;
	}
	static const TCHAR* Path = TEXT("/OpenXRRenderModel/Materials/M_OpenXRRenderModel_PBR.M_OpenXRRenderModel_PBR");
	UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, Path);
	if (Loaded == nullptr)
	{
		UE_LOG(LogOpenXRRenderModel, Warning,
			TEXT("Failed to load parent PBR material at %s — meshes will fall back to the engine default material."), Path);
		return;
	}
	ParentPbrMaterial = Loaded;
}

void FOpenXRRenderModelModule::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(ParentPbrMaterial);
}

void FOpenXRRenderModelModule::StartupModule()
{
	RegisterOpenXRExtensionModularFeature();
}

bool FOpenXRRenderModelModule::GetOptionalExtensions(TArray<const ANSICHAR*>& OutExtensions)
{
	// XR_EXT_uuid is required on 1.0-base runtimes for XrUuidEXT; no-op on 1.1.
	OutExtensions.Add("XR_EXT_uuid");
	OutExtensions.Add(XR_EXT_RENDER_MODEL_EXTENSION_NAME);
	OutExtensions.Add(XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME);
	return true;
}

void FOpenXRRenderModelModule::ResolveAllPfns(XrInstance InInstance)
{
	// C-style cast avoids C4191 on the function-pointer rvalue; matches OpenXRCore.cpp.
	#define RESOLVE_PFN(Name) \
		do { \
			const XrResult R = xrGetInstanceProcAddr(InInstance, #Name, (PFN_xrVoidFunction*)&Pfns.Name); \
			if (XR_FAILED(R) || !Pfns.Name) { UE_LOG(LogOpenXRRenderModel, Verbose, TEXT("PFN missing: %s"), TEXT(#Name)); } \
		} while(0)

	RESOLVE_PFN(xrCreateRenderModelEXT);
	RESOLVE_PFN(xrDestroyRenderModelEXT);
	RESOLVE_PFN(xrGetRenderModelPropertiesEXT);
	RESOLVE_PFN(xrCreateRenderModelSpaceEXT);
	RESOLVE_PFN(xrCreateRenderModelAssetEXT);
	RESOLVE_PFN(xrDestroyRenderModelAssetEXT);
	RESOLVE_PFN(xrGetRenderModelAssetDataEXT);
	RESOLVE_PFN(xrEnumerateInteractionRenderModelIdsEXT);
	RESOLVE_PFN(xrGetRenderModelPoseTopLevelUserPathEXT);

	#undef RESOLVE_PFN
}

void FOpenXRRenderModelModule::PostCreateInstance(XrInstance InInstance)
{
	Instance = InInstance;
	bIsAvailable = false;

	uint32_t Count = 0;
	if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, 0, &Count, nullptr)) || Count == 0)
	{
		return;
	}
	TArray<XrExtensionProperties> Props;
	Props.SetNum(int32(Count));
	for (auto& P : Props) { P.type = XR_TYPE_EXTENSION_PROPERTIES; }
	if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, Count, &Count, Props.GetData())))
	{
		return;
	}

	bool bRenderModel = false;
	bool bInteractionRenderModel = false;
	for (const auto& P : Props)
	{
		if (FCStringAnsi::Strcmp(P.extensionName, XR_EXT_RENDER_MODEL_EXTENSION_NAME) == 0)              bRenderModel = true;
		if (FCStringAnsi::Strcmp(P.extensionName, XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME) == 0)  bInteractionRenderModel = true;
	}
	if (!bRenderModel || !bInteractionRenderModel)
	{
		UE_LOG(LogOpenXRRenderModel, Display,
			TEXT("Render-model plugin disabled. render_model=%s interaction_render_model=%s"),
			bRenderModel ? TEXT("yes") : TEXT("no"),
			bInteractionRenderModel ? TEXT("yes") : TEXT("no"));
		return;
	}

	ResolveAllPfns(InInstance);
	if (!Pfns.AllResolved())
	{
		UE_LOG(LogOpenXRRenderModel, Display, TEXT("Render-model plugin disabled - at least one PFN failed to resolve."));
		return;
	}

	Loader = MakeUnique<FOpenXRRenderModelLoader>(Pfns);
	Cache  = MakeUnique<FOpenXRRenderModelCache>();

	if (XR_FAILED(xrStringToPath(InInstance, "/user/hand/left",  &LeftHandPath)))  { LeftHandPath  = XR_NULL_PATH; }
	if (XR_FAILED(xrStringToPath(InInstance, "/user/hand/right", &RightHandPath))) { RightHandPath = XR_NULL_PATH; }

	// Pre-load ImageWrapper on the game thread so background PNG decode never races first-time init.
	FModuleManager::Get().LoadModuleChecked<IImageWrapperModule>(FName(TEXT("ImageWrapper")));

	RegisterGCObject();

	bIsAvailable = true;
}

void FOpenXRRenderModelModule::PostCreateSession(XrSession InSession)
{
	Session = InSession;
}

void FOpenXRRenderModelModule::OnDestroySession(XrSession /*InSession*/)
{
	if (Cache)
	{
		Cache->DrainAll();
	}
	// XrSpaces in DeferredDeviceSpaces are owned by OpenXRHMD's tracked-device table — observed, not allocated.
	DeferredDeviceSpaces.Empty();
	AlreadyBroadcastForKey.Empty();
	Session           = XR_NULL_HANDLE;
	LastDisplayTime   = 0;
	LastTrackingSpace = XR_NULL_HANDLE;
}

void FOpenXRRenderModelModule::OnEvent(XrSession /*InSession*/, const XrEventDataBaseHeader* InHeader)
{
	if (!bIsAvailable || !InHeader || !Cache) return;

	if (InHeader->type == XR_TYPE_EVENT_DATA_INTERACTION_RENDER_MODELS_CHANGED_EXT
		|| InHeader->type == XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED)
	{
		// Event payload has no per-device discriminator — drain the whole cache. Evict the
		// retry guard too so a dropped-and-reconnected controller isn't permanently blocked.
		Cache->DrainAll();
		AlreadyBroadcastForKey.Empty();
	}
}

namespace
{
	UMotionControllerComponent* FindMatchingMotionController(AActor* Owner, EControllerHand TargetHand)
	{
		if (!Owner)
		{
			return nullptr;
		}
		TArray<UMotionControllerComponent*, TInlineAllocator<4>> Controllers;
		Owner->GetComponents<UMotionControllerComponent>(Controllers);
		for (UMotionControllerComponent* MC : Controllers)
		{
			if (!MC) continue;
			EControllerHand MCHand;
			if (FXRMotionControllerBase::GetHandEnumForSourceName(MC->GetTrackingMotionSource(), MCHand)
				&& MCHand == TargetHand)
			{
				return MC;
			}
		}
		return nullptr;
	}

	bool QueryMotionSourcePose(FName MotionSource, float WorldToMeters, FTransform& OutPose)
	{
		if (MotionSource.IsNone())
		{
			return false;
		}
		TArray<IMotionController*> MotionControllers = IModularFeatures::Get().GetModularFeatureImplementations<IMotionController>(IMotionController::GetModularFeatureName());
		FRotator Rot = FRotator::ZeroRotator;
		FVector  Pos = FVector::ZeroVector;
		for (IMotionController* IMC : MotionControllers)
		{
			if (!IMC)
			{
				continue;
			}
			// Gate on Tracked: GetControllerOrientationAndPosition's bool only reflects VALID flags,
			// which some runtimes set for an unpicked-up controller and return identity.
			if (IMC->GetControllerTrackingStatus(0, MotionSource) != ETrackingStatus::Tracked)
			{
				continue;
			}
			if (IMC->GetControllerOrientationAndPosition(0, MotionSource, Rot, Pos, WorldToMeters))
			{
				OutPose = FTransform(Rot.Quaternion(), Pos);
				return true;
			}
		}
		return false;
	}

	bool DecodeImageBytesToBgra(const TArray<uint8>& Bytes, int32& OutWidth, int32& OutHeight, TArray64<uint8>& OutRawBgra)
	{
		OutWidth = 0;
		OutHeight = 0;
		OutRawBgra.Reset();
		if (Bytes.Num() == 0)
		{
			return false;
		}

		IImageWrapperModule& ImgModule = FModuleManager::Get().GetModuleChecked<IImageWrapperModule>(FName(TEXT("ImageWrapper")));
		const EImageFormat Format = ImgModule.DetectImageFormat(Bytes.GetData(), Bytes.Num());
		if (Format == EImageFormat::Invalid)
		{
			return false;
		}

		TSharedPtr<IImageWrapper> Wrapper = ImgModule.CreateImageWrapper(Format);
		if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
		{
			return false;
		}

		if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, OutRawBgra))
		{
			return false;
		}

		OutWidth  = Wrapper->GetWidth();
		OutHeight = Wrapper->GetHeight();
		return OutWidth > 0 && OutHeight > 0 && OutRawBgra.Num() >= int64(OutWidth) * OutHeight * 4;
	}

	// Game-thread only (UObject creation + BulkData lock).
	UTexture2D* CreateTransientBgraTexture(const TArray64<uint8>& RawBgra, int32 W, int32 H, const FString& DebugName)
	{
		check(IsInGameThread());
		UTexture2D* Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8,
			MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(),
				*FString::Printf(TEXT("OpenXR_BaseColor_%s"), *DebugName)));
		if (!Tex || !Tex->GetPlatformData() || Tex->GetPlatformData()->Mips.Num() == 0)
		{
			return nullptr;
		}

		FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
		void* Dst = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Dst, RawBgra.GetData(), int64(W) * H * 4);
		Mip.BulkData.Unlock();

		Tex->SRGB = true;
		Tex->CompressionSettings = TC_Default;
		Tex->Filter = TF_Trilinear;
		Tex->AddressX = TA_Wrap;
		Tex->AddressY = TA_Wrap;
		Tex->NeverStream = true;
		Tex->UpdateResource();
		return Tex;
	}
}

UPrimitiveComponent* FOpenXRRenderModelModule::CreateControllerModelComponent(
	XrInstance /*InInstance*/, XrPath InteractionProfile, XrPath DevicePath, XrSpace DeviceSpace,
	AActor* Owner, EObjectFlags Flags)
{
	if (!bIsAvailable || Session == XR_NULL_HANDLE || !Cache || !Loader)
	{
		return nullptr;
	}

	EControllerHand TargetHand = EControllerHand::ControllerHand_Count;
	if (LeftHandPath  != XR_NULL_PATH && DevicePath == LeftHandPath)  TargetHand = EControllerHand::Left;
	else if (RightHandPath != XR_NULL_PATH && DevicePath == RightHandPath) TargetHand = EControllerHand::Right;

	UMotionControllerComponent* TargetMC = (TargetHand != EControllerHand::ControllerHand_Count)
		? FindMatchingMotionController(Owner, TargetHand) : nullptr;
	const FName TargetMotionSource = TargetMC ? TargetMC->GetTrackingMotionSource() : NAME_None;

	const FOpenXRRenderModelCacheKey Key{ InteractionProfile, DevicePath, TargetMotionSource };

	auto MakeMeshComponent = [&](UStaticMesh* Mesh) -> UPrimitiveComponent*
	{
		const FName N = MakeUniqueObjectName(Owner, UStaticMeshComponent::StaticClass(),
			TEXT("OpenXRRenderModelMesh"));
		UStaticMeshComponent* MC = NewObject<UStaticMeshComponent>(Owner, N, Flags);
		MC->SetStaticMesh(Mesh);
		return MC;
	};

	if (const FOpenXRRenderModelCacheValue* Hit = Cache->Find(Key))
	{
		if (Hit->Mesh)
		{
			return MakeMeshComponent(Hit->Mesh);
		}
		return nullptr;
	}

	TArray<FOpenXRRenderModelAsset> Assets;
	const XrResult R = Loader->ResolveAndLoadGltfsForDevice(
		Session, InteractionProfile, DevicePath, Assets);

	auto DestroyAssetHandles = [this](TArray<FOpenXRRenderModelAsset>& InAssets)
	{
		// Spec order: spaces before originating handles.
		for (FOpenXRRenderModelAsset& A : InAssets)
		{
			if (A.ModelSpace != XR_NULL_HANDLE)
			{
				xrDestroySpace(A.ModelSpace);
				A.ModelSpace = XR_NULL_HANDLE;
			}
		}
		for (FOpenXRRenderModelAsset& A : InAssets)
		{
			if (A.ModelHandle != XR_NULL_HANDLE && Pfns.xrDestroyRenderModelEXT)
			{
				Pfns.xrDestroyRenderModelEXT(A.ModelHandle);
				A.ModelHandle = XR_NULL_HANDLE;
			}
		}
	};

	if (XR_FAILED(R) || Assets.Num() == 0)
	{
		DestroyAssetHandles(Assets);
		// Cache permanently for non-recoverable outcomes so the next viz refresh skips the
		// enumerate/load walk:
		//   - GLTF_REQUIRED: the runtime advertises a glTF extension we don't support.
		//   - XR_SUCCESS with zero assets: the runtime has no model for this device path.
		// Leave transient XR_FAILED codes uncached — the loader's contract says those are
		// recoverable, retry on the next refresh.
		const bool bPermanentFailure =
			R == XR_ERROR_RENDER_MODEL_GLTF_EXTENSION_REQUIRED_EXT
			|| (XR_SUCCEEDED(R) && Assets.Num() == 0);
		if (bPermanentFailure)
		{
			FOpenXRRenderModelCacheValue Negative;
			Negative.bIsNegative = true;
			Cache->Add(Key, MoveTemp(Negative));
		}
		return nullptr;
	}

	const XrUuid PrimaryCacheId = Assets[0].CacheId;

	const float WorldToMeters =
		(Owner && Owner->GetWorld() && Owner->GetWorld()->GetWorldSettings())
			? Owner->GetWorld()->GetWorldSettings()->WorldToMeters
			: 100.0f;

	// Bake against the same source the parent MC tracks so mesh.world == xrLocateSpace(ModelSpace)
	// per spec, regardless of which source the user attached the viz component under.
	FTransform MCInTracking_Ue = FTransform::Identity;
	bool bHaveMCPose = false;
	if (InteractionProfile != XR_NULL_PATH && !TargetMotionSource.IsNone()
		&& TargetHand != EControllerHand::ControllerHand_Count)
	{
		EControllerHand SourceHand = EControllerHand::ControllerHand_Count;
		const bool bSourceMapsToHand =
			FXRMotionControllerBase::GetHandEnumForSourceName(TargetMotionSource, SourceHand);

		// If we can classify the source's hand and it doesn't match the device, abort — would
		// otherwise compose two unrelated controller frames into the offset.
		if (bSourceMapsToHand && SourceHand != TargetHand)
		{
			UE_LOG(LogOpenXRRenderModel, Warning,
				TEXT("MC '%s' MotionSource '%s' maps to %s hand but device is %s — bake aborted."),
				TargetMC ? *TargetMC->GetName() : TEXT("<none>"),
				*TargetMotionSource.ToString(),
				SourceHand   == EControllerHand::Left ? TEXT("Left") : TEXT("Right"),
				TargetHand   == EControllerHand::Left ? TEXT("Left") : TEXT("Right"));
		}
		else if (QueryMotionSourcePose(TargetMotionSource, WorldToMeters, MCInTracking_Ue))
		{
			bHaveMCPose = true;
		}
	}

	TArray<OpenXRRenderModel::FGlbInput, TInlineAllocator<8>> Inputs;
	Inputs.Reserve(Assets.Num());
	int32 ValidOffsetCount = 0;
	for (const FOpenXRRenderModelAsset& A : Assets)
	{
		OpenXRRenderModel::FGlbInput& In = Inputs.Emplace_GetRef();
		In.Gltf      = A.Gltf;
		In.DebugName = A.DebugName;

		In.UeOffset = FTransform::Identity;
		if (bHaveMCPose && A.ModelSpace != XR_NULL_HANDLE
			&& LastTrackingSpace != XR_NULL_HANDLE && LastDisplayTime != 0)
		{
			XrSpaceLocation Loc{};
			Loc.type = XR_TYPE_SPACE_LOCATION;
			if (XR_SUCCEEDED(xrLocateSpace(A.ModelSpace, LastTrackingSpace, LastDisplayTime, &Loc)))
			{
				// Require TRACKED, not just VALID — a set-down controller can flag VALID with
				// stale near-identity pose, which would bake into a permanently-wrong offset.
				constexpr XrSpaceLocationFlags Required =
					XR_SPACE_LOCATION_ORIENTATION_VALID_BIT   | XR_SPACE_LOCATION_POSITION_VALID_BIT
					| XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
				if ((Loc.locationFlags & Required) == Required)
				{
					const FTransform ModelInTracking_Ue = ToFTransform(Loc.pose, WorldToMeters);
					In.UeOffset = ModelInTracking_Ue * MCInTracking_Ue.Inverse();
					++ValidOffsetCount;
				}
			}
		}
	}

	// Defer (return null-mesh, NOT nullptr) when offsets unresolved: a nullptr return falls
	// through to the FBX fallback which then locks RefreshMesh into a short-circuit that
	// blocks our broadcast retry. AlreadyBroadcastForKey breaks the loop if the post-broadcast
	// retry still can't resolve.
	if (DeviceSpace != XR_NULL_HANDLE && ValidOffsetCount < Assets.Num())
	{
		DestroyAssetHandles(Assets);
		if (AlreadyBroadcastForKey.Contains(Key))
		{
			UE_LOG(LogOpenXRRenderModel, Warning,
				TEXT("Render model for dev=%llx still can't resolve offsets after device became tracked (MC='%s', poseValid=%s). Giving up — check the Owner has a UMotionControllerComponent for this hand with a MotionSource OpenXR understands."),
				uint64(DevicePath),
				TargetMC ? *TargetMC->GetName() : TEXT("<none>"),
				bHaveMCPose ? TEXT("yes") : TEXT("no"));
		}
		else
		{
			DeferredDeviceSpaces.Add(Key, DeviceSpace);
		}
		return MakeMeshComponent(nullptr);
	}

	const FString CompositeDebugName = FString::Printf(TEXT("dev_%llx_prof_%llx_x%d"),
		uint64(DevicePath), uint64(InteractionProfile), Assets.Num());

	TArray<OpenXRRenderModel::FGltfMaterialDesc> MaterialDescs;
	UStaticMesh* Built = OpenXRRenderModel::BuildCompositeTransientStaticMesh(Inputs, CompositeDebugName, MaterialDescs);

	DestroyAssetHandles(Assets);

	if (!Built)
	{
		FOpenXRRenderModelCacheValue Negative;
		Negative.CacheId     = PrimaryCacheId;
		Negative.bIsNegative = true;
		Cache->Add(Key, MoveTemp(Negative));
		return nullptr;
	}

	// MIDs are outered to the static mesh, so they're rooted as long as the mesh is.
	EnsureParentMaterialLoaded();
	if (ParentPbrMaterial != nullptr && MaterialDescs.Num() > 0)
	{
		TArray<FStaticMaterial>& SMs = Built->GetStaticMaterials();
		const int32 Count = FMath::Min(SMs.Num(), MaterialDescs.Num());
		if (SMs.Num() != MaterialDescs.Num())
		{
			UE_LOG(LogOpenXRRenderModel, Warning,
				TEXT("Material descriptor count (%d) != StaticMaterials slot count (%d) for '%s'. Binding the first %d slots only."),
				MaterialDescs.Num(), SMs.Num(), *CompositeDebugName, Count);
		}
		for (int32 i = 0; i < Count; ++i)
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(ParentPbrMaterial, Built);
			if (MID == nullptr)
			{
				continue;
			}
			const OpenXRRenderModel::FGltfMaterialDesc& Desc = MaterialDescs[i];
			MID->SetVectorParameterValue(TEXT("BaseColor"),     Desc.BaseColor);
			MID->SetScalarParameterValue(TEXT("Metallic"),      Desc.Metallic);
			MID->SetScalarParameterValue(TEXT("Roughness"),     Desc.Roughness);
			MID->SetVectorParameterValue(TEXT("EmissiveColor"), Desc.Emissive);
			SMs[i].MaterialInterface = MID;

			// Decode off the game thread — synchronous PNG decode stalls per texture.
			if (Desc.BaseColorTextureBytes.Num() > 0)
			{
				TArray<uint8>                            BytesCopy = Desc.BaseColorTextureBytes;
				FString                                  SlotNameCopy = Desc.SlotName.ToString();
				TWeakObjectPtr<UMaterialInstanceDynamic> MIDWeak = MID;
				TWeakObjectPtr<UStaticMesh>              BuiltWeak = Built;

				Async(EAsyncExecution::ThreadPool,
					[BytesCopy = MoveTemp(BytesCopy), SlotNameCopy = MoveTemp(SlotNameCopy), MIDWeak, BuiltWeak]() mutable
					{
						int32 W = 0, H = 0;
						TArray64<uint8> RawBgra;
						if (!DecodeImageBytesToBgra(BytesCopy, W, H, RawBgra))
						{
							UE_LOG(LogOpenXRRenderModel, Warning,
								TEXT("Base-color decode failed for slot '%s'"), *SlotNameCopy);
							return;
						}
						AsyncTask(ENamedThreads::GameThread,
							[RawBgra = MoveTemp(RawBgra), W, H, SlotNameCopy = MoveTemp(SlotNameCopy), MIDWeak, BuiltWeak]()
							{
								UMaterialInstanceDynamic* MIDStrong = MIDWeak.Get();
								UStaticMesh*              BuiltStrong = BuiltWeak.Get();
								if (!MIDStrong || !BuiltStrong)
								{
									return;
								}
								UTexture2D* Tex = CreateTransientBgraTexture(RawBgra, W, H, SlotNameCopy);
								if (!Tex)
								{
									return;
								}
								MIDStrong->SetTextureParameterValue(TEXT("BaseColorTexture"), Tex);
							});
					});
			}
		}
	}

	FOpenXRRenderModelCacheValue Value;
	Value.Mesh    = Built;
	Value.CacheId = PrimaryCacheId;
	Cache->Add(Key, MoveTemp(Value));

	DeferredDeviceSpaces.Remove(Key);

	return MakeMeshComponent(Built);
}

void FOpenXRRenderModelModule::ShutdownModule()
{
	// Unregister the modular feature first so no further OpenXRHMD callbacks land mid-teardown.
	UnregisterOpenXRExtensionModularFeature();

	if (Cache)
	{
		Cache->DrainAll();
	}
	Cache.Reset();
	Loader.Reset();

	// Drop the GC handle WITHOUT dereferencing: by here the plugin content package may be
	// unmounted, leaving the handle's slot freed in FUObjectArray.
	UnregisterGCObject();
	ParentPbrMaterial = nullptr;
	DeferredDeviceSpaces.Empty();
	AlreadyBroadcastForKey.Empty();
	Pfns = {};

	bIsAvailable      = false;
	Instance          = XR_NULL_HANDLE;
	Session           = XR_NULL_HANDLE;
	LastDisplayTime   = 0;
	LastTrackingSpace = XR_NULL_HANDLE;
	LeftHandPath      = XR_NULL_PATH;
	RightHandPath     = XR_NULL_PATH;
}

IMPLEMENT_MODULE(FOpenXRRenderModelModule, OpenXRRenderModel)
