// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CascadeRuntimeModule.h"
#include "CascadeFunctionLibrary.h"
#if WITH_EDITOR
#include "EditorSupportDelegates.h"
#endif
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Evaluation/MovieSceneParticleParameterTemplate.h"
#include "FXCommon.h"
#include "FXSystem.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "ParticleHelper.h"
#include "Particles/FXSystemPrivate.h"
#include "Particles/ParticleEventManager.h"
#include "Particles/ParticleSystemComponent.h"
#include "Particles/ParticleSystemManager.h"
#include "UObject/UObjectIterator.h"

extern CASCADERUNTIME_API bool GIsAllowingParticles;

#if WITH_EDITOR
void DrawParticleSystemHelpers(const FSceneView* View, FPrimitiveDrawInterface* PDI);
#endif

void FCascadeRuntimeModule::StartupModule()
{
	using FSpawnAtLocationPtr = UParticleSystemComponent* (*)(const UObject*, UParticleSystem*, FVector, FRotator, FVector, bool, EPSCPoolMethod, bool);
	using FSpawnAttachedPtr = UParticleSystemComponent* (*)(UParticleSystem*, USceneComponent*, FName, FVector, FRotator, FVector, EAttachLocation::Type, bool, EPSCPoolMethod, bool);

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	UGameplayStatics::SetEmitterCallbacksInternal(
		static_cast<FSpawnAtLocationPtr>(&UCascadeFunctionLibrary::SpawnEmitterAtLocation),
		static_cast<FSpawnAttachedPtr>(&UCascadeFunctionLibrary::SpawnEmitterAttached));
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddStatic(&FParticleSystemWorldManager::OnStartup);
	EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddStatic(&FParticleSystemWorldManager::OnShutdown);

	FFXSystemInterface::RegisterDefaultFXSystem(FCreateDefaultFXSystemDelegate::CreateStatic(
		[](ERHIFeatureLevel::Type InFeatureLevel, EShaderPlatform InShaderPlatform, FGPUSortManager* InGPUSortManager) -> FFXSystemInterface*
		{
			return new FFXSystem(InFeatureLevel, InShaderPlatform, InGPUSortManager);
		}));
	bRegisteredDefaultFXSystem = true;

	WorldInitializedActorsHandle = FWorldDelegates::OnWorldInitializedActors.AddLambda(
		[](const UWorld::FActorsInitializedParams& Params)
		{
			UWorld* World = Params.World;
			if (!World || World->GetNetMode() == NM_DedicatedServer || !GEngine || GEngine->ParticleEventManagerClassPath.IsEmpty())
			{
				return;
			}

			FParticleSystemWorldManager* PSCWorldManager = FParticleSystemWorldManager::Get(World);
			if (!PSCWorldManager || PSCWorldManager->GetMyParticleEventManager() != nullptr)
			{
				return;
			}

			UObject* Object = StaticLoadObject(UClass::StaticClass(), nullptr, *GEngine->ParticleEventManagerClassPath, nullptr, LOAD_NoWarn, nullptr);
			if (!Object)
			{
				return;
			}

			TSubclassOf<AParticleEventManager> ParticleEventManagerClass = Cast<UClass>(Object);
			if (!ParticleEventManagerClass)
			{
				return;
			}

			FActorSpawnParameters SpawnParameters;
			SpawnParameters.Owner = World->GetWorldSettings();
			SpawnParameters.ObjectFlags |= RF_Transient;
			PSCWorldManager->SetMyParticleEventManager(World->SpawnActor<AParticleEventManager>(ParticleEventManagerClass, SpawnParameters));
		});

	KillParticlesHandle = UGameViewportClient::OnKillParticlesRequested().AddLambda(
		[]()
		{
			for (TObjectIterator<UParticleSystemComponent> It; It; ++It)
			{
				UParticleSystemComponent* ParticleSystemComponent = *It;
				ParticleSystemComponent->DeactivateSystem();
				ParticleSystemComponent->KillParticlesForced();
			}
			GIsAllowingParticles = false;
		}
	);

#if STATS
	UpdateParticleMemoryStatsHandle = FEngineFXDelegates::OnUpdateParticleMemoryStats.AddStatic(&FParticleMemoryStatManager::UpdateStats);
#endif

#if WITH_EDITOR
	FXSystemRefreshNeededHandle = FEditorSupportDelegates::OnFXSystemRefreshNeeded.AddLambda(
		[]()
		{
			for (TObjectIterator<UParticleSystemComponent> It(/*AdditionalExclusionFlags = */RF_ClassDefaultObject, /*InInternalExclusionFlags = */EInternalObjectFlags::Garbage); It; ++It)
			{
				It->bIsViewRelevanceDirty = true;
			}
		});

	DrawFXSystemHelpersHandle = FEngineFXDelegates::OnDrawFXSystemHelpers.AddStatic(&DrawParticleSystemHelpers);
#endif

	GMovieSceneCacheParticleParametersDelegate.BindLambda(
		[](UObject* BoundObject, FMovieSceneParticleParameterSnapshot& OutSnapshot)
		{
			UParticleSystemComponent* ParticleSystemComponent = Cast<UParticleSystemComponent>(BoundObject);
			if (!ParticleSystemComponent)
			{
				return;
			}

			for (const FParticleSysParam& Param : ParticleSystemComponent->GetAsyncInstanceParameters())
			{
				switch (Param.ParamType)
				{
				case PSPT_Scalar:
					OutSnapshot.Scalars.Emplace(Param.Name, Param.Scalar);
					break;
				case PSPT_Vector:
					OutSnapshot.Vectors.Emplace(Param.Name, Param.Vector);
					break;
				case PSPT_Color:
					OutSnapshot.Colors.Emplace(Param.Name, Param.Color);
					break;
				default:
					break;
				}
			}
		});
	bBoundCacheParticleParametersDelegate = true;
}

void FCascadeRuntimeModule::ShutdownModule()
{
	if (bRegisteredDefaultFXSystem)
	{
		FFXSystemInterface::UnregisterDefaultFXSystem();
		bRegisteredDefaultFXSystem = false;
	}

	if (bBoundCacheParticleParametersDelegate)
	{
		GMovieSceneCacheParticleParametersDelegate.Unbind();
		bBoundCacheParticleParametersDelegate = false;
	}

	FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
	FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
	FWorldDelegates::OnWorldInitializedActors.Remove(WorldInitializedActorsHandle);
	UGameViewportClient::OnKillParticlesRequested().Remove(KillParticlesHandle);
#if STATS
	FEngineFXDelegates::OnUpdateParticleMemoryStats.Remove(UpdateParticleMemoryStatsHandle);
#endif

#if WITH_EDITOR
	FEditorSupportDelegates::OnFXSystemRefreshNeeded.Remove(FXSystemRefreshNeededHandle);
	FEngineFXDelegates::OnDrawFXSystemHelpers.Remove(DrawFXSystemHelpersHandle);
#endif

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	UGameplayStatics::SetEmitterCallbacksInternal(nullptr, nullptr);
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

IMPLEMENT_MODULE(FCascadeRuntimeModule, CascadeRuntime);
