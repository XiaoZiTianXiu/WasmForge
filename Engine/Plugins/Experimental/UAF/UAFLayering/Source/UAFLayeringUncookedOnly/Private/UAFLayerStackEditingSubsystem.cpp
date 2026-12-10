// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFLayerStackEditingSubsystem.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "AssetRegistry/AssetData.h"
#include "Factories/Factory.h"
#include "Layers/LayeringEditorUtils.h"
#include "Layers/UAFBaseLayer.h"
#include "Layers/UAFLayer.h"
#include "Layers/UAFLayerAssetProvider.h"
#include "ScopedTransaction.h"
#include "UAFLayerStack.h"
#include "UncookedOnlyUtils.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFLayerStackEditingSubsystem)

#define LOCTEXT_NAMESPACE "UAFLayerStackEditingSubsystem"

namespace UE::UAF::Layering::Private
{
	static void ReportError(const TCHAR* InMessage)
	{
		UUAFRigVMAssetEditorData::ReportError(InMessage);
	}

	static bool IsLayerGivenOrReportError(const UUAFLayer* InLayer, const TCHAR* InFunctionName)
	{
		if (InLayer == nullptr)
		{
			ReportError(*FString::Printf(TEXT("%s: no layer given."), InFunctionName));
			return false;
		}
		return true;
	}

	static UUAFLayerStack_EditorData* GetEditorDataOrReportError(UUAFLayerStack* InLayerStack, const TCHAR* InFunctionName)
	{
		if (InLayerStack == nullptr)
		{
			ReportError(*FString::Printf(TEXT("%s: no layer stack given."), InFunctionName));
			return nullptr;
		}

		UUAFLayerStack_EditorData* EditorData = Cast<UUAFLayerStack_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InLayerStack));
		if (EditorData == nullptr)
		{
			ReportError(*FString::Printf(TEXT("%s: '%s' has no layer stack editor data."), InFunctionName, *InLayerStack->GetPathName()));
		}
		return EditorData;
	}

	static UUAFLayerStack_EditorData* GetLayerEditorDataOrReportError(UUAFLayer* InLayer, const TCHAR* InFunctionName)
	{
		if (!IsLayerGivenOrReportError(InLayer, InFunctionName))
		{
			return nullptr;
		}

		// A removed layer keeps the editor data as its outer.
		UUAFLayerStack_EditorData* EditorData = Cast<UUAFLayerStack_EditorData>(InLayer->GetOuter());
		if (EditorData == nullptr || !EditorData->GetAllLayers().Contains(InLayer))
		{
			ReportError(*FString::Printf(TEXT("%s: layer '%s' is not in a layer stack."), InFunctionName, *InLayer->GetLayerName().ToString()));
			return nullptr;
		}
		return EditorData;
	}

	// Python passes any struct for an instanced struct, so the type is checked against the provider base too.
	static bool IsProviderTypeAllowed(const UScriptStruct* InProviderType, const TNonNullPtr<const UScriptStruct> InProviderBaseType, const bool bIsBaseLayer,
		FString& OutError)
	{
		using UE::UAF::LayeringEditor::FUAFLayeringEditorUtils;

		if (FUAFLayeringEditorUtils::IsProviderTypeOfferedOnLayer(InProviderType, InProviderBaseType, bIsBaseLayer))
		{
			return true;
		}

		if (InProviderType == nullptr || !InProviderType->IsChildOf(InProviderBaseType))
		{
			OutError = FString::Printf(TEXT("'%s' is not a %s."), *GetNameSafe(InProviderType), *InProviderBaseType->GetName());
		}
		else if (!FUAFLayeringEditorUtils::IsProviderTypeSupportedOnLayer(InProviderType, bIsBaseLayer))
		{
			OutError = FString::Printf(TEXT("'%s' is not supported on %s."), *InProviderType->GetName(), bIsBaseLayer ? TEXT("the base layer") : TEXT("a layer other than the base layer"));
		}
		else
		{
			OutError = FString::Printf(TEXT("'%s' is a base or hidden provider type; use a type derived from it."), *InProviderType->GetName());
		}
		return false;
	}

	static TArray<UScriptStruct*> GetAllowedProviderTypes(const TNonNullPtr<const UScriptStruct> InProviderBaseType, const bool bIsBaseLayer)
	{
		TArray<UScriptStruct*> Types;
		for (TObjectIterator<UScriptStruct> It; It; ++It)
		{
			if (UE::UAF::LayeringEditor::FUAFLayeringEditorUtils::IsProviderTypeOfferedOnLayer(*It, InProviderBaseType, bIsBaseLayer))
			{
				Types.Add(*It);
			}
		}
		return Types;
	}

	// The asset picker's rules, which CanUseAsLayerAsset covers only in part.
	static bool CanLayerTakeAsset(const UUAFLayerStack_EditorData& InEditorData, const UObject& InAsset, FString& OutError)
	{
		if (&InAsset == InEditorData.GetTypedOuter<UUAFLayerStack>())
		{
			OutError = FString::Printf(TEXT("'%s' is the layer stack itself, which cannot play itself."), *InAsset.GetPathName());
			return false;
		}

		// Saving drops a reference from a saved package to a transient object.
		if (InAsset.GetOutermost() == GetTransientPackage() && InEditorData.GetOutermost() != GetTransientPackage())
		{
			OutError = FString::Printf(TEXT("'%s' is transient, so the saved layer stack would lose it."), *InAsset.GetPathName());
			return false;
		}

		if (!FUAFLayerAssetProvider::CanUseAsLayerAsset(FAssetData(&InAsset), &InEditorData))
		{
			OutError = FString::Printf(TEXT("'%s' cannot be the content of a layer in this layer stack."), *InAsset.GetPathName());
			return false;
		}
		return true;
	}

	// An asset provider copied from another layer brings its asset, which the asset rules must take too.
	static bool CanLayerTakeContentProvider(const UUAFLayerStack_EditorData& InEditorData, const TInstancedStruct<FUAFLayerContentProviderBase>& InContentProvider,
		FString& OutError)
	{
		const FUAFLayerAssetProvider* AssetProvider = InContentProvider.GetPtr<FUAFLayerAssetProvider>();
		const UObject* Asset = AssetProvider ? AssetProvider->GetLayerAsset() : nullptr;
		return Asset == nullptr || CanLayerTakeAsset(InEditorData, *Asset, OutError);
	}
}

UUAFLayerStack* UUAFLayerStackEditingSubsystem::CreateLayerStackAsset(const FString& InPackagePath, const FString& InAssetName)
{
	// The factory lives in UAFLayeringEditor, which depends on this module.
	UClass* FactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/UAFLayeringEditor.UAFLayerStackFactory"));
	if (FactoryClass == nullptr || !FactoryClass->IsChildOf(UFactory::StaticClass()))
	{
		UE::UAF::Layering::Private::ReportError(TEXT("CreateLayerStackAsset: the layer stack factory is not loaded."));
		return nullptr;
	}

	return Cast<UUAFLayerStack>(UUAFRigVMAssetLibrary::CreateAsset(FactoryClass, FName(*InAssetName), InPackagePath));
}

UUAFLayer* UUAFLayerStackEditingSubsystem::GetBaseLayer(UUAFLayerStack* InLayerStack) const
{
	const UUAFLayerStack_EditorData* EditorData = UE::UAF::Layering::Private::GetEditorDataOrReportError(InLayerStack, TEXT("GetBaseLayer"));
	return EditorData ? EditorData->GetBaseLayer() : nullptr;
}

TArray<UUAFLayer*> UUAFLayerStackEditingSubsystem::GetLayers(UUAFLayerStack* InLayerStack) const
{
	const UUAFLayerStack_EditorData* EditorData = UE::UAF::Layering::Private::GetEditorDataOrReportError(InLayerStack, TEXT("GetLayers"));
	return EditorData ? ObjectPtrDecay(EditorData->Layers) : TArray<UUAFLayer*>();
}

UUAFLayer* UUAFLayerStackEditingSubsystem::FindLayer(UUAFLayerStack* InLayerStack, FName InLayerName) const
{
	const UUAFLayerStack_EditorData* EditorData = UE::UAF::Layering::Private::GetEditorDataOrReportError(InLayerStack, TEXT("FindLayer"));
	if (EditorData == nullptr)
	{
		return nullptr;
	}

	for (UUAFLayer* Layer : EditorData->GetAllLayers())
	{
		if (Layer && Layer->GetLayerName() == InLayerName)
		{
			return Layer;
		}
	}
	return nullptr;
}

UUAFLayer* UUAFLayerStackEditingSubsystem::AddLayer(UUAFLayerStack* InLayerStack, FName InLayerName, UObject* InAsset, const TInstancedStruct<FUAFLayerContentProviderBase>& InContentProvider,
	const TInstancedStruct<FUAFLayerBlendProviderBase>& InBlendProvider, int32 InIndex)
{
	using namespace UE::UAF::Layering::Private;

	UUAFLayerStack_EditorData* EditorData = GetEditorDataOrReportError(InLayerStack, TEXT("AddLayer"));
	if (EditorData == nullptr)
	{
		return nullptr;
	}

	// Checks every refusal it can before the transaction, so a refusal leaves no undo entry.
	// Cancelling a transaction nested in the caller's would cancel the caller's whole transaction.
	FString Error;
	constexpr bool bIsBaseLayer = false;
	if (InContentProvider.IsValid() && !IsProviderTypeAllowed(InContentProvider.GetScriptStruct(), FUAFLayerContentProviderBase::StaticStruct(), bIsBaseLayer, Error))
	{
		ReportError(*FString::Printf(TEXT("AddLayer: %s"), *Error));
		return nullptr;
	}
	if (InBlendProvider.IsValid() && !IsProviderTypeAllowed(InBlendProvider.GetScriptStruct(), FUAFLayerBlendProviderBase::StaticStruct(), bIsBaseLayer, Error))
	{
		ReportError(*FString::Printf(TEXT("AddLayer: %s"), *Error));
		return nullptr;
	}
	if (InIndex < INDEX_NONE || InIndex > EditorData->Layers.Num())
	{
		ReportError(*FString::Printf(TEXT("AddLayer: index %d is out of range; the layer stack has %d layers above the base layer."), InIndex, EditorData->Layers.Num()));
		return nullptr;
	}
	if (!InLayerName.IsNone() && FindLayer(InLayerStack, InLayerName) != nullptr)
	{
		ReportError(*FString::Printf(TEXT("AddLayer: the layer stack already has a layer named '%s'."), *InLayerName.ToString()));
		return nullptr;
	}
	if (InAsset != nullptr)
	{
		if (InContentProvider.IsValid() && !InContentProvider.GetScriptStruct()->IsChildOf(FUAFLayerAssetProvider::StaticStruct()))
		{
			ReportError(*FString::Printf(TEXT("AddLayer: an asset needs an asset content provider, not '%s'."), *InContentProvider.GetScriptStruct()->GetName()));
			return nullptr;
		}
		if (!CanLayerTakeAsset(*EditorData, *InAsset, Error))
		{
			ReportError(*FString::Printf(TEXT("AddLayer: %s"), *Error));
			return nullptr;
		}
	}
	else if (InContentProvider.IsValid() && !CanLayerTakeContentProvider(*EditorData, InContentProvider, Error))
	{
		ReportError(*FString::Printf(TEXT("AddLayer: %s"), *Error));
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("AddLayerAction", "Add Layer"));

	// A new layer already has an asset provider and the default blend, so an empty argument keeps them.
	UUAFLayer* NewLayer = NewObject<UUAFLayer>(EditorData, NAME_None, RF_Transactional);
	if (InContentProvider.IsValid())
	{
		NewLayer->SetLayerContentProvider(InContentProvider);
	}
	if (InBlendProvider.IsValid())
	{
		NewLayer->SetLayerBlendProvider(InBlendProvider);
	}
	NewLayer->RenameLayer(InLayerName);

	if (InAsset != nullptr)
	{
		// SetLayerAsset checks the loaded asset again, which the registry data above can miss.
		// Its refusal records nothing, and the new layer is not in the stack.
		FUAFLayerAssetProvider* AssetProvider = NewLayer->GetLayerContentProvider().GetMutablePtr<FUAFLayerAssetProvider>();
		if (AssetProvider == nullptr || !AssetProvider->SetLayerAsset(InAsset))
		{
			ReportError(*FString::Printf(TEXT("AddLayer: the layer refused '%s' as its asset."), *InAsset->GetPathName()));
			return nullptr;
		}
	}

	EditorData->Modify();
	if (InIndex == INDEX_NONE)
	{
		EditorData->Layers.Add(NewLayer);
	}
	else
	{
		EditorData->Layers.Insert(NewLayer, InIndex);
	}

	// OnLayerAdded names an unnamed layer and notifies the editor, as the layer stack editor's Add Layer does.
	EditorData->OnLayerAdded(NewLayer);
	return NewLayer;
}

bool UUAFLayerStackEditingSubsystem::RemoveLayer(UUAFLayerStack* InLayerStack, UUAFLayer* InLayer)
{
	using namespace UE::UAF::Layering::Private;

	UUAFLayerStack_EditorData* EditorData = GetEditorDataOrReportError(InLayerStack, TEXT("RemoveLayer"));
	if (EditorData == nullptr || !IsLayerGivenOrReportError(InLayer, TEXT("RemoveLayer")))
	{
		return false;
	}
	if (InLayer == EditorData->GetBaseLayer())
	{
		ReportError(TEXT("RemoveLayer: the base layer cannot be removed."));
		return false;
	}
	if (!EditorData->Layers.Contains(InLayer))
	{
		ReportError(*FString::Printf(TEXT("RemoveLayer: '%s' is not a layer of this layer stack."), *InLayer->GetLayerName().ToString()));
		return false;
	}

	EditorData->RemoveLayer(InLayer);
	return true;
}

bool UUAFLayerStackEditingSubsystem::MoveLayer(UUAFLayerStack* InLayerStack, UUAFLayer* InLayer, int32 InIndex)
{
	using namespace UE::UAF::Layering::Private;

	UUAFLayerStack_EditorData* EditorData = GetEditorDataOrReportError(InLayerStack, TEXT("MoveLayer"));
	if (EditorData == nullptr || !IsLayerGivenOrReportError(InLayer, TEXT("MoveLayer")))
	{
		return false;
	}
	if (InLayer == EditorData->GetBaseLayer())
	{
		ReportError(TEXT("MoveLayer: the base layer cannot be moved."));
		return false;
	}

	const int32 CurrentIndex = EditorData->Layers.Find(InLayer);
	if (CurrentIndex == INDEX_NONE)
	{
		ReportError(*FString::Printf(TEXT("MoveLayer: '%s' is not a layer of this layer stack."), *InLayer->GetLayerName().ToString()));
		return false;
	}
	if (!EditorData->Layers.IsValidIndex(InIndex))
	{
		ReportError(*FString::Printf(TEXT("MoveLayer: index %d is out of range; the layer stack has %d layers above the base layer."), InIndex, EditorData->Layers.Num()));
		return false;
	}
	if (InIndex == CurrentIndex)
	{
		return false;
	}

	EditorData->MoveLayerToIndex(InLayer, InIndex);
	return true;
}

UE::UAF::Layering::ELayerDataGenerationMode UUAFLayerStackEditingSubsystem::GetGenerationMode(UUAFLayerStack* InLayerStack) const
{
	const UUAFLayerStack_EditorData* EditorData = UE::UAF::Layering::Private::GetEditorDataOrReportError(InLayerStack, TEXT("GetGenerationMode"));
	return EditorData ? EditorData->GetGenerationMode() : UE::UAF::Layering::ELayerDataGenerationMode::AnimNodeOnly;
}

void UUAFLayerStackEditingSubsystem::SetGenerationMode(UUAFLayerStack* InLayerStack, UE::UAF::Layering::ELayerDataGenerationMode InGenerationMode)
{
	UUAFLayerStack_EditorData* EditorData = UE::UAF::Layering::Private::GetEditorDataOrReportError(InLayerStack, TEXT("SetGenerationMode"));
	if (EditorData == nullptr || EditorData->GenerationMode == InGenerationMode)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetGenerationModeAction", "Set Layer Stack Generation Mode"));
	EditorData->Modify();
	EditorData->GenerationMode = InGenerationMode;
	EditorData->BroadcastLayerStackChanged(EAnimNextEditorDataNotifType::PropertyChanged);
}

bool UUAFLayerStackEditingSubsystem::RenameLayer(UUAFLayer* InLayer, FName InNewName)
{
	using namespace UE::UAF::Layering::Private;

	UUAFLayerStack_EditorData* EditorData = GetLayerEditorDataOrReportError(InLayer, TEXT("RenameLayer"));
	if (EditorData == nullptr)
	{
		return false;
	}
	if (!EditorData->IsLayerNameValid(InLayer, InNewName))
	{
		ReportError(*FString::Printf(TEXT("RenameLayer: '%s' is empty or taken by another layer of the stack."), *InNewName.ToString()));
		return false;
	}
	if (InLayer->GetLayerName() == InNewName)
	{
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("RenameLayerAction", "Rename Layer"));
	InLayer->Modify();
	InLayer->RenameLayer(InNewName);
	EditorData->BroadcastLayerStackChanged(EAnimNextEditorDataNotifType::PropertyChanged);
	return true;
}

bool UUAFLayerStackEditingSubsystem::IsBaseLayer(UUAFLayer* InLayer) const
{
	return InLayer != nullptr && InLayer->IsA<UUAFBaseLayer>();
}

TInstancedStruct<FUAFLayerContentProviderBase> UUAFLayerStackEditingSubsystem::GetContentProvider(UUAFLayer* InLayer) const
{
	if (!UE::UAF::Layering::Private::IsLayerGivenOrReportError(InLayer, TEXT("GetContentProvider")))
	{
		return {};
	}
	return InLayer->GetLayerContentProvider();
}

bool UUAFLayerStackEditingSubsystem::SetContentProvider(UUAFLayer* InLayer, const TInstancedStruct<FUAFLayerContentProviderBase>& InContentProvider)
{
	using namespace UE::UAF::Layering::Private;

	UUAFLayerStack_EditorData* EditorData = GetLayerEditorDataOrReportError(InLayer, TEXT("SetContentProvider"));
	if (EditorData == nullptr)
	{
		return false;
	}

	FString Error;
	if (!IsProviderTypeAllowed(InContentProvider.GetScriptStruct(), FUAFLayerContentProviderBase::StaticStruct(), IsBaseLayer(InLayer), Error)
		|| !CanLayerTakeContentProvider(*EditorData, InContentProvider, Error))
	{
		ReportError(*FString::Printf(TEXT("SetContentProvider: %s"), *Error));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetLayerContentProviderAction", "Set Layer Content Provider"));
	InLayer->Modify();
	InLayer->SetLayerContentProvider(InContentProvider);
	EditorData->BroadcastLayerStackChanged(EAnimNextEditorDataNotifType::PropertyChanged);
	return true;
}

TInstancedStruct<FUAFLayerBlendProviderBase> UUAFLayerStackEditingSubsystem::GetBlendProvider(UUAFLayer* InLayer) const
{
	if (!UE::UAF::Layering::Private::IsLayerGivenOrReportError(InLayer, TEXT("GetBlendProvider")))
	{
		return {};
	}
	return InLayer->GetLayerBlendProvider();
}

bool UUAFLayerStackEditingSubsystem::SetBlendProvider(UUAFLayer* InLayer, const TInstancedStruct<FUAFLayerBlendProviderBase>& InBlendProvider)
{
	using namespace UE::UAF::Layering::Private;

	UUAFLayerStack_EditorData* EditorData = GetLayerEditorDataOrReportError(InLayer, TEXT("SetBlendProvider"));
	if (EditorData == nullptr)
	{
		return false;
	}

	// Anim node data leaves out a layer that has no blend provider.
	const bool bIsBaseLayer = IsBaseLayer(InLayer);
	if (!InBlendProvider.IsValid() && !bIsBaseLayer)
	{
		ReportError(*FString::Printf(TEXT("SetBlendProvider: layer '%s' needs a blend provider; only the base layer has none."), *InLayer->GetLayerName().ToString()));
		return false;
	}

	FString Error;
	if (InBlendProvider.IsValid() && !IsProviderTypeAllowed(InBlendProvider.GetScriptStruct(), FUAFLayerBlendProviderBase::StaticStruct(), bIsBaseLayer, Error))
	{
		ReportError(*FString::Printf(TEXT("SetBlendProvider: %s"), *Error));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetLayerBlendProviderAction", "Set Layer Blend Provider"));
	InLayer->Modify();
	InLayer->SetLayerBlendProvider(InBlendProvider);
	EditorData->BroadcastLayerStackChanged(EAnimNextEditorDataNotifType::PropertyChanged);
	return true;
}

bool UUAFLayerStackEditingSubsystem::SetLayerAsset(UUAFLayer* InLayer, UObject* InAsset)
{
	using namespace UE::UAF::Layering::Private;

	UUAFLayerStack_EditorData* EditorData = GetLayerEditorDataOrReportError(InLayer, TEXT("SetLayerAsset"));
	if (EditorData == nullptr)
	{
		return false;
	}

	FUAFLayerAssetProvider* AssetProvider = InLayer->GetLayerContentProvider().GetMutablePtr<FUAFLayerAssetProvider>();
	if (AssetProvider == nullptr)
	{
		ReportError(*FString::Printf(TEXT("SetLayerAsset: layer '%s' has no asset content provider."), *InLayer->GetLayerName().ToString()));
		return false;
	}

	FString Error;
	if (InAsset != nullptr && !CanLayerTakeAsset(*EditorData, *InAsset, Error))
	{
		ReportError(*FString::Printf(TEXT("SetLayerAsset: %s"), *Error));
		return false;
	}

	// A layer loaded from an older asset can have an asset provider with no owning layer, and SetLayerAsset needs one.
	AssetProvider->SetOwningLayer(InLayer);
	if (!AssetProvider->SetLayerAsset(InAsset))
	{
		ReportError(*FString::Printf(TEXT("SetLayerAsset: layer '%s' refused '%s'."), *InLayer->GetLayerName().ToString(), *GetPathNameSafe(InAsset)));
		return false;
	}
	return true;
}

UObject* UUAFLayerStackEditingSubsystem::GetLayerAsset(UUAFLayer* InLayer) const
{
	if (!UE::UAF::Layering::Private::IsLayerGivenOrReportError(InLayer, TEXT("GetLayerAsset")))
	{
		return nullptr;
	}

	const FUAFLayerAssetProvider* AssetProvider = InLayer->GetLayerContentProvider().GetPtr<FUAFLayerAssetProvider>();
	return AssetProvider ? AssetProvider->GetLayerAsset() : nullptr;
}

TArray<UScriptStruct*> UUAFLayerStackEditingSubsystem::GetAllowedContentProviderTypes(UUAFLayer* InLayer) const
{
	if (!UE::UAF::Layering::Private::IsLayerGivenOrReportError(InLayer, TEXT("GetAllowedContentProviderTypes")))
	{
		return {};
	}
	return UE::UAF::Layering::Private::GetAllowedProviderTypes(FUAFLayerContentProviderBase::StaticStruct(), IsBaseLayer(InLayer));
}

TArray<UScriptStruct*> UUAFLayerStackEditingSubsystem::GetAllowedBlendProviderTypes(UUAFLayer* InLayer) const
{
	if (!UE::UAF::Layering::Private::IsLayerGivenOrReportError(InLayer, TEXT("GetAllowedBlendProviderTypes")))
	{
		return {};
	}
	return UE::UAF::Layering::Private::GetAllowedProviderTypes(FUAFLayerBlendProviderBase::StaticStruct(), IsBaseLayer(InLayer));
}

#undef LOCTEXT_NAMESPACE
