// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineComponentLocator.h"
#include "Containers/Map.h"
#include "Delegates/IDelegateInstance.h"
#include "Containers/Array.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/GCObject.h"

class AActor;
class UObject;
class UWorld;
class UClass;
class USkeletalMeshComponent;
class USkeletalMesh;

namespace UE::AnimGenOffline
{
	class FAnimGenOfflinePreparationWorld;
	/** Constructs an editor preview from class defaults and preserves its authored collision policy. */
	ANIMGENOFFLINE_API AActor* SpawnCharacterBlueprintDefaults(UWorld& World, UClass& ActorClass, FText& OutError);
	enum class EAnimGenOfflinePreparationState : uint8
	{
		Ready,
		Pending,
		Unsupported,
		Failed,
	};

	struct ANIMGENOFFLINE_API FAnimGenOfflineCharacterMeshChoice
	{
		FAnimGenOfflineComponentLocator Locator;
		FText Label;
		FText Error;
		bool bCanGenerate = false;
	};

	/** Inspects Blueprint class defaults or an existing actor to select its animation mesh. */
	class ANIMGENOFFLINE_API FAnimGenOfflinePreparedCharacter : public FGCObject
	{
	public:
		FAnimGenOfflinePreparedCharacter();
		~FAnimGenOfflinePreparedCharacter();
		bool Prepare(const FAnimGenOfflineCharacterSettings& Settings);
		bool PrepareExisting(AActor& LiveActor, const FAnimGenOfflineCharacterSettings& Settings);
		const FAnimGenOfflineCharacterSettings& GetSettings() const;
		uint64 GetPreparationRevision() const;
		virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
		virtual FString GetReferencerName() const override;
		void Refresh();
		void Cancel();
		AActor* GetActor() const;
		EAnimGenOfflinePreparationState GetState() const;
		const FText& GetError() const;
		const TArray<TSharedPtr<FAnimGenOfflineCharacterMeshChoice>>& GetMeshChoices() const;
		FAnimGenOfflineComponentLocator GetUnambiguousMainMesh() const;
		/** Recommends a generation target by automatic retarget chain coverage, bone overlap, and attachment role, returning empty for tied candidates. */
		FAnimGenOfflineComponentLocator GetRecommendedMainMesh(USkeletalMesh* GenerationMesh) const;
		static void InspectMeshes(AActor& Actor, TArray<TSharedPtr<FAnimGenOfflineCharacterMeshChoice>>& OutChoices);

	private:
		bool BeginPreparation(AActor& PreparedActor, const FAnimGenOfflineCharacterSettings& Settings);
		void OnObjectsReplaced(const TMap<UObject*, UObject*>& ReplacementObjects);
		FAnimGenOfflineCharacterSettings PreparationSettings;
		FDelegateHandle ObjectsReplacedHandle;
		uint64 PreparationRevision = 0;
		TUniquePtr<FAnimGenOfflinePreparationWorld> PreviewScene;
		TWeakObjectPtr<AActor> Actor;
		EAnimGenOfflinePreparationState State = EAnimGenOfflinePreparationState::Failed;
		FText Error;
		TArray<TSharedPtr<FAnimGenOfflineCharacterMeshChoice>> MeshChoices;
	};
}
