// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAssetInstance.h"

#include "AnimNextRigVMAsset.h"
#include "ObjectTrace.h"
#include "Logging/StructuredLog.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/VariableOverrides.h"
#include "Variables/VariableOverridesCollection.h"
#include "UAFAssetInstanceComponent.h"
#include "Module/AnimNextModuleInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAssetInstance)

void FUAFAssetInstance::InitializeVariables(const TSharedPtr<const UE::UAF::FVariableOverridesCollection>& InOverrides, bool bInstanceLocalOwnVariables)
{
	Variables.Initialize(*this, InOverrides, bInstanceLocalOwnVariables);
}

void FUAFAssetInstance::InitializeFromStruct(const UScriptStruct* InStruct)
{
	check(Asset == nullptr && HostInstance == nullptr);

	if (InStruct == nullptr)
	{
		return;
	}

	Variables.Reset();
	Variables.OwningInstance = this;
	Variables.AddVariablesContainer(InStruct, *this, nullptr);
}

#if WITH_EDITOR
void FUAFAssetInstance::MigrateVariables()
{
	Variables.Migrate(*this);
}
#endif

void FUAFAssetInstance::CopyDefaultComponents()
{
	Components = GetAsset<UUAFRigVMAsset>()->Components;
}

void FUAFAssetInstance::BindDefaultComponents()
{
	// A bind can add components through GetOrAddComponent, which binds them itself and may reallocate the array.
	// Each component lives in its own allocation, so the one being bound stays valid.
	const int32 NumComponentsToBind = Components.Num();
	for (int32 ComponentIndex = 0; ComponentIndex < NumComponentsToBind; ++ComponentIndex)
	{
		FUAFAssetInstanceComponent& Component = Components[ComponentIndex].GetMutable<FUAFAssetInstanceComponent>();
		Component.Instance = this;
		Component.OnBindToInstance();
	}
}

void FUAFAssetInstance::ReleaseComponents()
{
	Components.Empty();
}

FUAFAssetInstance::FUAFAssetInstance(UScriptStruct* InScriptStruct)
	: ScriptStruct(InScriptStruct)
{
	check(ScriptStruct != nullptr);
#if UAF_TRACE_ENABLED
	UniqueId = FObjectTrace::AllocateInstanceId();
#endif
}

FUAFAssetInstance::FUAFAssetInstance(const UUAFSharedVariables* InAsset, FUAFAssetInstance* InHost)
	: FUAFAssetInstance(StaticStruct())
{
	InitializeFromAsset(InAsset, InHost);
}

void FUAFAssetInstance::InitializeFromAsset(const UUAFSharedVariables* InAsset, FUAFAssetInstance* InHost)
{
	Asset = InAsset;
	HostInstance = InHost;

	ReleaseComponents();

	if (Asset == nullptr)
	{
		Variables.Reset();
		return;
	}

	CopyDefaultComponents();

	// Variables declared on the asset itself are per instance, so each instance of the asset holds its own copy
	InitializeVariables(nullptr, /*bInstanceLocalOwnVariables*/ true);

	// Components bind only once the variables they read are in place
	BindDefaultComponents();
}

#if DO_CHECK
bool FUAFAssetInstance::LayoutMatches(const FInstancedPropertyBag& InPropertyBag) const
{
	const UPropertyBag* PropertyBagStruct = InPropertyBag.GetPropertyBagStruct();
	if (PropertyBagStruct == nullptr)
	{
		return Variables.NumInternalVariables == 0;
	}

	if (Variables.NumInternalVariables != InPropertyBag.GetNumPropertiesInBag())
	{
		UE_LOGF(LogAnimation, Warning, "FUAFAssetInstance::LayoutMatches: Number of internal variables does not match number of properties in PropertyBag.");
		return false;
	}

	bool bMatches = true;
	TConstArrayView<FPropertyBagPropertyDesc> Descs = PropertyBagStruct->GetPropertyDescs();
	Variables.ForEachVariable([&Descs, &bMatches](FName InName, const FAnimNextParamType& InType, int32 InVariableIndex)
	{
		if (!Descs.IsValidIndex(InVariableIndex))
		{
			UE_LOGF(LogAnimation, Warning, "FUAFAssetInstance::LayoutMatches: Variable Index %d is not a valid index into the PropertyBag's description.", InVariableIndex);
			bMatches = false;
			return false;
		}

		const FPropertyBagPropertyDesc& Desc = Descs[InVariableIndex];
		if (Desc.Name != InName)
		{
			UE_LOGF(LogAnimation, Warning, "FUAFAssetInstance::LayoutMatches: Variable name [%ls] does not match the PropertyBag's entry name [%ls].", *InName.ToString(), *Desc.Name.ToString());
			bMatches = false;
			return false;
		}

		if (Desc.ValueType != InType.GetValueType() ||
			Desc.ContainerTypes.GetFirstContainerType() != InType.GetContainerType() ||
			Desc.ValueTypeObject != InType.GetValueTypeObject())
		{
			UE_LOGF(LogAnimation, Warning, "FUAFAssetInstance::LayoutMatches: Variable type does not match the type of the PropertyBag's entry.");
			bMatches = false;
			return false;
		}

		return true;
	});

	return bMatches;
}
#endif

FUAFAssetInstanceComponent* FUAFAssetInstance::TryGetComponent(const UScriptStruct* InStruct)
{
	checkf(InStruct->IsChildOf<FUAFAssetInstanceComponent>(), TEXT("ComponentType type must derive from FUAFAssetInstanceComponent"));

	for (TInstancedStruct<FUAFAssetInstanceComponent>& Component : Components)
	{
		if(Component.GetScriptStruct()->IsChildOf(InStruct))
		{
			return Component.GetMutablePtr<FUAFAssetInstanceComponent>();
		}
	}

	return nullptr;
}

FAnimNextModuleInstance* FUAFAssetInstance::GetRootInstance()
{
	for (FUAFAssetInstance* CurrentHost = this; CurrentHost != nullptr; CurrentHost = CurrentHost->HostInstance)
	{
		if (CurrentHost->HostInstance == nullptr)
		{
			return CurrentHost->AsPtr<FAnimNextModuleInstance>();
		}
	}

	return nullptr;
}
