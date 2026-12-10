// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/Object.h"
#include "MVVM/ViewModelPtr.h"

#include "OutlinerScriptingObject.generated.h"

namespace UE::Sequencer
{
	class FOutlinerViewModel;
}

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSequencerOutlinerSelectionChanged);

UCLASS(MinimalAPI)
class USequencerOutlinerScriptingObject : public UObject
{
public:

	GENERATED_BODY()

	UPROPERTY(BlueprintAssignable, Category="Sequencer Editor")
	FSequencerOutlinerSelectionChanged OnSelectionChanged;

	SEQUENCERCORE_API void Initialize(UE::Sequencer::TViewModelPtr<UE::Sequencer::FOutlinerViewModel> InOutliner);

	UFUNCTION(BlueprintCallable, Category="Sequencer Editor")
	SEQUENCERCORE_API FSequencerViewModelScriptingStruct GetRootNode() const;

	UFUNCTION(BlueprintCallable, Category="Sequencer Editor")
	SEQUENCERCORE_API TArray<FSequencerViewModelScriptingStruct> GetChildren(FSequencerViewModelScriptingStruct Node, FName TypeName = NAME_None) const;

	UFUNCTION(BlueprintCallable, Category="Sequencer Editor")
	SEQUENCERCORE_API TArray<FSequencerViewModelScriptingStruct> GetSelection() const;

	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API void SetSelection(const TArray<FSequencerViewModelScriptingStruct>& InSelection);

	// Mute
	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API TArray<FSequencerViewModelScriptingStruct> GetMuteNodes();

	/** Mute or unmute each node as the outliner's mute column does: the node when it can be muted, otherwise the inheritable mutable nodes below it. */
	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API void SetMuteNodes(const TArray<FSequencerViewModelScriptingStruct>& InNodes, bool bInMuted);

	// Solo
	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API TArray<FSequencerViewModelScriptingStruct> GetSoloNodes();

	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API void SetSoloNodes(const TArray<FSequencerViewModelScriptingStruct>& InNodes, bool bInSoloed);

	// Deactivated
	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API TArray<FSequencerViewModelScriptingStruct> GetDeactivatedNodes();

	/** Deactivate or reactivate each node as the outliner's deactivate column does: the node when it can be deactivated, otherwise the inheritable deactivatable nodes below it. */
	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API void SetDeactivatedNodes(const TArray<FSequencerViewModelScriptingStruct>& InNodes, bool bInDeactivated);

	// Locked
	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API TArray<FSequencerViewModelScriptingStruct> GetLockedNodes();

	/** Lock or unlock each node and every lockable node below it, as the outliner's lock column does. */
	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API void SetLockedNodes(const TArray<FSequencerViewModelScriptingStruct>& InNodes, bool bInLocked);

	// Pinned
	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API TArray<FSequencerViewModelScriptingStruct> GetPinnedNodes();

	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API void SetPinnedNodes(const TArray<FSequencerViewModelScriptingStruct>& InNodes, bool bInPinned);

	// Expansion
	UFUNCTION(BlueprintCallable, Category = "Sequencer Editor")
	SEQUENCERCORE_API void SetExpansion(const TArray<FSequencerViewModelScriptingStruct>& InNodes, bool bExpanded);

	UFUNCTION(BlueprintPure, Category = "Sequencer Editor")
	SEQUENCERCORE_API bool IsExpanded(FSequencerViewModelScriptingStruct InNode) const;

protected:

	UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::FOutlinerViewModel> WeakOutliner;

private:

	void BroadcastSelectionChanged();
};
