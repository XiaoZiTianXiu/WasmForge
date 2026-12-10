// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeEditorUtils.h"

#include "Algo/Unique.h"
#include "CompositeActor.h"
#include "CompositeAnalytics.h"
#include "CompositeEditorSettingsTypes.h"
#include "Layers/CompositeLayerBase.h"
#include "Passes/CompositePassBase.h"
#include "UI/SCompositePassTree.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::CompositeEditor::Private
{
	float ResolveMeshVisualizationValue(ECompositeMeshVisualizationMode Mode, bool bIsPilotingCompositeCamera)
	{
		switch (Mode)
		{
		case ECompositeMeshVisualizationMode::Enabled:
			return 1.0f;
		case ECompositeMeshVisualizationMode::EnabledWhenNotPiloting:
			return bIsPilotingCompositeCamera ? 0.0f : 1.0f;
		case ECompositeMeshVisualizationMode::Disabled:
		default:
			return 0.0f;
		}
	}

	void NotifyCompositeLayersChanged(
		ACompositeActor& CompositeActor, FProperty* CompositeLayersProperty, EPropertyChangeType::Type ChangeType)
	{
		FEditPropertyChain EditChain;
		EditChain.AddTail(CompositeLayersProperty);
		EditChain.SetActivePropertyNode(CompositeLayersProperty);

		FPropertyChangedEvent ChangeEvent(CompositeLayersProperty, ChangeType);
		FPropertyChangedChainEvent ChainEvent(EditChain, ChangeEvent);
		CompositeActor.PostEditChangeChainProperty(ChainEvent);
	}

	int32 RemoveLayersAtIndices(
		ACompositeActor& CompositeActor, FProperty* CompositeLayersProperty,
		TArray<TObjectPtr<UCompositeLayerBase>>& CompositeLayers, TArray<int32> LayerIndices)
	{
		LayerIndices.RemoveAll([&CompositeLayers](int32 LayerIndex)
		{
			return !CompositeLayers.IsValidIndex(LayerIndex);
		});
		LayerIndices.Sort();
		LayerIndices.SetNum(Algo::Unique(LayerIndices));
		if (LayerIndices.IsEmpty())
		{
			return 0;
		}

		CompositeActor.Modify();
		CompositeActor.PreEditChange(CompositeLayersProperty);

		// Remove in reverse so earlier indices stay valid. Like the details panel's instanced array removal,
		// removed layer objects are moved to the transient package.
		for (int32 Index = LayerIndices.Num() - 1; Index >= 0; --Index)
		{
			const int32 LayerIndex = LayerIndices[Index];
			if (UCompositeLayerBase* Layer = CompositeLayers[LayerIndex]; IsValid(Layer))
			{
				Layer->Modify();
				Layer->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
			}
			CompositeLayers.RemoveAt(LayerIndex);
		}

		NotifyCompositeLayersChanged(CompositeActor, CompositeLayersProperty, EPropertyChangeType::ArrayRemove);
		return LayerIndices.Num();
	}

	int32 AddUniquelyNamedPass(ICompositePassListOwner& Owner, const UClass* PassClass, int32 GroupIndex, int32 Index)
	{
		const int32 NewPassIndex = Owner.AddPass(PassClass, GroupIndex, Index);
		if (UCompositePassBase* NewPass = Owner.GetPass(GroupIndex, NewPassIndex))
		{
			TArray<TObjectPtr<UCompositePassBase>>& Passes = Owner.GetPassesForGroup(GroupIndex);
			NewPass->SetDisplayName(
				UCompositePassBase::MakeUniqueDisplayName(NewPass->GetDisplayName(), MakeArrayView(Passes), NewPass));
			::Composite::Analytics::RecordPassAdded(*NewPass);
		}
		return NewPassIndex;
	}

	TArray<int32> CopyPasses(
		UCompositeLayerBase& DestinationLayer, FProperty* PassListProperty,
		TArray<TObjectPtr<UCompositePassBase>>& DestinationPasses, const TArray<UCompositePassBase*>& SourcePasses, int32 Index)
	{
		TArray<int32> AddedIndices;
		if (SourcePasses.IsEmpty())
		{
			return AddedIndices;
		}

		DestinationLayer.Modify();
		DestinationLayer.PreEditChange(PassListProperty);
		int32 NewIndex = Index == INDEX_NONE ? DestinationPasses.Num() : FMath::Clamp(Index, 0, DestinationPasses.Num());
		for (UCompositePassBase* SourcePass : SourcePasses)
		{
			UCompositePassBase* NewPass = DuplicateObject(SourcePass, &DestinationLayer);
			NewPass->SetFlags(RF_Transactional);
			NewPass->SetDisplayName(MakeUniqueCopiedDisplayName(
				NewPass->GetDisplayName(), MakeArrayView(DestinationPasses), NewPass));
			AddedIndices.Add(DestinationPasses.Insert(NewPass, NewIndex++));
			::Composite::Analytics::RecordPassAdded(*NewPass);
		}

		FPropertyChangedEvent ChangeEvent(PassListProperty, EPropertyChangeType::ArrayAdd);
		DestinationLayer.PostEditChangeProperty(ChangeEvent);
		return AddedIndices;
	}
}
