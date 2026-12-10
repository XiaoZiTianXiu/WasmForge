// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFInstanceVariableContainer.h"
#include "Variables/UAFVariableTypeConversion.h"

#include "AnimNextRigVMAsset.h"
#include "StructUtils/UserDefinedStruct.h"

#include "RigVMRuntimeAsset.h"
#include "Variables/StructDataCache.h"
#include "VariableOverrides.h"
#include "Param/ParamType.h"
#include "Variables/VariableOverridesCollection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFInstanceVariableContainer)

FUAFInstanceVariableContainer::FUAFInstanceVariableContainer(const FUAFAssetInstance& InHostInstance, const UScriptStruct* InStruct, const TSharedPtr<const UE::UAF::FVariableOverridesCollection>& InOverrides, int32 InOverridesIndex)
	: HostInstance(&InHostInstance)
{
	AssetOrStructData.Set<FStructType>(InStruct);
	StructDataCache = UE::UAF::FStructDataCache::GetStructInfo(InStruct);
	NumVariables = StructDataCache->GetProperties().Num();
	VariablesContainer.Set<FInstancedStruct>(FInstancedStruct());
	VariablesContainer.Get<FInstancedStruct>().InitializeAs(InStruct);

	Overrides = InOverrides;
	OverridesIndex = InOverridesIndex;
	ResolveOverrides();
}

FUAFInstanceVariableContainer::FUAFInstanceVariableContainer(const FUAFAssetInstance& InHostInstance, const UUAFRigVMAsset* InAsset, const TSharedPtr<const UE::UAF::FVariableOverridesCollection>& InOverrides, int32 InOverridesIndex)
	: HostInstance(&InHostInstance)
{
	AssetOrStructData.Set<FAssetType>(InAsset);
	NumVariables = InAsset->GetInternalVariableDefaults().GetNumPropertiesInBag();
	VariablesContainer.Set<FInstancedPropertyBag>(InAsset->GetInternalVariableDefaults());

	Overrides = InOverrides;
	OverridesIndex = InOverridesIndex;
	ResolveOverrides();
}

FUAFInstanceVariableContainer::FUAFInstanceVariableContainer(const FUAFAssetInstance& InHostInstance, const IRigVMRuntimeAssetInterface* InAsset, const TSharedPtr<const UE::UAF::FVariableOverridesCollection>& InOverrides, int32 InOverridesIndex)
	: HostInstance(&InHostInstance)
{
	TArray<FRigVMExternalVariable> ExternalVariables = const_cast<IRigVMRuntimeAssetInterface*>(InAsset)->GetExternalVariables();
	FInstancedPropertyBag DefaultProperties;
	
	for (const FRigVMExternalVariable& Variable : ExternalVariables)
	{
		// Add to schema
		DefaultProperties.AddProperty(Variable.GetName(), Variable.GetProperty());

		// Copy in the default value
		DefaultProperties.SetValue(Variable.GetName(), Variable.GetProperty(), InAsset->GetVariablesMemory());
	}
	
	NumVariables = DefaultProperties.GetNumPropertiesInBag();

	// Copy the variables into the container
	VariablesContainer.Set<FInstancedPropertyBag>(MoveTemp(DefaultProperties));

	const UObject* InterfaceObject = Cast< const UObject>(InAsset);
	TScriptInterface<const IRigVMRuntimeAssetInterface> Interface = InterfaceObject;
	AssetOrStructData.Set<FRigVMAssetType>(Interface);

	Overrides = InOverrides;
	OverridesIndex = InOverridesIndex;
	ResolveOverrides();
	
}

FUAFInstanceVariableContainer::FUAFInstanceVariableContainer(const FUAFAssetInstance& InHostInstance, const UObject* InAsset, const TSharedPtr<const UE::UAF::FVariableOverridesCollection>& InOverrides, int32 InOverridesIndex)
	: HostInstance(&InHostInstance)
{
	// @TODO: Possibly remove the above ctors, just move the body into here.
	if (const UUAFRigVMAsset* AsAsset = Cast<const UUAFRigVMAsset>(InAsset))
	{
		AssetOrStructData.Set<FAssetType>(AsAsset);
		NumVariables = AsAsset->GetInternalVariableDefaults().GetNumPropertiesInBag();
		VariablesContainer.Set<FInstancedPropertyBag>(AsAsset->GetInternalVariableDefaults());
	}
	else if (const UScriptStruct* AsStruct = Cast<const UScriptStruct>(InAsset))
	{
		AssetOrStructData.Set<FStructType>(AsStruct);
		StructDataCache = UE::UAF::FStructDataCache::GetStructInfo(AsStruct);
		NumVariables = StructDataCache->GetProperties().Num();
		VariablesContainer.Set<FInstancedStruct>(FInstancedStruct());
		VariablesContainer.Get<FInstancedStruct>().InitializeAs(AsStruct);
	}
	else if (const IRigVMRuntimeAssetInterface* AsRigVMAsset = Cast<const IRigVMRuntimeAssetInterface>(InAsset))
	{
		TArray<FRigVMExternalVariable> ExternalVariables = const_cast<IRigVMRuntimeAssetInterface*>(AsRigVMAsset)->GetExternalVariables();
		FInstancedPropertyBag DefaultProperties;
		for (const FRigVMExternalVariable& Variable : ExternalVariables)
		{
			DefaultProperties.AddProperty(Variable.GetName(), Variable.GetProperty());
			DefaultProperties.SetValue(Variable.GetName(), Variable.GetProperty(), AsRigVMAsset->GetVariablesMemory());
		}
		NumVariables = DefaultProperties.GetNumPropertiesInBag();
		VariablesContainer.Set<FInstancedPropertyBag>(MoveTemp(DefaultProperties));

		TScriptInterface<const IRigVMRuntimeAssetInterface> Interface = InAsset;
		AssetOrStructData.Set<FRigVMAssetType>(Interface);
	}
	else
	{
		// Null or unsupported source — leave fields default-constructed (NumVariables == 0).
		return;
	}

	Overrides = InOverrides;
	OverridesIndex = InOverridesIndex;
	ResolveOverrides();
}

EPropertyBagResult FUAFInstanceVariableContainer::GetVariable(int32 InVariableIndex, const FAnimNextParamType& InType, TArrayView<uint8> OutResult, const FProperty* InDestProperty) const
{
	using namespace UE::UAF;

	const bool bHasOverrides = ResolvedOverrides.Num() > 0;
	FAnimNextParamType FoundType;
	const uint8* Memory = nullptr;
	const FProperty* Property = nullptr;
	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			const FInstancedPropertyBag& Variables = VariablesContainer.Get<FInstancedPropertyBag>();
			
			const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();
			
			check(PropertyBag != nullptr);
			TConstArrayView<FPropertyBagPropertyDesc> Descs = PropertyBag->GetPropertyDescs();
			const FPropertyBagPropertyDesc& Desc = Descs[InVariableIndex];
			FoundType = FAnimNextParamType::FromPropertyBagPropertyDesc(Desc);
			Property = Desc.CachedProperty;
			if (bHasOverrides && ResolvedOverrides[InVariableIndex] != nullptr)
			{
				Memory = ResolvedOverrides[InVariableIndex];
			}
			else
			{
				Memory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(Variables.GetValue().GetMemory());
			}
			break;
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			const FStructDataCache::FPropertyInfo& PropertyInfo = StructDataCache->GetProperties()[InVariableIndex];
			FoundType = PropertyInfo.Type;
			Property = PropertyInfo.Property;
			if (bHasOverrides && ResolvedOverrides[InVariableIndex] != nullptr)
			{
				Memory = ResolvedOverrides[InVariableIndex];
			}
			else
			{
				const FInstancedStruct& Variables = VariablesContainer.Get<FInstancedStruct>();
				Memory = Property->ContainerPtrToValuePtr<uint8>(Variables.GetMemory());
			}
			break;
		}
	default:
		checkNoEntry();
		break;
	}

	if (FoundType != InType)
	{
		return Private::GetVariableFromMismatchedType(Property, FoundType, InType, Memory, OutResult.GetData(), InDestProperty);
	}

	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
	{
		*reinterpret_cast<bool*>(OutResult.GetData()) = BoolProperty->GetPropertyValue(Memory);
	}
	else
	{
		Property->CopyCompleteValue(OutResult.GetData(), Memory);
	}

	return EPropertyBagResult::Success;
}

EPropertyBagResult FUAFInstanceVariableContainer::AccessVariable(int32 InVariableIndex, const FAnimNextParamType& InType, TArrayView<uint8>& OutResult)
{
	using namespace UE::UAF;

	const bool bHasOverrides = ResolvedOverrides.Num() > 0;
	FAnimNextParamType FoundType;
	uint8* Memory = nullptr;
	const FProperty* Property = nullptr;
	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			FInstancedPropertyBag& Variables = VariablesContainer.Get<FInstancedPropertyBag>();
			
			const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();
			
			check(PropertyBag != nullptr);
			TConstArrayView<FPropertyBagPropertyDesc> Descs = PropertyBag->GetPropertyDescs();
			const FPropertyBagPropertyDesc& Desc = Descs[InVariableIndex];
			FoundType = FAnimNextParamType::FromPropertyBagPropertyDesc(Desc);
			Property = Desc.CachedProperty;
			if (bHasOverrides && ResolvedOverrides[InVariableIndex] != nullptr)
			{
				Memory = ResolvedOverrides[InVariableIndex];
			}
			else
			{
				Memory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(Variables.GetMutableValue().GetMemory());
			}
			break;
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			const FStructDataCache::FPropertyInfo& PropertyInfo = StructDataCache->GetProperties()[InVariableIndex];
			Property = PropertyInfo.Property;
			FoundType = PropertyInfo.Type;
			if (bHasOverrides && ResolvedOverrides[InVariableIndex] != nullptr)
			{
				Memory = ResolvedOverrides[InVariableIndex];
			}
			else
			{
				FInstancedStruct& Variables = VariablesContainer.Get<FInstancedStruct>();
				Memory = PropertyInfo.Property->ContainerPtrToValuePtr<uint8>(Variables.GetMutableMemory());
			}
			break;
		}
	default:
		checkNoEntry();
		break;
	}

	if (FoundType != InType)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
	{
		ensureMsgf(BoolProperty->IsNativeBool(), TEXT("Warning: Accessing non-native bool via AccessVariable will result in incorrect results"));
	}

	OutResult = TArrayView<uint8>(Memory, FoundType.GetSize());
	return EPropertyBagResult::Success;
}

void FUAFInstanceVariableContainer::AccessVariableUnchecked(int32 InVariableIndex, const FProperty*& OutProperty, TArrayView<uint8>& OutResult)
{
	using namespace UE::UAF;

	const bool bHasOverrides = ResolvedOverrides.Num() > 0;
	int32 Size = 0;
	uint8* Memory = nullptr;
	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			FInstancedPropertyBag& Variables = VariablesContainer.Get<FInstancedPropertyBag>();
			const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();
			
			check(PropertyBag != nullptr);
			TConstArrayView<FPropertyBagPropertyDesc> Descs = PropertyBag->GetPropertyDescs();
			const FPropertyBagPropertyDesc& Desc = Descs[InVariableIndex];
			OutProperty = Desc.CachedProperty;
			Size = Desc.CachedProperty->GetElementSize();
			if (bHasOverrides && ResolvedOverrides[InVariableIndex] != nullptr)
			{
				Memory = ResolvedOverrides[InVariableIndex];
			}
			else
			{
				Memory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(Variables.GetMutableValue().GetMemory());
			}
			break;
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			const FStructDataCache::FPropertyInfo& PropertyInfo = StructDataCache->GetProperties()[InVariableIndex];
			OutProperty = PropertyInfo.Property;
			Size = PropertyInfo.Property->GetElementSize();
			if (bHasOverrides && ResolvedOverrides[InVariableIndex] != nullptr)
			{
				Memory = ResolvedOverrides[InVariableIndex];
			}
			else
			{
				FInstancedStruct& Variables = VariablesContainer.Get<FInstancedStruct>();
				Memory = PropertyInfo.Property->ContainerPtrToValuePtr<uint8>(Variables.GetMutableMemory());
			}
			break;
		}
	default:
		checkNoEntry();
		break;
	}

	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(OutProperty))
	{
		ensureMsgf(BoolProperty->IsNativeBool(), TEXT("Warning: Accessing non-native bool via AccessVariable will result in incorrect results"));
	}

	OutResult = TArrayView<uint8>(Memory, Size);
}

FName FUAFInstanceVariableContainer::GetFName() const
{
	switch (AssetOrStructData.GetIndex())
	{
		case FAssetOrStructType::IndexOfType<FAssetType>():
			{
				return AssetOrStructData.Get<FAssetType>().GetFName();
			}
		case FAssetOrStructType::IndexOfType<FRigVMAssetType>():
			{
				return AssetOrStructData.Get<FRigVMAssetType>().GetObject()->GetFName();
			}
	case FAssetOrStructType::IndexOfType<FStructType>():
		{
			return AssetOrStructData.Get<FStructType>().GetFName();
		}
	default:
		checkNoEntry();
		break;
	}

	return NAME_None;
}

const UObject* FUAFInstanceVariableContainer::GetSourceObject() const
{
	switch (AssetOrStructData.GetIndex())
	{
	case FAssetOrStructType::IndexOfType<FAssetType>():
		return AssetOrStructData.Get<FAssetType>();
	case FAssetOrStructType::IndexOfType<FRigVMAssetType>():
		return AssetOrStructData.Get<FRigVMAssetType>().GetObject();
	case FAssetOrStructType::IndexOfType<FStructType>():
		return AssetOrStructData.Get<FStructType>();
	default:
		return nullptr;
	}
}

int32 FUAFInstanceVariableContainer::FindVariableIndex(FName InName) const
{
	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			const FInstancedPropertyBag& Variables = VariablesContainer.Get<FInstancedPropertyBag>();
			if (const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct())
			{
				TConstArrayView<FPropertyBagPropertyDesc> Descs = PropertyBag->GetPropertyDescs();
				for (int32 DescIndex = 0; DescIndex < Descs.Num(); ++DescIndex)
				{
					if (Descs[DescIndex].Name == InName)
					{
						return DescIndex;
					}
				}
			}
			break;
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			TConstArrayView<UE::UAF::FStructDataCache::FPropertyInfo> Properties = StructDataCache->GetProperties();
			for (int32 PropertyIndex = 0; PropertyIndex < Properties.Num(); ++PropertyIndex)
			{
				if (Properties[PropertyIndex].Property->GetFName() == InName)
				{
					return PropertyIndex;
				}
			}
			break;
		}
	default:
		break;
	}
	return INDEX_NONE;
}

EPropertyBagResult FUAFInstanceVariableContainer::SetVariable(int32 InVariableIndex, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue)
{
	// @TODO: Take an optional property describing InNewValue, so mismatched writes needn't look one up from InType. Typed callers
	// could pass one cached per type, and the untyped ones (notify, StateTree task, Blueprint) already hold one.
	using namespace UE::UAF;

	const bool bHasOverrides = ResolvedOverrides.Num() > 0;
	FAnimNextParamType FoundType;
	uint8* Memory = nullptr;
	const FProperty* Property = nullptr;
	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			FInstancedPropertyBag& Variables = VariablesContainer.Get<FInstancedPropertyBag>();
			const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();
			
			check(PropertyBag != nullptr);
			TConstArrayView<FPropertyBagPropertyDesc> Descs = PropertyBag->GetPropertyDescs();
			const FPropertyBagPropertyDesc& Desc = Descs[InVariableIndex];
			FoundType = FAnimNextParamType::FromPropertyBagPropertyDesc(Desc);
			Property = Desc.CachedProperty;
			if (bHasOverrides && ResolvedOverrides[InVariableIndex] != nullptr)
			{
				Memory = ResolvedOverrides[InVariableIndex];
			}
			else
			{
				Memory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(Variables.GetMutableValue().GetMemory());
			}
			break;
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			const FStructDataCache::FPropertyInfo& PropertyInfo = StructDataCache->GetProperties()[InVariableIndex];
			FoundType = PropertyInfo.Type;
			Property = PropertyInfo.Property;
			if (bHasOverrides && ResolvedOverrides[InVariableIndex] != nullptr)
			{
				Memory = ResolvedOverrides[InVariableIndex];
			}
			else
			{
				FInstancedStruct& Variables = VariablesContainer.Get<FInstancedStruct>();
				Memory = Property->ContainerPtrToValuePtr<uint8>(Variables.GetMutableMemory());
			}
			break;
		}
	default:
		checkNoEntry();
		break;
	}
	
	// Enum storage and payload widths can differ, so enums always go through the converter.
	if (FoundType != InType || InType.GetValueType() == EPropertyBagPropertyType::Enum)
	{
		return Private::CopyVariableToProperty(InType, InNewValue, Property, Memory);
	}

	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
	{
		BoolProperty->SetPropertyValue(Memory, *reinterpret_cast<const bool*>(InNewValue.GetData()));
	}
	else
	{
		Property->CopyCompleteValue(Memory, InNewValue.GetData());
	}
	return EPropertyBagResult::Success;
}

void FUAFInstanceVariableContainer::GetAllVariablesOfType(const FAnimNextParamType& InType, TArray<FAnimNextVariableReference>& OutVariables) const
{
	using namespace UE::UAF;

	if (NumVariables == 0)
	{
		return;
	}

	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			const FInstancedPropertyBag& Variables = VariablesContainer.Get<FInstancedPropertyBag>();
			const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();;
			const UObject* OwnerObject = nullptr;

			if (AssetOrStructData.IsType<FAssetType>())
			{
				const FAssetType& Asset = AssetOrStructData.Get<FAssetType>();
				OwnerObject = Asset;
			}
			else if(AssetOrStructData.IsType<FRigVMAssetType>())
			{
				FRigVMAssetType AssetInterface = AssetOrStructData.Get<FRigVMAssetType>();
				check(AssetInterface.GetObject());
				OwnerObject = AssetInterface.GetObject();
			}
			
			check(PropertyBag != nullptr);
			for (const FPropertyBagPropertyDesc& Desc : PropertyBag->GetPropertyDescs())
			{
				if (Desc.ValueType == InType.GetValueType() &&
					Desc.ContainerTypes.GetFirstContainerType() == InType.GetContainerType() &&
					Desc.ValueTypeObject == InType.GetValueTypeObject())
				{
					OutVariables.Add(FAnimNextVariableReference::FromName(Desc.Name, OwnerObject));
				}
			}
			break;
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			const UScriptStruct* Struct = AssetOrStructData.Get<FStructType>();
			for (const FStructDataCache::FPropertyInfo& PropertyInfo : StructDataCache->GetProperties())
			{
				if (PropertyInfo.Type == InType)
				{
					OutVariables.Add(FAnimNextVariableReference::FromName(PropertyInfo.Property->GetFName(), Struct));
				}
			}
			break;
		}
	default:
		checkNoEntry();
		break;
	}
}

bool FUAFInstanceVariableContainer::ForEachVariable(TFunctionRef<bool(FName, const FAnimNextParamType&, int32)> InFunction, int32& InOutVariableIndex) const
{
	using namespace UE::UAF;
	
	if (NumVariables == 0)
	{
		return true;
	}

	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			const UPropertyBag* PropertyBag = VariablesContainer.Get<FInstancedPropertyBag>().GetPropertyBagStruct();

			check(PropertyBag != nullptr);
			for (const FPropertyBagPropertyDesc& Desc : PropertyBag->GetPropertyDescs())
			{
				if (!InFunction(Desc.Name, FAnimNextParamType::FromPropertyBagPropertyDesc(Desc), InOutVariableIndex))
				{
					return false;
				}
				InOutVariableIndex++;
			}
			break;
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			for (const FStructDataCache::FPropertyInfo& PropertyInfo : StructDataCache->GetProperties())
			{
				if (!InFunction(PropertyInfo.Property->GetFName(), PropertyInfo.Type, InOutVariableIndex))
				{
					return false;
				}
				InOutVariableIndex++;
			}
			break;
		}
	default:
		checkNoEntry();
		break;
	}

	return true;
}

FAnimNextParamType FUAFInstanceVariableContainer::GetVariableType(int32 InVariableIndex) const
{
	using namespace UE::UAF;

	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			const FInstancedPropertyBag& Variables = VariablesContainer.Get<FInstancedPropertyBag>();
			const UPropertyBag* PropertyBag = Variables.GetPropertyBagStruct();
			
			check(PropertyBag != nullptr);
			TConstArrayView<FPropertyBagPropertyDesc> Descs = PropertyBag->GetPropertyDescs();
			return FAnimNextParamType::FromPropertyBagPropertyDesc(Descs[InVariableIndex]);
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			const FStructDataCache::FPropertyInfo& PropertyInfo = StructDataCache->GetProperties()[InVariableIndex];
			return PropertyInfo.Type;
		}
	default:
		checkNoEntry();
		break;
	}

	return FAnimNextParamType();
}

void FUAFInstanceVariableContainer::ResolveOverrides()
{
	using namespace UE::UAF;

	TSharedPtr<const FVariableOverridesCollection> PinnedOverrides = Overrides.Pin();
	if (!PinnedOverrides.IsValid())
	{
		ResolvedOverrides.Reset();
		return;
	}

	check(PinnedOverrides->Collection.IsValidIndex(OverridesIndex));
	

	ResolvedOverrides.SetNumZeroed(NumVariables, EAllowShrinking::No);

	switch (AssetOrStructData.GetIndex())
	{
	case FAssetOrStructType::IndexOfType<FAssetType>():
		{
			const UUAFRigVMAsset* Asset = AssetOrStructData.Get<FAssetType>();
			const FInstancedPropertyBag& PropertyBag = Asset->GetInternalVariableDefaults();
			checkf(Asset == PinnedOverrides->Collection[OverridesIndex].AssetOrStructData.Get<FAssetType>(), TEXT("Variable overrides asset does not match"));
			TConstArrayView<FVariableOverrides::FOverride> OverridesView = PinnedOverrides->Collection[OverridesIndex].Overrides;
			const int32 NumOverrides = OverridesView.Num();
			for (int32 OverrideIndex = 0; OverrideIndex < NumOverrides; ++OverrideIndex)
			{
				const FVariableOverrides::FOverride& Override = OverridesView[OverrideIndex];
				if (IsExternallyAccessible(Asset->GetVariableScope(Override.Name)))
				{
					UE_LOGF(LogAnimation, Error, "Variable '%ls' cannot be overridden per instance; only Internal/Local storage accepts overrides.", *Override.Name.ToString());
					continue;
				}
				const FPropertyBagPropertyDesc* Desc = PropertyBag.FindPropertyDescByName(Override.Name);
				if (Desc == nullptr)
				{
					ensureMsgf(false, TEXT("Variable not found"));
					continue;
				}
				if (Override.Type != FAnimNextParamType::FromPropertyBagPropertyDesc(*Desc))
				{
					ensureMsgf(false, TEXT("Variable type does not match"));
					continue;
				}
				int32 VariableIndex = Desc - PropertyBag.GetPropertyBagStruct()->GetPropertyDescs().GetData();
				ResolvedOverrides[VariableIndex] = Override.Memory;
			}
			break;
		}
	case FAssetOrStructType::IndexOfType<FStructType>():
		{
			const UScriptStruct* Struct = AssetOrStructData.Get<FStructType>();
			check(StructDataCache.IsValid());
			checkf(Struct == PinnedOverrides->Collection[OverridesIndex].AssetOrStructData.Get<FVariableOverrides::FStructType>(), TEXT("Variable overrides struct does not match"));
			TConstArrayView<FVariableOverrides::FOverride> OverridesView = PinnedOverrides->Collection[OverridesIndex].Overrides;
			const int32 NumOverrides = OverridesView.Num();
			for (int32 OverrideIndex = 0; OverrideIndex < NumOverrides; ++OverrideIndex)
			{
				const FVariableOverrides::FOverride& Override = OverridesView[OverrideIndex];
				int32 PropertyIndex = StructDataCache->GetProperties().IndexOfByPredicate([&Override](const FStructDataCache::FPropertyInfo& InPropertyInfo)
				{
					return Override.Name == InPropertyInfo.Property->GetFName();
				});
				if (PropertyIndex == INDEX_NONE)
				{
					ensureMsgf(false, TEXT("Variable not found"));
					continue;	
				}

				const FStructDataCache::FPropertyInfo& PropertyInfo = StructDataCache->GetProperties()[PropertyIndex];
				check(PropertyInfo.Property != nullptr);

				if (Override.Type != PropertyInfo.Type)
				{
					ensureMsgf(false, TEXT("Variable type does not match"));
					continue;
				}
				ResolvedOverrides[PropertyIndex] = Override.Memory;
			}
			break;
		}
		case FAssetOrStructType::IndexOfType<FRigVMAssetType>():
		{
			const IRigVMRuntimeAssetInterface* RigVMAsset = AssetOrStructData.Get<FRigVMAssetType>().GetInterface();
			checkf(RigVMAsset == PinnedOverrides->Collection[OverridesIndex].AssetOrStructData.Get<FVariableOverrides::FRigVMAssetType>().GetInterface(), TEXT("Variable overrides RigVMRuntimeAsset does not match"));
			TConstArrayView<FVariableOverrides::FOverride> OverridesView = PinnedOverrides->Collection[OverridesIndex].Overrides;
			const int32 NumOverrides = OverridesView.Num();
			TArray<FRigVMExternalVariable> ExternalVariables = const_cast<IRigVMRuntimeAssetInterface*>(RigVMAsset)->GetExternalVariables();
			for (int32 OverrideIndex = 0; OverrideIndex < NumOverrides; ++OverrideIndex)
			{
				const FVariableOverrides::FOverride& Override = OverridesView[OverrideIndex];
				int32 VariableIndex = ExternalVariables.IndexOfByPredicate([&Override](const FRigVMExternalVariable& InVariable)
					{
						return InVariable.GetName() == Override.Name;
					});

				if (VariableIndex == INDEX_NONE)
				{
					ensureMsgf(false, TEXT("Variable not found"));
					continue;
				}
				
				const FProperty* Property = ExternalVariables[VariableIndex].GetProperty();
				if (Property == nullptr)
				{
					ensureMsgf(false, TEXT("Property not found"));
					continue;
				}
				
				FPropertyBagPropertyDesc Desc(Override.Name, Property);
				if (Override.Type != FAnimNextParamType::FromPropertyBagPropertyDesc(Desc))
				{
					ensureMsgf(false, TEXT("Variable type does not match"));
					continue;
				}
				ResolvedOverrides[VariableIndex] = Override.Memory;
			}
			break;
		}
	default:
		checkNoEntry();
		break;
	}
}

#if WITH_EDITOR
void FUAFInstanceVariableContainer::Migrate()
{
	using namespace UE::UAF;

	switch (AssetOrStructData.GetIndex())
	{
	case FAssetOrStructType::IndexOfType<FAssetType>():
		{
			FInstancedPropertyBag& PropertyBag = VariablesContainer.Get<FInstancedPropertyBag>();
			PropertyBag.MigrateToNewBagInstance(AssetOrStructData.Get<FAssetType>()->GetInternalVariableDefaults());
			NumVariables = PropertyBag.GetNumPropertiesInBag();
			break;
		}
	case FAssetOrStructType::IndexOfType<FStructType>():
		{
			const UScriptStruct* CurrentStruct = AssetOrStructData.Get<FStructType>();
			if (!CurrentStruct || !CurrentStruct->IsA<UUserDefinedStruct>())
			{
				break;
			}

			// Reset to defaults — user-set values are dropped on UDS recompile.
			FInstancedStruct& InstancedStruct = VariablesContainer.Get<FInstancedStruct>();
			InstancedStruct.InitializeAs(CurrentStruct);

			StructDataCache = UE::UAF::FStructDataCache::GetStructInfo(CurrentStruct);
			NumVariables = StructDataCache->GetProperties().Num();
			break;
		}
	case FAssetOrStructType::IndexOfType<FRigVMAssetType>():
		{
			FInstancedPropertyBag& PropertyBag = VariablesContainer.Get<FInstancedPropertyBag>();

			const FRigVMAssetType& RigVMAsset = AssetOrStructData.Get<FRigVMAssetType>();
			const IRigVMRuntimeAssetInterface* Asset = RigVMAsset.GetInterface();
			TArray<FRigVMExternalVariable> ExternalVariables = const_cast<IRigVMRuntimeAssetInterface*>(Asset)->GetExternalVariables();

			// Migrate via GUID — renames carry values, incompatible types reset, new vars keep defaults.
			FInstancedPropertyBag NewBag;
			for (const FRigVMExternalVariable& Variable : ExternalVariables)
			{
				NewBag.AddProperty(Variable.GetName(), Variable.GetProperty());
				NewBag.SetValue(Variable.GetName(), Variable.GetProperty(), Asset->GetVariablesMemory());
			}

			PropertyBag.MigrateToNewBagInstance(NewBag);
			NumVariables = PropertyBag.GetNumPropertiesInBag();
			break;
		}
	default:
		checkNoEntry();
		break;
	}

	ResolveOverrides();
}
#endif

void FUAFInstanceVariableContainer::GetRigVMMemoryForVariables(TConstArrayView<FRigVMExternalVariableDef> InVariableDefs, TArray<FRigVMExternalVariableRuntimeData>& OutRuntimeData)
{
	using namespace UE::UAF;
	
	if (NumVariables == 0)
	{
		return;
	}

	const bool bHasOverrides = ResolvedOverrides.Num() > 0;

	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			FInstancedPropertyBag& Variables = VariablesContainer.Get<FInstancedPropertyBag>();
			uint8* BasePtr = Variables.GetMutableValue().GetMemory();
			TConstArrayView<FPropertyBagPropertyDesc> Descs = Variables.GetPropertyBagStruct()->GetPropertyDescs();
			check(InVariableDefs.Num() == Descs.Num());
			for (int32 VariableIndex = 0; VariableIndex < Descs.Num(); ++VariableIndex)
			{
				if (bHasOverrides && ResolvedOverrides[VariableIndex] != nullptr)
				{
					OutRuntimeData.Emplace(ResolvedOverrides[VariableIndex]);
				}
				else
				{
					const FPropertyBagPropertyDesc& Desc = Descs[VariableIndex];
					const FRigVMExternalVariableDef& Def = InVariableDefs[VariableIndex];

					// Verify the container slot matches the VM's external def by name and type. A skew
					// otherwise binds the wrong variable's memory or crashes in VM init. In the editor
					// a skew is transient: assets bind before their in-session compiles run, then
					// rebind once compiled. A cooked build bakes the layouts together, so a skew is
					// corrupt data.
					const bool bSlotMatches = Desc.CachedProperty->GetClass() == Def.GetProperty()->GetClass() && Desc.Name == Def.GetName();
#if !WITH_EDITOR
					ensure(bSlotMatches);
#endif
					if (!bSlotMatches)
					{
						UE_LOGF(LogRigVM, Warning, "FUAFInstanceVariableContainer::GetRigVMMemoryForVariables: external def '%ls' does not match container variable '%ls' at index %d (name/type skew) - aborting external binding.", *Def.GetName().ToString(), *Desc.Name.ToString(), VariableIndex);
						OutRuntimeData.Empty();
						return;
					}
					OutRuntimeData.Emplace(Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(BasePtr));
				}
			}
			break;
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			FInstancedStruct& Variables = VariablesContainer.Get<FInstancedStruct>();
			uint8* BasePtr = Variables.GetMutableMemory();
			TConstArrayView<FStructDataCache::FPropertyInfo> Properties = StructDataCache->GetProperties();
			check(InVariableDefs.Num() == Properties.Num());
			for (int32 VariableIndex = 0; VariableIndex < Properties.Num(); ++VariableIndex)
			{
				if (bHasOverrides && ResolvedOverrides[VariableIndex] != nullptr)
				{
					OutRuntimeData.Emplace(ResolvedOverrides[VariableIndex]);
				}
				else
				{
					const FStructDataCache::FPropertyInfo& Property = Properties[VariableIndex];
					const FRigVMExternalVariableDef& Def = InVariableDefs[VariableIndex];
					const bool bSlotMatches = Property.Property->GetClass() == Def.GetProperty()->GetClass() && Property.Property->GetFName() == Def.GetName();
#if !WITH_EDITOR
					ensure(bSlotMatches);
#endif
					if (!bSlotMatches)
					{
						UE_LOGF(LogRigVM, Warning, "FUAFInstanceVariableContainer::GetRigVMMemoryForVariables: external def '%ls' does not match container struct property '%ls' at index %d (name/type skew) - aborting external binding.", *Def.GetName().ToString(), *Property.Property->GetFName().ToString(), VariableIndex);
						OutRuntimeData.Empty();
						return;
					}
					OutRuntimeData.Emplace(Property.Property->ContainerPtrToValuePtr<uint8>(BasePtr));
				}
			}
			break;
		}
	default:
		checkNoEntry();
		break;
	}
}

void FUAFInstanceVariableContainer::AddStructReferencedObjects(FReferenceCollector& Collector)
{
	switch (AssetOrStructData.GetIndex())
	{
	case FAssetOrStructType::IndexOfType<FAssetType>():
		{
			Collector.AddReferencedObject(AssetOrStructData.Get<FAssetType>());
			break;
		}
	case FAssetOrStructType::IndexOfType<FStructType>():
		{
			Collector.AddReferencedObject(AssetOrStructData.Get<FStructType>());
			break;
		}
	case FAssetOrStructType::IndexOfType<FRigVMAssetType>():
		{
			Collector.AddReferencedObject(AssetOrStructData.Get<FRigVMAssetType>().GetObjectRef());
			break;
		}
	default:
		checkNoEntry();	
	}

	switch (VariablesContainer.GetIndex())
	{
	case FVariablesContainerType::IndexOfType<FInstancedPropertyBag>():
		{
			FInstancedPropertyBag& InstancedPropertyBag = VariablesContainer.Get<FInstancedPropertyBag>();
			Collector.AddPropertyReferencesWithStructARO(FInstancedPropertyBag::StaticStruct(), &InstancedPropertyBag);
			break;
		}
	case FVariablesContainerType::IndexOfType<FInstancedStruct>():
		{
			FInstancedStruct& InstancedStruct = VariablesContainer.Get<FInstancedStruct>();
			Collector.AddPropertyReferencesWithStructARO(FInstancedStruct::StaticStruct(), &InstancedStruct);
			break;
		}
	default:
		checkNoEntry();
		break;
	}
}
