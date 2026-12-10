// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindSubsystem.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "DynamicWindData.h"
#include "DynamicWindProvider.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTargetVolume.h"
#include "RenderingThread.h"
#include "ScenePrivate.h"
#include "SceneInterface.h"
#include "UObject/UObjectIterator.h"

namespace
{
	constexpr float DefaultForceTurbulence = 1.0f;
	constexpr float MaxForceTurbulence = 100.0f;

	TAutoConsoleVariable<bool> CVarDynamicWindEnable(
		TEXT("DynamicWind.Enable"),
		true,
		TEXT("Whether or not to enable the dynamic wind subsystem"),
		ECVF_RenderThreadSafe | ECVF_ReadOnly);

	TAutoConsoleVariable<bool> CVarDynamicWindEnableForceSimulation(
		TEXT("DynamicWind.Force.Enable"),
		true,
		TEXT("Whether to register the dynamic wind subsystem's component delegates and run ")
		TEXT("the force / push-capsule simulation pipeline. Read-only because the delegates ")
		TEXT("are bound at subsystem PostInitialize and not torn down later."),
		ECVF_ReadOnly);
}

//
// Subsystem lifecycle
//

bool UDynamicWindSubsystem::IsEnabled()
{
	return CVarDynamicWindEnable.GetValueOnAnyThread();
}

bool UDynamicWindSubsystem::IsForceSimulationEnabled()
{
	return CVarDynamicWindEnableForceSimulation.GetValueOnAnyThread();
}

bool UDynamicWindSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!IsEnabled())
	{
		return false;
	}

	if (const UWorld* World = Cast<UWorld>(Outer))
	{
		if (World->GetFeatureLevel() < ERHIFeatureLevel::SM6)
		{
			return false;
		}
	}

	return true;
}

void UDynamicWindSubsystem::PostInitialize()
{
	Super::PostInitialize();

	if (UWorld* World = GetWorld())
	{
		CreateTransformProvider(*World);
	}

	const UWorld* World = GetWorld();
	const bool bShouldRegisterDelegates = World != nullptr && CVarDynamicWindEnableForceSimulation.GetValueOnGameThread();

	if (bShouldRegisterDelegates)
	{
		OnRegisteredHandle               = UInstancedSkinnedMeshComponent::OnRegistered.AddUObject(this, &UDynamicWindSubsystem::OnComponentRegistered);
		OnUnregisteredHandle             = UInstancedSkinnedMeshComponent::OnUnregistered.AddUObject(this, &UDynamicWindSubsystem::OnComponentUnregistered);
		OnTransformProviderChangedHandle = UInstancedSkinnedMeshComponent::OnTransformProviderChanged.AddUObject(this, &UDynamicWindSubsystem::OnComponentSetTransformProvider);

		for (TObjectIterator<UInstancedSkinnedMeshComponent> It; It; ++It)
		{
			if (It->GetWorld() != World)
			{
				continue;
			}
			OnComponentRegistered(*It);
		}
	}

	// A destroyed owner leaves no callback behind, so stale registrations are collected here. Blueprint
	// reinstancing on recompile is the common case.
	OnPostGarbageCollectHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddUObject(
		this, &UDynamicWindSubsystem::SweepStaleExternalVolumes);

#if WITH_EDITOR
	OnPreRecreateScene = FWorldDelegates::OnPreRecreateScene.AddLambda(
		[this](UWorld* InWorld)
		{
			if (InWorld == GetWorld())
			{
				ReleaseTransformProvider();
			}
		});

	OnPostRecreateScene = FWorldDelegates::OnPostRecreateScene.AddLambda(
		[this](UWorld* InWorld)
		{
			if (InWorld == GetWorld())
			{
				CreateTransformProvider(*InWorld);
			}
		});
#endif
}

bool UDynamicWindSubsystem::IsTickable() const
{
	if (!PendingForceReleases.IsEmpty())
	{
		return true;
	}

	return false;
}

bool UDynamicWindSubsystem::IsTickableInEditor() const
{
	return IsTickable();
}

TStatId UDynamicWindSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDynamicWindSubsystem, STATGROUP_Tickables);
}

void UDynamicWindSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const double CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	bool bForcesChanged = false;
	for (TMap<FDynamicWindForceHandle, double>::TIterator It(PendingForceReleases); It; ++It)
	{
		if (CurrentTime >= It.Value())
		{
			const FDynamicWindForceHandle Handle = It.Key();
			It.RemoveCurrent();
			bForcesChanged |= RemoveForce(Handle);
		}
	}
	if (bForcesChanged)
	{
		PushForcesToProvider();
	}
}

void UDynamicWindSubsystem::PreDeinitialize()
{
	if (OnRegisteredHandle.IsValid())
	{
		UInstancedSkinnedMeshComponent::OnRegistered.Remove(OnRegisteredHandle);
		OnRegisteredHandle.Reset();
	}

	if (OnUnregisteredHandle.IsValid())
	{
		UInstancedSkinnedMeshComponent::OnUnregistered.Remove(OnUnregisteredHandle);
		OnUnregisteredHandle.Reset();
	}

	if (OnTransformProviderChangedHandle.IsValid())
	{
		UInstancedSkinnedMeshComponent::OnTransformProviderChanged.Remove(OnTransformProviderChangedHandle);
		OnTransformProviderChangedHandle.Reset();
	}

	if (OnPostGarbageCollectHandle.IsValid())
	{
		FCoreUObjectDelegates::GetPostGarbageCollect().Remove(OnPostGarbageCollectHandle);
		OnPostGarbageCollectHandle.Reset();
	}

	Forces.Reset();
	PendingForceReleases.Reset();
	PushCapsules.Reset();
	ExternalVolumes.Reset();
	ReferencedVolumeTextures.Reset();
	ComponentToAssetId.Reset();

	ReleaseTransformProvider();

#if WITH_EDITOR
	if (OnPreRecreateScene.IsValid())
	{
		FWorldDelegates::OnPreRecreateScene.Remove(OnPreRecreateScene);
		OnPreRecreateScene.Reset();
	}

	if (OnPostRecreateScene.IsValid())
	{
		FWorldDelegates::OnPostRecreateScene.Remove(OnPostRecreateScene);
		OnPostRecreateScene.Reset();
	}
#endif

	Super::PreDeinitialize();
}

//
// Wind parameters
//

float UDynamicWindSubsystem::GetBlendedWindAmplitude() const
{
	return TransformProvider.IsValid() ? TransformProvider->GetBlendedWindAmplitude() : 0.0f;
}

void UDynamicWindSubsystem::UpdateWindParameters(const FDynamicWindParameters& Parameters)
{
	if (!TransformProvider.IsValid())
	{
		return;
	}

	ENQUEUE_RENDER_COMMAND(DynamicWindUpdateParameters)(
		[Provider = TransformProvider, Parameters](FRHICommandListImmediate&)
		{
			Provider->UpdateParameters(Parameters);
		});
}

//
// Component lifecycle
//

static uint32 GetComponentAssetUniqueId(const UInstancedSkinnedMeshComponent* Component)
{
	const USkinnedAsset* SkinnedAsset = Component ? Component->GetSkinnedAsset() : nullptr;
	return SkinnedAsset ? SkinnedAsset->GetUniqueID() : 0;
}

void UDynamicWindSubsystem::SendAddComponentId(uint32 AssetUniqueId, FPrimitiveComponentId ComponentId)
{
	if (!TransformProvider.IsValid() || AssetUniqueId == 0u)
	{
		return;
	}
	ENQUEUE_RENDER_COMMAND(DynamicWindAddComponentId)(
		[Provider = TransformProvider, AssetUniqueId, ComponentId](FRHICommandListImmediate&)
		{
			Provider->AddComponentId(AssetUniqueId, ComponentId);
		});
}

void UDynamicWindSubsystem::SendRemoveComponentId(uint32 AssetUniqueId, FPrimitiveComponentId ComponentId)
{
	if (!TransformProvider.IsValid() || AssetUniqueId == 0u)
	{
		return;
	}
	ENQUEUE_RENDER_COMMAND(DynamicWindRemoveComponentId)(
		[Provider = TransformProvider, AssetUniqueId, ComponentId](FRHICommandListImmediate&)
		{
			Provider->RemoveComponentId(AssetUniqueId, ComponentId);
		});
}

void UDynamicWindSubsystem::OnComponentRegistered(UInstancedSkinnedMeshComponent* Component)
{
	if (!IsValid(Component) || Component->GetWorld() != GetWorld())
	{
		return;
	}

	if (!Cast<UDynamicWindData>(Component->GetTransformProvider()))
	{
		return;
	}

	const uint32 AssetUniqueId = GetComponentAssetUniqueId(Component);
	if (AssetUniqueId == 0u)
	{
		return;
	}

	ComponentToAssetId.Add(Component, AssetUniqueId);
	SendAddComponentId(AssetUniqueId, Component->GetPrimitiveSceneId());
}

void UDynamicWindSubsystem::OnComponentUnregistered(UInstancedSkinnedMeshComponent* Component)
{
	if (!Component)
	{
		return;
	}

	uint32 RegisteredAssetId = 0u;
	if (ComponentToAssetId.RemoveAndCopyValue(Component, RegisteredAssetId))
	{
		SendRemoveComponentId(RegisteredAssetId, Component->GetPrimitiveSceneId());
	}
}

void UDynamicWindSubsystem::OnComponentSetTransformProvider(UInstancedSkinnedMeshComponent* Component, UTransformProviderData* NewProvider)
{
	if (!IsValid(Component) || Component->GetWorld() != GetWorld())
	{
		return;
	}

	// Drop any prior registration regardless of what changed.
	OnComponentUnregistered(Component);

	if (Cast<UDynamicWindData>(NewProvider))
	{
		OnComponentRegistered(Component);
	}
}

//
// Forces
//

void UDynamicWindSubsystem::PushForcesToProvider()
{
	if (!TransformProvider.IsValid())
	{
		return;
	}

	TArray<FDynamicWindForceSourceDesc> Snapshot;
	Snapshot.Reserve(Forces.Num());
	for (TSparseArray<FForceSlot>::TConstIterator It(Forces); It; ++It)
	{
		const FDynamicWindForceParameters& Src = It->Data;
		FDynamicWindForceSourceDesc& SourceDesc = Snapshot.AddDefaulted_GetRef();
		SourceDesc.SourceId = (uint64(It->Generation) << 32u) | uint32(It.GetIndex());
		SourceDesc.HistorySampleCount = uint32(FMath::Clamp(Src.PropagationHistorySamples, 0, 255));
		SourceDesc.EventStrength = FMath::Max(Src.Strength, 0.0f);
		SourceDesc.PropagationSpeed = UE::DynamicWind::ClampPropagationSpeed(Src.PropagationSpeed);
		SourceDesc.PropagationCompression = FMath::Max(Src.PropagationCompression, 0.0f);
		const bool bEventOnly = Src.BaseStrengthMode == EDynamicWindBaseStrengthMode::EventOnly;
		FDynamicWindForce& Dst = SourceDesc.Force;
		Dst.Origin       = FVector3f(Src.Origin);
		Dst.Strength     = bEventOnly ? 0.0f : Src.Strength;
		Dst.Radius       = Src.Radius;
		Dst.TemporalEventOffset = 0u;
		Dst.TemporalEventCount = 0u;
		Dst.Reserved0 = 0.0f;
		Dst.HalfHeight = Src.Basis == EDynamicWindForceBasis::Cone
			? 0.0f
			: FMath::Max(Src.HalfHeight, 0.0f);
		SetForceFalloffAndLobe(Dst, FMath::Clamp(Src.FalloffPower, 0.0f, 4.0f), 0.0f);
		const float TurbulenceScale = FMath::IsFinite(Src.TurbulenceScale)
			? FMath::Clamp(Src.TurbulenceScale, 0.0f, MaxForceTurbulence)
			: DefaultForceTurbulence;
		const float TurbulenceRate = FMath::IsFinite(Src.TurbulenceRate)
			? FMath::Clamp(Src.TurbulenceRate, 0.0f, MaxForceTurbulence)
			: DefaultForceTurbulence;
		SetForceTurbulence(Dst, TurbulenceScale, TurbulenceRate);
		Dst.LobeDirection = FVector3f(Src.LobeDirection.GetSafeNormal());

		SetForceBasis(Dst, uint32(Src.Basis));

		Dst.LobeAmount = (Src.Basis == EDynamicWindForceBasis::Radial)
			? FMath::Clamp(Src.LobeAmount, 0.0f, 1.0f)
			: FMath::Max(Src.SwirlCoreRadius, 1.0f);
		if (Src.Basis == EDynamicWindForceBasis::Cone)
		{
			Dst.LobeAmount = FMath::DegreesToRadians(FMath::Clamp(Src.ConeAngleDegrees, 1.0f, 89.0f));
		}
	}

	ENQUEUE_RENDER_COMMAND(DynamicWindUpdateForces)(
		[Provider = TransformProvider, Snap = MoveTemp(Snapshot)](FRHICommandListImmediate&) mutable
		{
			Provider->SetForces(MoveTemp(Snap));
		});
}

FDynamicWindForceHandle UDynamicWindSubsystem::RegisterForce(const FDynamicWindForceParameters& Params)
{
	FForceSlot Slot;
	Slot.Data = Params;
	Slot.Generation = NextSlotGeneration++;
	const int32 Index = Forces.Emplace(MoveTemp(Slot));
	PushForcesToProvider();
	return FDynamicWindForceHandle(Index, Forces[Index].Generation);
}

void UDynamicWindSubsystem::UpdateForce(FDynamicWindForceHandle Handle, const FDynamicWindForceParameters& Params)
{
	if (!Forces.IsValidIndex(Handle.Index) || Forces[Handle.Index].Generation != Handle.Generation)
	{
		return;
	}
	Forces[Handle.Index].Data = Params;
	PushForcesToProvider();
}

void UDynamicWindSubsystem::EmitTemporalEvent(
	FDynamicWindForceHandle Handle,
	const FDynamicWindTemporalEventParameters& Event)
{
	if (!TransformProvider.IsValid()
		|| !Forces.IsValidIndex(Handle.Index)
		|| Forces[Handle.Index].Generation != Handle.Generation)
	{
		return;
	}

	const uint64 SourceId = (uint64(Handle.Generation) << 32u) | uint32(Handle.Index);
	ENQUEUE_RENDER_COMMAND(DynamicWindEmitTemporalEvent)(
		[Provider = TransformProvider, SourceId, Event](FRHICommandListImmediate&)
		{
			Provider->EmitTemporalEvent(SourceId, Event);
		});
}

bool UDynamicWindSubsystem::RemoveForce(FDynamicWindForceHandle Handle)
{
	if (!Forces.IsValidIndex(Handle.Index) || Forces[Handle.Index].Generation != Handle.Generation)
	{
		return false;
	}
	Forces.RemoveAt(Handle.Index);
	return true;
}

void UDynamicWindSubsystem::ReleaseForce(FDynamicWindForceHandle Handle)
{
	PendingForceReleases.Remove(Handle);
	if (RemoveForce(Handle))
	{
		PushForcesToProvider();
	}
}

void UDynamicWindSubsystem::QueueForceRelease(FDynamicWindForceHandle Handle)
{
	if (!Forces.IsValidIndex(Handle.Index) || Forces[Handle.Index].Generation != Handle.Generation)
	{
		return;
	}

	const double CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	PendingForceReleases.Add(Handle, CurrentTime + 0.25);
}

bool UDynamicWindSubsystem::CancelForceRelease(FDynamicWindForceHandle Handle)
{
	if (!Forces.IsValidIndex(Handle.Index) || Forces[Handle.Index].Generation != Handle.Generation)
	{
		return false;
	}

	return PendingForceReleases.Remove(Handle) > 0;
}

//
// Push capsules
//

void UDynamicWindSubsystem::PushCapsulesToProvider()
{
	if (!TransformProvider.IsValid())
	{
		return;
	}

	TArray<FDynamicWindPushCapsule> Snapshot;
	Snapshot.Reserve(PushCapsules.Num());
	for (TSparseArray<FPushCapsuleSlot>::TConstIterator It(PushCapsules); It; ++It)
	{
		const FDynamicWindPushCapsuleParameters& Src = It->Data;
		FDynamicWindPushCapsule& Dst = Snapshot.AddDefaulted_GetRef();
		Dst.A                  = FVector3f(Src.A);
		Dst.B                  = FVector3f(Src.B);
		Dst.Radius             = Src.Radius;
		Dst.Strength           = Src.Strength;
		Dst.PenetrationFalloff = Src.PenetrationFalloff;
	}

	ENQUEUE_RENDER_COMMAND(DynamicWindUpdatePushCapsules)(
		[Provider = TransformProvider, Snap = MoveTemp(Snapshot)](FRHICommandListImmediate&) mutable
		{
			Provider->SetPushCapsules(MoveTemp(Snap));
		});
}

FDynamicWindPushCapsuleHandle UDynamicWindSubsystem::RegisterPushCapsule(const FDynamicWindPushCapsuleParameters& Params)
{
	FPushCapsuleSlot Slot;
	Slot.Data = Params;
	Slot.Generation = NextSlotGeneration++;
	const int32 Index = PushCapsules.Emplace(MoveTemp(Slot));
	PushCapsulesToProvider();
	return FDynamicWindPushCapsuleHandle(Index, PushCapsules[Index].Generation);
}

void UDynamicWindSubsystem::UpdatePushCapsule(FDynamicWindPushCapsuleHandle Handle, const FDynamicWindPushCapsuleParameters& Params)
{
	if (!PushCapsules.IsValidIndex(Handle.Index) || PushCapsules[Handle.Index].Generation != Handle.Generation)
	{
		return;
	}
	PushCapsules[Handle.Index].Data = Params;
	PushCapsulesToProvider();
}

void UDynamicWindSubsystem::ReleasePushCapsule(FDynamicWindPushCapsuleHandle Handle)
{
	if (!PushCapsules.IsValidIndex(Handle.Index) || PushCapsules[Handle.Index].Generation != Handle.Generation)
	{
		return;
	}
	PushCapsules.RemoveAt(Handle.Index);
	PushCapsulesToProvider();
}

//
// External volumes
//

void UDynamicWindSubsystem::SetExternalVolumeSlotData(FExternalVolumeSlot& Slot, const FDynamicWindSimulationVolumeParameters& Params)
{
	if (Slot.Data.VolumeTexture != Params.VolumeTexture)
	{
		if (Slot.Data.VolumeTexture != nullptr)
		{
			ReferencedVolumeTextures.RemoveSingleSwap(Slot.Data.VolumeTexture);
		}
		if (Params.VolumeTexture != nullptr)
		{
			ReferencedVolumeTextures.Add(Params.VolumeTexture);
		}
	}

	Slot.Data = Params;

	// A zero size along any axis makes the transform singular.
	auto NonDegenerateAxis = [](double Size)
	{
		return FMath::Abs(Size) < UE_KINDA_SMALL_NUMBER ? UE_KINDA_SMALL_NUMBER : Size;
	};

	FTransform VolumeUVToWorld = Params.VolumeUVToWorld;
	const FVector Size = VolumeUVToWorld.GetScale3D();
	VolumeUVToWorld.SetScale3D(FVector(
		NonDegenerateAxis(Size.X),
		NonDegenerateAxis(Size.Y),
		NonDegenerateAxis(Size.Z)));

	// Texture space is what the volume is addressed in, so the authored transform needs no remap.
	Slot.VolumeUVToWorld = FMatrix44f(VolumeUVToWorld.ToMatrixWithScale());
	Slot.WorldToVolumeUV = FMatrix44f(VolumeUVToWorld.ToInverseMatrixWithScale());
}

void UDynamicWindSubsystem::ReleaseExternalVolumeSlotData(FExternalVolumeSlot& Slot)
{
	if (Slot.Data.VolumeTexture != nullptr)
	{
		ReferencedVolumeTextures.RemoveSingleSwap(Slot.Data.VolumeTexture);
	}
}

void UDynamicWindSubsystem::PushExternalVolumesToProvider()
{
	if (!TransformProvider.IsValid())
	{
		return;
	}

	TArray<FDynamicWindExternalVolumeDesc> Snapshot;
	Snapshot.Reserve(ExternalVolumes.Num());
	for (TSparseArray<FExternalVolumeSlot>::TConstIterator It(ExternalVolumes); It; ++It)
	{
		if (!It->Data.VolumeTexture)
		{
			continue;
		}

		FDynamicWindExternalVolumeDesc& Destination = Snapshot.AddDefaulted_GetRef();

		// Re-fetched rather than cached: the resource is replaced whenever the render target is reinitialised.
		Destination.Resource = It->Data.VolumeTexture->GameThread_GetRenderTargetResource();
		Destination.VolumeUVToWorld = It->VolumeUVToWorld;
		Destination.WorldToVolumeUV = It->WorldToVolumeUV;
		Destination.VelocityToMeters = It->Data.VelocityToMeters;
	}

	ENQUEUE_RENDER_COMMAND(DynamicWindUpdateExternalVolumes)(
		[Provider = TransformProvider, Snapshot = MoveTemp(Snapshot)](FRHICommandListImmediate&) mutable
		{
			Provider->SetExternalVolumes(MoveTemp(Snapshot));
		});
}

void UDynamicWindSubsystem::SweepStaleExternalVolumes()
{
	bool bRemovedAny = false;

	for (TSparseArray<FExternalVolumeSlot>::TIterator It(ExternalVolumes); It; ++It)
	{
		// An explicitly null owner opted out of scoping, so only a resolved-but-dead owner frees the slot.
		if (!It->Owner.IsExplicitlyNull() && !It->Owner.IsValid())
		{
			ReleaseExternalVolumeSlotData(*It);
			It.RemoveCurrent();
			bRemovedAny = true;
		}
	}

	if (bRemovedAny)
	{
		PushExternalVolumesToProvider();
	}
}

FDynamicWindSimulationVolumeHandle UDynamicWindSubsystem::RegisterExternalVolume(
	const FDynamicWindSimulationVolumeParameters& Params, const UObject* Owner)
{
	FExternalVolumeSlot Slot;
	Slot.Generation = NextSlotGeneration++;
	Slot.Owner = Owner;
	const int32 Index = ExternalVolumes.Emplace(MoveTemp(Slot));
	SetExternalVolumeSlotData(ExternalVolumes[Index], Params);
	PushExternalVolumesToProvider();
	return FDynamicWindSimulationVolumeHandle(Index, ExternalVolumes[Index].Generation);
}

void UDynamicWindSubsystem::UpdateExternalVolume(FDynamicWindSimulationVolumeHandle Handle, const FDynamicWindSimulationVolumeParameters& Params)
{
	if (!ExternalVolumes.IsValidIndex(Handle.Index) || ExternalVolumes[Handle.Index].Generation != Handle.Generation)
	{
		return;
	}
	SetExternalVolumeSlotData(ExternalVolumes[Handle.Index], Params);
	PushExternalVolumesToProvider();
}

void UDynamicWindSubsystem::ReleaseExternalVolume(FDynamicWindSimulationVolumeHandle Handle)
{
	if (!ExternalVolumes.IsValidIndex(Handle.Index) || ExternalVolumes[Handle.Index].Generation != Handle.Generation)
	{
		return;
	}

	FExternalVolumeSlot& Slot = ExternalVolumes[Handle.Index];
	ReleaseExternalVolumeSlotData(Slot);
	ExternalVolumes.RemoveAt(Handle.Index);
	PushExternalVolumesToProvider();
}

//
// TransformProvider lifecycle
//

void UDynamicWindSubsystem::CreateTransformProvider(UWorld& World)
{
	if (FSceneInterface* Scene = World.Scene)
	{
		if (FScene* RenderScene = Scene->GetRenderScene())
		{
			TransformProvider = MakeShared<FDynamicWindTransformProvider, ESPMode::ThreadSafe>(*RenderScene);

			ENQUEUE_RENDER_COMMAND(RegisterDynamicWindProvider)(
				[ProviderToRegister = TransformProvider](FRHICommandListImmediate&)
				{
					ProviderToRegister->Register();
				});

			// A new provider starts with nothing, and registrations only push on change, so anything registered
			// before this point (or before a scene recreate) has to be re-sent now or it stays dropped.
			PushForcesToProvider();
			PushCapsulesToProvider();
			PushExternalVolumesToProvider();
		}
	}
}

void UDynamicWindSubsystem::ReleaseTransformProvider()
{
	if (TransformProvider.IsValid())
	{
		ENQUEUE_RENDER_COMMAND(UnregisterAndDestroyDynamicWindProvider)(
			[ProviderToDestroy = MoveTemp(TransformProvider)](FRHICommandListImmediate&) mutable
			{
				ProviderToDestroy->Unregister();
				ProviderToDestroy.Reset();
			});
	}
}