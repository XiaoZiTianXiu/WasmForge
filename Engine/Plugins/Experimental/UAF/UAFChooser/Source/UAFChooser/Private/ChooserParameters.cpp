// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserParameters.h"
#include "ChooserParameterUtils.h"
#include "GameplayTagContainer.h"
#include "ProxyTable.h"
#include "PropertyBindingDataView.h"
#include "PropertyBindingPath.h"
#include "UAFAssetInstance.h"
#include "Param/ParamType.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "Variables/UAFVariableTypeConversion.h"

#define LOCTEXT_NAMESPACE "UAFChooserParameters"

namespace UE::UAF::Private
{

// Helper function to find the first data interface instance in the context
FUAFAssetInstance* GetFirstUAFAssetInstance(FChooserEvaluationContext& Context)
{
	for(const FStructView& Param : Context.Params)
	{
		if(Param.GetScriptStruct()->IsChildOf(FUAFAssetInstance::StaticStruct()))
		{
			return Param.GetPtr<FUAFAssetInstance>();
		}
	}

	return nullptr;
}

// Bindables only resolve values for reading.  Parameters which write, or which need the live
// storage itself, resolve Variable and SubProperty bindings to the bound property here.
// Function bindings have no storage, so never resolve.
bool AccessBoundProperty(const FBindableValueBase& Bindable, FUAFAssetInstance* Instance, TFunctionRef<bool(const FProperty*, uint8*)> InFunction)
{
	const FUAFPropertyBinding* Binding = Bindable.GetBinding();
	if (Instance == nullptr || Binding == nullptr || Binding->SourceType == EUAFBindingSourceType::Function)
	{
		return false;
	}

	bool bResult = false;
	const EPropertyBagResult Result = Instance->AccessVariableProperty(Binding->SourceVariable,
		[Binding, &InFunction, &bResult](const FProperty* Property, TArrayView<uint8> Data)
		{
			if (Binding->SourceType == EUAFBindingSourceType::Variable)
			{
				bResult = InFunction(Property, Data.GetData());
				return;
			}

			const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
			if (StructProperty == nullptr || StructProperty->Struct == nullptr)
			{
				return;
			}

			TArray<FPropertyBindingPathIndirection, TInlineAllocator<16>> Indirections;
			const FPropertyBindingDataView DataView(StructProperty->Struct, Data.GetData());
			if (!Binding->SubPropertyPath.ResolveIndirectionsWithValue(DataView, Indirections) || Indirections.IsEmpty())
			{
				return;
			}

			const FPropertyBindingPathIndirection& Leaf = Indirections.Last();
			if (Leaf.GetProperty() != nullptr && Leaf.GetMutablePropertyAddress() != nullptr)
			{
				bResult = InFunction(Leaf.GetProperty(), static_cast<uint8*>(Leaf.GetMutablePropertyAddress()));
			}
		});

	return Result == EPropertyBagResult::Success && bResult;
}

// Read parameters are also used by columns which both filter and output, so they still write.
template <typename ValueType>
bool SetBoundValue(const FBindableValueBase& Bindable, FUAFAssetInstance* Instance, const ValueType& InValue)
{
	const FUAFPropertyBinding* Binding = Bindable.GetBinding();
	if (Instance == nullptr || Binding == nullptr)
	{
		return false;
	}

	if (Binding->SourceType == EUAFBindingSourceType::Variable)
	{
		return Instance->SetVariable(Binding->SourceVariable, InValue) == EPropertyBagResult::Success;
	}

	return AccessBoundProperty(Bindable, Instance, [&InValue](const FProperty* Property, uint8* Address)
		{
			const TConstArrayView<uint8> ValueBytes(reinterpret_cast<const uint8*>(&InValue), sizeof(ValueType));
			return CopyVariableToProperty(FAnimNextParamType::GetType<ValueType>(), ValueBytes, Property, Address) == EPropertyBagResult::Success;
		});
}

#if WITH_EDITOR
// The property a Variable or SubProperty binding resolves to, for deriving the bound type.
const FProperty* ResolveBoundProperty(const FBindableValueBase& Bindable)
{
	const FUAFPropertyBinding* Binding = Bindable.GetBinding();
	if (Binding == nullptr)
	{
		return nullptr;
	}

	const FProperty* VariableProperty = Binding->SourceVariable.ResolveProperty();
	if (Binding->SourceType == EUAFBindingSourceType::Variable)
	{
		return VariableProperty;
	}

	if (Binding->SourceType == EUAFBindingSourceType::SubProperty)
	{
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(VariableProperty))
		{
			TArray<FPropertyBindingPathIndirection, TInlineAllocator<16>> Indirections;
			if (Binding->SubPropertyPath.ResolveIndirections(StructProperty->Struct, Indirections, nullptr, /*bHandleRedirects*/ true) && !Indirections.IsEmpty())
			{
				return Indirections.Last().GetProperty();
			}
		}
	}

	return nullptr;
}

// Binding from the menus stamps the bound type onto the bindable, but upgraded bindings are
// created during serialization, before the bound variable's asset can be resolved.  Called from
// the owning column's PostLoad, which runs after it.
const FProperty* ResolveBoundPropertyForPostLoad(const FBindableValueBase& Bindable)
{
	if (const FUAFPropertyBinding* Binding = Bindable.GetBinding())
	{
		if (UObject* SourceObject = const_cast<UObject*>(Binding->SourceVariable.GetObject().Get()))
		{
			SourceObject->ConditionalPostLoad();
		}
	}

	return ResolveBoundProperty(Bindable);
}

UEnum* GetPropertyEnum(const FProperty* Property)
{
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
	{
		return EnumProperty->GetEnum();
	}
	if (const FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
	{
		return ByteProperty->Enum;
	}
	return nullptr;
}
#endif

// Variable names are stored qualified by their containing scope; the chooser table column
// header only has room for the leaf.
FString GetVariableLeafName(const FAnimNextVariableReference& Variable)
{
	FString DisplayName = Variable.GetName().ToString();
	int Index = -1;
	DisplayName.FindLastChar(':', Index);
	if (Index >= 0)
	{
		DisplayName = DisplayName.RightChop(Index + 1);
	}

	return DisplayName;
}

FString GetBindingLabel(const FUAFPropertyBinding& Binding)
{
	if (Binding.SourceType == EUAFBindingSourceType::Function)
	{
		return Binding.FunctionCall.GetDebugName();
	}

	FString Label = GetVariableLeafName(Binding.SourceVariable);
	if (Binding.SourceType == EUAFBindingSourceType::SubProperty && Binding.SubPropertyPath.NumSegments() > 0)
	{
		Label += TEXT(".") + Binding.SubPropertyPath.ToString();
	}

	return Label;
}

// Unbound parameters show their constant value in place of a binding.
template <typename BindableType>
void GetBindableDisplayName(const BindableType& Bindable, FText& OutName)
{
	if (const FUAFPropertyBinding* Binding = Bindable.GetBinding())
	{
		OutName = FText::FromString(GetBindingLabel(*Binding));
		return;
	}

	static const FName ConstantValueName("ConstantValue");
	if (const FProperty* ConstantProperty = BindableType::StaticStruct()->FindPropertyByName(ConstantValueName))
	{
		FString ValueString;
		ConstantProperty->ExportText_InContainer(0, ValueString, &Bindable, nullptr, nullptr, PPF_None);
		OutName = FText::FromString(ValueString);
		return;
	}

	OutName = FText::GetEmpty();
}

void GetBindableContainerName(const FBindableValueBase& Bindable, FText& OutName)
{
	const UObject* SourceObject = nullptr;
	if (const FUAFPropertyBinding* Binding = Bindable.GetBinding())
	{
		SourceObject = Binding->SourceType == EUAFBindingSourceType::Function
			? Binding->FunctionCall.GetObject().Get()
			: Binding->SourceVariable.GetObject().Get();
	}

	OutName = SourceObject ? FText::FromString(SourceObject->GetName()) : FText::GetEmpty();
}

void AddBindableSearchName(const FBindableValueBase& Bindable, FStringBuilderBase& Builder)
{
	if (const FUAFPropertyBinding* Binding = Bindable.GetBinding())
	{
		Builder.Append(GetBindingLabel(*Binding));
		Builder.Append(";");
	}
}

#if WITH_EDITORONLY_DATA
void UpgradeVariableToBindable(FAnimNextVariableReference& Variable, FBindableValueBase& Bindable)
{
	if (!Variable.IsNone() && !Bindable.HasBinding())
	{
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = Variable;
		Bindable.SetBinding(MoveTemp(Binding));
	}

	Variable = FAnimNextVariableReference();
}

void UpgradeVariableNameToBindable(const FArchive& Ar, FName VariableName, FAnimNextVariableReference& Variable, FBindableValueBase& Bindable)
{
	if (Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::AnimNextVariableReferences)
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		Variable = FAnimNextVariableReference(VariableName);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	UpgradeVariableToBindable(Variable, Bindable);
}
#endif

}

bool FBoolAnimProperty::GetValue(FChooserEvaluationContext& Context, bool& OutResult) const
{
	OutResult = Value.GetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context));
	return true;
}

bool FBoolAnimProperty::SetValue(FChooserEvaluationContext& Context, bool InValue) const
{
	return UE::UAF::Private::SetBoundValue(Value, UE::UAF::Private::GetFirstUAFAssetInstance(Context), InValue);
}

void FBoolAnimProperty::GetDisplayName(FText& OutName) const
{
	UE::UAF::Private::GetBindableDisplayName(Value, OutName);
}

void FBoolAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	UE::UAF::Private::GetBindableContainerName(Value, OutName);
}

void FBoolAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	UE::UAF::Private::AddBindableSearchName(Value, Builder);
}

#if WITH_EDITORONLY_DATA
bool FBoolAnimProperty::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	return false;
}

void FBoolAnimProperty::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		UE::UAF::Private::UpgradeVariableNameToBindable(Ar, VariableName_DEPRECATED, Variable_DEPRECATED, Value);
	}
}
#endif

bool FFloatAnimProperty::GetValue(FChooserEvaluationContext& Context, double& OutResult) const
{
	OutResult = Value.GetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context));
	return true;
}

bool FFloatAnimProperty::SetValue(FChooserEvaluationContext& Context, double InValue) const
{
	return UE::UAF::Private::SetBoundValue(Value, UE::UAF::Private::GetFirstUAFAssetInstance(Context), InValue);
}

void FFloatAnimProperty::GetDisplayName(FText& OutName) const
{
	UE::UAF::Private::GetBindableDisplayName(Value, OutName);
}

void FFloatAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	UE::UAF::Private::GetBindableContainerName(Value, OutName);
}

void FFloatAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	UE::UAF::Private::AddBindableSearchName(Value, Builder);
}

#if WITH_EDITORONLY_DATA
bool FFloatAnimProperty::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	return false;
}

void FFloatAnimProperty::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		UE::UAF::Private::UpgradeVariableNameToBindable(Ar, VariableName_DEPRECATED, Variable_DEPRECATED, Value);
	}
}
#endif

bool FEnumAnimProperty::GetValue(FChooserEvaluationContext& Context, uint8& OutResult) const
{
	OutResult = static_cast<uint8>(Value.GetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context)));
	return true;
}

bool FEnumAnimProperty::SetValue(FChooserEvaluationContext& Context, uint8 InValue) const
{
	return UE::UAF::Private::SetBoundValue(Value, UE::UAF::Private::GetFirstUAFAssetInstance(Context), InValue);
}

void FEnumAnimProperty::GetDisplayName(FText& OutName) const
{
	if (!Value.HasBinding() && Value.GetEnumClass() != nullptr)
	{
		OutName = Value.GetEnumClass()->GetDisplayNameTextByValue(Value.GetConstantValue());
		return;
	}

	UE::UAF::Private::GetBindableDisplayName(Value, OutName);
}

void FEnumAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	UE::UAF::Private::GetBindableContainerName(Value, OutName);
}

void FEnumAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	UE::UAF::Private::AddBindableSearchName(Value, Builder);
}

#if WITH_EDITORONLY_DATA
bool FEnumAnimProperty::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	return false;
}

void FEnumAnimProperty::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		UE::UAF::Private::UpgradeVariableNameToBindable(Ar, VariableName_DEPRECATED, Variable_DEPRECATED, Value);
	}
}
#endif

#if WITH_EDITOR
const UEnum* FEnumAnimProperty::GetEnum() const
{
	if (const UEnum* EnumClass = Value.GetEnumClass())
	{
		return EnumClass;
	}

	// For bindings PostLoad couldn't stamp, such as ones whose variable didn't resolve yet.
	return UE::UAF::Private::GetPropertyEnum(UE::UAF::Private::ResolveBoundProperty(Value));
}
#endif

void FEnumAnimProperty::PostLoad()
{
#if WITH_EDITOR
	if (Value.HasBinding() && Value.GetEnumClass() == nullptr)
	{
		Value.SetEnumClass(UE::UAF::Private::GetPropertyEnum(UE::UAF::Private::ResolveBoundPropertyForPostLoad(Value)));
	}
#endif
}

bool FNameAnimProperty::GetValue(FChooserEvaluationContext& Context, FName& OutResult) const
{
	OutResult = Value.GetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context));
	return true;
}

bool FNameAnimProperty::SetValue(FChooserEvaluationContext& Context, const FName& InValue) const
{
	return UE::UAF::Private::SetBoundValue(Value, UE::UAF::Private::GetFirstUAFAssetInstance(Context), InValue);
}

void FNameAnimProperty::GetDisplayName(FText& OutName) const
{
	UE::UAF::Private::GetBindableDisplayName(Value, OutName);
}

void FNameAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	UE::UAF::Private::GetBindableContainerName(Value, OutName);
}

void FNameAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	UE::UAF::Private::AddBindableSearchName(Value, Builder);
}

#if WITH_EDITORONLY_DATA
void FNameAnimProperty::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		UE::UAF::Private::UpgradeVariableToBindable(Variable_DEPRECATED, Value);
	}
}
#endif

bool FObjectAnimProperty::GetValue(FChooserEvaluationContext& Context, FSoftObjectPath& OutResult) const
{
	// todo: support reading soft object reference variables
	if (UObject* Result = Value.GetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context)))
	{
		OutResult = Result;
	}
	else
	{
		OutResult.Reset();
	}
	return true;
}

bool FObjectAnimProperty::GetValue(FChooserEvaluationContext& Context, UObject*& OutResult) const
{
	OutResult = Value.GetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context));
	return true;
}

bool FObjectAnimProperty::SetValue(FChooserEvaluationContext& Context, const FSoftObjectPath& InValue) const
{
	// todo: support writing to a Soft Object Ptr property without loading the asset
	UObject* ResolvedValue = InValue.ResolveObject();
	return UE::UAF::Private::SetBoundValue(Value, UE::UAF::Private::GetFirstUAFAssetInstance(Context), ResolvedValue);
}

bool FObjectAnimProperty::SetValue(FChooserEvaluationContext& Context, UObject* InValue) const
{
	return UE::UAF::Private::SetBoundValue(Value, UE::UAF::Private::GetFirstUAFAssetInstance(Context), InValue);
}

void FObjectAnimProperty::GetDisplayName(FText& OutName) const
{
	UE::UAF::Private::GetBindableDisplayName(Value, OutName);
}

void FObjectAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	UE::UAF::Private::GetBindableContainerName(Value, OutName);
}

void FObjectAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	UE::UAF::Private::AddBindableSearchName(Value, Builder);
}

#if WITH_EDITOR
UClass* FObjectAnimProperty::GetAllowedClass() const
{
	if (UClass* ObjectClass = Value.GetObjectClass())
	{
		return ObjectClass;
	}

	// For bindings PostLoad couldn't stamp, such as ones whose variable didn't resolve yet.
	if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(UE::UAF::Private::ResolveBoundProperty(Value)))
	{
		return ObjectProperty->PropertyClass;
	}

	return FChooserParameterObjectBase::GetAllowedClass();
}
#endif

void FObjectAnimProperty::PostLoad()
{
#if WITH_EDITOR
	if (Value.HasBinding() && Value.GetObjectClass() == nullptr)
	{
		if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(UE::UAF::Private::ResolveBoundPropertyForPostLoad(Value)))
		{
			Value.SetObjectClass(ObjectProperty->PropertyClass);
		}
	}
#endif
}

#if WITH_EDITORONLY_DATA
void FObjectAnimProperty::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		UE::UAF::Private::UpgradeVariableToBindable(Variable_DEPRECATED, Value);
	}
}
#endif

FRandomizeAnimProperty::FRandomizeAnimProperty()
	: Value(FChooserRandomizationContext::StaticStruct())
{
}

bool FRandomizeAnimProperty::GetValue(FChooserEvaluationContext& Context, FChooserRandomizationContext*& OutResult) const
{
	return UE::UAF::Private::AccessBoundProperty(Value, UE::UAF::Private::GetFirstUAFAssetInstance(Context),
		[&OutResult](const FProperty* Property, uint8* Address)
		{
			const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
			if (StructProperty != nullptr && StructProperty->Struct == FChooserRandomizationContext::StaticStruct())
			{
				OutResult = reinterpret_cast<FChooserRandomizationContext*>(Address);
				return true;
			}
			return false;
		});
}

void FRandomizeAnimProperty::GetDisplayName(FText& OutName) const
{
	UE::UAF::Private::GetBindableDisplayName(Value, OutName);
}

void FRandomizeAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	UE::UAF::Private::GetBindableContainerName(Value, OutName);
}

void FRandomizeAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	UE::UAF::Private::AddBindableSearchName(Value, Builder);
}

#if WITH_EDITORONLY_DATA
void FRandomizeAnimProperty::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		UE::UAF::Private::UpgradeVariableToBindable(Variable_DEPRECATED, Value);
	}
}
#endif

bool FStructAnimProperty::SetValue(FChooserEvaluationContext& Context, const FInstancedStruct& InValue) const
{
	const UScriptStruct* ScriptStruct = InValue.GetScriptStruct();
	const FUAFOutputPropertyBinding* Binding = Output.GetBinding();
	FUAFAssetInstance* Instance = UE::UAF::Private::GetFirstUAFAssetInstance(Context);
	if (ScriptStruct == nullptr || Binding == nullptr || Instance == nullptr || Binding->TargetVariable.IsNone())
	{
		return false;
	}

	bool bWritten = false;

	// Copying through the raw property keeps this to an exact type match.  Writing through
	// FBindableOutputStruct instead would let a struct which is merely a base of the bound type
	// through, and copy only that base slice over it, leaving the remainder of it stale.
	const EPropertyBagResult Result = Instance->AccessVariableProperty(Binding->TargetVariable,
		[Binding, ScriptStruct, &InValue, &bWritten](const FProperty* RootProperty, TArrayView<uint8> Data)
		{
			uint8* Address = Data.GetData();
			const FStructProperty* StructProperty = CastField<FStructProperty>(Binding->ResolveTargetProperty(RootProperty, &Address));
			if (StructProperty != nullptr && StructProperty->Struct.Get() == ScriptStruct)
			{
				ScriptStruct->CopyScriptStruct(Address, InValue.GetMemory());
				bWritten = true;
			}
		});

	return Result == EPropertyBagResult::Success && bWritten;
}

void FStructAnimProperty::GetDisplayName(FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, false);
}

void FStructAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, true);
}

void FStructAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	if (Output.HasBinding())
	{
		Builder.Append(UE::UAF::Private::OutputLabel(Output, false).ToString());
		Builder.Append(";");
	}
}

bool FStructAnimProperty::HasCompileErrors(FText& OutMessage) const
{
#if WITH_EDITOR
	if (Output.HasBinding())
	{
		// Without a resolvable struct type the owning column has no type for its row values, and
		// would silently write nothing.
		UScriptStruct* StructType = GetStructType();
		if (StructType == nullptr)
		{
			OutMessage = LOCTEXT("UnresolvedStructTypeError", "Could not resolve the struct type of the bound output.");
			return true;
		}

		// Upgraded bindings are not stamped with their struct on load, so validate against the resolved type.
		FBindableOutputStruct ResolvedOutput = Output;
		ResolvedOutput.StructClass = StructType;
		return UE::UAF::Private::OutputHasErrors(ResolvedOutput, FBindableOutputStruct::StaticStruct(), OutMessage);
	}
#endif

	return false;
}

#if WITH_EDITOR
UScriptStruct* FStructAnimProperty::GetStructType() const
{
	if (Output.StructClass != nullptr)
	{
		return Output.StructClass;
	}

	if (const FUAFOutputPropertyBinding* Binding = Output.GetBinding())
	{
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Binding->ResolveTargetProperty()))
		{
			return StructProperty->Struct;
		}
	}

	return nullptr;
}
#endif

#if WITH_EDITORONLY_DATA
void FStructAnimProperty::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		if (!Variable_DEPRECATED.IsNone() && !Output.HasBinding())
		{
			Output.SetBinding(FUAFOutputPropertyBinding::Make(Variable_DEPRECATED));
		}

		Variable_DEPRECATED = FAnimNextVariableReference();
	}
}
#endif

FProxyTableAnimProperty::FProxyTableAnimProperty()
	: Value(UProxyTable::StaticClass())
{
}

bool FProxyTableAnimProperty::GetValue(FChooserEvaluationContext& Context, const UProxyTable*& OutResult) const
{
	OutResult = Cast<UProxyTable>(Value.GetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context)));
	return true;
}

void FProxyTableAnimProperty::GetDisplayName(FText& OutName) const
{
	UE::UAF::Private::GetBindableDisplayName(Value, OutName);
}

void FProxyTableAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	UE::UAF::Private::GetBindableContainerName(Value, OutName);
}

void FProxyTableAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	UE::UAF::Private::AddBindableSearchName(Value, Builder);
}

#if WITH_EDITORONLY_DATA
void FProxyTableAnimProperty::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		UE::UAF::Private::UpgradeVariableToBindable(Variable_DEPRECATED, Value);
	}
}
#endif

FGameplayTagAnimProperty::FGameplayTagAnimProperty()
	: Value(FGameplayTagContainer::StaticStruct())
{
}

bool FGameplayTagAnimProperty::GetValue(FChooserEvaluationContext& Context, FGameplayTagContainer& OutResult) const
{
	Value.GetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context), OutResult);
	return true;
}

bool FGameplayTagAnimProperty::SetValue(FChooserEvaluationContext& Context, const FGameplayTagContainer& InValue) const
{
	return UE::UAF::Private::SetBoundValue(Value, UE::UAF::Private::GetFirstUAFAssetInstance(Context), InValue);
}

void FGameplayTagAnimProperty::GetDisplayName(FText& OutName) const
{
	if (!Value.HasBinding())
	{
		if (const FGameplayTagContainer* ConstantTags = Value.GetConstantValue().GetPtr<FGameplayTagContainer>())
		{
			OutName = FText::FromString(ConstantTags->ToStringSimple());
			return;
		}
	}

	UE::UAF::Private::GetBindableDisplayName(Value, OutName);
}

void FGameplayTagAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	UE::UAF::Private::GetBindableContainerName(Value, OutName);
}

void FGameplayTagAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	UE::UAF::Private::AddBindableSearchName(Value, Builder);
}

FGameplayTagQueryAnimProperty::FGameplayTagQueryAnimProperty()
	: Output(FGameplayTagQuery::StaticStruct())
{
}

bool FGameplayTagQueryAnimProperty::SetValue(FChooserEvaluationContext& Context, const FGameplayTagQuery& InValue) const
{
	return Output.SetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context), InValue);
}

void FGameplayTagQueryAnimProperty::GetDisplayName(FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, false);
}

void FGameplayTagQueryAnimProperty::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, true);
}

void FGameplayTagQueryAnimProperty::AddSearchNames(FStringBuilderBase& Builder) const
{
	if (Output.HasBinding())
	{
		Builder.Append(UE::UAF::Private::OutputLabel(Output, false).ToString());
		Builder.Append(";");
	}
}

bool FGameplayTagQueryAnimProperty::HasCompileErrors(FText& OutMessage) const
{
	return UE::UAF::Private::OutputHasErrors(Output, FBindableOutputStruct::StaticStruct(), OutMessage);
}

#undef LOCTEXT_NAMESPACE
