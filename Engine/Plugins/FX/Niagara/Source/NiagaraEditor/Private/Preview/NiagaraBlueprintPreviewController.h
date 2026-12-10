// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UObject/GCObject.h"
#include "UObject/WeakObjectPtr.h"
#include "Templates/SharedPointer.h"

class AActor;
class FAdvancedPreviewScene;
class UClass;
class UNiagaraSystem;
class UObject;
class UWorld;

class FNiagaraBlueprintPreviewController : public FGCObject
{
public:
	DECLARE_MULTICAST_DELEGATE(FOnSpawnedActorChanged)

	explicit FNiagaraBlueprintPreviewController(UNiagaraSystem* InSystem);
	virtual ~FNiagaraBlueprintPreviewController() override;

	TSharedPtr<FAdvancedPreviewScene> GetPreviewScene() const { return PreviewScene; }
	AActor* GetSpawnedActor() const { return SpawnedActor; }
	UNiagaraSystem* GetEditedSystem() const { return SystemWeak.Get(); }

	UClass* GetPreviewClass() const;
	void SetPreviewClass(UClass* NewClass);

	void Reset();

	bool IsPlaying() const { return bPlaying; }
	void SetPlaying(bool bInPlaying) { bPlaying = bInPlaying; }

	FOnSpawnedActorChanged& OnSpawnedActorChanged() { return SpawnedActorChangedDelegate; }

	//~ FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FNiagaraBlueprintPreviewController"); }

private:
	void SpawnActorInternal();
	void DestroyActorInternal();
	void RequestDeferredReset();

	void HandleBlueprintCompiled();
	void HandleObjectsReplaced(const TMap<UObject*, UObject*>& Map);

	TWeakObjectPtr<UNiagaraSystem> SystemWeak;
	TSharedPtr<FAdvancedPreviewScene> PreviewScene;

	TObjectPtr<AActor> SpawnedActor = nullptr;

	FDelegateHandle BPCompiledHandle;
	FDelegateHandle ObjectsReplacedHandle;
	FTSTicker::FDelegateHandle DeferredResetHandle;

	bool bPlaying = true;
	bool bSpawning = false;
	bool bResetPending = false;

	FOnSpawnedActorChanged SpawnedActorChangedDelegate;
};
