// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Notify/UAFAnimNotify.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/Notify/UAFNotifyInjectedModifierDesc.h"
#include "UAFSpawnModifierNotifyState.generated.h"

struct FUAFNotifyPayload;

#define UE_API UAFANIMNODE_API

/**
 * Base for immediate notifies that spawn a modifier node injected at a site.
 * The site is the authored one tagged with SiteTag, or with no SiteTag, the implicit site created with the player that fires it.
 */
UCLASS(MinimalAPI, Abstract, Blueprintable, Const, hidecategories=Object, collapsecategories)
class UUAFSpawnModifierNotifyState : public UUAFAnimNotifyState
{
	GENERATED_BODY()

public:
	UE_API UUAFSpawnModifierNotifyState(const FObjectInitializer& ObjectInitializer);

	/**
	 * Builds the desc of the modifier spawned for this span.
	 * Only a modifier with a FUAFNotifyInjectedModifierDesc can be injected.
	 * Provided payload should not be captured like any other payload, instead bake any info needed into the desc.
	 */
	UE_API virtual TInstancedStruct<UE::UAF::FUAFNotifyInjectedModifierDesc> MakeModifierNodeDesc(const FUAFNotifyPayload& InPayload) const;

#if WITH_EDITOR
	//~ Begin UObject Interface
	UE_API virtual void PostLoad() override;
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	UE_API virtual void PostEditUndo() override;
	//~ End UObject Interface

	//~ Begin UAnimNotifyState Interface
	UE_API virtual void OnAnimNotifyCreatedInEditor(FAnimNotifyEvent& ContainingAnimNotifyEvent) override;
	//~ End UAnimNotifyState Interface
#endif

	// Tag of the authored injection site to add our modifier at.
	// Empty means the site created with the player that fires this notify; an authored site never takes an untagged request.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Injection")
	FGameplayTag SiteTag;

#if WITH_EDITOR
private:
	// Listens to the notify changes of the owning asset, which the notify panel and the scripting library both report.
	void ListenToOwnerNotifyChanges();

	// Rewrites the UUAFNotifyAssetInfo of the owning asset.
	void UpdateOwnerNotifyAssetInfo();
#endif
};

#undef UE_API
