// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/StructDataCache.h"

#if WITH_LIVE_CODING
#include "ILiveCodingModule.h"
#endif

#include "Containers/StripedMap.h"
#include "EngineLogs.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "StructUtils/InstancedStruct.h"
#include "Variables/UAFNativeInputVariables.h"
#include "Variables/UAFVariableTypeConversion.h"
#include "UObject/ObjectKey.h"

namespace UE::UAF
{

namespace Private
{
	static TStripedMap<32, TObjectKey<const UScriptStruct>, TSharedRef<FStructDataCache>> GStructDataMap;

#if WITH_LIVE_CODING
	void HandleLiveCodingPatchComplete()
	{
		GStructDataMap.ForEach([](const TPair<TObjectKey<const UScriptStruct>, TSharedRef<FStructDataCache>>& InStructData)
		{
			InStructData.Value->Rebuild();
		});
	}

	FDelegateHandle LiveCodingPatchHandle;
#endif

	FDelegateHandle PreExitHandle;
}

FStructDataCache::FStructDataCache(const UScriptStruct* InStruct)
	: WeakStruct(InStruct)
{
	Rebuild();
}

TSharedRef<FStructDataCache> FStructDataCache::GetStructInfo(const UScriptStruct* InStruct)
{
	auto ProduceStructData = [InStruct]()
	{
		return MakeShared<FStructDataCache>(InStruct);
	};

	return Private::GStructDataMap.FindOrProduce(InStruct, ProduceStructData);
}

void FStructDataCache::RebuildStructInfo(const UScriptStruct* InStruct)
{
	Private::GStructDataMap.FindAndApply(TObjectKey<const UScriptStruct>(InStruct), [](const TSharedRef<FStructDataCache>& Entry) { Entry->Rebuild(); });
}

FGuid FStructDataCache::MakeVariableGuid(const FProperty* InProperty)
{
	check(InProperty);
	return FGuid::NewDeterministicGuid(InProperty->GetPathName(), FCrc::StrCrc32<TCHAR>(TEXT("StructBasedSharedVariableEntry")));
}

EUAFVariableScope FStructDataCache::GetVariableScope(FName InVariableName) const
{
	const UScriptStruct* Struct = WeakStruct.Get();
	return bIsInputStruct && Struct != nullptr && Struct->FindPropertyByName(InVariableName) != nullptr ? EUAFVariableScope::Input : EUAFVariableScope::Internal;
}

void FStructDataCache::Rebuild()
{
	Properties.Reset();
	bIsInputStruct = false;

	const UScriptStruct* Struct = WeakStruct.Get();
	if (Struct == nullptr)
	{
		InputVariableDefaults.Reset();
		return;
	}

	// Grab all the struct's properties
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		Properties.Add({*It, FAnimNextParamType::FromProperty(*It) });
	}

	// Sort by offset
	Properties.Sort([](const FPropertyInfo& InA, const FPropertyInfo& InB)
	{
		return InA.Property->GetOffset_ForInternal() < InB.Property->GetOffset_ForInternal();
	});

	if (!IsNativeInputVariablesStruct(Struct))
	{
		InputVariableDefaults.Reset();
		return;
	}

	// An Input struct's members move to the input variable context. Members a property bag can't hold are unreachable.
	TArray<FPropertyBagPropertyDesc> InputDescs;
	InputDescs.Reserve(Properties.Num());
	for (const FPropertyInfo& PropertyInfo : Properties)
	{
		FPropertyBagPropertyDesc Desc(PropertyInfo.Property->GetFName(), PropertyInfo.Property);
		if (Desc.ValueType == EPropertyBagPropertyType::None || PropertyInfo.Property->ArrayDim > 1)
		{
			UE_LOGF(LogAnimation, Error,
				"FStructDataCache: Input member '%ls.%ls' has a type the input variable context can't hold; it is not reachable as a variable.",
				*Struct->GetName(),
				*PropertyInfo.Property->GetName());
			continue;
		}
		Desc.ID = MakeVariableGuid(PropertyInfo.Property);
		InputDescs.Add(MoveTemp(Desc));
	}

	// Rebuilt with the properties because member offsets and native defaults can change (live coding, struct edits)
	FInstancedPropertyBag NewInputVariableDefaults;
	bool bBuilt = InputDescs.IsEmpty() || NewInputVariableDefaults.AddProperties(InputDescs) == EPropertyBagAlterationResult::Success;
	if (bBuilt && !InputDescs.IsEmpty())
	{
		// Copy through the properties: a bitfield bool shares its byte with its neighbors
		FInstancedStruct StructDefaults;
		StructDefaults.InitializeAs(Struct);
		const UPropertyBag* InputBag = NewInputVariableDefaults.GetPropertyBagStruct();
		uint8* InputMemory = NewInputVariableDefaults.GetMutableValue().GetMemory();
		for (const FPropertyBagPropertyDesc& InputDesc : InputDescs)
		{
			const FProperty* Property = Struct->FindPropertyByName(InputDesc.Name);
			const FPropertyBagPropertyDesc* BagDesc = InputBag->FindPropertyDescByName(InputDesc.Name);
			bBuilt &= Property != nullptr && BagDesc != nullptr && Private::CopyPropertyValueCoerced(Property, Property->ContainerPtrToValuePtr<uint8>(StructDefaults.GetMemory()),
				BagDesc->CachedProperty, BagDesc->CachedProperty->ContainerPtrToValuePtr<uint8>(InputMemory));
		}
	}

	// The base class decides the scope (containers check it too), so a failed build leaves the members unreachable
	bIsInputStruct = true;
	Properties.Reset();
	if (!bBuilt)
	{
		UE_LOGF(LogAnimation, Error, "FStructDataCache: failed to build Input variable defaults for '%ls'; its members are not reachable as variables.", *Struct->GetName());
		InputVariableDefaults.Reset();
		return;
	}

	// RigVM externals can bind straight to the defaults memory (no input context), so keep it when the layout is unchanged.
	// A layout change (live coding, struct edit) frees it; those VMs rebind when the assets referencing the struct recompile.
	const UPropertyBag* NewBag = NewInputVariableDefaults.GetPropertyBagStruct();
	if (NewBag != nullptr && NewBag == InputVariableDefaults.GetPropertyBagStruct())
	{
		NewBag->CopyScriptStruct(InputVariableDefaults.GetMutableValue().GetMemory(), NewInputVariableDefaults.GetValue().GetMemory());
	}
	else
	{
		InputVariableDefaults = MoveTemp(NewInputVariableDefaults);
	}
}

void FStructDataCache::Init()
{
	// Modules shut down after the UObject system purges its objects on exit, so release the cache before that
	if (!Private::PreExitHandle.IsValid())
	{
		Private::PreExitHandle = FCoreDelegates::OnPreExit.AddStatic(&FStructDataCache::ReleaseAll);
	}

#if WITH_LIVE_CODING
	if (!Private::LiveCodingPatchHandle.IsValid())
	{
		if (ILiveCodingModule* LiveCoding = FModuleManager::GetModulePtr<ILiveCodingModule>(LIVE_CODING_MODULE_NAME))
		{
			Private::LiveCodingPatchHandle = LiveCoding->GetOnPatchCompleteDelegate().AddStatic(&Private::HandleLiveCodingPatchComplete);
		}
	}
#endif
}

void FStructDataCache::Destroy()
{
	FCoreDelegates::OnPreExit.Remove(Private::PreExitHandle);
	Private::PreExitHandle.Reset();

#if WITH_LIVE_CODING
	if (ILiveCodingModule* LiveCoding = FModuleManager::GetModulePtr<ILiveCodingModule>(LIVE_CODING_MODULE_NAME))
	{
		LiveCoding->GetOnPatchCompleteDelegate().Remove(Private::LiveCodingPatchHandle);
	}
	Private::LiveCodingPatchHandle.Reset();
#endif

	// Also covers a module unload that is not an exit
	ReleaseAll();
}

void FStructDataCache::ReleaseAll()
{
	// Input defaults hold a UPropertyBag. If the map still held them when the UObject system frees it, the static
	// map's destructor would read the freed bag at exit.
	Private::GStructDataMap.Empty();
}


}