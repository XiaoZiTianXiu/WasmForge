// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Layers/UAFLayerAssetProvider.h"

#include "AnimNextAnimGraphSettings.h"
#include "AnimNextController.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "UAFAnimNodeDescFactory.h"
#include "UAFLayeringStyle.h"
#include "UAFLayeringUtils.h"
#include "UAFLayerStack_EditorData.h"
#include "UncookedOnlyUtils.h"
#include "Factory/AnimGraphFactory.h"
#include "Graph/RigUnit_AnimNextTraitStack.h"
#include "Layers/UAFBaseLayer.h"
#include "Layers/UAFLayer.h"
#include "Layers/UAFNestedInputProvider.h"
#include "RigVMCore/RigVMStruct.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "TraitCore/Trait.h"
#include "Traits/BlendStackTrait.h"
#include "Traits/LayerAssetDataTraitData.h"
#include "UAF/UAFAssetFactory.h"
#include "AssetRegistry/AssetData.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "Widgets/Layout/SBox.h"
#include "UObject/SoftObjectPath.h"
#include "UAFLayerStack.h"
#include "ThumbnailRendering/ThumbnailManager.h"

#define LOCTEXT_NAMESPACE "UAFLayerAssetContentProvider"

namespace UE::UAF::Layering::Private
{
	// Whether the trait data factory knows the class of the asset, and the filter of the class refuses the asset
	static bool IsRefusedForTraitData(const FAssetData& InAssetData)
	{
		const UClass* AssetClass = InAssetData.GetClass();
		return AssetClass != nullptr && FAssetDataFactory::IsAssetRegistered(AssetClass) && !FAssetDataFactory::IsAssetAllowed(InAssetData);
	}
}

URigVMPin* FUAFLayerAssetProvider::CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext)
{
	if (IsObjectOwningLayerStack(LayerAsset))
	{
		LayerCreationContext.CompileSettings.ReportError(FString::Printf(
				TEXT("Can not set the owning layer stack as a source asset for this layer [%s]"), OuterLayer.IsValid() ? *OuterLayer->GetLayerName().ToString() : TEXT("[INVALID]")));
		return nullptr;
	}
	
	LayerCreationContext.LastNodeLocation += FVector2D(0.0f, 500.0f);
	URigVMUnitNode* ContentHostTraitStackNode = LayerCreationContext.GraphController->AddUnitNode(FRigUnit_AnimNextTraitStack::StaticStruct(), FRigVMStruct::ExecuteName, LayerCreationContext.LastNodeLocation, FString(), false);
	if (ContentHostTraitStackNode == nullptr)
	{
		LayerCreationContext.CompileSettings.ReportError(TEXT("Failed to create trait stack to host layer content."));
		return nullptr;
	}
	
	// Create blend stack trait
	const FName BlendStackTraitName = LayerCreationContext.GraphController->AddTraitStruct(ContentHostTraitStackNode, TInstancedStruct<FAnimNextBlendStackCoreTraitSharedData>::Make(), INDEX_NONE, false, false);
	if (BlendStackTraitName.IsNone())
	{
		LayerCreationContext.CompileSettings.ReportError(TEXT("Failed to create Blend Stack Trait."));
		return nullptr;
	}

	if (!AssetData.IsValid() && LayerAsset)
	{
		AssetData = UE::UAF::FAssetDataFactory::CreateUAFAssetDataFromObject<FUAFGraphFactoryAsset>(LayerAsset);
		if (!AssetData.IsValid())
		{
			LayerCreationContext.CompileSettings.ReportError(FString::Printf(
				TEXT("Could not create asset data for layer %s. Consider changing the asset on the layer to a supported type."),
				OuterLayer.IsValid() ? *OuterLayer->GetLayerName().ToString() : TEXT("[INVALID]")));
		}
	}
	
	// Create asset data provider trait 
	FUAFLayerAssetDataTraitSharedData AssetDataDefaults;
	AssetDataDefaults.GraphAssetHandle = AssetData;
	
	const FName AssetDataTraitName = LayerCreationContext.GraphController->AddTraitStruct(ContentHostTraitStackNode, TInstancedStruct<FUAFLayerAssetDataTraitSharedData>::Make(AssetDataDefaults), INDEX_NONE, false, false);
	if (AssetDataTraitName.IsNone())
	{
		LayerCreationContext.CompileSettings.ReportError(TEXT("Failed to create LayerAssetData Trait."));
		return nullptr;
	}
	
	// Expand trait pin per default
	URigVMPin* TraitPin = ContentHostTraitStackNode->FindTrait(AssetDataTraitName);
	LayerCreationContext.GraphController->SetPinExpansion(TraitPin->GetPinPath(), true, false);
	
	// Return the result pin of the trait stack to allow building of the graph
	URigVMPin* BlendTraitStackResult = ContentHostTraitStackNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigUnit_AnimNextTraitStack, Result));
	if (BlendTraitStackResult == nullptr)
	{
		LayerCreationContext.CompileSettings.ReportError(TEXT("Failed to retrieve Result pin from trait stack"));
		return nullptr;
	}
	
	return BlendTraitStackResult;
}

bool FUAFLayerAssetProvider::CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData)
{
	if (IsObjectOwningLayerStack(LayerAsset))
	{
		LayerCreationContext.CompileSettings.ReportError(FString::Printf(
				TEXT("Can not set the owning layer stack as a source asset for this layer [%s]"), OuterLayer.IsValid() ? *OuterLayer->GetLayerName().ToString() : TEXT("[INVALID]")));
		return false;
	}
	
	if (!LayerAssetAnimNodeDesc.IsValid() && LayerAsset)
	{
		if (UE::UAF::FUAFAnimNodeDataFactory::IsAssetRegistered(LayerAsset->GetClass()))
		{
			// The layer content is the base of a node list, which gets no input pose, so the factory refuses an
			// asset that would make a modifier there
			UE::UAF::FUAFAnimNodeDataFactory::FAssetFilterContext LayerBaseSlot;
			LayerBaseSlot.bAllowModifiers = false;

			LayerAssetAnimNodeDesc.SetBase(UE::UAF::FUAFAnimNodeDataFactory::CreateUAFAnimNodeDataFromObjectForSlot(LayerAsset, LayerBaseSlot));
			if (!LayerAssetAnimNodeDesc.IsValid())
			{
				LayerCreationContext.CompileSettings.ReportError(FString::Printf(
					TEXT("Could not create anim node data from asset %s on layer %s. The asset may not suit a layer. For example, a layer gives its content no input pose, so it refuses an asset that makes a modifier node, such as a Control Rig with a Backwards Solve event."),
					*GetNameSafe(LayerAsset), OuterLayer.IsValid() ? *OuterLayer->GetLayerName().ToString() : TEXT("[INVALID]")));
			}
		}
		else
		{
			LayerCreationContext.CompileSettings.ReportError(FString::Printf(
				TEXT("Could not retrieve anim node data for layer %s. Consider setting the Generation Mode on the layer stack to not generate AnimNode data or change the asset on the layer to a supported type."),
				OuterLayer.IsValid() ? *OuterLayer->GetLayerName().ToString() : TEXT("[INVALID]")));
		}
	}
	
	OutAnimNodeData = LayerAssetAnimNodeDesc;
	return LayerAssetAnimNodeDesc.IsValid();
}

TSharedRef<SWidget> FUAFLayerAssetProvider::CreateLayerContentWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator)
{
	OuterLayer = InLayer;

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.VAlign(EVerticalAlignment::VAlign_Center)
		[
			SNew(SObjectPropertyEntryBox)
				.AllowedClass(UObject::StaticClass())
				.DisplayThumbnail(true)
				.DisplayCompactSize(false)
				.OnShouldFilterAsset_Lambda([this](const FAssetData& InAssetData)
					{
						// Filter the owning layer stack of this layer to avoid circular references
						bool bIsOwningAsset = IsObjectOwningLayerStack(InAssetData.GetSoftObjectPath());
						
						// Filter out classes we know we cannot create data for
						const UUAFLayerStack_EditorData* EditorData = OuterLayer.IsValid() ? OuterLayer->GetTypedOuter<UUAFLayerStack_EditorData>() : nullptr;
						const bool bIsAllowedClass = CanUseAsLayerAsset(InAssetData, EditorData);
						
						return (!bIsAllowedClass || bIsOwningAsset);
					})
				.ObjectPath_Lambda([this]()
					{
						if (LayerAsset)
						{
							return LayerAsset->GetPathName();
						}
						return FString();
					})
				.OnObjectChanged_Raw(this, &FUAFLayerAssetProvider::OnLayerAssetSelectionChanged)
				.ThumbnailPool(UThumbnailManager::Get().GetSharedThumbnailPool())
		];
}

bool FUAFLayerAssetProvider::GetIndicatorConfigOverride(UE::UAF::Layering::FLayerIndicatorConfig& OutIndicator) const
{
	// If the content of this layer is a nested layer stack that uses this layers stack output as input we want to override the indicator
	const UUAFLayerStack* NestedLayerStack = Cast<UUAFLayerStack>(LayerAsset);
	if (NestedLayerStack == nullptr)
	{
		return false;
	}

	const UUAFLayerStack_EditorData* NestedEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFLayerStack_EditorData>(NestedLayerStack);
	if (NestedEditorData == nullptr)
	{
		return false;
	}

	// Only the base layer is considered: it is the one that consumes the pose this layer hands to the nested stack.
	UUAFBaseLayer* NestedBaseLayer = NestedEditorData->GetBaseLayer();
	if (NestedBaseLayer == nullptr || !NestedBaseLayer->IsLayerContentProviderValid())
	{
		return false;
	}

	if (NestedBaseLayer->GetLayerContentProvider().GetScriptStruct() != FUAFNestedInputProvider::StaticStruct())
	{
		return false;
	}

	OutIndicator.Color = FUAFLayeringStyle::Get().GetSlateColor("Layer.Colors.NestedInputIndicator");
	OutIndicator.ToolTip = LOCTEXT("NestedInputIndicatorTooltip", "The layer stack in this layer uses the output pose of the previous layer in this stack as base layer input.");
	return true;
}

bool FUAFLayerAssetProvider::IsObjectOwningLayerStack(const FSoftObjectPath& InObjectPath) const
{
	bool bIsOwningAsset = false;
	if (InObjectPath.IsValid())
	{
		const UUAFLayerStack* LayerStack = OuterLayer.IsValid() ? OuterLayer->GetTypedOuter<UUAFLayerStack>() : nullptr;
		if (LayerStack)
		{
			const FSoftObjectPath LayerStackPath = FSoftObjectPath::ConstructFromObject(LayerStack);
			bIsOwningAsset = InObjectPath == LayerStackPath;
		}
	}
	
	return bIsOwningAsset;
}

bool FUAFLayerAssetProvider::IsObjectOwningLayerStack(const TObjectPtr<UObject> InObject) const
{
	return InObject ? IsObjectOwningLayerStack(FSoftObjectPath::ConstructFromObject(InObject)) : false;
}

void FUAFLayerAssetProvider::SetOwningLayer(UUAFLayer* InOwningLayer)
{
	OuterLayer = InOwningLayer;
}

bool FUAFLayerAssetProvider::CanUseAsLayerAsset(const FAssetData& InAssetData, const UUAFLayerStack_EditorData* EditorData)
{
	// Where the stack creates anim node data for a class that the anim node factory knows, that factory decides, as it
	// does in SetLayerAsset
	const UClass* AssetClass = InAssetData.GetClass();
	const bool bAnimNodeFactoryDecides = EditorData != nullptr && EditorData->ShouldCreateAnimNodeData()
		&& AssetClass != nullptr && UE::UAF::FUAFAnimNodeDataFactory::IsAssetRegistered(AssetClass);

	// SetLayerAsset refuses an asset that the trait data factory refuses, where it creates trait data
	const bool bCreatesTraitData = !bAnimNodeFactoryDecides || EditorData->ShouldCreateTraitData();
	if (bCreatesTraitData && UE::UAF::Layering::Private::IsRefusedForTraitData(InAssetData))
	{
		return false;
	}

	// The layer content is the base of a node list, which gets no input pose, so an asset that makes a modifier is not
	// anim node data
	UE::UAF::FUAFAnimNodeDataFactory::FAssetFilterContext LayerBaseSlot;
	LayerBaseSlot.bAllowModifiers = false;
	if (UE::UAF::FUAFAnimNodeDataFactory::IsAssetAllowed(InAssetData, LayerBaseSlot))
	{
		return true;
	}

	return !bAnimNodeFactoryDecides && UE::UAF::FAssetDataFactory::GetRegisteredObjectClasses().Contains(AssetClass);
}

bool FUAFLayerAssetProvider::SetLayerAsset(UObject* InNewAsset)
{
	if (!OuterLayer.IsValid())
	{
		return false;
	}
	
	const UUAFLayerStack_EditorData* EditorData = OuterLayer->GetTypedOuter<UUAFLayerStack_EditorData>();
	const bool bCreateAnimNodeData = InNewAsset != nullptr && EditorData != nullptr && EditorData->ShouldCreateAnimNodeData()
		&& UE::UAF::FUAFAnimNodeDataFactory::IsAssetRegistered(InNewAsset->GetClass());

	// Where we create trait data, the trait data factory must take the asset, as CanUseAsLayerAsset checks. The loaded
	// asset gives its current tags, which can be newer than the registry data that a picker reads
	const bool bCreatesTraitData = !bCreateAnimNodeData || EditorData->ShouldCreateTraitData();
	if (InNewAsset != nullptr && bCreatesTraitData && UE::UAF::Layering::Private::IsRefusedForTraitData(FAssetData(InNewAsset)))
	{
		// The trait data factory refused the asset, and it gives no reason. The reason of the anim node data factory
		// could name a different cause, or a refusal that did not occur where the layer makes no anim node data
		UE::UAF::FUAFAnimNodeDataFactory::SpawnAssetRefusedNotification(InNewAsset, FText::GetEmpty());
		return false;
	}

	// The same base slot rule as CreateLayerContentAnimNodeDesc. Made before the transaction, so a refused asset
	// leaves the layer as it was
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> NewAnimNodeDesc;
	if (bCreateAnimNodeData)
	{
		UE::UAF::FUAFAnimNodeDataFactory::FAssetFilterContext LayerBaseSlot;
		LayerBaseSlot.bAllowModifiers = false;

		NewAnimNodeDesc = UE::UAF::FUAFAnimNodeDataFactory::CreateUAFAnimNodeDataFromObjectForSlot(InNewAsset, LayerBaseSlot);
		if (!NewAnimNodeDesc.IsValid())
		{
			UE::UAF::FUAFAnimNodeDataFactory::SpawnAssetRefusedNotification(InNewAsset, LayerBaseSlot);
			return false;
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("OnLayerAssetSelectionChangedAction", "Set Layer Asset"));
	
	OuterLayer->Modify();
	
	AssetData.Reset();

	LayerAssetAnimNodeDesc.ResetBase();
	LayerAsset = InNewAsset;
	
	if (LayerAsset && EditorData)
	{
		if (EditorData->ShouldCreateAnimNodeData())
		{
			if (bCreateAnimNodeData)
			{
				LayerAssetAnimNodeDesc.SetBase(NewAnimNodeDesc);
			}
			else
			{
				UE_LOGFMT(LogAnimation, Error, "Object type {0} in Layer {1} is not supported for AnimNodes", GetNameSafe(LayerAsset->GetClass()), OuterLayer->GetLayerName());
			}
		}

		if (EditorData->ShouldCreateTraitData())
		{
			AssetData = UE::UAF::FAssetDataFactory::CreateUAFAssetDataFromObject<FUAFGraphFactoryAsset>(LayerAsset);
		}
	}
	
	OuterLayer->BroadcastModified(EAnimNextEditorDataNotifType::PropertyChanged);
	return true;
}

void FUAFLayerAssetProvider::OnLayerAssetSelectionChanged(const FAssetData& InAssetData)
{
	UObject* Obj = Cast<UObject>(InAssetData.GetAsset());
	SetLayerAsset(Obj);
}

#if WITH_EDITOR
void FUAFLayerAssetProvider::GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const
{
	OutReferencedObjects.Add(LayerAsset);
}
#endif

#if WITH_EDITORONLY_DATA
void FUAFLayerAssetProvider::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		if (LayerAsset == nullptr)
		{
			if (AssetData.IsValid())
			{
				TArray<const UObject*> ReferencedObjects;
				AssetData->GetObjectReferences(ReferencedObjects);
				if (ReferencedObjects.Num() > 0)
				{
					LayerAsset = const_cast<UObject*>(ReferencedObjects[0]);
				}
			}
			else if (LayerAssetAnimNodeDesc.GetBase().IsValid())
			{
				if (const UE::UAF::IUAFAnimNodeDescHasAsset* HasAsset = LayerAssetAnimNodeDesc.GetBase()->FindInterface<
					UE::UAF::IUAFAnimNodeDescHasAsset>())
				{
					if (UObject* Asset = HasAsset->GetAsset())
					{
						LayerAsset = Asset;
					}
				}
			}
		}
	}
}

#endif

#undef LOCTEXT_NAMESPACE //UAFLayerAssetContentProvider

