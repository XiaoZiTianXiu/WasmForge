// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/GeometrySelectionManager.h"
#include "CoreGlobals.h" // for GIsTransacting
#include "Engine/Engine.h"
#include "Selection/DynamicMeshSelector.h"
#include "Selection/ToolSelectionUtil.h"
#include "Selection/SelectionEditInteractiveCommand.h"
#include "InteractiveToolsContext.h"
#include "InteractiveToolManager.h"
#include "ToolContextInterfaces.h"
#include "ToolDataVisualizer.h"
#include "Selections/GeometrySelectionUtil.h"
#include "Util/ColorConstants.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GeometrySelectionManager)



using namespace UE::Geometry;


#define LOCTEXT_NAMESPACE "UGeometrySelectionManager"


void UGeometrySelectionManager::Initialize( UInteractiveToolsContext* ToolsContextIn, IToolsContextTransactionsAPI* TransactionsAPIIn )
{
	ToolsContext = ToolsContextIn;
	TransactionsAPI = TransactionsAPIIn;

	OnSelectionModified.AddUObject(this, &UGeometrySelectionManager::HandleSelectionModified);
}

void UGeometrySelectionManager::RegisterSelectorFactory(TUniquePtr<IGeometrySelectorFactory> Factory)
{
	Factories.Add(MoveTemp(Factory));
	ResetTargetCache();
}

void UGeometrySelectionManager::UnregisterSelectorFactories()
{
	Factories.Empty();
	ResetTargetCache();
}

void UGeometrySelectionManager::Shutdown()
{
	DiscardSavedSelection();
	OnSelectionModified.Clear();
	ToolsContext = nullptr;
	TransactionsAPI = nullptr;

	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		SleepOrShutdownTarget(Target, false);
	}

	ResetTargetCache();
	ActiveTargetReferences.Reset();
	ActiveTargetMap.Reset();
}

bool UGeometrySelectionManager::HasBeenShutDown() const
{
	return (ToolsContext == nullptr);
}


class FGeometrySelectionManager_SelectionTypeChange : public FToolCommandChange
{
public:
	EGeometryElementType FromElementType = EGeometryElementType::Face;
	EGeometryElementType ToElementType = EGeometryElementType::Face;

	UGeometrySelectionManager::EMeshTopologyMode FromTopologyMode = UGeometrySelectionManager::EMeshTopologyMode::None;
	UGeometrySelectionManager::EMeshTopologyMode ToTopologyMode = UGeometrySelectionManager::EMeshTopologyMode::None;

	/** Makes the change to the object */
	virtual void Apply(UObject* Object) override
	{
		UGeometrySelectionManager* GeoSelectionManager = CastChecked<UGeometrySelectionManager>(Object);

		if (FromTopologyMode != ToTopologyMode)
		{
			GeoSelectionManager->SetMeshTopologyModeInternal(ToTopologyMode);
		}
		
		if (FromElementType != ToElementType)
		{
			GeoSelectionManager->SetSelectionElementTypeInternal(ToElementType);
		}
	}

	/** Reverts change to the object */
	virtual void Revert(UObject* Object) override
	{
		UGeometrySelectionManager* GeoSelectionManager = CastChecked<UGeometrySelectionManager>(Object);

		if (FromTopologyMode != ToTopologyMode)
		{
			GeoSelectionManager->SetMeshTopologyModeInternal(FromTopologyMode);
		}
		
		if (FromElementType != ToElementType)
		{
			GeoSelectionManager->SetSelectionElementTypeInternal(FromElementType);
		}
	}

	/** Describes this change (for debugging) */
	virtual FString ToString() const override { return TEXT("FGeometrySelectionManager_SelectionTypeChange"); }

	virtual bool HasExpired(UObject* Object) const override
	{
		UGeometrySelectionManager* Manager = Cast<UGeometrySelectionManager>(Object);
		return (Manager == nullptr || IsValid(Manager) == false || Manager->HasBeenShutDown());
	}
};



void UGeometrySelectionManager::SetSelectionElementTypeInternal(EGeometryElementType NewElementType)
{
	if (SelectionElementType != NewElementType)
	{
		SelectionElementType = NewElementType;

		for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
		{
			Target->Selection.ElementType = SelectionElementType;
			bool bEnableTopologyFilter = (Target->Selection.TopologyType == EGeometryTopologyType::Polygroup && Target->Selection.ElementType != EGeometryElementType::Vertex);
			Target->SelectionEditor->UpdateQueryConfig(GetCurrentSelectionQueryConfig(), bEnableTopologyFilter);
		}

		ResetClickedElements();
		MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::All);
		ClearSelectionPreview();
	}
}


void UGeometrySelectionManager::SetSelectionElementType(EGeometryElementType NewElementType)
{
	if (SelectionElementType != NewElementType)
	{
		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("ChangeElementType", "Selection Type"));

		if (HasSelection())
		{
			ClearSelection();
		}

		// We have to undo/redo the change to the selection type because if we want to 'undo' this later and restore
		// the current selection, we need the active element type to be correct. Note that it goes *after* the Clear
		// so that when we undo, we change to the correct type before we restore
		TUniquePtr<FGeometrySelectionManager_SelectionTypeChange> TypeChange = MakeUnique<FGeometrySelectionManager_SelectionTypeChange>();
		TypeChange->FromElementType = SelectionElementType;
		TypeChange->ToElementType = NewElementType;
		TypeChange->FromTopologyMode = TypeChange->ToTopologyMode = MeshTopologyMode;		// no-op
		GetTransactionsAPI()->AppendChange(this, MoveTemp(TypeChange), LOCTEXT("ChangeElementType", "Selection Type"));

		SetSelectionElementTypeInternal(NewElementType);

		GetTransactionsAPI()->EndUndoTransaction();
	}
}




void UGeometrySelectionManager::SetMeshTopologyModeInternal(EMeshTopologyMode NewTopologyMode)
{
	if (MeshTopologyMode != NewTopologyMode)
	{
		MeshTopologyMode = NewTopologyMode;

		for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
		{
			Target->Selection.TopologyType = GetSelectionTopologyType();
			bool bEnableTopologyFilter = (Target->Selection.TopologyType == EGeometryTopologyType::Polygroup && Target->Selection.ElementType != EGeometryElementType::Vertex);
			Target->SelectionEditor->UpdateQueryConfig(GetCurrentSelectionQueryConfig(), bEnableTopologyFilter);
		}

		ResetClickedElements();
		MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::All);
		ClearSelectionPreview();
	}
}


void UGeometrySelectionManager::SetMeshTopologyMode(EMeshTopologyMode NewTopologyMode)
{
	if (MeshTopologyMode != NewTopologyMode)
	{
		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("ChangeSelectionMode", "Selection Mode"));

		if (HasSelection())
		{
			ClearSelection();
		}

		// We have to undo/redo the change to the selection type because if we want to 'undo' this later and restore
		// the current selection, we need the active element type to be correct. Note that it goes *after* the Clear
		// so that when we undo, we change to the correct type before we restore
		TUniquePtr<FGeometrySelectionManager_SelectionTypeChange> TypeChange = MakeUnique<FGeometrySelectionManager_SelectionTypeChange>();
		TypeChange->FromTopologyMode = MeshTopologyMode;
		TypeChange->ToTopologyMode = NewTopologyMode;
		TypeChange->FromElementType = TypeChange->ToElementType = SelectionElementType;		// no-op
		GetTransactionsAPI()->AppendChange(this, MoveTemp(TypeChange),LOCTEXT("ChangeSelectionMode", "Selection Mode"));

		SetMeshTopologyModeInternal(NewTopologyMode);

		GetTransactionsAPI()->EndUndoTransaction();
	}
}

PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
void UGeometrySelectionManager::HandleSelectionModified()
{
	if (!HasActiveTargets())
	{
		return;
	}
	// currently only going to support one object, not sure how to support more yet...
	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	IGeometrySelector::FUpdateSoftSelectionConfig SoftSelectionConfig;
	SoftSelectionConfig.bRecomputeDistances = true;
	SoftSelectionConfig.bEnabled = bEnableSoftSelection;
	SoftSelectionConfig.Radius = SoftSelectionRadius;
	SoftSelectionConfig.DistanceMode = SoftSelectionDistanceMode;
	Target->Selector->UpdateSoftSelection(Target->Selection, SoftSelectionConfig);
	
	// the hover preview is presented relative to the selection, so it restates when the selection does
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Selection | EGeometrySelectionVisualizerDirtyFlags::Hover | EGeometrySelectionVisualizerDirtyFlags::SoftSelection);
}
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS




void UGeometrySelectionManager::SetMeshSelectionTypeAndMode(EGeometryElementType NewElementType, EMeshTopologyMode NewTopologyMode, bool bConvertSelection)
{
	if (MeshTopologyMode != NewTopologyMode || SelectionElementType != NewElementType)
	{
		bool bHasSelection = HasSelection();

		// If we're converting selections, save the old one; we will re-add it after changing the mode
		TArray<FGeometrySelection> OldTypeSelections;
		if (bHasSelection && bConvertSelection)
		{
			for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
			{
				OldTypeSelections.Add(Target->Selection);
			}
		}

		ClearSelection();

		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("ChangeElementMethod", "Change Selection Method"));

		// We have to undo/redo the change to the selection type because if we want to 'undo' this later and restore
		// the current selection, we need the active element type to be correct. Note that it goes *after* the Clear
		// so that when we undo, we change to the correct type before we restore
		TUniquePtr<FGeometrySelectionManager_SelectionTypeChange> TypeChange = MakeUnique<FGeometrySelectionManager_SelectionTypeChange>();
		TypeChange->FromElementType = SelectionElementType;
		TypeChange->ToElementType = NewElementType;
		TypeChange->FromTopologyMode = MeshTopologyMode;
		TypeChange->ToTopologyMode = NewTopologyMode;
		GetTransactionsAPI()->AppendChange(this, MoveTemp(TypeChange), LOCTEXT("ChangeElementMethod", "Change Selection Method"));

		SetSelectionElementTypeInternal(NewElementType);
		SetMeshTopologyModeInternal(NewTopologyMode);

		if (bHasSelection && bConvertSelection && ensure(ActiveTargetReferences.Num() == OldTypeSelections.Num()))
		{
			for (int32 TargetIdx = 0; TargetIdx < ActiveTargetReferences.Num(); ++TargetIdx)
			{
				// Add back the old selection, converted to the new mode/type
				TSharedPtr<FGeometrySelectionTarget> Target = ActiveTargetReferences[TargetIdx];
				FGeometrySelection InitialSelection = Target->Selection;
				FGeometrySelectionDelta AfterDelta;
				Target->Selector->UpdateSelectionFromSelection(OldTypeSelections[TargetIdx], true, *Target->SelectionEditor, FGeometrySelectionUpdateConfig{EGeometrySelectionChangeType::Replace}, &AfterDelta);
				if (!AfterDelta.IsEmpty())
				{
					TUniquePtr<FGeometrySelectionReplaceChange> NewSelectionChange = MakeUnique<FGeometrySelectionReplaceChange>();
					NewSelectionChange->Identifier = Target->TargetIdentifier;
					NewSelectionChange->After = Target->Selection;
					NewSelectionChange->Before = InitialSelection;
					GetTransactionsAPI()->AppendChange(this, MoveTemp(NewSelectionChange), LOCTEXT("ConvertSelection", "Convert Selection"));
				}
			}
		}

		GetTransactionsAPI()->EndUndoTransaction();

		OnSelectionModified.Broadcast();
	}
}


EGeometryTopologyType UGeometrySelectionManager::GetSelectionTopologyType() const
{
	if (MeshTopologyMode == EMeshTopologyMode::Polygroup)
	{
		return EGeometryTopologyType::Polygroup;
	}
	else
	{
		return EGeometryTopologyType::Triangle;
	}
}


FGeometrySelectionHitQueryConfig UGeometrySelectionManager::GetCurrentSelectionQueryConfig() const
{
	FGeometrySelectionHitQueryConfig HitQueryConfig;
	HitQueryConfig.TopologyType = GetSelectionTopologyType();
	HitQueryConfig.ElementType = GetSelectionElementType();
	HitQueryConfig.bOnlyVisible = !GetIncludeOccluded();
	HitQueryConfig.bHitBackFaces = GetHitBackFaces();
	return HitQueryConfig;
}


void UGeometrySelectionManager::SetHitBackFaces(const bool bInHitBackFaces)
{
	bHitBackFaces = bInHitBackFaces;
	for (const TSharedPtr<FGeometrySelectionTarget>& Target : ActiveTargetReferences)
	{
		FGeometrySelectionHitQueryConfig TargetQueryConfig = Target->SelectionEditor->GetQueryConfig();
		TargetQueryConfig.bHitBackFaces = bHitBackFaces;
		Target->SelectionEditor->UpdateQueryConfig(TargetQueryConfig, Target->SelectionEditor->GetIsTopologyIDFilteringEnabled());
	}

	if (IGeometrySelectionVisualizer* Visualizer = ActiveVisualizer.GetInterface())
	{
		Visualizer->SetShowBackFaces(bHitBackFaces);
	}
}

void UGeometrySelectionManager::SetIncludeOccluded(const bool bInIncludeOccluded)
{
	bIncludeOccluded = bInIncludeOccluded;
	for (const TSharedPtr<FGeometrySelectionTarget>& Target : ActiveTargetReferences)
	{
		FGeometrySelectionHitQueryConfig TargetQueryConfig = Target->SelectionEditor->GetQueryConfig();
		TargetQueryConfig.bOnlyVisible = !bIncludeOccluded;
		Target->SelectionEditor->UpdateQueryConfig(TargetQueryConfig, Target->SelectionEditor->GetIsTopologyIDFilteringEnabled());
	}
}

PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
void UGeometrySelectionManager::UpdateSoftSelectionOnConfigModified(bool bRecomputeDistances)
{
	if (!HasActiveTargets())
	{
		return;
	}
	// currently only going to support one object, not sure how to support more yet...
	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	IGeometrySelector::FUpdateSoftSelectionConfig Config;
	Config.bRecomputeDistances = bRecomputeDistances;
	Config.bEnabled = bEnableSoftSelection;
	Config.Radius = SoftSelectionRadius;
	Config.DistanceMode = SoftSelectionDistanceMode;
	Target->Selector->UpdateSoftSelection(Target->Selection, Config);

	// the hover preview is presented relative to the selection, so it restates when the selection does
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Selection | EGeometrySelectionVisualizerDirtyFlags::Hover | EGeometrySelectionVisualizerDirtyFlags::SoftSelection);
}
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

void UGeometrySelectionManager::SetSoftSelectionEnabled(bool bEnable)
{
	if (bEnableSoftSelection != bEnable)
	{
		bEnableSoftSelection = bEnable;
		constexpr bool bRecomputeDistances = false;
		UpdateSoftSelectionOnConfigModified(bRecomputeDistances);
	}
}

void UGeometrySelectionManager::SetSoftSelectionRadius(double Radius)
{
	double ClampedRadius = FMath::Max(Radius, 0);
	if (SoftSelectionRadius != ClampedRadius)
	{
		SoftSelectionRadius = ClampedRadius;
		constexpr bool bRecomputeDistances = false;
		UpdateSoftSelectionOnConfigModified(bRecomputeDistances);
	}
}

PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
void UGeometrySelectionManager::SetSoftSelectionDistanceMode(IGeometrySelector::ESoftSelectionDistanceMode InMode)
{
	if (SoftSelectionDistanceMode != InMode)
	{
		SoftSelectionDistanceMode = InMode;
		constexpr bool bRecomputeDistances = true;
		UpdateSoftSelectionOnConfigModified(bRecomputeDistances);
	}
}
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS


bool UGeometrySelectionManager::HasSelection() const
{
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		if (Target->Selection.IsEmpty() == false)
		{
			return true;
		}
	}
	return false;
}


void UGeometrySelectionManager::GetActiveSelectionInfo(EGeometryTopologyType& TopologyTypeOut, EGeometryElementType& ElementTypeOut, int& NumTargetsOut, bool& bIsEmpty) const
{
	FGeometrySelectionHitQueryConfig Config = GetCurrentSelectionQueryConfig();
	TopologyTypeOut = Config.TopologyType;
	ElementTypeOut = Config.ElementType;
	NumTargetsOut = ActiveTargetReferences.Num();
	bIsEmpty = (NumTargetsOut == 0) || ActiveTargetReferences[0]->Selection.IsEmpty();
}


class FGeometrySelectionManager_ActiveTargetsChange : public FToolCommandChange
{
public:
	TArray<FGeometryIdentifier> TargetsBefore;
	TArray<FGeometryIdentifier> TargetsAfter;

	virtual void Apply(UObject* Object) override
	{
		CastChecked<UGeometrySelectionManager>(Object)->SetTargetsOnUndoRedo(TargetsAfter);
	}

	virtual void Revert(UObject* Object) override
	{
		CastChecked<UGeometrySelectionManager>(Object)->SetTargetsOnUndoRedo(TargetsBefore);
	}

	virtual FString ToString() const override { return TEXT("FGeometrySelectionManager_ActiveTargetsChange"); }

	virtual bool HasExpired(UObject* Object) const override
	{
		UGeometrySelectionManager* Manager = Cast<UGeometrySelectionManager>(Object);
		return (Manager == nullptr || IsValid(Manager) == false || Manager->HasBeenShutDown());
	}
};



class FGeometrySelectionManager_TargetLockStateChange : public FToolCommandChange
{
public:
	FGeometryIdentifier TargetIdentifier;
	bool bToState;

	virtual void Apply(UObject* Object) override
	{
		CastChecked<UGeometrySelectionManager>(Object)->SetTargetLockStateOnUndoRedo(TargetIdentifier, bToState);
	}

	virtual void Revert(UObject* Object) override
	{
		CastChecked<UGeometrySelectionManager>(Object)->SetTargetLockStateOnUndoRedo(TargetIdentifier, !bToState);
	}

	virtual FString ToString() const override { return TEXT("FGeometrySelectionManager_TargetLockStateChange"); }

	virtual bool HasExpired(UObject* Object) const override
	{
		UGeometrySelectionManager* Manager = Cast<UGeometrySelectionManager>(Object);
		return (Manager == nullptr || IsValid(Manager) == false || Manager->HasBeenShutDown());
	}
};



bool UGeometrySelectionManager::HasActiveTargets() const
{
	return (ActiveTargetReferences.Num() > 0);
}

bool UGeometrySelectionManager::ValidateSelectionState() const
{
	for (const TSharedPtr<FGeometrySelectionTarget>& Target : ActiveTargetReferences)
	{
		if (!Target.IsValid())
		{
			return false;
		}
		// if we have a stale target/selection object, selection state is not valid
		// Note: it is ok for the object to be explicitly null, just not stale
		if (Target->SelectionIdentifer.TargetObject.IsStale())
		{
			return false;
		}
		if (Target->TargetIdentifier.TargetObject.IsStale())
		{
			return false;
		}
	}
	return true;
}

void UGeometrySelectionManager::ClearActiveTargets()
{
	// generally at this point is it too late to clear the selection, because it will emit an
	// undo that cannot be redone later, because on redo the Targets will not exist yet
	// (one possibility would be to emit separate changes for when the target set is modified?? would that work w/ delete?? )
	ensure(HasSelection() == false);
	DiscardSavedSelection();

	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		SleepOrShutdownTarget(Target, false);
	}

	ActiveTargetReferences.Reset();
	ActiveTargetMap.Reset();
	ResetClickedElements();

	OnSelectionModified.Broadcast();
}

bool UGeometrySelectionManager::AddActiveTarget(FGeometryIdentifier TargetIdentifier)
{
	if (ActiveTargetMap.Contains(TargetIdentifier))
	{
		return false;
	}

	// need to have a selector factory that can build for this target
	const IGeometrySelectorFactory* UseFactory = nullptr;
	for (const TUniquePtr<IGeometrySelectorFactory>& Factory : Factories)
	{
		if (Factory->CanBuildForTarget(TargetIdentifier))
		{
			UseFactory = Factory.Get();
			break;
		}
	}
	if (UseFactory == nullptr)
	{
		return false;
	}

	TSharedPtr<FGeometrySelectionTarget> SelectionTarget = GetCachedTarget(TargetIdentifier, UseFactory);
	if (SelectionTarget.IsValid() == false)
	{
		return false;
	}

	ActiveTargetMap.Add(TargetIdentifier, SelectionTarget);
	ActiveTargetReferences.Add(SelectionTarget);
	ResetClickedElements();
	
	SelectionTarget->OnGeometryModifiedHandle = 
		SelectionTarget->Selector->GetOnGeometryModifed().AddUObject(this, &UGeometrySelectionManager::OnTargetGeometryModified);

	CreateVisualizerForTarget();

	return true;
}


void UGeometrySelectionManager::SynchronizeActiveTargets(
	const TArray<FGeometryIdentifier>& DesiredActiveSet,
	TFunctionRef<void()> WillChangeActiveTargetsCallback)
{
	TArray<FGeometryIdentifier> Before = GetCurrentTargetIdentifiers();
	
	// currently only support single selection
	if (DesiredActiveSet.Num() == 1)
	{
		// if we do not already have this target, select it
		if ( ActiveTargetMap.Contains(DesiredActiveSet[0]) == false )
		{
			WillChangeActiveTargetsCallback();
			ClearActiveTargets();
			AddActiveTarget(DesiredActiveSet[0]);
		}
	}
	else
	{
		WillChangeActiveTargetsCallback();
		ClearActiveTargets();
	}

	TArray<FGeometryIdentifier> After = GetCurrentTargetIdentifiers();
	if (Before != After)
	{
		TUniquePtr<FGeometrySelectionManager_ActiveTargetsChange> Change = MakeUnique<FGeometrySelectionManager_ActiveTargetsChange>();
		Change->TargetsBefore = Before;
		Change->TargetsAfter = After;
		GetTransactionsAPI()->AppendChange(this, MoveTemp(Change), LOCTEXT("Change Targets", "Change Targets"));
	}
}


bool UGeometrySelectionManager::GetAnyCurrentTargetsLockable() const
{
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		if (Target->Selector->IsLockable())
		{
			return true;
		}
	}
	return false;
}

bool UGeometrySelectionManager::GetAnyCurrentTargetsLocked() const
{
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		if (Target->Selector->IsLockable() && Target->Selector->IsLocked())
		{
			return true;
		}
	}
	return false;
}

void UGeometrySelectionManager::SetCurrentTargetsLockState(bool bLocked)
{
	bool bInTransaction = false;

	bool bLockStateModified = false;
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		if (Target->Selector->IsLockable() && Target->Selector->IsLocked() != bLocked)
		{
			Target->Selector->SetLockedState(bLocked);
			bLockStateModified = true;

			if (!bInTransaction)
			{
				GetTransactionsAPI()->BeginUndoTransaction(
					(bLocked) ? LOCTEXT("Lock Target", "Lock Target") : LOCTEXT("Unlock Target", "Unlock Target"));
				bInTransaction = true;
			}

			TUniquePtr<FGeometrySelectionManager_TargetLockStateChange> Change = MakeUnique<FGeometrySelectionManager_TargetLockStateChange>();
			Change->TargetIdentifier = Target->TargetIdentifier;
			Change->bToState = bLocked;
			GetTransactionsAPI()->AppendChange(this, MoveTemp(Change), 
				(bLocked) ? LOCTEXT("Lock Target", "Lock Target") : LOCTEXT("Unlock Target", "Unlock Target"));
		}
	}

	if (bLockStateModified)
	{
		ClearSelection();
	}

	if (bInTransaction)
	{
		GetTransactionsAPI()->EndUndoTransaction();
	}
}

void UGeometrySelectionManager::SetTargetLockStateOnUndoRedo(FGeometryIdentifier TargetIdentifier, bool bLocked)
{
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		if (Target->TargetIdentifier == TargetIdentifier)
		{
			Target->Selector->SetLockedState(bLocked);
		}
	}
}


TArray<FGeometryIdentifier> UGeometrySelectionManager::GetCurrentTargetIdentifiers() const
{
	TArray<FGeometryIdentifier> Result;
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		Result.Add(Target->TargetIdentifier);
	}
	return Result;
}

void UGeometrySelectionManager::SetTargetsOnUndoRedo(TArray<FGeometryIdentifier> NewTargets)
{
	ClearActiveTargets();
	for (FGeometryIdentifier Identifier : NewTargets)
	{
		AddActiveTarget(Identifier);
	}
}



void UGeometrySelectionManager::SleepOrShutdownTarget(TSharedPtr<FGeometrySelectionTarget> Target, bool bForceShutdown)
{
	if (HasActiveTargets() && ActiveTargetReferences[0] == Target)
	{
		DestroyActiveVisualizer();
	}

	if (Target->Selector->SupportsSleep() && bForceShutdown == false)
	{
		if (Target->Selector->Sleep())
		{
			return;
		}
	}

	// if target cannot sleep or if sleeping failed, make sure it is not in the target
	// cache so that we do not try to restore it later
	TargetCache.Remove(Target->TargetIdentifier);

	Target->Selector->GetOnGeometryModifed().Remove(Target->OnGeometryModifiedHandle);
	Target->Selector->Shutdown();
}

TSharedPtr<UGeometrySelectionManager::FGeometrySelectionTarget> UGeometrySelectionManager::GetCachedTarget(FGeometryIdentifier TargetIdentifier, const IGeometrySelectorFactory* UseFactory)
{
	if (TargetCache.Contains(TargetIdentifier))
	{
		TSharedPtr<FGeometrySelectionTarget> FoundTarget = TargetCache[TargetIdentifier];
		FoundTarget->Selection.Reset();
		bool bRestored = FoundTarget->Selector->Restore();
		if (bRestored)
		{
			// ensure these are current, as they may have changed while Target was asleep
			FoundTarget->Selection.ElementType = GetSelectionElementType();
			FoundTarget->Selection.TopologyType = GetSelectionTopologyType();
			bool bEnableTopologyFilter = (FoundTarget->Selection.TopologyType == EGeometryTopologyType::Polygroup && FoundTarget->Selection.ElementType != EGeometryElementType::Vertex);
			FoundTarget->SelectionEditor->UpdateQueryConfig(GetCurrentSelectionQueryConfig(), bEnableTopologyFilter);

			return FoundTarget;
		}
		else
		{
			// if restore failed, something is wrong w/ TargetCache, remove this Target
			TargetCache.Remove(TargetIdentifier);
		}
	}

	// if we are in a situation where we don't have a cache, currently we need the Factory to exist?
	if (UseFactory == nullptr)
	{
		return nullptr;
	}

	// selector has to be built properly
	TUniquePtr<IGeometrySelector> Selector = UseFactory->BuildForTarget(TargetIdentifier);
	if (Selector.IsValid() == false)
	{
		return nullptr;
	}

	TSharedPtr<FGeometrySelectionTarget> SelectionTarget = MakeShared<FGeometrySelectionTarget>();
	SelectionTarget->Selector = MoveTemp(Selector);
	SelectionTarget->TargetIdentifier = TargetIdentifier;
	SelectionTarget->SelectionIdentifer = SelectionTarget->Selector->GetIdentifier();
	SelectionTarget->Selection.ElementType = GetSelectionElementType();
	SelectionTarget->Selection.TopologyType = GetSelectionTopologyType();

	SelectionTarget->SelectionEditor = MakeUnique<FGeometrySelectionEditor>();
	FGeometrySelectionHitQueryConfig HitQueryConfig = GetCurrentSelectionQueryConfig();
	bool bEnableTopologyFilter = (HitQueryConfig.TopologyType == EGeometryTopologyType::Polygroup && HitQueryConfig.ElementType != EGeometryElementType::Vertex);
	SelectionTarget->SelectionEditor->Initialize(&SelectionTarget->Selection, HitQueryConfig, bEnableTopologyFilter);

	if (SelectionTarget->Selector->SupportsSleep())
	{
		TargetCache.Add(TargetIdentifier, SelectionTarget);
	}
	
	return SelectionTarget;
}

void UGeometrySelectionManager::ResetTargetCache()
{
	// SleepOrShutdownTarget may modify TargetCache
	TArray<TSharedPtr<FGeometrySelectionTarget>> ToShutdown;
	TargetCache.GenerateValueArray(ToShutdown);
	for (TSharedPtr<FGeometrySelectionTarget> Target : ToShutdown)
	{
		SleepOrShutdownTarget(Target, true);
	}
	TargetCache.Reset();
}



bool UGeometrySelectionManager::RayHitTest(
	const FRay3d& WorldRay,
	FInputRayHit& HitResultOut )
{
	return RayHitTest(FInputDeviceRay(WorldRay), HitResultOut);
}


bool UGeometrySelectionManager::RayHitTest(
	const FInputDeviceRay& DeviceRay,
	FInputRayHit& HitResultOut )
{
	HitResultOut = FInputRayHit();
	if (ActiveTargetReferences.Num() == 0)
	{
		return false;
	}

	IGeometrySelector::FInputDeviceRayQueryInfo RayQueryInfo;
	RayQueryInfo.DeviceRay = DeviceRay;
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	RayQueryInfo.WorldRay = DeviceRay.WorldRay;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	IToolsContextQueriesAPI* QueryAPI = this->ToolsContext->ToolManager->GetContextQueriesAPI();
	QueryAPI->GetCurrentViewState(RayQueryInfo.CameraState);

	// currently only going to support one object, not sure how to support more yet...
	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	FGeometrySelectionHitQueryConfig HitQueryConfig = GetCurrentSelectionQueryConfig();
	bool bHit = Target->Selector->RayHitTest(RayQueryInfo, HitQueryConfig, HitResultOut);
	if (bHit)
	{
		HitResultOut.HitOwner = ActiveTargetReferences[0].Get();
		HitResultOut.HitObject = (ActiveTargetReferences[0]->TargetIdentifier.TargetType == FGeometryIdentifier::ETargetType::PrimitiveComponent) ?
			ActiveTargetReferences[0]->TargetIdentifier.TargetObject : nullptr;
	}

	// currently only going to support one object, not sure how to support more yet...
	return bHit;
}


void UGeometrySelectionManager::ClearSelection(bool bSaveSelectionBeforeClear)
{
	bool bTransact = true;
	
#if WITH_EDITORONLY_DATA
	// Cannot update the selection if we're already in a transaction (can happen e.g. when we undo out of a tool)
	if (GIsTransacting)
	{
		bTransact = false;
	}
#endif
	
	if (!HasSelection())
	{
		return;
	}

	if (bSaveSelectionBeforeClear)
	{
		SaveCurrentSelection();
	}

	if (bTransact)
	{
		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("ClearSelection", "Clear Selection"));
	}

	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		FGeometrySelectionDelta ClearDelta;
		Target->SelectionEditor->ClearSelection(ClearDelta);
		if (ClearDelta.IsEmpty() == false)
		{
			TUniquePtr<FGeometrySelectionDeltaChange> ClearChange = MakeUnique<FGeometrySelectionDeltaChange>();
			ClearChange->Identifier = Target->TargetIdentifier;
			ClearChange->Delta = MoveTemp(ClearDelta);

			if (bTransact)
			{
				GetTransactionsAPI()->AppendChange(this, MoveTemp(ClearChange), LOCTEXT("ClearSelection", "Clear Selection"));
			}
		}
	}

	if (bTransact)
	{
		GetTransactionsAPI()->EndUndoTransaction();
	}

	OnSelectionModified.Broadcast();
}


void UGeometrySelectionManager::UpdateSelectionViaRaycast(
	const FRay3d& WorldRay,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut
)
{
	UpdateSelectionViaRaycast(FInputDeviceRay(WorldRay), UpdateConfig, ResultOut);
}


void UGeometrySelectionManager::UpdateSelectionViaRaycast(
	const FInputDeviceRay& DeviceRay,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut
)
{
	ResultOut.bSelectionModified = false;

	if (ActiveTargetReferences.Num() == 0)
	{
		return;
	}

	// currently only going to support one object, not sure how to support more yet...
	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	IGeometrySelector::FInputDeviceRayQueryInfo RayQueryInfo;
	RayQueryInfo.DeviceRay = DeviceRay;
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	RayQueryInfo.WorldRay = DeviceRay.WorldRay;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	IToolsContextQueriesAPI* QueryAPI = this->ToolsContext->ToolManager->GetContextQueriesAPI();
	QueryAPI->GetCurrentViewState(RayQueryInfo.CameraState);

	Target->Selector->UpdateSelectionViaRaycast(
		RayQueryInfo, *Target->SelectionEditor, UpdateConfig, ResultOut
	);

	if (ResultOut.bSelectionModified)
	{
		TUniquePtr<FGeometrySelectionDeltaChange> DeltaChange = MakeUnique<FGeometrySelectionDeltaChange>();
		DeltaChange->Identifier = Target->TargetIdentifier;
		DeltaChange->Delta = ResultOut.SelectionDelta;

		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("UpdateSelectionViaRaycast", "Change Selection"));
		GetTransactionsAPI()->AppendChange(this, MoveTemp(DeltaChange), LOCTEXT("UpdateSelectionViaRaycast", "Change Selection"));
		GetTransactionsAPI()->EndUndoTransaction();

		OnSelectionModified.Broadcast();
	}
	else if (ResultOut.bSelectionMissed && UpdateConfig.ChangeType == EGeometrySelectionChangeType::Replace)
	{
		ClearSelection();
	}

	TrackClickedElement(*Target, UpdateConfig, ResultOut);
}

void UGeometrySelectionManager::UpdateSelectionViaIslandRaycast(
	const FInputDeviceRay& DeviceRay,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut
)
{
	ResultOut.bSelectionModified = false;

	if (ActiveTargetReferences.Num() == 0)
	{
		return;
	}

	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	IGeometrySelector::FInputDeviceRayQueryInfo RayQueryInfo;
	RayQueryInfo.DeviceRay = DeviceRay;
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	RayQueryInfo.WorldRay = DeviceRay.WorldRay;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	IToolsContextQueriesAPI* QueryAPI = this->ToolsContext->ToolManager->GetContextQueriesAPI();
	QueryAPI->GetCurrentViewState(RayQueryInfo.CameraState);

	// Pick into an empty selection, so the pick finds the element under the cursor instead of cycling away from the selected one
	FGeometrySelection PickedSelection;
	PickedSelection.InitializeTypes(Target->Selection);
	FGeometrySelectionEditor PickedSelectionEditor;
	PickedSelectionEditor.Initialize(&PickedSelection, Target->SelectionEditor->GetQueryConfig(), Target->SelectionEditor->GetIsTopologyIDFilteringEnabled());
	FGeometrySelectionUpdateConfig PickConfig;
	PickConfig.ChangeType = EGeometrySelectionChangeType::Add;
	FGeometrySelectionUpdateResult PickResult;
	Target->Selector->UpdateSelectionViaRaycast(RayQueryInfo, PickedSelectionEditor, PickConfig, PickResult);
	ResultOut.bSelectionMissed = PickedSelection.IsEmpty();
	if (ResultOut.bSelectionMissed)
	{
		return;
	}

	FGeometrySelection IslandSelection;
	IslandSelection.InitializeTypes(Target->Selection);
	Target->Selector->InitializeSelectionFromPredicate(IslandSelection, [](FGeoSelectionID) { return true; },
		IGeometrySelector::EInitializeSelectionMode::Connected, &PickedSelection);

	ResultOut.bSelectionModified = UpdateSelectionWithNewElements(
		Target->SelectionEditor.Get(), UpdateConfig.ChangeType, IslandSelection.Selection.Array(), &ResultOut.SelectionDelta);
	if (ResultOut.bSelectionModified)
	{
		TUniquePtr<FGeometrySelectionDeltaChange> DeltaChange = MakeUnique<FGeometrySelectionDeltaChange>();
		DeltaChange->Identifier = Target->TargetIdentifier;
		DeltaChange->Delta = ResultOut.SelectionDelta;

		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("UpdateSelectionViaIslandRaycast", "Select Island"));
		GetTransactionsAPI()->AppendChange(this, MoveTemp(DeltaChange), LOCTEXT("UpdateSelectionViaIslandRaycast", "Select Island"));
		GetTransactionsAPI()->EndUndoTransaction();

		OnSelectionModified.Broadcast();
	}
}

void UGeometrySelectionManager::TrackClickedElement(
	const FGeometrySelectionTarget& InTarget,
	const FGeometrySelectionUpdateConfig& InUpdateConfig,
	const FGeometrySelectionUpdateResult& InResult)
{
	// The selector does not report the picked elements, so tell them from the selection change: a Replace click leaves exactly
	// the picked elements selected and an Add click adds the picked elements that were not selected yet
	TArray<uint64> ClickedElements;
	if (InResult.bSelectionMissed == false)
	{
		if (InUpdateConfig.ChangeType == EGeometrySelectionChangeType::Replace)
		{
			ClickedElements = InTarget.Selection.Selection.Array();
		}
		else if (InUpdateConfig.ChangeType == EGeometrySelectionChangeType::Add)
		{
			// An Add click on an already selected element leaves no trace of which element it hit
			if (InResult.SelectionDelta.Added.IsEmpty())
			{
				bLastClickedElementUnknown = true;
				return;
			}
			ClickedElements = InResult.SelectionDelta.Added;
		}
	}
	bLastClickedElementUnknown = false;

	// Clicking the last clicked element again keeps the two remembered elements distinct.
	// An interior triangle edge is picked as both of its tri-edge IDs, which name the same edge.
	if (LastClickedElement.IsSet() && ClickedElements.Contains(LastClickedElement.GetValue()))
	{
		return;
	}

	PreviousClickedElement = LastClickedElement;
	LastClickedElement.Reset();
	if (ClickedElements.IsEmpty() == false)
	{
		LastClickedElement = ClickedElements[0];
	}
}

void UGeometrySelectionManager::ResetClickedElements()
{
	LastClickedElement.Reset();
	PreviousClickedElement.Reset();
	bLastClickedElementUnknown = false;
}

void UGeometrySelectionManager::UpdateSelectionViaLoop(
	FGeometrySelectionUpdateResult& ResultOut
)
{
	ResultOut.bSelectionModified = false;

	if (bLastClickedElementUnknown || LastClickedElement.IsSet() == false || PreviousClickedElement.IsSet() == false || ActiveTargetReferences.IsEmpty())
	{
		return;
	}

	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();
	const FGeometrySelection& Selection = Target->Selection;
	if (Selection.Selection.Contains(PreviousClickedElement.GetValue()) == false || Selection.Selection.Contains(LastClickedElement.GetValue()) == false)
	{
		return;
	}

	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	Target->Selector->UpdateSelectionViaLoop(
		PreviousClickedElement.GetValue(), LastClickedElement.GetValue(), *Target->SelectionEditor, ResultOut
	);
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

	if (ResultOut.bSelectionModified)
	{
		TUniquePtr<FGeometrySelectionDeltaChange> DeltaChange = MakeUnique<FGeometrySelectionDeltaChange>();
		DeltaChange->Identifier = Target->TargetIdentifier;
		DeltaChange->Delta = ResultOut.SelectionDelta;

		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("UpdateSelectionViaLoop", "Select Loop"));
		GetTransactionsAPI()->AppendChange(this, MoveTemp(DeltaChange), LOCTEXT("UpdateSelectionViaLoop", "Select Loop"));
		GetTransactionsAPI()->EndUndoTransaction();

		OnSelectionModified.Broadcast();
	}
}


void UGeometrySelectionManager::UpdateSelectionViaConvex(
	const FConvexVolume& ConvexVolume,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut )
{
	ResultOut.bSelectionModified = false;

	if (ActiveTargetReferences.Num() == 0)
	{
		return;
	}

	// currently only going to support one object, not sure how to support more yet...
	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	IGeometrySelector::FWorldShapeQueryInfo ShapeQueryInfo;
	ShapeQueryInfo.Convex = ConvexVolume;
	IToolsContextQueriesAPI* QueryAPI = this->ToolsContext->ToolManager->GetContextQueriesAPI();
	QueryAPI->GetCurrentViewState(ShapeQueryInfo.CameraState);

	Target->Selector->UpdateSelectionViaShape(
		ShapeQueryInfo, *Target->SelectionEditor, UpdateConfig, ResultOut );

	if (ResultOut.bSelectionModified)
	{
		TUniquePtr<FGeometrySelectionDeltaChange> DeltaChange = MakeUnique<FGeometrySelectionDeltaChange>();
		DeltaChange->Identifier = Target->TargetIdentifier;
		DeltaChange->Delta = ResultOut.SelectionDelta;

		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("UpdateSelectionViaConvex", "Change Selection"));
		GetTransactionsAPI()->AppendChange(this, MoveTemp(DeltaChange), LOCTEXT("UpdateSelectionViaConvex", "Change Selection"));
		GetTransactionsAPI()->EndUndoTransaction();

		OnSelectionModified.Broadcast();
	}
	else if (ResultOut.bSelectionMissed && UpdateConfig.ChangeType == EGeometrySelectionChangeType::Replace)
	{
		ClearSelection();
	}
}


void UGeometrySelectionManager::UpdateSelectionViaRectangleMarquee(
	const IGeometrySelector::FRectangleMarqueeQueryInfo& RectangleMarqueeInfo,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut )
{
	ResultOut.bSelectionModified = false;

	if (ActiveTargetReferences.Num() == 0)
	{
		return;
	}

	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	Target->Selector->UpdateSelectionViaRectangleMarquee(
		RectangleMarqueeInfo, *Target->SelectionEditor, UpdateConfig, ResultOut );

	if (ResultOut.bSelectionModified)
	{
		TUniquePtr<FGeometrySelectionDeltaChange> DeltaChange = MakeUnique<FGeometrySelectionDeltaChange>();
		DeltaChange->Identifier = Target->TargetIdentifier;
		DeltaChange->Delta = ResultOut.SelectionDelta;

		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("UpdateSelectionViaRectangleMarquee", "Change Selection"));
		GetTransactionsAPI()->AppendChange(this, MoveTemp(DeltaChange), LOCTEXT("UpdateSelectionViaRectangleMarquee", "Change Selection"));
		GetTransactionsAPI()->EndUndoTransaction();

		OnSelectionModified.Broadcast();
	}
	else if (ResultOut.bSelectionMissed && UpdateConfig.ChangeType == EGeometrySelectionChangeType::Replace)
	{
		ClearSelection();
	}
}


void UGeometrySelectionManager::UpdateSelectionViaPolyLassoMarquee(
	const IGeometrySelector::FPolyLassoMarqueeQueryInfo& PolyLassoMarqueeInfo,
	const FGeometrySelectionUpdateConfig& UpdateConfig,
	FGeometrySelectionUpdateResult& ResultOut )
{
	ResultOut.bSelectionModified = false;

	if (ActiveTargetReferences.Num() == 0)
	{
		return;
	}

	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	Target->Selector->UpdateSelectionViaPolyLassoMarquee(
		PolyLassoMarqueeInfo, *Target->SelectionEditor, UpdateConfig, ResultOut );

	if (ResultOut.bSelectionModified)
	{
		TUniquePtr<FGeometrySelectionDeltaChange> DeltaChange = MakeUnique<FGeometrySelectionDeltaChange>();
		DeltaChange->Identifier = Target->TargetIdentifier;
		DeltaChange->Delta = ResultOut.SelectionDelta;

		GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("UpdateSelectionViaPolyLassoMarquee", "Change Selection"));
		GetTransactionsAPI()->AppendChange(this, MoveTemp(DeltaChange), LOCTEXT("UpdateSelectionViaPolyLassoMarquee", "Change Selection"));
		GetTransactionsAPI()->EndUndoTransaction();

		OnSelectionModified.Broadcast();
	}
	else if (ResultOut.bSelectionMissed && UpdateConfig.ChangeType == EGeometrySelectionChangeType::Replace)
	{
		ClearSelection();
	}
}



bool UGeometrySelectionManager::CanBeginTrackedSelectionChange() const
{
	return ActiveTargetReferences.Num() > 0 && bInTrackedSelectionChange == false;
}

bool UGeometrySelectionManager::BeginTrackedSelectionChange(FGeometrySelectionUpdateConfig UpdateConfig, bool bClearOnBegin)
{
	if (ensureMsgf(CanBeginTrackedSelectionChange(), TEXT("Cannot begin Selection Change - validate CanBeginTrackedSelectionChange() before calling BeginTrackedSelectionChange()")) == false)
	{
		return false;
	}

	GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("ChangeSelection", "Change Selection"));
	bInTrackedSelectionChange = true;

	// currently only going to support one object, not sure how to support more yet...
	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	ActiveTrackedUpdateConfig = UpdateConfig;
	bSelectionModifiedDuringTrackedChange = false;

	// if we are doing a Replace selection, we want to clear on initialization...
	InitialTrackedDelta = FGeometrySelectionDelta();
	if (bClearOnBegin)
	{
		Target->SelectionEditor->ClearSelection(InitialTrackedDelta);
		bSelectionModifiedDuringTrackedChange = true;
	}

	ActiveTrackedSelection = Target->Selection;
	ActiveTrackedDelta = FGeometrySelectionDelta();

	if (bClearOnBegin && InitialTrackedDelta.IsEmpty() == false)
	{
		OnSelectionModified.Broadcast();
	}

	return true;
}

void UGeometrySelectionManager::AccumulateSelectionUpdate_Raycast(
	const FRay3d& WorldRay,
	FGeometrySelectionUpdateResult& ResultOut )
{
	AccumulateSelectionUpdate_Raycast(FInputDeviceRay(WorldRay), ResultOut);
}

void UGeometrySelectionManager::AccumulateSelectionUpdate_Raycast(
	const FInputDeviceRay& DeviceRay,
	FGeometrySelectionUpdateResult& ResultOut )
{
	if (!ensure(bInTrackedSelectionChange)) return;

	// currently only going to support one object, not sure how to support more yet...
	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	IGeometrySelector::FInputDeviceRayQueryInfo RayQueryInfo;
	RayQueryInfo.DeviceRay = DeviceRay;
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	RayQueryInfo.WorldRay = DeviceRay.WorldRay;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	IToolsContextQueriesAPI* QueryAPI = this->ToolsContext->ToolManager->GetContextQueriesAPI();
	QueryAPI->GetCurrentViewState(RayQueryInfo.CameraState);

	Target->Selector->UpdateSelectionViaRaycast(
		RayQueryInfo, *Target->SelectionEditor, ActiveTrackedUpdateConfig, ResultOut );

	if (ResultOut.bSelectionModified)
	{
		bSelectionModifiedDuringTrackedChange = true;
		ActiveTrackedDelta.Added.Append( ResultOut.SelectionDelta.Added );
		ActiveTrackedDelta.Removed.Append( ResultOut.SelectionDelta.Removed );

		OnSelectionModified.Broadcast();
	}
}

void UGeometrySelectionManager::EndTrackedSelectionChange()
{
	if ( ensure(bInTrackedSelectionChange) )
	{
		if (bSelectionModifiedDuringTrackedChange)
		{
			FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

			if (InitialTrackedDelta.IsEmpty() == false)
			{
				TUniquePtr<FGeometrySelectionDeltaChange> InitialDeltaChange = MakeUnique<FGeometrySelectionDeltaChange>();
				InitialDeltaChange->Identifier = Target->TargetIdentifier;
				InitialDeltaChange->Delta = MoveTemp(InitialTrackedDelta);
				GetTransactionsAPI()->AppendChange(this, MoveTemp(InitialDeltaChange), LOCTEXT("ChangeSelection", "Change Selection"));
			}

			if (ActiveTrackedDelta.IsEmpty() == false)
			{
				TUniquePtr<FGeometrySelectionDeltaChange> AccumDeltaChange = MakeUnique<FGeometrySelectionDeltaChange>();
				AccumDeltaChange->Identifier = Target->TargetIdentifier;
				AccumDeltaChange->Delta = MoveTemp(ActiveTrackedDelta);
				GetTransactionsAPI()->AppendChange(this, MoveTemp(AccumDeltaChange), LOCTEXT("ChangeSelection", "Change Selection"));
			}
		}

		GetTransactionsAPI()->EndUndoTransaction();
		bInTrackedSelectionChange = false;
	}
}


bool UGeometrySelectionManager::SetSelectionForComponent(UPrimitiveComponent* Component, const FGeometrySelection& NewSelection)
{
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		if (Target->TargetIdentifier.TargetObject == Component)
		{
			FGeometrySelection InitialSelection = Target->Selection;
			FGeometrySelectionDelta AfterDelta;
			Target->Selector->UpdateSelectionFromSelection(
				NewSelection, true, *Target->SelectionEditor, 
				FGeometrySelectionUpdateConfig{EGeometrySelectionChangeType::Replace}, &AfterDelta);
			if ( AfterDelta.IsEmpty() == false )
			{
				TUniquePtr<FGeometrySelectionReplaceChange> NewSelectionChange = MakeUnique<FGeometrySelectionReplaceChange>();
				NewSelectionChange->Identifier = Target->TargetIdentifier; //Target->Selector->GetIdentifier();
				NewSelectionChange->After = Target->Selection;
				NewSelectionChange->Before = InitialSelection;
				GetTransactionsAPI()->AppendChange(this, MoveTemp(NewSelectionChange), LOCTEXT("NewSelection", "New Selection"));

				OnSelectionModified.Broadcast();
			}
			return true;
		}
	}
	return false;
}

void UGeometrySelectionManager::SaveCurrentSelection()
{
	SavedSelection.Reset();
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		SavedSelection.Targets.Add(Target->TargetIdentifier.TargetObject);
		SavedSelection.Selections.Add(Target->Selection);
	}
}

bool UGeometrySelectionManager::RestoreSavedSelection()
{
#if WITH_EDITORONLY_DATA
	// Cannot update the selection if we're already in a transaction (can happen e.g. when we undo out of a tool)
	if (GIsTransacting)
	{
		DiscardSavedSelection();
		return false;
	}
#endif

	check(SavedSelection.Targets.Num() == SavedSelection.Selections.Num());
	GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("RestoreSelection", "Restore Selection"));

	bool bSuccess = true;
	for (int32 TargetIdx = 0; TargetIdx < SavedSelection.Targets.Num(); ++TargetIdx)
	{
		if (!SavedSelection.Targets[TargetIdx].IsValid())
		{
			bSuccess = false;
			continue;
		}
		const FGeometrySelection& NewSelection = SavedSelection.Selections[TargetIdx];
		bool bFound = false;
		for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
		{
			if (SavedSelection.Targets[TargetIdx] == Target->TargetIdentifier.TargetObject)
			{
				FGeometrySelection InitialSelection = Target->Selection;
				FGeometrySelectionDelta AfterDelta;
				Target->Selector->UpdateSelectionFromSelection(
					NewSelection, true, *Target->SelectionEditor,
					FGeometrySelectionUpdateConfig{ EGeometrySelectionChangeType::Replace }, &AfterDelta);
				if (AfterDelta.IsEmpty() == false)
				{
					TUniquePtr<FGeometrySelectionReplaceChange> NewSelectionChange = MakeUnique<FGeometrySelectionReplaceChange>();
					NewSelectionChange->Identifier = Target->TargetIdentifier;
					NewSelectionChange->After = Target->Selection;
					NewSelectionChange->Before = InitialSelection;
					GetTransactionsAPI()->AppendChange(this, MoveTemp(NewSelectionChange), LOCTEXT("RestoreSelection", "Restore Selection"));

					OnSelectionModified.Broadcast();
				}
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			bSuccess = false;
		}
	}

	GetTransactionsAPI()->EndUndoTransaction();

	DiscardSavedSelection();

	return bSuccess;
}

void UGeometrySelectionManager::DiscardSavedSelection()
{
	SavedSelection.Empty();
}

bool UGeometrySelectionManager::HasSavedSelection()
{
	return !SavedSelection.Selections.IsEmpty();
}


bool UGeometrySelectionManager::UpdateSelectionPreviewViaRaycast(
	const FRay3d& WorldRay )
{
	return UpdateSelectionPreviewViaRaycast(FInputDeviceRay(WorldRay));
}


bool UGeometrySelectionManager::UpdateSelectionPreviewViaRaycast(
	const FInputDeviceRay& DeviceRay )
{
	if (ActiveTargetReferences.Num() == 0)
	{
		return false;
	}

	// currently only going to support one object, not sure how to support more yet...

	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	IGeometrySelector::FInputDeviceRayQueryInfo RayQueryInfo;
	RayQueryInfo.DeviceRay = DeviceRay;
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	RayQueryInfo.WorldRay = DeviceRay.WorldRay;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	IToolsContextQueriesAPI* QueryAPI = this->ToolsContext->ToolManager->GetContextQueriesAPI();
	QueryAPI->GetCurrentViewState(RayQueryInfo.CameraState);

	ActiveHoverRay = RayQueryInfo;
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Hover);

	FInputRayHit HoverHit;
	return Target->Selector->RayHitTest(RayQueryInfo, GetCurrentSelectionQueryConfig(), HoverHit);
}

void UGeometrySelectionManager::ClearSelectionPreview()
{
	if (ActiveHoverRay.IsSet())
	{
		ActiveHoverRay.Reset();
		MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::Hover);
	}
}

void UGeometrySelectionManager::UpdateSelectionPreviewViaRectangleMarquee(
	const IGeometrySelector::FRectangleMarqueeQueryInfo& RectangleMarqueeInfo,
	const FGeometrySelectionUpdateConfig& UpdateConfig )
{
	ActiveRectangleMarqueePreview = RectangleMarqueeInfo;
	ActivePolyLassoMarqueePreview.Reset();
	ActiveMarqueePreviewUpdateConfig = UpdateConfig;
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
}

void UGeometrySelectionManager::UpdateSelectionPreviewViaPolyLassoMarquee(
	const IGeometrySelector::FPolyLassoMarqueeQueryInfo& PolyLassoMarqueeInfo,
	const FGeometrySelectionUpdateConfig& UpdateConfig )
{
	ActivePolyLassoMarqueePreview = PolyLassoMarqueeInfo;
	ActiveRectangleMarqueePreview.Reset();
	ActiveMarqueePreviewUpdateConfig = UpdateConfig;
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
}

void UGeometrySelectionManager::ClearMarqueeSelectionPreview()
{
	if (ActiveRectangleMarqueePreview.IsSet() || ActivePolyLassoMarqueePreview.IsSet())
	{
		ActiveRectangleMarqueePreview.Reset();
		ActivePolyLassoMarqueePreview.Reset();
		MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::MarqueePreview);
	}
}

bool UGeometrySelectionManager::GetSelectionBounds(FGeometrySelectionBounds& BoundsOut) const
{
	BoundsOut = FGeometrySelectionBounds();

	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		Target->Selector->AccumulateSelectionBounds(Target->Selection, BoundsOut, true);
	}

	return (BoundsOut.WorldBounds.IsEmpty() == false);
}


void UGeometrySelectionManager::GetSelectionWorldFrame(FFrame3d& SelectionFrame) const
{
	SelectionFrame = FFrame3d();
	if (HasSelection())
	{
		// only handling this case for now
		//if (ActiveTargetReferences.Num() == 1)
		TSharedPtr<FGeometrySelectionTarget> Target = ActiveTargetReferences[0];
		Target->Selector->GetSelectionFrame(Target->Selection, SelectionFrame, true);
	}
}

void UGeometrySelectionManager::GetTargetWorldFrame(FFrame3d& SelectionFrame) const
{
	SelectionFrame = FFrame3d();
	if (HasSelection())
	{
		// only handling one target for now
		//if (ActiveTargetReferences.Num() == 1)
		TSharedPtr<FGeometrySelectionTarget> Target = ActiveTargetReferences[0];
		Target->Selector->GetTargetFrame(Target->Selection, SelectionFrame);
	}
}

bool UGeometrySelectionManager::HasSelectionForComponent(UPrimitiveComponent* Component) const
{
	if (HasSelection())
	{
		for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
		{
			if (Target->TargetIdentifier.TargetObject == Component)
			{
				return Target->Selection.IsEmpty();
			}
		}
	}
	return false;
}

bool UGeometrySelectionManager::GetSelectionForComponent(UPrimitiveComponent* Component, FGeometrySelection& SelectionOut) const
{
	if (HasSelection())
	{
		for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
		{
			if (Target->TargetIdentifier.TargetObject == Component)
			{
				SelectionOut = Target->Selection;
				return ! Target->Selection.IsEmpty();
			}
		}
	}
	return false;
}



bool UGeometrySelectionManager::BeginTransformation()
{
	if (!ensure(IsInActiveTransformation() == false))
	{
		return false;
	}
	if (HasSelection() == false)
	{
		return false;
	}

	bool bHaveTransformers = false;
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		IGeometrySelectionTransformer* Transformer = Target->Selector->InitializeTransformation(Target->Selection);
		if (Transformer != nullptr)
		{
			Transformer->BeginTransform(Target->Selection);
			ActiveTransformations.Add(Transformer);
			bHaveTransformers = true;
		}
		else
		{
			ActiveTransformations.Add(nullptr);
		}
	}

	if (!bHaveTransformers)
	{
		ActiveTransformations.Reset();
		return false;
	}

	return true;
}

void UGeometrySelectionManager::UpdateTransformation(
	TFunctionRef<FVector3d(int32 VertexID, const FVector3d&, const FTransform&)> PositionTransformFunc)
{
	auto PositionTransformFuncWithUnusedWeight = [&PositionTransformFunc](int32 VertexID, double Weight, const FVector3d& Position, const FTransform& Transform)
		{
			return PositionTransformFunc(VertexID, Position, Transform);
		};
	UpdateTransformation(PositionTransformFuncWithUnusedWeight);
}

void UGeometrySelectionManager::UpdateTransformation( 
	TFunctionRef<FVector3d(int32 VertexID, double Weight, const FVector3d&, const FTransform&)> PositionTransformFunc )
{
	if ( ! ensure(IsInActiveTransformation()) ) return;

	for (int32 k = 0; k < ActiveTargetReferences.Num(); ++k)
	{
		if (ActiveTransformations[k] != nullptr)
		{
			ActiveTransformations[k]->UpdateTransform(PositionTransformFunc);
		}
	}

}

void UGeometrySelectionManager::EndTransformation()
{
	if ( ! ensure(IsInActiveTransformation()) ) return;

	// Take ownership of ActiveTransformations locally before iterating. If EndTransform synchronously pumps
	// messages (e.g. a slow-task dialog shown during PostEditChange triggers focus loss, which routes through
	// UInputRouter::ForceTerminateAll back into OnEndGizmoTransform), any reentrant call to EndTransformation
	// will see IsInActiveTransformation() return false and bail at the ensure above.
	TArray<IGeometrySelectionTransformer*> LocalTransformations = MoveTemp(ActiveTransformations);

	GetTransactionsAPI()->BeginUndoTransaction(LOCTEXT("EndTransformation", "Transform Selection"));

	for (int32 k = 0; k < ActiveTargetReferences.Num(); ++k)
	{
		if (LocalTransformations[k] != nullptr)
		{
			LocalTransformations[k]->EndTransform(GetTransactionsAPI());

			ActiveTargetReferences[k]->Selector->ShutdownTransformation(LocalTransformations[k]);
		}
	}

	GetTransactionsAPI()->EndUndoTransaction();
}

void UGeometrySelectionManager::UpdateTransformation(
	const FTransform& StartTransform,
	const FVector& TranslationToApply,
	const FQuat& RotationToApply,
	const FVector& ScaleToApply,
	bool bWorldSpaceScale
	)
{
	if (bWorldSpaceScale)
	{
		// For a world frame gizmo, the scaling needs to happen in world aligned gizmo space, but the 
		// rotation is still encoded in the local gizmo frame change.
		UpdateTransformation([&StartTransform, &TranslationToApply, &RotationToApply, &ScaleToApply](int32 VertexID, double Weight, const FVector3d& InitialPosition, const FTransform3d& WorldTransform)
			{
				FVector3d PosLocal = InitialPosition;
				FVector3d PosWorld = WorldTransform.TransformPosition(PosLocal);
				FVector3d PosWorldGizmo = PosWorld - StartTransform.GetLocation();

				FVector3d NewPosWorld = FQuat::Slerp(FQuat::Identity, RotationToApply, Weight) * (((ScaleToApply * Weight ) + 1.0f) * PosWorldGizmo) + (StartTransform.GetLocation() + TranslationToApply * Weight);
				FVector3d NewPosLocal = WorldTransform.InverseTransformPosition(NewPosWorld);
				return NewPosLocal;
			});	
	}
	else
	{
		UpdateTransformation([&StartTransform, &TranslationToApply, &RotationToApply, &ScaleToApply](int32 VertexID, double Weight, const FVector3d& InitialPosition, const FTransform3d& WorldTransform)
			{
				// For a local gizmo, we just get the coordinates in the original frame, scale in that frame,
				// then interpret them as coordinates in the new frame.
				FVector3d PosLocal = InitialPosition;
				FVector3d PosWorld = WorldTransform.TransformPosition(PosLocal);
				FVector3d PosGizmo = StartTransform.InverseTransformPosition(PosWorld);
				PosGizmo = ((ScaleToApply * Weight ) + 1.0f) * PosGizmo;
				FVector3d NewPosWorld = FQuat::Slerp(FQuat::Identity, RotationToApply, Weight) * StartTransform.GetRotation() * PosGizmo + (StartTransform.GetLocation() + TranslationToApply * Weight);
				FVector3d NewPosLocal = WorldTransform.InverseTransformPosition(NewPosWorld);
				return NewPosLocal;
			});
	}	
}



bool UGeometrySelectionManager::CanExecuteSelectionCommand(UGeometrySelectionEditCommand* Command)
{
	if (SelectionArguments == nullptr)
	{
		SelectionArguments = NewObject<UGeometrySelectionEditCommandArguments>();
	}

	bool bCanExecute = true;
	bool bHaveSelections = false;
	ProcessActiveSelections([&](FGeometrySelectionHandle Handle)
	{
		SelectionArguments->SelectionHandle = Handle;
		SelectionArguments->SetTransactionsAPI(TransactionsAPI);
		bCanExecute = bCanExecute && Command->CanExecuteCommand(SelectionArguments);
		bHaveSelections = true;
	});

	return ( bHaveSelections || (Command->AllowEmptySelection() && HasActiveTargets() && MeshTopologyMode != EMeshTopologyMode::None ) ) && bCanExecute;
}

void UGeometrySelectionManager::ExecuteSelectionCommand(UGeometrySelectionEditCommand* Command)
{
	if (SelectionArguments == nullptr)
	{
		SelectionArguments = NewObject<UGeometrySelectionEditCommandArguments>();
	}

	// open transaction to wrap the entire set of Commands and selection changes
	FText CommandText = Command->GetCommandShortString();
	GetTransactionsAPI()->BeginUndoTransaction(CommandText);

	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		if (Target->Selection.IsEmpty() && Command->AllowEmptySelection() == false) continue;

		// TODO: can use Command->IsModifySelectionCommand() to check if this is a command that only affects selection
		// and not geometry. In that case we can skip the intermediate clear-selection and emit a single change.

		// When initially executing the command, we do not clear the selection, because we pass it to the command.
		// However, when we later *undo* any changes emitted by the command, we need to restore the selection aftewards.
		// So we emit a clearing change here, so that undo un-clears. 
		// When we later Redo, it is also necessary to Clear as otherwise an invalid Selection might hang around.
		// Note that this must happen *before* the Command. The Command will not be re-executed, only its emitted Changes,
		// so it will not be holding onto the active Selection on Redo later
		// (if that becomes necessary, this sequence of changes will need to become more complicated....)
		TUniquePtr<FGeometrySelectionReplaceChange> ClearChange = MakeUnique<FGeometrySelectionReplaceChange>();
		ClearChange->Identifier = Target->TargetIdentifier; //Target->Selector->GetIdentifier();
		ClearChange->Before = Target->Selection;
		ClearChange->After.InitializeTypes(ClearChange->Before);
		GetTransactionsAPI()->AppendChange(this, MoveTemp(ClearChange), LOCTEXT("ClearSelection", "Clear Selection"));

		// q: we could clear the selection here, and pass the Handle a copy. Perhaps safer?
		UInteractiveCommandResult* ResultPtr = nullptr;
		SelectionArguments->SelectionHandle = FGeometrySelectionHandle{ Target->Selector->GetIdentifier(), &Target->Selection, Target->Selector.Get() };
		SelectionArguments->ElementType = SelectionElementType;
		SelectionArguments->TopologyMode = GetSelectionTopologyType();
		SelectionArguments->SetTransactionsAPI(TransactionsAPI);

		if (Command->CanExecuteCommand(SelectionArguments))
		{
			Command->ExecuteCommand(SelectionArguments, &ResultPtr);
		}

		// actually clear selection after executing command. 
		FGeometrySelectionDelta ClearDelta;
		Target->SelectionEditor->ClearSelection(ClearDelta);

		// if selection returned a result, and it was a non-empty selection, select it
		if ( UGeometrySelectionEditCommandResult* SelectionResult = Cast<UGeometrySelectionEditCommandResult>(ResultPtr) )
		{
			if (SelectionResult->OutputSelection.IsEmpty() == false )
			{
				FGeometrySelectionDelta AfterDelta;
				Target->Selector->UpdateSelectionFromSelection(
					SelectionResult->OutputSelection, true, *Target->SelectionEditor, 
					FGeometrySelectionUpdateConfig{EGeometrySelectionChangeType::Add}, &AfterDelta);
				if (Target->Selection.IsEmpty() == false)
				{
					TUniquePtr<FGeometrySelectionReplaceChange> NewSelectionChange = MakeUnique<FGeometrySelectionReplaceChange>();
					NewSelectionChange->Identifier = Target->TargetIdentifier; //Target->Selector->GetIdentifier();
					NewSelectionChange->After = Target->Selection;
					NewSelectionChange->Before.InitializeTypes(Target->Selection);
					GetTransactionsAPI()->AppendChange(this, MoveTemp(NewSelectionChange), LOCTEXT("NewSelection", "New Selection"));
				}
			}
		}
	}

	GetTransactionsAPI()->EndUndoTransaction();

	OnSelectionModified.Broadcast();
}


void UGeometrySelectionManager::ProcessActiveSelections(TFunctionRef<void(FGeometrySelectionHandle)> ProcessFunc)
{
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		if (Target->Selection.IsEmpty() == false)
		{
			FGeometrySelectionHandle Handle;
			Handle.Selection = & Target->Selection;
			Handle.Identifier = Target->Selector->GetIdentifier();
			Handle.Selector = Target->Selector.Get();
			ProcessFunc(Handle);
		}
	}
}









void UGeometrySelectionManager::ApplyChange(IGeometrySelectionChange* Change)
{
	// We should not get here because selection changes should have been expired.
	if ( ! ensure(HasBeenShutDown() == false) )
	{
		return;
	}

	FGeometryIdentifier Identifer = Change->GetIdentifier();

	for (int32 k = 0; k < ActiveTargetReferences.Num(); ++k)
	{
		if (ActiveTargetReferences[k]->TargetIdentifier == Identifer)
		{
			FGeometrySelectionDelta ApplyDelta;
			Change->ApplyChange( ActiveTargetReferences[k]->SelectionEditor.Get(), ApplyDelta);

			if (ApplyDelta.IsEmpty() == false)
			{
				OnSelectionModified.Broadcast();
			}

			break;
		}
	}
}


void UGeometrySelectionManager::RevertChange(IGeometrySelectionChange* Change)
{
	// We should not get here because selection changes should have been expired.
	if ( ! ensure(HasBeenShutDown() == false) )
	{
		return;
	}

	FGeometryIdentifier Identifer = Change->GetIdentifier();

	for (int32 k = 0; k < ActiveTargetReferences.Num(); ++k)
	{
		if (ActiveTargetReferences[k]->TargetIdentifier == Identifer) 
		{
			FGeometrySelectionDelta RevertDelta;
			Change->RevertChange( ActiveTargetReferences[k]->SelectionEditor.Get(), RevertDelta);

			if (RevertDelta.IsEmpty() == false)
			{
				OnSelectionModified.Broadcast();
			}

			break;
		}
	}
}


void UGeometrySelectionManager::OnTargetGeometryModified(IGeometrySelector* Selector)
{
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::All);
	ClearSelectionPreview();
}


void UGeometrySelectionManager::CreateVisualizerForTarget()
{
	DestroyActiveVisualizer();

	UWorld* World = GetWorld();
	if (World == nullptr || HasActiveTargets() == false)
	{
		return;
	}

	// currently only going to support one object, not sure how to support more yet...
	FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

	ActiveVisualizer = Target->Selector->CreateVisualizer(this, World);
	IGeometrySelectionVisualizer* Visualizer = ActiveVisualizer.GetInterface();
	if (Visualizer == nullptr)
	{
		ActiveVisualizer = TScriptInterface<IGeometrySelectionVisualizer>();
		return;
	}

	ActiveVisualizerTarget = ActiveTargetReferences[0];
	Visualizer->SetStyle(CachedVisualizerStyle);
	Visualizer->SetShowBackFaces(bHitBackFaces);
	Visualizer->MarkDirty(EGeometrySelectionVisualizerDirtyFlags::All);
}


void UGeometrySelectionManager::DestroyActiveVisualizer()
{
	if (IGeometrySelectionVisualizer* Visualizer = ActiveVisualizer.GetInterface())
	{
		if (TSharedPtr<FGeometrySelectionTarget> Target = ActiveVisualizerTarget.Pin())
		{
			Target->Selector->DestroyVisualizer(Visualizer);
		}
	}

	ActiveVisualizer = TScriptInterface<IGeometrySelectionVisualizer>();
	ActiveVisualizerTarget.Reset();

	// the preview refers to elements of the Target that is no longer presented
	ActiveHoverRay.Reset();
	ActiveRectangleMarqueePreview.Reset();
	ActivePolyLassoMarqueePreview.Reset();
}


void UGeometrySelectionManager::MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags Flags)
{
	if (IGeometrySelectionVisualizer* Visualizer = ActiveVisualizer.GetInterface())
	{
		Visualizer->MarkDirty(Flags);
	}
}


PRAGMA_DISABLE_DEPRECATION_WARNINGS

void UGeometrySelectionManager::UpdateSelectionRenderCacheOnTargetChange()
{
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::All);
	ClearSelectionPreview();
}

void UGeometrySelectionManager::MarkRenderCachesDirty(bool bMarkSelectableDirty)
{
	EGeometrySelectionVisualizerDirtyFlags Flags = EGeometrySelectionVisualizerDirtyFlags::Selection | EGeometrySelectionVisualizerDirtyFlags::Hover | EGeometrySelectionVisualizerDirtyFlags::SoftSelection;
	if (bMarkSelectableDirty)
	{
		Flags |= EGeometrySelectionVisualizerDirtyFlags::Selectable;
	}
	MarkVisualizerDirty(Flags);
}

void UGeometrySelectionManager::RebuildSelectionRenderCaches()
{
	MarkVisualizerDirty(EGeometrySelectionVisualizerDirtyFlags::All);
}

void UGeometrySelectionManager::ClearActivePreview()
{
	ClearSelectionPreview();
}


void UGeometrySelectionManager::RemoveSets(const TArrayView<FString>& SetIdentifiers) const
{
}

void UGeometrySelectionManager::CreateOrUpdateAllSets(const FGeometrySelectionElements& Elements, const FMeshElementSelectionParams SelectionParams) const
{
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS

void UGeometrySelectionManager::DebugPrintSelection()
{
	if (ActiveTargetReferences.Num() == 0)
	{
		UE_LOGF(LogGeometry, Warning, "[SelectionManager] No Active Selection");
		return;
	}
	
	int32 NumSelected = 0;
	for (TSharedPtr<FGeometrySelectionTarget> Target : ActiveTargetReferences)
	{
		NumSelected += Target->Selection.Num();
	}
	UE_LOGF(LogGeometry, Warning, "[SelectionManager] %d selected items in %d active targets", NumSelected, ActiveTargetReferences.Num());
}


void UGeometrySelectionManager::Render(IToolsContextRenderAPI* RenderAPI)
{
	if (IsInActiveTransformation())
	{
		for (int32 k = 0; k < ActiveTargetReferences.Num(); ++k)
		{
			if (ActiveTransformations[k] != nullptr)
			{
				ActiveTransformations[k]->PreviewRender(RenderAPI);
			}
		}
	}

	IGeometrySelectionVisualizer* Visualizer = ActiveVisualizer.GetInterface();
	if (Visualizer == nullptr)
	{
		return;
	}

	const bool bToolActive = (ToolsContext != nullptr) && ToolsContext->ToolManager->HasAnyActiveTool();
	Visualizer->SetEnabled((bToolActive == false) && MeshTopologyMode != EMeshTopologyMode::None);
	Visualizer->SetInActiveTransformation(IsInActiveTransformation());

	if (HasActiveTargets())
	{
		// currently only going to support one object, not sure how to support more yet...
		FGeometrySelectionTarget* Target = ActiveTargetReferences[0].Get();

		Target->Selector->UpdateVisualizerSelection(Visualizer, Target->Selection);
		Target->Selector->UpdateVisualizerHover(Visualizer, ActiveHoverRay, Target->Selection);
		if (ActivePolyLassoMarqueePreview.IsSet())
		{
			Target->Selector->UpdateVisualizerPolyLassoMarquee(
				Visualizer, ActivePolyLassoMarqueePreview, *Target->SelectionEditor, ActiveMarqueePreviewUpdateConfig);
		}
		else
		{
			Target->Selector->UpdateVisualizerRectangleMarquee(
				Visualizer, ActiveRectangleMarqueePreview, *Target->SelectionEditor, ActiveMarqueePreviewUpdateConfig);
		}
	}

	Visualizer->Render(RenderAPI);
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS

void UGeometrySelectionManager::DebugRender(IToolsContextRenderAPI* RenderAPI)
{
	Render(RenderAPI);
}

void UGeometrySelectionManager::DisconnectPreviewGeometry()
{
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS

void UGeometrySelectionManager::SetSelectionColors(
	FLinearColor UnselectedCol,
	FLinearColor HoverOverSelectedCol,
	FLinearColor HoverOverUnselectedCol,
	FLinearColor GeometrySelectedCol,
	FLinearColor SoftSelectedCol)
{
	CachedVisualizerStyle.Unselected = UnselectedCol;
	CachedVisualizerStyle.HoverOverSelected = HoverOverSelectedCol;
	CachedVisualizerStyle.HoverOverUnselected = HoverOverUnselectedCol;
	CachedVisualizerStyle.Selected = GeometrySelectedCol;
	CachedVisualizerStyle.SoftSelected = SoftSelectedCol;

	if (IGeometrySelectionVisualizer* Visualizer = ActiveVisualizer.GetInterface())
	{
		Visualizer->SetStyle(CachedVisualizerStyle);
	}
}


#undef LOCTEXT_NAMESPACE
