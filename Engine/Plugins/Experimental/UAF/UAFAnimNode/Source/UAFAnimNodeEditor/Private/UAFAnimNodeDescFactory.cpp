// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimNodeDescFactory.h"

#include "AssetRegistry/AssetData.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasParameterBindings.h"
#include "Templates/SubclassOf.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "UAFAnimNodeDescFactory"

namespace UE::UAF
{
namespace Private
{
	// Gives Desc the Asset, when the node type holds its asset in a property that accepts it. False when Desc takes no
	// asset, or holds its asset in a property that does not accept this one or does not say what class it accepts.
	static bool TrySetDescAsset(TInstancedStruct<FUAFAnimNodeDesc>& Desc, UObject* Asset)
	{
		FUAFAnimNodeDesc* DescPtr = Desc.GetMutablePtr();
		const IUAFAnimNodeDescHasAsset* HasAsset = DescPtr != nullptr ? Cast<IUAFAnimNodeDescHasAsset>(DescPtr) : nullptr;
		if (HasAsset == nullptr || Asset == nullptr)
		{
			return false;
		}

		const FProperty* AssetProperty = FindFProperty<FProperty>(Desc.GetScriptStruct(), HasAsset->GetAssetPropertyName());
		uint8* DescMemory = Desc.GetMutableMemory();

		if (const FObjectPropertyBase* ObjectProperty = CastField<const FObjectPropertyBase>(AssetProperty))
		{
			if (!Asset->IsA(ObjectProperty->PropertyClass))
			{
				return false;
			}

			ObjectProperty->SetObjectPropertyValue_InContainer(DescMemory, Asset);
			return true;
		}

		if (const FStructProperty* StructProperty = CastField<const FStructProperty>(AssetProperty);
			StructProperty != nullptr && StructProperty->Struct == FBindableObject::StaticStruct())
		{
			// A bindable without a class filter takes any object, which says nothing about whether the node is meant
			// for this asset
			FBindableObject* BindableObject = StructProperty->ContainerPtrToValuePtr<FBindableObject>(DescMemory);
			const UClass* ObjectClass = BindableObject->GetObjectClass();
			if (ObjectClass == nullptr || !Asset->IsA(ObjectClass))
			{
				return false;
			}

			BindableObject->SetConstantValue(Asset);
			return true;
		}

		return false;
	}
}

TMap<FTopLevelAssetPath, FUAFAnimNodeDataFactory::FInitializerInfo> FUAFAnimNodeDataFactory::AssetInitializers;
TArray<FTopLevelAssetPath> FUAFAnimNodeDataFactory::AllSupportedObjectClassPaths;

const FUAFAnimNodeDataFactory::FInitializerInfo* FUAFAnimNodeDataFactory::FindAssetInitializer(const UClass* Class)
{
	check(Class != nullptr);
	FInitializerInfo* InitializerInfo;
	const UClass* SearchClass = Class;
	do
	{
		InitializerInfo = AssetInitializers.Find(SearchClass->GetClassPathName());
		SearchClass = SearchClass->GetSuperClass();
	}
	while (InitializerInfo == nullptr && SearchClass != nullptr);
	return InitializerInfo;
}

FTopLevelAssetPath FUAFAnimNodeDataFactory::RegisterAsset(TSubScriptStructOf<FUAFAnimNodeDesc> AnimNodeDataType, UClass* ObjectClass, FAssetInitializer&& Initializer)
{
	const FTopLevelAssetPath ClassPathName = ObjectClass->GetClassPathName();
	
	// todo: we may want to support this for licensee overrides
	checkf(AssetInitializers.Contains(ClassPathName) == false, TEXT("Attempting to register type %s in UAF::FUAFAnimNodeDataFactory twice"), *ObjectClass->GetFullName());

	// A fixed descriptor type does not depend on the slot, so the initializer ignores it
	FChosenDescInitializer SlotInitializer = [Initializer = MoveTemp(Initializer)](UObject* Object, const FAssetFilterContext& Context)
		{
			return Initializer(Object);
		};

	AssetInitializers.Add(ClassPathName, FInitializerInfo(AnimNodeDataType, MoveTemp(SlotInitializer)));
	AllSupportedObjectClassPaths.Add(ClassPathName);
	return ClassPathName;
}

FTopLevelAssetPath FUAFAnimNodeDataFactory::RegisterAssetWithChosenDesc(TSubScriptStructOf<FUAFAnimNodeDesc> DeclaredDataType, UClass* ObjectClass, FChosenDescInitializer&& Initializer, FAssetFilter&& AssetFilter, FLoadedAssetFilter&& LoadedAssetFilter)
{
	const FTopLevelAssetPath ClassPathName = RegisterAsset(DeclaredDataType, ObjectClass, FAssetInitializer());

	// The loaded overload of IsAssetAllowed asks LoadedAssetFilter in place of AssetFilter. Without an AssetFilter, the
	// registry overload applies the fixed type rule, which the loaded overload would skip, so the two would disagree
	const bool bKeepLoadedAssetFilter = ensureMsgf(!LoadedAssetFilter || AssetFilter,
		TEXT("RegisterAssetWithChosenDesc: %s gives a LoadedAssetFilter without an AssetFilter. The factory ignores it"), *ClassPathName.ToString());

	FInitializerInfo& InitializerInfo = AssetInitializers.FindChecked(ClassPathName);
	InitializerInfo.Initializer = MoveTemp(Initializer);
	InitializerInfo.bChoosesDescPerAsset = true;
	InitializerInfo.AssetFilter = MoveTemp(AssetFilter);
	if (bKeepLoadedAssetFilter)
	{
		InitializerInfo.LoadedAssetFilter = MoveTemp(LoadedAssetFilter);
	}

	return ClassPathName;
}

bool FUAFAnimNodeDataFactory::IsDescTypeAllowed(const UScriptStruct* DescType, const FAssetFilterContext& Context)
{
	return Context.bAllowModifiers || DescType == nullptr || !DescType->IsChildOf(FUAFModifierAnimNodeDesc::StaticStruct());
}

bool FUAFAnimNodeDataFactory::IsAllowedByInitializer(const FInitializerInfo& InitializerInfo, TFunctionRef<FAssetData()> MakeAssetData, const FAssetFilterContext& Context, FText* OutReason)
{
	if (InitializerInfo.AssetFilter)
	{
		return InitializerInfo.AssetFilter(MakeAssetData(), Context, OutReason);
	}

	if (IsDescTypeAllowed(InitializerInfo.AnimNodeDataType.Get(), Context))
	{
		return true;
	}

	if (OutReason != nullptr)
	{
		*OutReason = LOCTEXT("ModifierRefused", "This asset makes a modifier, which needs an input pose, and this slot gives no input pose.");
	}
	return false;
}

bool FUAFAnimNodeDataFactory::IsAssetAllowed(const FAssetData& AssetData, const FAssetFilterContext& Context, FText* OutReason)
{
	// A filter writes the reason only when it refuses, so a reason from an earlier call must not survive
	if (OutReason != nullptr)
	{
		*OutReason = FText::GetEmpty();
	}

	const UClass* AssetClass = AssetData.GetClass();
	if (AssetClass == nullptr)
	{
		return false;
	}

	const FInitializerInfo* InitializerInfo = FindAssetInitializer(AssetClass);
	if (InitializerInfo == nullptr)
	{
		return false;
	}

	return IsAllowedByInitializer(*InitializerInfo, [&AssetData]() { return AssetData; }, Context, OutReason);
}

bool FUAFAnimNodeDataFactory::IsAssetAllowed(const UObject* Asset, const FAssetFilterContext& Context)
{
	if (Asset == nullptr)
	{
		return false;
	}

	const FInitializerInfo* InitializerInfo = FindAssetInitializer(Asset->GetClass());
	if (InitializerInfo == nullptr)
	{
		return false;
	}

	if (InitializerInfo->LoadedAssetFilter)
	{
		return InitializerInfo->LoadedAssetFilter(Asset, Context, nullptr);
	}

	return IsAllowedByInitializer(*InitializerInfo, [Asset]() { return FAssetData(Asset); }, Context, nullptr);
}

FText FUAFAnimNodeDataFactory::GetAssetRefusedReason(const UObject* Asset, const FAssetFilterContext& Context)
{
	const FInitializerInfo* InitializerInfo = Asset != nullptr ? FindAssetInitializer(Asset->GetClass()) : nullptr;
	if (InitializerInfo == nullptr)
	{
		return FText::GetEmpty();
	}

	FText Reason;
	const bool bAllowed = InitializerInfo->LoadedAssetFilter
		? InitializerInfo->LoadedAssetFilter(Asset, Context, &Reason)
		: IsAllowedByInitializer(*InitializerInfo, [Asset]() { return FAssetData(Asset); }, Context, &Reason);
	if (bAllowed)
	{
		return FText::GetEmpty();
	}

	ensureMsgf(!Reason.IsEmpty(), TEXT("The filter for %s refused %s without a reason"), *Asset->GetClass()->GetName(), *Asset->GetName());
	return Reason;
}

void FUAFAnimNodeDataFactory::SpawnAssetRefusedNotification(const UObject* Asset, const FAssetFilterContext& Context)
{
	// A commandlet or an automation run without a UI has no notification area
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	SpawnAssetRefusedNotification(Asset, GetAssetRefusedReason(Asset, Context));
}

void FUAFAnimNodeDataFactory::SpawnAssetRefusedNotification(const UObject* Asset, const FText& Reason)
{
	// A commandlet or an automation run without a UI has no notification area
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	// Every filter gives a reason when it refuses. The general message is for a refusal that no filter makes: an
	// initializer that makes no descriptor after the filter allowed the asset, for example because the registry tags
	// are out of date, or a refusal by another factory
	FNotificationInfo Info(Reason.IsEmpty()
		? FText::Format(
			LOCTEXT("AssetRefused", "Cannot use '{0}' here, because the node it makes does not suit this slot."),
			FText::FromString(GetNameSafe(Asset)))
		: FText::Format(
			LOCTEXT("AssetRefusedWithReason", "Cannot use '{0}': {1}"),
			FText::FromString(GetNameSafe(Asset)), Reason));
	Info.ExpireDuration = 8.0f;
	FSlateNotificationManager::Get().AddNotification(Info);
}

TInstancedStruct<FUAFAnimNodeDesc> FUAFAnimNodeDataFactory::CreateUAFAnimNodeDataFromObjectForSlot(UObject* Object, const FAssetFilterContext& Context)
{
	check(Object != nullptr);

	const FInitializerInfo* InitializerInfo = FindAssetInitializer(Object->GetClass());
	if (ensureMsgf(InitializerInfo != nullptr, TEXT("Unsupported object type (%s) passed to UAF::FAnimNodeFactory"), *Object->GetClass()->GetFullName()))
	{
		TInstancedStruct<FUAFAnimNodeDesc> Result = InitializerInfo->Initializer(Object, Context);

		// GetRegisteredObjectClasses filters on the declared type, so a result outside it would reach a slot
		// that asked for a narrower type. Refuse it, as a slot refuses any asset that does not suit it
		const UScriptStruct* ResultStruct = Result.GetScriptStruct();
		if (!ensureMsgf(ResultStruct == nullptr || ResultStruct->IsChildOf(InitializerInfo->AnimNodeDataType.Get()),
			TEXT("The initializer for %s made a %s, which does not derive from the declared %s"),
			*Object->GetClass()->GetName(), *ResultStruct->GetName(), *InitializerInfo->AnimNodeDataType->GetName()))
		{
			return TInstancedStruct<FUAFAnimNodeDesc>();
		}

		// The fixed type rule of IsAssetAllowed. Tested on the result, so it also holds for an initializer that
		// picks the type and does not check the slot itself
		if (!IsDescTypeAllowed(ResultStruct, Context))
		{
			return TInstancedStruct<FUAFAnimNodeDesc>();
		}

		// A new node offers a binding for each Parameter variable of its asset.
		if (Result.IsValid())
		{
			RefreshParameterBindings(Result.GetMutable());
		}

		return Result;
	}

	return TInstancedStruct<FUAFAnimNodeDesc>();
}

TInstancedStruct<FUAFAnimNodeDesc> FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectWithSettings(UObject* Asset, const TInstancedStruct<FUAFAnimNodeDesc>& CurrentDesc)
{
	return CreateUAFAnimNodeDescFromObjectForSlot(Asset, CurrentDesc, /*bAllowModifiers*/ true);
}

TInstancedStruct<FUAFAnimNodeDesc> FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(UObject* Asset, const TInstancedStruct<FUAFAnimNodeDesc>& CurrentDesc, bool bAllowModifiers)
{
	FAssetFilterContext Context;
	Context.bAllowModifiers = bAllowModifiers;
	Context.CurrentDescType = CurrentDesc.GetScriptStruct();

	TInstancedStruct<FUAFAnimNodeDesc> FromAsset = CreateUAFAnimNodeDataFromObjectForSlot(Asset, Context);

	const UScriptStruct* NewStruct = FromAsset.GetScriptStruct();

	// The asset makes another type than the current one, but the current one takes the asset too, as a sequence
	// makes a Sequence Player and a Sequence Sampler takes a sequence. The author chose the current type, so it keeps
	// its type and settings and only its asset changes. Only when the asset made a node: a slot that refuses the asset
	// still refuses it.
	// A class registered with RegisterAssetWithChosenDesc picks the type for each asset, so the node takes the picked type.
	// For example, an Anim Tree node can hold any anim tree, but only a Modifier Tree node can play a modifier tree.
	if (NewStruct != nullptr && CurrentDesc.IsValid() && CurrentDesc.GetScriptStruct() != NewStruct
		&& !FindAssetInitializer(Asset->GetClass())->bChoosesDescPerAsset
		&& IsDescTypeAllowed(CurrentDesc.GetScriptStruct(), Context))
	{
		TInstancedStruct<FUAFAnimNodeDesc> KeptDesc = CurrentDesc;
		if (Private::TrySetDescAsset(KeptDesc, Asset))
		{
			KeptDesc.GetMutable().PostAssetReplaced();
			RefreshParameterBindings(KeptDesc.GetMutable());
			return KeptDesc;
		}
	}

	// If the asset produces a different type (or there's no prior value), there's nothing to retain
	if (NewStruct == nullptr || !CurrentDesc.IsValid() || CurrentDesc.GetScriptStruct() != NewStruct)
	{
		return FromAsset;
	}

	// Copy over any non-default properties from Factory generated Desc to a copy of CurrentDesc
	TInstancedStruct<FUAFAnimNodeDesc> Result = CurrentDesc;
	TInstancedStruct<FUAFAnimNodeDesc> DefaultInstance;
	DefaultInstance.InitializeAsScriptStruct(NewStruct);

	uint8* ResultMemory = Result.GetMutableMemory();
	const uint8* AssetMemory = FromAsset.GetMemory();
	const uint8* DefaultMemory = DefaultInstance.GetMemory();

	for (TFieldIterator<FProperty> PropertyIt(NewStruct); PropertyIt; ++PropertyIt)
	{
		const FProperty* Property = *PropertyIt;
		if (!Property->Identical_InContainer(AssetMemory, DefaultMemory))
		{
			Property->CopyCompleteValue_InContainer(ResultMemory, AssetMemory);
		}
	}

	// The copy takes a value from the asset only where that value differs from the default, so data that the
	// previous asset derived can survive it. The descriptor rebuilds that data from its new asset
	Result.GetMutable().PostAssetReplaced();

	// The copy keeps the previous asset's parameter bindings wherever the new asset's bindings are empty, which is their default.
	RefreshParameterBindings(Result.GetMutable());

	return Result;
}

void FUAFAnimNodeDataFactory::UnregisterAsset(const FTopLevelAssetPath& InObjectClassPath)
{
	check(InObjectClassPath.IsValid());

	int Removed = AssetInitializers.Remove(InObjectClassPath);
	ensure(Removed > 0);
	Removed = AllSupportedObjectClassPaths.Remove(InObjectClassPath);
	ensure(Removed > 0);
}

UAFANIMNODEEDITOR_API bool FUAFAnimNodeDataFactory::IsAssetRegistered(const UClass* AssetClass)
{
	return FindAssetInitializer(AssetClass) != nullptr;
}

const UScriptStruct* FUAFAnimNodeDataFactory::GetRegisteredDescType(const UClass* AssetClass)
{
	if (AssetClass == nullptr)
	{
		return nullptr;
	}

	const FInitializerInfo* InitializerInfo = FindAssetInitializer(AssetClass);
	return InitializerInfo != nullptr ? InitializerInfo->AnimNodeDataType.Get() : nullptr;
}

TArray<UClass*> FUAFAnimNodeDataFactory::GetRegisteredObjectClasses()
{
	TArray<UClass*> AllSupportedObjectClasses;
	AllSupportedObjectClasses.Reserve(AllSupportedObjectClassPaths.Num());
	for (const FTopLevelAssetPath& ClassName : AllSupportedObjectClassPaths)
	{
		if (UClass* Class = FindObject<UClass>(nullptr, ClassName.ToString()))
		{
			AllSupportedObjectClasses.Add(Class);
		}
	}
	return AllSupportedObjectClasses;
}

TArray<UClass*> FUAFAnimNodeDataFactory::GetRegisteredObjectClasses(TSubScriptStructOf<FUAFAnimNodeDesc> BaseAssetType)
{
	TArray<UClass*> CompatibleClasses;
	CompatibleClasses.Reserve(AllSupportedObjectClassPaths.Num());

	for (const TPair<FTopLevelAssetPath, FInitializerInfo>& Info : AssetInitializers)
	{
		if (Info.Value.AnimNodeDataType->IsChildOf(BaseAssetType.Get()))
		{
			if (UClass* Class = FindObject<UClass>(nullptr, Info.Key.ToString()))
			{
				CompatibleClasses.Add(Class);
			}
		}
	}

	return CompatibleClasses;
}
}

#undef LOCTEXT_NAMESPACE
