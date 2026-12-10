// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Layers/UAFLayer.h"

#include "UAFLayerStack_EditorData.h"
#include "UAF/AnimNodes/UAFWritePoseToCacheNode.h"
#include "UAF/AnimNodes/UAFMakeAndCacheAdditivePoseNode.h"
#include "AnimNodes/UAFLayerAnimNode.h"
#include "Layers/UAFBaseLayer.h"
#include "Layers/UAFLayerDefaultBlendProvider.h"
#include "Layers/UAFLayerAssetProvider.h"
#include "Layers/LayeringEditorUtils.h"
#include "ScopedTransaction.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/SLayer.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "FUAFLayer"

UUAFLayer::UUAFLayer()
{
	// Editor representation; must be transactional so property edits in the layer stack editor are undoable.
	SetFlags(RF_Transactional);

	SetLayerContentProvider(TInstancedStruct<FUAFLayerAssetProvider>::Make());
	SetLayerBlendProvider(TInstancedStruct<FUAFDefaultBlendProvider>::Make());
}

bool UUAFLayer::VerifyValidContentProviderType(FText& OutErrorMessage) const
{
	if (LayerContentProvider.IsValid())
	{
		const bool bIsBaseLayer = IsA<UUAFBaseLayer>();
		switch (LayerContentProvider.Get().GetSupportedLayers())
		{
		case UE::UAF::Layering::ESupportedLayers::BaseLayerOnly:
			{
				if (!bIsBaseLayer)
				{
					OutErrorMessage =  FText::Format(LOCTEXT("ContentProviderBaseLayerOnly", "Layer [{0}] uses the [{1}] content provider, which is only supported on the base layer of a layer stack."), 
						FText::FromName(LayerName), LayerContentProvider.GetScriptStruct()->GetDisplayNameText());
					return false;
				}
				break;
			}	
		case UE::UAF::Layering::ESupportedLayers::AllLayersExceptBase:
			{
				if (bIsBaseLayer)
				{
					OutErrorMessage =  FText::Format(LOCTEXT("ContentProviderNotOnBaseLayer", "Layer [{0}] uses the [{1}] content provider, which is not supported on the base layer of a layer stack."), 
						FText::FromName(LayerName), LayerContentProvider.GetScriptStruct()->GetDisplayNameText());
					return false;
				}
				break;
			}
		case UE::UAF::Layering::ESupportedLayers::AllLayers:
		default:
			break;
		}
	}
	
	return true;
}

bool UUAFLayer::VerifyValidBlendProviderType(FText& OutErrorMessage) const
{
	if (LayerBlendProvider.IsValid())
	{
		const bool bIsBaseLayer = IsA<UUAFBaseLayer>();
		switch (LayerBlendProvider.Get().GetSupportedLayers())
		{
		case UE::UAF::Layering::ESupportedLayers::BaseLayerOnly:
			{
				if (!bIsBaseLayer)
				{
					OutErrorMessage =  FText::Format(LOCTEXT("BlendProviderBaseLayerOnly", "Layer [{0}] uses the [{1}] blend provider, which is only supported on the base layer of a layer stack."), 
						FText::FromName(LayerName), LayerBlendProvider.GetScriptStruct()->GetDisplayNameText());
					return false;
				}
				break;
			}	
		case UE::UAF::Layering::ESupportedLayers::AllLayersExceptBase:
			{
				if (bIsBaseLayer)
				{
					OutErrorMessage =  FText::Format(LOCTEXT("BlendProviderNotOnBaseLayer", "Layer [{0}] uses the [{1}] blend provider, which is not supported on the base layer of a layer stack."), 
						FText::FromName(LayerName), LayerBlendProvider.GetScriptStruct()->GetDisplayNameText());
					return false;
				}
				break;
			}
		case UE::UAF::Layering::ESupportedLayers::AllLayers:
		default:
			break;
		}
	}
	
	return true;
}

URigVMPin* UUAFLayer::CreateLayerGraphContentTraits(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext)
{
	LayerCreationContext.Layer = this;

	FText PlacementError;
	if (!VerifyValidContentProviderType(PlacementError) || !VerifyValidBlendProviderType(PlacementError))
	{
		LayerCreationContext.CompileSettings.ReportError(PlacementError.ToString());
		return nullptr;
	}

	// Create layer content traits
	URigVMPin* ContentOutputPin = LayerContentProvider.IsValid() ? LayerContentProvider.GetMutable().CreateLayerContentTrait(LayerCreationContext) : nullptr;
	if (ContentOutputPin == nullptr)
	{
		LayerCreationContext.CompileSettings.ReportErrorf(TEXT("Layer content traits for Layer [%s] could not be created."), *LayerName.ToString());
		return nullptr;
	}
	
	// The blend trait can be optional, some layers e.g. the base layer might only provide content but no blend 
	// in these cases we pass through the layer content output 
	if (LayerBlendProvider.IsValid())
	{
		// The layer content is the second input for the layering trait (ChildB) 
		// The previous layer output will be at index 0, if applicable 
		LayerCreationContext.LayerInputs[1] = ContentOutputPin;
		
		if (URigVMPin* BlendOutputPin = LayerBlendProvider.GetMutable().CreateBlendGraphTrait(LayerCreationContext))
		{
			return BlendOutputPin;
		}
	}
	
	return ContentOutputPin;
}

bool UUAFLayer::CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData)
{
	using namespace UE::UAF;

	FText PlacementError;
	if (!VerifyValidContentProviderType(PlacementError))
	{
		LayerCreationContext.CompileSettings.ReportError(PlacementError.ToString());
		return false;
	}

	if (LayerContentProvider.IsValid())
	{
		const bool bContentCreated = LayerContentProvider.GetMutable().CreateLayerContentAnimNodeDesc(LayerCreationContext, OutAnimNodeData);
		if (bContentCreated)
		{
			const bool bRequiresCachedPoseModifier = RequiresCachedPoseModifier();
			const bool bRequiresAdditiveCachedPoseModifier = RequiresAdditiveCachedPoseModifier();

			if (bRequiresCachedPoseModifier)
			{
				FUAFWritePoseToCacheNodeDesc Desc;
				Desc.CachedPoseName = LayerCachedPoseName;
				Desc.bAutoPushCachedPoseReference = !IsCacheOnly() || bRequiresAdditiveCachedPoseModifier;
				OutAnimNodeData.AddModifier(TInstancedStruct<FUAFWritePoseToCacheNodeDesc>::Make(Desc));
			}

			if (bRequiresAdditiveCachedPoseModifier)
			{
				FUAFMakeAndCacheAdditivePoseNodeDesc Desc;
				Desc.AdditiveCachedPoseName = AdditiveLayerCachedPoseName;
				Desc.CachedPoseName = AdditiveCounterCachedPoseName;
				Desc.AdditiveSpace = DynamicAdditiveSpace;
				// The layer output will be the pose already on the stack, so the cached pose needs to act as the opposite to what the layer is set to
				Desc.CachedPoseMakeAdditiveRole = LayerMakeDynamicAdditiveRole == EUAFMakeDynamicAdditivePoseRole::Source ? EUAFMakeDynamicAdditivePoseRole::Base : EUAFMakeDynamicAdditivePoseRole::Source;
				Desc.bKeepPoseOnStack = !IsCacheOnly();
				OutAnimNodeData.AddModifier(TInstancedStruct<FUAFMakeAndCacheAdditivePoseNodeDesc>::Make(Desc));
			}

			// If we have a Cache Only layer we expect to cache its output as it is otherwise simply not ever used
			if (IsCacheOnly() && !bRequiresCachedPoseModifier && !bRequiresAdditiveCachedPoseModifier)
			{
				LayerCreationContext.CompileSettings.ReportWarningf(
					TEXT("Layer [%s] is set to Cache Only but no cached pose names are configured. The layer's output will not be captured."),
					*LayerName.ToString());
			}
		}
		return bContentCreated;
	}
	
	return false;
}

bool UUAFLayer::CreateLayerAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, TInstancedStruct<UE::UAF::Layering::FUAFDefaultLayerNodeDesc>& OutAnimNodeData)
{
	FText PlacementError;
	if (!VerifyValidBlendProviderType(PlacementError))
	{
		LayerCreationContext.CompileSettings.ReportError(PlacementError.ToString());
		return false;
	}

	if (LayerBlendProvider.IsValid() && LayerContentProvider.IsValid())
	{
		if (LayerBlendProvider.GetMutable().CreateLayerBlendAnimNodeDesc(LayerCreationContext, OutAnimNodeData))
		{
			return CreateLayerContentAnimNodeDesc(LayerCreationContext, OutAnimNodeData->Content);
		}
	}
	
	return false;
}

void UUAFLayer::TogglePreviewVisibility()
{
	EUAFLayerState NewLayerState = LayerState;
	switch (LayerState)
	{
	case EUAFLayerState::Enabled:
		NewLayerState = EUAFLayerState::PreviewDisabled;
		break;
	case EUAFLayerState::PreviewDisabled:
		NewLayerState = EUAFLayerState::Enabled;
		break;
	case EUAFLayerState::Disabled:
	default:
		break;
	}

	// A disabled layer has no preview state to toggle, so do not dirty the asset for it
	if (NewLayerState == LayerState)
	{
		return;
	}

	// LayerState is a saved property, so the toggle is an asset edit like the enable/disable context menu.
	// No broadcast: the layer widgets read the state live and the compile ignores PreviewDisabled, so it would only request a recompile with the same result.
	// Undo and redo still broadcast, through the editor data's PostUndo, which does not know which property the transaction restored.
	const FScopedTransaction Transaction(LOCTEXT("TogglePreviewVisibilityAction", "Toggle Layer Preview Visibility"));
	Modify();
	LayerState = NewLayerState;
}

void UUAFLayer::BroadcastModified(EAnimNextEditorDataNotifType InType, bool bNotifyLayerLayoutChanges) const
{
	if (UUAFLayerStack_EditorData* OuterEditorData = Cast<UUAFLayerStack_EditorData>(GetOuter()))
	{
		OuterEditorData->BroadcastLayerStackChanged(InType, bNotifyLayerLayoutChanges);
	}
}

void UUAFLayer::PostLoad()
{
	Super::PostLoad();

	if (bCreateMeshSpaceAdditive_DEPRECATED)
	{
		DynamicAdditiveSpace = UE::UAF::EUAFAdditiveSpace::Mesh;
		bCreateMeshSpaceAdditive_DEPRECATED = false;
	}
}

#if WITH_EDITOR
void UUAFLayer::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);
	
	if (PropertyAboutToChange && PropertyAboutToChange->GetName() == GET_MEMBER_NAME_CHECKED(UUAFLayer, LayerName))
	{
		PreRenameLayerName = LayerName;
	}
}

void UUAFLayer::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		bool bUpdateLayerLayout = false;
		if (PropertyChangedEvent.MemberProperty)
		{
			if (PropertyChangedEvent.MemberProperty->GetName() == GET_MEMBER_NAME_CHECKED(UUAFLayer, LayerName))
			{
				if (!IsLayerNameValid(LayerName) && !PreRenameLayerName.IsNone())
				{
					UE_LOGFMT(LogAnimation, Error, "Layer Name {LayerName} is invalid, will reset to previous name {PreLayerName}", LayerName, PreRenameLayerName);
					LayerName = PreRenameLayerName;
				}
			}
		}
	
		if (PropertyChangedEvent.PropertyChain.GetHead())
		{
			if (const FProperty* const Property = PropertyChangedEvent.PropertyChain.GetHead()->GetValue())
			{
				if (Property->GetName() == GET_MEMBER_NAME_CHECKED(UUAFLayer, LayerBlendProvider)
				|| Property->GetName() == GET_MEMBER_NAME_CHECKED(UUAFLayer, LayerContentProvider))
				{
					bUpdateLayerLayout = true;
				}
			}
		}
	
		BroadcastModified(EAnimNextEditorDataNotifType::PropertyChanged, bUpdateLayerLayout);
	}
}

void UUAFLayer::GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const
{
	if (IsLayerBlendProviderValid())
	{
		LayerBlendProvider.GetPtr()->GetObjectReferences(OutReferencedObjects);
	}

	if (IsLayerContentProviderValid())
	{
		LayerContentProvider.GetPtr()->GetObjectReferences(OutReferencedObjects);
	}
}
#endif


void UUAFLayer::RenameLayer(const FName NewName)
{
	LayerName = NewName;
}

bool UUAFLayer::IsLayerNameValid(const FName NewName) const
{
	if (const UUAFLayerStack_EditorData* EditorData = Cast<UUAFLayerStack_EditorData>(GetOuter()))
	{
		return EditorData->IsLayerNameValid(this, NewName);
	}
	
	return false;
}

EUAFLayerState UUAFLayer::GetLayerState() const
{
	return LayerState;
}

void UUAFLayer::SetLayerState(const EUAFLayerState InLayerState)
{
	this->LayerState = InLayerState;
}

bool UUAFLayer::IsLayerContentProviderValid() const
{
	return LayerContentProvider.IsValid();
}

FName UUAFLayer::GetLayerName() const
{
	return LayerName;
}

TInstancedStruct<FUAFLayerBlendProviderBase>& UUAFLayer::GetLayerBlendProvider()
{
	return LayerBlendProvider;
}

void UUAFLayer::SetLayerBlendProvider(const TInstancedStruct<FUAFLayerBlendProviderBase>& InLayerBlendProvider)
{
	LayerBlendProvider = InLayerBlendProvider;
}

bool UUAFLayer::IsLayerBlendProviderValid() const
{
	return LayerBlendProvider.IsValid();
}

TInstancedStruct<FUAFLayerContentProviderBase>& UUAFLayer::GetLayerContentProvider()
{
	return LayerContentProvider;
}

void UUAFLayer::SetLayerContentProvider(const TInstancedStruct<FUAFLayerContentProviderBase>& InLayerContentProvider)
{
	LayerContentProvider = InLayerContentProvider;

	// An asset provider copied from another layer, or made without a layer, points at the wrong owning layer.
	if (FUAFLayerAssetProvider* AssetProvider = LayerContentProvider.GetMutablePtr<FUAFLayerAssetProvider>())
	{
		AssetProvider->SetOwningLayer(this);
	}
}


TSharedRef<SWidget> UUAFLayer::CreateLayerWidget(const TWeakPtr<const UE::UAF::Layering::SLayerStack> WeakLayerStackWidget)
{
	return SNew(UE::UAF::Layering::SLayer)
		.Layer(this)
		.WeakLayerStackWidget(WeakLayerStackWidget);
}

void UUAFLayer::RequestRename() const
{
	OnRenameRequestedDelegate.ExecuteIfBound();
}

bool UUAFLayer::IsCacheOnly() const
{
	return LayerBlendProvider.IsValid() && LayerBlendProvider.Get().IsCacheOnly();
}

bool UUAFLayer::RequiresCachedPoseModifier() const
{
	return LayerCachedPoseName.HasBinding() || !LayerCachedPoseName.GetConstantValue().IsNone();
}

bool UUAFLayer::RequiresAdditiveCachedPoseModifier() const
{
	return (AdditiveLayerCachedPoseName.HasBinding() || !AdditiveLayerCachedPoseName.GetConstantValue().IsNone())
			&& (AdditiveCounterCachedPoseName.HasBinding() || !AdditiveCounterCachedPoseName.GetConstantValue().IsNone());
}

#if WITH_EDITOR
TArray<TSoftObjectPtr<UScriptStruct>> UUAFLayer::GetUnsupportedProviderTypes(const UScriptStruct* ProviderBaseStruct) const
{
	const bool bIsBaseLayer = IsA<UUAFBaseLayer>();

	TArray<TSoftObjectPtr<UScriptStruct>> UnsupportedTypes;
	for (TObjectIterator<UScriptStruct> It; It; ++It)
	{
		UScriptStruct* ProviderType = *It;
		if (ProviderType == ProviderBaseStruct || !ProviderType->IsChildOf(ProviderBaseStruct))
		{
			continue;
		}

		if (!UE::UAF::LayeringEditor::FUAFLayeringEditorUtils::IsProviderTypeSupportedOnLayer(ProviderType, bIsBaseLayer))
		{
			UnsupportedTypes.Add(ProviderType);
		}
	}

	return UnsupportedTypes;
}

TArray<TSoftObjectPtr<UScriptStruct>> UUAFLayer::GetDisallowedContentProviderTypes() const
{
	return GetUnsupportedProviderTypes(FUAFLayerContentProviderBase::StaticStruct());
}

TArray<TSoftObjectPtr<UScriptStruct>> UUAFLayer::GetDisallowedBlendProviderTypes() const
{
	return GetUnsupportedProviderTypes(FUAFLayerBlendProviderBase::StaticStruct());
}
#endif

#undef LOCTEXT_NAMESPACE
