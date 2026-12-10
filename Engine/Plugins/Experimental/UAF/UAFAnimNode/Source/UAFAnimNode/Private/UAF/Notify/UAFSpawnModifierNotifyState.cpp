// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Notify/UAFSpawnModifierNotifyState.h"

#include "Animation/AnimSequenceBase.h"
#include "UAF/Notify/UAFNotifyAssetInfo.h"
#include "UAF/Notify/UAFSpawnModifierNotifyHandler.h"
#include "UObject/UObjectThreadContext.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFSpawnModifierNotifyState)

UUAFSpawnModifierNotifyState::UUAFSpawnModifierNotifyState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Handler = GetMutableDefault<UUAFSpawnModifierNotifyHandler>();

#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(110, 150, 200, 255);
#endif
}

TInstancedStruct<UE::UAF::FUAFNotifyInjectedModifierDesc> UUAFSpawnModifierNotifyState::MakeModifierNodeDesc(const FUAFNotifyPayload& InPayload) const
{
	checkf(false, TEXT("Did not implement node desc creation"));
	return TInstancedStruct<UE::UAF::FUAFNotifyInjectedModifierDesc>();
}

#if WITH_EDITOR
void UUAFSpawnModifierNotifyState::OnAnimNotifyCreatedInEditor(FAnimNotifyEvent& ContainingAnimNotifyEvent)
{
	Super::OnAnimNotifyCreatedInEditor(ContainingAnimNotifyEvent);

	// The event is already in the asset's notifies here, so the scan finds this state.
	UpdateOwnerNotifyAssetInfo();
	ListenToOwnerNotifyChanges();
}

void UUAFSpawnModifierNotifyState::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// The details panel edits this object through a copy of its notify event, and reports nothing to the asset for a tag change.
	UpdateOwnerNotifyAssetInfo();
}

void UUAFSpawnModifierNotifyState::PostEditUndo()
{
	Super::PostEditUndo();

	UpdateOwnerNotifyAssetInfo();
}

void UUAFSpawnModifierNotifyState::PostLoad()
{
	Super::PostLoad();

	ListenToOwnerNotifyChanges();
}

void UUAFSpawnModifierNotifyState::ListenToOwnerNotifyChanges()
{
	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		return;
	}

	// The asset reports every change to its notifies here: an add, a removal or a move, from the notify panel or from a script.
	// A state that was removed stays bound until it is collected, which is how the removal of the last one is seen.
	if (UAnimSequenceBase* Asset = Cast<UAnimSequenceBase>(GetOuter()))
	{
		Asset->UnregisterOnNotifyChanged(this);
		Asset->RegisterOnNotifyChanged(UAnimSequenceBase::FOnNotifyChanged::CreateUObject(this, &UUAFSpawnModifierNotifyState::UpdateOwnerNotifyAssetInfo));
	}
}

void UUAFSpawnModifierNotifyState::UpdateOwnerNotifyAssetInfo()
{
	// An asset refreshes its notifies while it loads. That is not an edit, and the flag it was saved with stands.
	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) || FUObjectThreadContext::Get().IsRoutingPostLoad)
	{
		return;
	}

	if (UAnimSequenceBase* Asset = Cast<UAnimSequenceBase>(GetOuter()))
	{
		UE::UAF::Notify::UpdateNotifyAssetInfo(*Asset);
	}
}
#endif
