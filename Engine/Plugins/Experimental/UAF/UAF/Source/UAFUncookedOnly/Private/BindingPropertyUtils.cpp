// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindingPropertyUtils.h"

#include "Algo/Compare.h"
#include "Algo/NoneOf.h"
#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "BindableValue/UAFFunctionCall.h"
#include "EngineLogs.h"
#include "Logging/TokenizedMessage.h"
#include "PropertyBindingDataView.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Param/ParamCompatibility.h"
#include "Param/ParamType.h"
#include "Param/ParamUtils.h"
#include "PropertyBindingPath.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "RigVMCore/RigVMStruct.h"
#include "RigVMModel/RigVMClient.h"
#include "StructUtils/InstancedStruct.h"
#include "UncookedOnlyUtils.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "UObject/Class.h"
#include "UObject/PropertyVisitor.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "UAFBindingValidation"

namespace UE::UAF::UncookedOnly
{
FBindableValueBase* BindingPropertyUtils::ResolvePathToBindable(void* InContainerMemory, const UStruct* InContainerStruct, const FString& InPropertyPath)
{
	if (InPropertyPath.IsEmpty() || InContainerMemory == nullptr || InContainerStruct == nullptr)
	{
		return nullptr;
	}

	FPropertyBindingPath Path;
	TArray<FPropertyBindingPathIndirection> Indirections;
	if (!Path.FromString(InPropertyPath)
		|| !Path.ResolveIndirectionsWithValue(FPropertyBindingDataView(InContainerStruct, InContainerMemory), Indirections)
		|| Indirections.IsEmpty())
	{
		return nullptr;
	}

	const FStructProperty* Leaf = CastField<FStructProperty>(Indirections.Last().GetProperty());
	if (Leaf == nullptr)
	{
		return nullptr;
	}

	void* LeafMemory = Indirections.Last().GetMutablePropertyAddress();
	const UStruct* LeafStruct = Leaf->Struct;
	// A function argument holds its bindable in an FInstancedStruct, which the path resolves to but does not step into.
	if (LeafStruct == TBaseStructure<FInstancedStruct>::Get())
	{
		FInstancedStruct* Instanced = static_cast<FInstancedStruct*>(LeafMemory);
		LeafMemory = Instanced->GetMutableMemory();
		LeafStruct = Instanced->GetScriptStruct();
	}

	return LeafStruct != nullptr && LeafStruct->IsChildOf(FBindableValueBase::StaticStruct()) ? static_cast<FBindableValueBase*>(LeafMemory) : nullptr;
}

FBindableOutputBase* BindingPropertyUtils::ResolvePathToOutputBindable(
	void* InContainerMemory,
	const UStruct* InContainerStruct,
	const FString& InPropertyPath)
{
	if (!InContainerMemory || !InContainerStruct)
	{
		return nullptr;
	}
	if (InPropertyPath.IsEmpty() && InContainerStruct->IsChildOf(FBindableOutputBase::StaticStruct()))
	{
		return static_cast<FBindableOutputBase*>(InContainerMemory);
	}
	FPropertyBindingPath Path;
	if (!Path.FromString(InPropertyPath))
	{
		return nullptr;
	}
	TArray<FPropertyBindingPathIndirection> Indirections;
	if (!Path.ResolveIndirectionsWithValue(FPropertyBindingDataView(InContainerStruct, InContainerMemory), Indirections) || Indirections.IsEmpty())
	{
		return nullptr;
	}
	const FStructProperty* Leaf = CastField<FStructProperty>(Indirections.Last().GetProperty());
	return Leaf && Leaf->Struct->IsChildOf(FBindableOutputBase::StaticStruct())
		? static_cast<FBindableOutputBase*>(Indirections.Last().GetMutablePropertyAddress()) : nullptr;
}

const FBindableValueBase* FUAFBindingSite::GetOwningBindable() const
{
	return OwningBindable;
}

TOptional<EUAFBindingSourceType> FUAFBindingSite::GetBindingType() const
{
	if (OwningBindable != nullptr)
	{
		if (const FUAFPropertyBinding* Binding = OwningBindable->GetBinding())
		{
			return Binding->SourceType;
		}
	}
	return {};
}

FString FUAFBindingSite::GetBindablePath() const
{
	FString Path = GetNameSafe(OwningObject);
	if (!PropertyPath.IsEmpty())
	{
		Path += TEXT(".") + PropertyPath;
	}
	
	return Path;
}

namespace
{
	// Guards cyclic data.
	// Each nested function call adds five path entries: Binding, FunctionCall, Arguments, the argument index and Value.
	constexpr int32 MaxVisitDepth = 16 + FUAFFunctionCall::MaxCallDepth * 5;

	// UPROPERTY metadata used to exclude it from the visitor walk/pattern.
	const FName NAME_SkipBindingTraversal(TEXT("SkipBindingTraversal"));
}

// Reports this struct value if it is a binding type that matches InMatchType.
// An output also visits its binding here, so that the binding's site knows the output.
void BindingPropertyUtils::HandleBindingProperty(const UStruct* InStructType, const void* InStructMemory, const UStruct* InMatchType, const FBindableVisitor& InVisit, const FUAFBindingSite& InSite, bool bInVisitSkippedProperties)
{
	if (InStructType == nullptr || InStructMemory == nullptr)
	{
		return;
	}

	if (InStructType->IsChildOf(FBindableOutputBase::StaticStruct()))
	{
		if (InStructType->IsChildOf(InMatchType))
		{
			InVisit(InStructMemory, InSite);
		}
		const FBindableOutputBase& Output = *static_cast<const FBindableOutputBase*>(InStructMemory);
		if (const FUAFOutputPropertyBinding* Binding = Output.GetBinding())
		{
			FUAFBindingSite ChildSite = InSite;
			ChildSite.OwningOutput = &Output;
			ChildSite.BindableType = Cast<UScriptStruct>(InStructType);
			VisitStruct(FUAFOutputPropertyBinding::StaticStruct(), Binding, InMatchType, InVisit, ChildSite, bInVisitSkippedProperties);
		}
		return;
	}

	const bool bIsBindable = InStructType->IsChildOf(FBindableValueBase::StaticStruct());
	const bool bIsBindingType = bIsBindable
		|| InStructType == InMatchType
		|| InStructType == FAnimNextFunctionReference::StaticStruct()
		|| InStructType == FUAFFunctionCall::StaticStruct()
		|| InStructType == FUAFPropertyBinding::StaticStruct()
		|| InStructType == FUAFOutputPropertyBinding::StaticStruct();
	if (!bIsBindingType || !InStructType->IsChildOf(InMatchType))
	{
		return;
	}

	if (bIsBindable)
	{
		FUAFBindingSite BindableSite = InSite;
		BindableSite.OwningBindable = static_cast<const FBindableValueBase*>(InStructMemory);
		BindableSite.BindableType = Cast<UScriptStruct>(InStructType);
		InVisit(InStructMemory, BindableSite);
	}
	else
	{
		InVisit(InStructMemory, InSite);
	}
}

namespace
{
	bool StructCanContain(const UStruct* InStruct, const UStruct* InMatchType, TSet<const UStruct*>& InSeen, int32 InDepth);

	bool PropertyCanContain(const FProperty* InProperty, const UStruct* InMatchType, TSet<const UStruct*>& InSeen, int32 InDepth)
	{
		// VisitStruct never traverses object/interface refs, so nothing inline-reachable through them.
		if (CastField<FObjectPropertyBase>(InProperty) || CastField<FInterfaceProperty>(InProperty))
		{
			return false;
		}

		if (const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty))
		{
			// An FInstancedStruct's runtime type is unknown statically - it could hold anything.
			if (StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get())
			{
				return true;
			}
			return StructCanContain(StructProperty->Struct, InMatchType, InSeen, InDepth);
		}

		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(InProperty))
		{
			return PropertyCanContain(ArrayProperty->Inner, InMatchType, InSeen, InDepth);
		}

		if (const FSetProperty* SetProperty = CastField<FSetProperty>(InProperty))
		{
			return PropertyCanContain(SetProperty->ElementProp, InMatchType, InSeen, InDepth);
		}

		if (const FMapProperty* MapProperty = CastField<FMapProperty>(InProperty))
		{
			return PropertyCanContain(MapProperty->KeyProp, InMatchType, InSeen, InDepth) || PropertyCanContain(MapProperty->ValueProp, InMatchType, InSeen, InDepth);
		}

		// Any other property (numeric, bool, name, string, enum, delegate, field-path) cannot hold an inline struct value.
		return false;
	}

	bool StructCanContain(const UStruct* InStruct, const UStruct* InMatchType, TSet<const UStruct*>& InSeen, int32 InDepth)
	{
		if (InStruct == nullptr || InMatchType == nullptr || InDepth > MaxVisitDepth)
		{
			return false;
		}

		if (InStruct->IsChildOf(InMatchType))
		{
			return true;
		}

		// VisitStruct treats a function reference as a leaf - nothing else inside it is reachable.
		if (InStruct == FAnimNextFunctionReference::StaticStruct())
		{
			return false;
		}

		bool bAlreadySeen = false;
		InSeen.Add(InStruct, &bAlreadySeen);
		if (bAlreadySeen)
		{
			return false;
		}

		for (TFieldIterator<FProperty> It(InStruct); It; ++It)
		{
			if (PropertyCanContain(*It, InMatchType, InSeen, InDepth + 1))
			{
				return true;
			}
		}

		return false;
	}
}

bool BindingPropertyUtils::CanContainMatchType(const UScriptStruct* InStructType, const UStruct* InMatchType)
{
	if (InStructType == nullptr || InMatchType == nullptr)
	{
		return false;
	}
	
	// Memoize the layout walk across ForEachBindingProperty calls. Keyed on path names, not raw pointers:
	// Live Coding / hot reload can recreate a struct at a recycled address, and a pointer key would then
	// return the destroyed struct's stale answer. Editor-only uncooked path.
	static TMap<TPair<FName, FName>, bool> LayoutCache;
	const TPair<FName, FName> Key(FName(InStructType->GetPathName()), FName(InMatchType->GetPathName()));
	if (const bool* Cached = LayoutCache.Find(Key))
	{
		return *Cached;
	}
	
	TSet<const UStruct*> Seen;
	const bool bResult = StructCanContain(InStructType, InMatchType, Seen, 0);
	LayoutCache.Add(Key, bResult);

	return bResult;
}

FString BindingPropertyUtils::ExportPinDefaultText(TNotNull<const FProperty*> InProperty, TNotNull<const uint8*> InValue)
{
	const FProperty* ValueProperty = InProperty;
	if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(ValueProperty))
	{
		ValueProperty = ArrayProperty->Inner;
	}

	// Bindables only import natively, so FRigVMStruct::ExportToFullyQualifiedText exports them against a default instance.
	// That leaves out an empty binding, and the pin would keep its old binding.
	// Passing the value as its own defaults writes every member, as FRigVMMemoryStorageStruct::GetDataAsString does.
	const FStructProperty* StructProperty = CastField<FStructProperty>(ValueProperty);
	if (StructProperty != nullptr && CanContainMatchType(StructProperty->Struct, FBindableValueBase::StaticStruct()))
	{
		FString ValueText;
		InProperty->ExportTextItem_Direct(ValueText, InValue, InValue, nullptr, PPF_None);
		return ValueText;
	}

	return FRigVMStruct::ExportToFullyQualifiedText(InProperty, InValue, false);
}

void BindingPropertyUtils::VisitStruct(const UStruct* InStructType, const void* InStructMemory, const UStruct* InMatchType, const FBindableVisitor& InVisit, const FUAFBindingSite& InSite, bool bInVisitSkippedProperties)
{
	if (InStructType == nullptr || InStructMemory == nullptr)
	{
		return;
	}

	// FPropertyVisitor only descends children; report the struct value itself here.
	HandleBindingProperty(InStructType, InStructMemory, InMatchType, InVisit, InSite, bInVisitSkippedProperties);
	if (InStructType->IsChildOf(FBindableOutputBase::StaticStruct()))
	{
		return;
	}

	// Function refs are treated as leaves — nothing inside that matches any binding type.
	if (InStructType == FAnimNextFunctionReference::StaticStruct())
	{
		return;
	}

	InStructType->Visit(const_cast<void*>(InStructMemory),
		[&InMatchType, &InVisit, &InSite, bInVisitSkippedProperties](const FPropertyVisitorContext& Context) -> EPropertyVisitorControlFlow
		{
			const FProperty* Property = Context.Path.Top().Property;
			const void* Data = Context.Data.PropertyData;

			if (!bInVisitSkippedProperties && Property->HasMetaData(NAME_SkipBindingTraversal))
			{
				return EPropertyVisitorControlFlow::StepOver;
			}

			// Skip traversal of object/interface properties
			if (CastField<FObjectPropertyBase>(Property) || CastField<FInterfaceProperty>(Property))
			{
				return EPropertyVisitorControlFlow::StepOver;
			}

			// Guard against _highly unlikely_ cyclical properties
			if (Context.Path.Num() > MaxVisitDepth)
			{
				return EPropertyVisitorControlFlow::StepOver;
			}

			const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
			if (StructProperty == nullptr || Data == nullptr)
			{
				return EPropertyVisitorControlFlow::StepInto;
			}

			// FPropertyVisitor steps into an FInstancedStruct's members but never reports the value it holds.
			const UStruct* ValueType = StructProperty->Struct;
			const void* ValueMemory = Data;
			if (ValueType == TBaseStructure<FInstancedStruct>::Get())
			{
				const FInstancedStruct& Instanced = *static_cast<const FInstancedStruct*>(Data);
				ValueType = Instanced.GetScriptStruct();
				ValueMemory = Instanced.GetMemory();
			}

			// Full path from the owning object to this property
			FUAFBindingSite Site = InSite;
			Site.PropertyPath = Context.Path.ToString(TEXT("."));
			Site.Property = Property;
			HandleBindingProperty(ValueType, ValueMemory, InMatchType, InVisit, Site, bInVisitSkippedProperties);

			// A reference is a leaf, and an output has already visited its binding
			const bool bIsLeaf = ValueType == FAnimNextFunctionReference::StaticStruct()
				|| (ValueType != nullptr && ValueType->IsChildOf(FBindableOutputBase::StaticStruct()));
			return bIsLeaf ? EPropertyVisitorControlFlow::StepOver : EPropertyVisitorControlFlow::StepInto;
		});
}

void BindingPropertyUtils::Visit(const UObject& InObject, const UStruct* InMatchType, FBindableVisitor InVisitor, const UObject* InOwningObject)
{
	if (InMatchType != nullptr)
	{
		FUAFBindingSite BaseBindingSite;
		BaseBindingSite.OwningObject = InOwningObject;
		VisitStruct(InObject.GetClass(), &InObject, InMatchType, InVisitor, BaseBindingSite, /*bInVisitSkippedProperties*/false);
	}
}

void BindingPropertyUtils::Visit(const FInstancedStruct& InInstancedStruct, const UStruct* InMatchType, FBindableVisitor InVisitor, const UObject* InOwningObject)
{
	if (InMatchType != nullptr)
	{
		FUAFBindingSite BaseBindingSite;
		BaseBindingSite.OwningObject = InOwningObject;
		VisitStruct(InInstancedStruct.GetScriptStruct(), InInstancedStruct.GetMemory(), InMatchType, InVisitor, BaseBindingSite, /*bInVisitSkippedProperties*/false);
	}
}

int32 BindingPropertyUtils::RemapDuplicatedFunctionReferenceGuids(UObject& InObject, const TMap<FGuid, FGuid>& InFunctionGuidOldToNew, const TMap<FGuid, FRigVMGraphFunctionHeader>& InPublishedHeaders, const UUAFRigVMAsset* InPreferredAsset)
{
	return RemapDuplicatedFunctionReferenceGuids(InObject.GetClass(), &InObject, InFunctionGuidOldToNew, InPublishedHeaders, InPreferredAsset);
}

int32 BindingPropertyUtils::RemapDuplicatedFunctionReferenceGuids(const UStruct* InStructType, void* InStructMemory, const TMap<FGuid, FGuid>& InFunctionGuidOldToNew, const TMap<FGuid, FRigVMGraphFunctionHeader>& InPublishedHeaders, const UUAFRigVMAsset* InPreferredAsset)
{
	if (InFunctionGuidOldToNew.IsEmpty())
	{
		return 0;
	}

	int32 NumRemapped = 0;
	FUAFBindingSite BaseBindingSite;
	VisitStruct(InStructType, InStructMemory, FAnimNextFunctionReference::StaticStruct(),
		[&NumRemapped, &InFunctionGuidOldToNew, &InPublishedHeaders, InPreferredAsset](const void* NodeMemory, const FUAFBindingSite& Site)
		{
			FAnimNextFunctionReference& Reference = *static_cast<FAnimNextFunctionReference*>(const_cast<void*>(NodeMemory));
			if (FUtils::RemapDuplicatedFunctionReferenceGuid(Reference, InFunctionGuidOldToNew, InPublishedHeaders, InPreferredAsset))
			{
				++NumRemapped;
			}
		},
		BaseBindingSite, /*bInVisitSkippedProperties*/true);

	return NumRemapped;
}

int32 BindingPropertyUtils::ReStampStaleFunctionReferences(UObject& InObject)
{
	return ReStampStaleFunctionReferences(InObject.GetClass(), &InObject);
}

int32 BindingPropertyUtils::ReStampStaleFunctionReferences(const UStruct* InStructType, void* InStructMemory)
{
	int32 NumReStamped = 0;

	// Skipped properties are visited on purpose: baked copies such as FUAFAnimNodeDescEx::BakedNode are what
	// runtime reads, so they must be fixed alongside the editable source values.
	FUAFBindingSite BaseBindingSite;
	VisitStruct(InStructType, InStructMemory, FAnimNextFunctionReference::StaticStruct(),
		[&NumReStamped](const void* NodeMemory, const FUAFBindingSite& Site)
		{
			// The walk operates on the caller's mutable memory; the const view is an artifact of the shared read path.
			FAnimNextFunctionReference& Reference = *static_cast<FAnimNextFunctionReference*>(const_cast<void*>(NodeMemory));
			if (FUtils::ReStampStaleFunctionReferenceGuid(Reference) || FUtils::RepairFunctionReferenceByNameOnOwner(Reference))
			{
				++NumReStamped;
			}
		},
		BaseBindingSite, /*bInVisitSkippedProperties*/true);

	return NumReStamped;
}

bool BindingPropertyUtils::TranslateLabelReferenceFromDuplicateSource(FUAFLabelReference& InOutReference, const FLabelCollectionSources& InSources)
{
	const UAbstractSkeletonLabelCollection* Copy = InOutReference.LabelCollection;
	const UAbstractSkeletonLabelCollection* const* Source = Copy ? InSources.Find(Copy) : nullptr;
	if (Source == nullptr)
	{
		return false;
	}

	const FName LabelName = (*Source)->FindLabelName(InOutReference.LabelGuid);
	if (LabelName.IsNone())
	{
		return false;
	}

	for (const FUAFLabel& Label : Copy->GetLabels())
	{
		if (Label.Label == LabelName)
		{
			InOutReference.LabelGuid = Label.Guid;
			return true;
		}
	}
	return false;
}

int32 BindingPropertyUtils::RemapLabelReferencesToDuplicatedCollections(const UStruct* InStructType, void* InStructMemory, const FLabelCollectionSources& InSources)
{
	int32 NumRemapped = 0;

	// Baked copies are visited for the same reason as in ReStampStaleFunctionReferences: runtime reads them.
	FUAFBindingSite BaseBindingSite;
	VisitStruct(InStructType, InStructMemory, FUAFLabelReference::StaticStruct(),
		[&NumRemapped, &InSources](const void* ReferenceMemory, const FUAFBindingSite& Site)
		{
			FUAFLabelReference& Reference = *static_cast<FUAFLabelReference*>(const_cast<void*>(ReferenceMemory));
			if (TranslateLabelReferenceFromDuplicateSource(Reference, InSources))
			{
				++NumRemapped;
			}
		},
		BaseBindingSite, /*bInVisitSkippedProperties*/true);

	return NumRemapped;
}

#if WITH_EDITOR
int32 BindingPropertyUtils::RemapLabelBindingsToDuplicatedCollections(const TArray<TMap<TSoftObjectPtr<UObject>, TSoftObjectPtr<UObject>>>& InDuplicatedObjects)
{
	FLabelCollectionSources Sources;
	TArray<UAbstractSkeletonLabelBinding*> CopiedBindings;
	for (const TMap<TSoftObjectPtr<UObject>, TSoftObjectPtr<UObject>>& PackageDuplications : InDuplicatedObjects)
	{
		for (const TPair<TSoftObjectPtr<UObject>, TSoftObjectPtr<UObject>>& Duplication : PackageDuplications)
		{
			UObject* Copy = Duplication.Value.Get();
			if (const UAbstractSkeletonLabelCollection* CopiedCollection = Cast<UAbstractSkeletonLabelCollection>(Copy))
			{
				if (const UAbstractSkeletonLabelCollection* SourceCollection = Cast<UAbstractSkeletonLabelCollection>(Duplication.Key.Get()))
				{
					Sources.Add(CopiedCollection, SourceCollection);
				}
			}
			else if (UAbstractSkeletonLabelBinding* CopiedBinding = Cast<UAbstractSkeletonLabelBinding>(Copy))
			{
				CopiedBindings.Add(CopiedBinding);
			}
		}
	}

	int32 NumRemapped = 0;
	if (Sources.IsEmpty())
	{
		return NumRemapped;
	}

	for (UAbstractSkeletonLabelBinding* Binding : CopiedBindings)
	{
		// Through the public bind API; iterate a copy, as rebinding edits the array
		const TArray<FAbstractSkeleton_LabelBinding> LabelBindings(Binding->GetLabelBindings());
		for (const FAbstractSkeleton_LabelBinding& LabelBinding : LabelBindings)
		{
			FUAFLabelReference Translated = LabelBinding.Label;
			if (TranslateLabelReferenceFromDuplicateSource(Translated, Sources) && Binding->UnbindAttribute(LabelBinding.Label))
			{
				Binding->BindAttribute(Translated, LabelBinding.AttributeName);
				++NumRemapped;
			}
		}
	}
	return NumRemapped;
}
#endif // WITH_EDITOR

bool BindingPropertyUtils::IsCallerSuppliedInput(const FRigVMGraphFunctionArgument& InArgument)
{
	return !InArgument.IsExecuteContext() && !InArgument.bIsInputVariable && InArgument.Direction == ERigVMPinDirection::Input;
}

namespace
{
// The value type of one of a function's arguments, as the binding system sees it.
FAnimNextParamType GetFunctionArgumentType(const FRigVMGraphFunctionArgument& InArgument)
{
	const FRigVMTemplateArgumentType RigVMArgType(InArgument.CPPType, InArgument.CPPTypeObject.Get());
	return FAnimNextParamType::FromRigVMTemplateArgument(RigVMArgType);
}

// Whether an argument can supply each of the function's inputs.
bool AreInputsBindable(const FRigVMGraphFunctionHeader& InHeader)
{
	return Algo::NoneOf(InHeader.Arguments, [](const FRigVMGraphFunctionArgument& InArgument)
	{
		return BindingPropertyUtils::IsCallerSuppliedInput(InArgument) && FBindableValueBase::GetBindableStructForType(GetFunctionArgumentType(InArgument)) == nullptr;
	});
}

bool IsFunctionBindable(const FRigVMGraphFunctionHeader& InHeader)
{
	int32 OutputCount = 0;
	for (const FRigVMGraphFunctionArgument& Arg : InHeader.Arguments)
	{
		if (Arg.IsExecuteContext() || Arg.bIsInputVariable)
		{
			continue;
		}
		if (Arg.Direction == ERigVMPinDirection::IO)
		{
			return false;
		}
		if (Arg.Direction == ERigVMPinDirection::Output)
		{
			OutputCount++;
		}
	}

	return OutputCount == 1 && AreInputsBindable(InHeader);
}

// How many function calls evaluate at once when InCall runs, counting InCall itself as InDepth.
// Counting stops past FUAFFunctionCall::MaxCallDepth, since only going past it matters.
int32 GetFunctionNestingDepth(const FUAFFunctionCall& InCall, int32 InDepth = 1)
{
	if (InDepth > FUAFFunctionCall::MaxCallDepth)
	{
		return InDepth;
	}

	int32 MaxDepth = InDepth;
	for (const FUAFFunctionArgument& Argument : InCall.GetArguments())
	{
		const FBindableValueBase* Bindable = Argument.GetValue().GetPtr();
		const FUAFPropertyBinding* Binding = Bindable != nullptr ? Bindable->GetBinding() : nullptr;
		if (Binding != nullptr && Binding->SourceType == EUAFBindingSourceType::Function)
		{
			MaxDepth = FMath::Max(MaxDepth, GetFunctionNestingDepth(Binding->FunctionCall, InDepth + 1));
		}
	}
	return MaxDepth;
}

// Validates InCall's arguments against InHeader, the header of its function.
EBindingValidationResult ValidateFunctionCallArguments(const FRigVMGraphFunctionHeader& InHeader, const FUAFFunctionCall& InCall)
{
	if (!AreInputsBindable(InHeader))
	{
		return EBindingValidationResult::FunctionIncompatible;
	}

	if (!BindingPropertyUtils::Validation::AreFunctionArgumentsValid(InHeader, InCall.GetArguments()))
	{
		return EBindingValidationResult::FunctionArgumentsInvalid;
	}

	// Past the limit the runtime fails every enclosing call, so no level can produce a value.
	if (GetFunctionNestingDepth(InCall) > FUAFFunctionCall::MaxCallDepth)
	{
		return EBindingValidationResult::FunctionNestingTooDeep;
	}

	return EBindingValidationResult::Valid;
}
}

bool BindingPropertyUtils::Validation::CanFunctionBindToType(const FRigVMGraphFunctionHeader& InHeader, const FAnimNextParamType& InTargetType)
{
	if (!IsFunctionBindable(InHeader))
	{
		return false;
	}

	if (!InTargetType.IsValid())
	{
		return true;
	}

	const FAnimNextParamType ReturnType = GetFunctionReturnType(InHeader);
	return ReturnType.IsValid() && FParamUtils::GetCompatibility(InTargetType, ReturnType).IsCompatibleWithDataLoss();
}

TInstancedStruct<FBindableValueBase> BindingPropertyUtils::MakeDefaultArgumentValue(const FRigVMGraphFunctionArgument& InInput)
{
	return FBindableValueBase::MakeBindableForType(GetFunctionArgumentType(InInput), InInput.DefaultValue);
}

bool BindingPropertyUtils::RegenerateFunctionArguments(FUAFFunctionCall& InOutCall)
{
	const TConstArrayView<FUAFFunctionArgument> OldArguments = InOutCall.GetArguments();
	if (InOutCall.IsNone())
	{
		if (OldArguments.IsEmpty())
		{
			return false;
		}

		InOutCall = FUAFFunctionCall(InOutCall.GetFunction());
		return true;
	}

	const FRigVMGraphFunctionHeader Header = FUtils::ResolveFunctionHeader(InOutCall.GetFunction());
	if (!Header.IsValid())
	{
		UE_LOGF(LogAnimation, Warning, "BindingPropertyUtils::RegenerateFunctionArguments: could not find '%ls', so its arguments are left as they are.", *InOutCall.GetFunction().GetDisplayName());
		return false;
	}

	TArray<const FRigVMGraphFunctionArgument*, TInlineAllocator<8>> Inputs;
	for (const FRigVMGraphFunctionArgument& Argument : Header.Arguments)
	{
		if (IsCallerSuppliedInput(Argument))
		{
			Inputs.Add(&Argument);
		}
	}

	auto IsInputName = [&Inputs](FName InName)
	{
		return Inputs.ContainsByPredicate([InName](const FRigVMGraphFunctionArgument* InInput)
		{
			return InInput->Name == InName;
		});
	};

	TArray<FUAFFunctionArgument> NewArguments;
	NewArguments.Reserve(Inputs.Num());
	for (int32 InputIndex = 0; InputIndex < Inputs.Num(); ++InputIndex)
	{
		const FRigVMGraphFunctionArgument& Input = *Inputs[InputIndex];
		const FAnimNextParamType InputType = GetFunctionArgumentType(Input);

		// A renamed input has no argument with its name, so it takes the argument at its position, unless another input still has that argument's name.
		const FUAFFunctionArgument* ExistingArgument = OldArguments.FindByPredicate([&Input](const FUAFFunctionArgument& InArgument)
		{
			return InArgument.GetName() == Input.Name;
		});
		if (ExistingArgument == nullptr && OldArguments.IsValidIndex(InputIndex) && !IsInputName(OldArguments[InputIndex].GetName()))
		{
			ExistingArgument = &OldArguments[InputIndex];
		}

		if (ExistingArgument != nullptr && FBindableValueBase::GetBindableValueType(ExistingArgument->GetValue()) == InputType)
		{
			NewArguments.Emplace(Input.Name, ExistingArgument->GetValue());
			continue;
		}

		NewArguments.Emplace(Input.Name, MakeDefaultArgumentValue(Input));
	}

	if (Algo::Compare(NewArguments, OldArguments))
	{
		return false;
	}

	InOutCall = FUAFFunctionCall(InOutCall.GetFunction(), MoveTemp(NewArguments));
	return true;
}

bool BindingPropertyUtils::Validation::AreFunctionArgumentsValid(const FRigVMGraphFunctionHeader& InHeader, TConstArrayView<FUAFFunctionArgument> InArguments)
{
	int32 NumInputs = 0;
	for (const FRigVMGraphFunctionArgument& Input : InHeader.Arguments)
	{
		if (!IsCallerSuppliedInput(Input))
		{
			continue;
		}

		++NumInputs;

		const FUAFFunctionArgument* Argument = InArguments.FindByPredicate([&Input](const FUAFFunctionArgument& InArgument)
		{
			return InArgument.GetName() == Input.Name;
		});
		if (Argument == nullptr)
		{
			return false;
		}

		const FAnimNextParamType ArgumentType = FBindableValueBase::GetBindableValueType(Argument->GetValue());
		if (!ArgumentType.IsValid() || ArgumentType != GetFunctionArgumentType(Input))
		{
			return false;
		}
	}

	// Input names are unique, so each input found a different argument.
	// Any further argument is a duplicate or names no input.
	return InArguments.Num() == NumInputs;
}

FAnimNextParamType BindingPropertyUtils::Validation::GetFunctionReturnType(const FRigVMGraphFunctionHeader& InHeader)
{
	if (!IsFunctionBindable(InHeader))
	{
		return FAnimNextParamType();
	}

	// Get and return first output variable its type
	for (const FRigVMGraphFunctionArgument& Arg : InHeader.Arguments)
	{
		if (!Arg.IsExecuteContext() && !Arg.bIsInputVariable && Arg.Direction == ERigVMPinDirection::Output)
		{
			const FRigVMTemplateArgumentType RigVMArgType(Arg.CPPType, Arg.CPPTypeObject.Get());
			return FAnimNextParamType::FromRigVMTemplateArgument(RigVMArgType);
		}
	}

	return FAnimNextParamType();
}

FAnimNextParamType BindingPropertyUtils::Validation::GetBindingValueType(const FUAFPropertyBinding& InBinding)
{
	switch (InBinding.SourceType)
	{
	case EUAFBindingSourceType::Variable:
	    {
		    return FUtils::FindVariableType(InBinding.SourceVariable);
	    }
	case EUAFBindingSourceType::SubProperty:
	    {
		    if (const UStruct* VariableStruct = Cast<UStruct>(FUtils::FindVariableType(InBinding.SourceVariable).GetValueTypeObject()))
		    {
			    TArray<FPropertyBindingPathIndirection> Indirections;
			    if (InBinding.SubPropertyPath.ResolveIndirections(VariableStruct, Indirections) && Indirections.Num() > 0)
			    {
				    if (const FProperty* LeafProperty = Indirections.Last().GetProperty())
				    {
					    return FAnimNextParamType::FromProperty(LeafProperty);
				    }
			    }
		    }
		    return FAnimNextParamType();
	    }
	case EUAFBindingSourceType::Function:
	    {
		    return GetFunctionReturnType(FUtils::ResolveFunctionHeader(InBinding.FunctionCall.GetFunction()));
	    }
	}

	return FAnimNextParamType();
}

EBindingValidationResult BindingPropertyUtils::Validation::ValidateFunctionAccessibility(const FAnimNextFunctionReference& InFunction, const FRigVMGraphFunctionHeader& InHeader, const UObject* InUsingAsset)
{
	// A private function is only dispatchable within its owning asset; a cross-asset function being referenced must be public
	const UObject* OwningAsset = InFunction.GetObject();
	const bool bFunctionFromDifferentAsset = OwningAsset != InUsingAsset;
	if (InUsingAsset != nullptr && OwningAsset != nullptr && bFunctionFromDifferentAsset)
	{
		if (const UUAFRigVMAsset* OwningRigVMAsset = Cast<UUAFRigVMAsset>(OwningAsset))
		{
			if (const UUAFRigVMAssetEditorData* OwningEditorData = FUtils::GetEditorData(OwningRigVMAsset))
			{
				if (!OwningEditorData->IsFunctionPublic(InHeader.Name))
				{
					return EBindingValidationResult::FunctionNotCallableCrossAsset;
				}
			}
		}
	}

	return EBindingValidationResult::Valid;
}

EBindingValidationResult BindingPropertyUtils::Validation::ValidateFunctionReference(const FAnimNextFunctionReference& InFunction, const UObject* InUsingAsset, FName* OutResolvedFunctionName)
{
	const FRigVMGraphFunctionHeader Header = FUtils::ResolveFunctionHeader(InFunction);
	if (!Header.IsValid())
	{
		return EBindingValidationResult::FunctionNotFound;
	}

	if (OutResolvedFunctionName != nullptr)
	{
		*OutResolvedFunctionName = Header.Name;
	}

	if (!FUtils::DoesFunctionExistInLiveLibrary(InFunction))
	{
		return EBindingValidationResult::FunctionNotFound;
	}

	return ValidateFunctionAccessibility(InFunction, Header, InUsingAsset);
}

EBindingValidationResult BindingPropertyUtils::Validation::ValidateFunctionCall(const FUAFFunctionCall& InCall, const UObject* InUsingAsset, FName* OutResolvedFunctionName)
{
	const FAnimNextFunctionReference& Function = InCall.GetFunction();
	const FRigVMGraphFunctionHeader Header = FUtils::ResolveFunctionHeader(Function);
	if (!Header.IsValid())
	{
		return EBindingValidationResult::FunctionNotFound;
	}

	if (OutResolvedFunctionName != nullptr)
	{
		*OutResolvedFunctionName = Header.Name;
	}

	if (!FUtils::DoesFunctionExistInLiveLibrary(Function))
	{
		return EBindingValidationResult::FunctionNotFound;
	}

	const EBindingValidationResult ArgumentsResult = ValidateFunctionCallArguments(Header, InCall);
	if (ArgumentsResult != EBindingValidationResult::Valid)
	{
		return ArgumentsResult;
	}

	return ValidateFunctionAccessibility(Function, Header, InUsingAsset);
}

EBindingValidationResult BindingPropertyUtils::Validation::ValidateFunctionBinding(const FUAFFunctionCall& InCall, const FAnimNextParamType& InTargetType, const UObject* InUsingAsset, FName* OutResolvedFunctionName, FAnimNextParamType* OutSourceType)
{
	const FAnimNextFunctionReference& Function = InCall.GetFunction();
	const FRigVMGraphFunctionHeader Header = FUtils::ResolveFunctionHeader(Function);
	if (!Header.IsValid())
	{
		return EBindingValidationResult::FunctionNotFound;
	}

	// Set last known function name from header, to handle deleted bindings which were renamed after original bind
	if (OutResolvedFunctionName != nullptr)
	{
		*OutResolvedFunctionName = Header.Name;
	}

	// ResolveFunctionHeader can match against a stale GraphFunctionStore in between compiles so confirm the function actually still exists
	if (!FUtils::DoesFunctionExistInLiveLibrary(Function))
	{
		return EBindingValidationResult::FunctionNotFound;
	}

	if (OutSourceType != nullptr)
	{
		*OutSourceType = GetFunctionReturnType(Header);
	}

	// As a value source the function must be bindable-shaped (single output, a bindable type for each input) with a fitting return type.
	if (!CanFunctionBindToType(Header, InTargetType))
	{
		return EBindingValidationResult::FunctionIncompatible;
	}

	const EBindingValidationResult ArgumentsResult = ValidateFunctionCallArguments(Header, InCall);
	if (ArgumentsResult != EBindingValidationResult::Valid)
	{
		return ArgumentsResult;
	}

	return ValidateFunctionAccessibility(Function, Header, InUsingAsset);
}

EBindingValidationResult BindingPropertyUtils::Validation::ValidateVariableDependency(const FAnimNextVariableReference& InVariable, const UObject* InUsingAsset)
{
	const UUAFRigVMAsset* UsingAsset = Cast<UUAFRigVMAsset>(InUsingAsset);
	if (!UsingAsset || !FUtils::GetEditorData(UsingAsset))
	{
		return EBindingValidationResult::Valid;
	}
	if (FUtils::HasSharedVariableDependency(UsingAsset, InVariable.GetObject()))
	{
		return EBindingValidationResult::Valid;
	}

	// The editor rejects an entry that closes a cycle, so asking for one would be a dead end.
	const UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(InVariable.GetObject());
	return ProviderAsset && FUtils::HasSharedVariableDependency(ProviderAsset, UsingAsset)
		? EBindingValidationResult::CircularSharedVariableDependency : EBindingValidationResult::MissingSharedVariableDependency;
}

namespace
{
EBindingValidationResult ValidateVariableAccessibility(const FAnimNextVariableReference& InVariable, const UObject* InUsingAsset)
{
	const UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(InVariable.GetObject());
	if (ProviderAsset == nullptr || ProviderAsset == InUsingAsset)
	{
		return EBindingValidationResult::Valid;
	}

	const UUAFRigVMAssetEditorData* ProviderEditorData = FUtils::GetEditorData<const UUAFRigVMAssetEditorData>(ProviderAsset);
	if (ProviderEditorData == nullptr)
	{
		return EBindingValidationResult::Valid;
	}

	const IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(ProviderEditorData->FindEntry(InVariable.GetName()));
	if (VariableInterface == nullptr)
	{
		return EBindingValidationResult::Valid;
	}

	return UE::UAF::IsCrossAssetVisible(VariableInterface->GetVariableScope())
		? EBindingValidationResult::Valid
		: EBindingValidationResult::VariableNotVisibleCrossAsset;
}
}

EBindingValidationResult BindingPropertyUtils::Validation::ValidateVariableReference(
	const FAnimNextVariableReference& InVariable,
	const UObject* InUsingAsset,
	FAnimNextParamType& OutVariableType)
{
	if (!InVariable.IsValid())
	{
		return EBindingValidationResult::VariableNotFound;
	}
	OutVariableType = FUtils::FindVariableType(InVariable);
	if (!OutVariableType.IsValid())
	{
		return EBindingValidationResult::VariableNotFound;
	}
	const EBindingValidationResult Access = ValidateVariableAccessibility(InVariable, InUsingAsset);
	return Access == EBindingValidationResult::Valid ? ValidateVariableDependency(InVariable, InUsingAsset) : Access;
}

FAnimNextParamType BindingPropertyUtils::Validation::GetBindingValueType(const FUAFOutputPropertyBinding& InBinding)
{
	const FAnimNextParamType VariableType = FUtils::FindVariableType(InBinding.TargetVariable);
	switch (InBinding.TargetType)
	{
	case EUAFBindingTargetType::Variable:
		// A whole-variable destination with a leftover path never writes at runtime.
		return InBinding.SubPropertyPath.NumSegments() == 0 ? VariableType : FAnimNextParamType();
	case EUAFBindingTargetType::SubProperty:
		if (VariableType.GetContainerType() == EPropertyBagContainerType::None)
		{
			if (const FProperty* Leaf = InBinding.ResolveTargetSubProperty(Cast<UStruct>(VariableType.GetValueTypeObject())))
			{
				return FAnimNextParamType::FromProperty(Leaf);
			}
		}
		return FAnimNextParamType();
	}
	return FAnimNextParamType();
}

EBindingValidationResult BindingPropertyUtils::Validation::ValidateOutputPropertyBinding(
	const FUAFOutputPropertyBinding& InBinding,
	const FAnimNextParamType& InValueType,
	const UObject* InUsingAsset)
{
	FAnimNextParamType VariableType;
	const EBindingValidationResult Access = ValidateVariableReference(InBinding.TargetVariable, InUsingAsset, VariableType);
	if (Access != EBindingValidationResult::Valid)
	{
		return Access;
	}
	const UObject* TargetProvider = InBinding.TargetVariable.GetObject();
	if ((Cast<UUAFRigVMAsset>(TargetProvider) || Cast<UScriptStruct>(TargetProvider)) && FUtils::IsInputScopeVariable(InBinding.TargetVariable))
	{
		return EBindingValidationResult::VariableNotWritable;
	}
	const FAnimNextParamType TargetType = GetBindingValueType(InBinding);
	if (!TargetType.IsValid())
	{
		return EBindingValidationResult::SubPropertyNotFound;
	}
	return !InValueType.IsValid() || FParamUtils::GetCompatibility(TargetType, InValueType).IsCompatibleWithDataLoss()
		? EBindingValidationResult::Valid : EBindingValidationResult::VariableIncompatible;
}

EBindingValidationResult BindingPropertyUtils::Validation::ValidatePropertyBinding(const FUAFPropertyBinding& InBinding, const FAnimNextParamType& InTargetType, const UObject* InUsingAsset, FName* OutResolvedFunctionName, FAnimNextParamType* OutSourceType)
{
	switch (InBinding.SourceType)
	{
	case EUAFBindingSourceType::Variable:
	    {
		    FAnimNextParamType VariableType;
		    const EBindingValidationResult ReferenceResult = ValidateVariableReference(InBinding.SourceVariable, InUsingAsset, VariableType);
		    if (ReferenceResult != EBindingValidationResult::Valid)
		    {
			    return ReferenceResult;
		    }

		    if (OutSourceType != nullptr)
		    {
			    *OutSourceType = VariableType;
		    }

		    // Catch type change after binding was set, data-loss coercion type does currently not output a warning
		    if (InTargetType.IsValid() && !FParamUtils::GetCompatibility(InTargetType, VariableType).IsCompatibleWithDataLoss())
		    {
			    return EBindingValidationResult::VariableIncompatible;
		    }
    
		    return EBindingValidationResult::Valid;
	    }
	case EUAFBindingSourceType::SubProperty:
	    {
		    FAnimNextParamType VariableType;
		    const EBindingValidationResult ReferenceResult = ValidateVariableReference(InBinding.SourceVariable, InUsingAsset, VariableType);
		    if (ReferenceResult != EBindingValidationResult::Valid)
		    {
			    return ReferenceResult;
		    }

		    const UStruct* VariableStruct = Cast<UStruct>(VariableType.GetValueTypeObject());
		    if (VariableStruct == nullptr)
		    {
			    return EBindingValidationResult::SubPropertyNotFound;
		    }
    
		    // Sub-property must still exist on the (possibly changed) struct type
		    TArray<FPropertyBindingPathIndirection> Indirections;
		    if (!InBinding.SubPropertyPath.ResolveIndirections(VariableStruct, Indirections) || Indirections.Num() == 0)
		    {
			    return EBindingValidationResult::SubPropertyNotFound;
		    }
    
		    // Leaf type is the source value type
		    const FProperty* LeafProperty = Indirections.Last().GetProperty();
		    const FAnimNextParamType LeafType = LeafProperty ? FAnimNextParamType::FromProperty(LeafProperty) : FAnimNextParamType();
		    if (OutSourceType != nullptr)
		    {
			    *OutSourceType = LeafType;
		    }

		    // Ensure leaf type must remain compatible with the property
		    if (InTargetType.IsValid() && LeafType.IsValid() && !FParamUtils::GetCompatibility(InTargetType, LeafType).IsCompatibleWithDataLoss())
		    {
			    return EBindingValidationResult::VariableIncompatible;
		    }
    
		    return EBindingValidationResult::Valid;
	    }
	case EUAFBindingSourceType::Function:
	    {
		    return ValidateFunctionBinding(InBinding.FunctionCall, InTargetType, InUsingAsset, OutResolvedFunctionName, OutSourceType);
	    }
	}

	return EBindingValidationResult::Valid;
}

FText BindingPropertyUtils::Validation::ResultToText(EBindingValidationResult InResult)
{
	switch (InResult)
	{
	case EBindingValidationResult::FunctionNotFound:
	    {
		    return LOCTEXT("StatusFunctionNotFound", "Bound function no longer exists");
	    }
	case EBindingValidationResult::FunctionIncompatible:
	    {
		    return LOCTEXT("StatusFunctionIncompatible", "Bound function signature/return type is incompatible");
	    }
	case EBindingValidationResult::FunctionArgumentsInvalid:
	    {
		    return LOCTEXT("StatusFunctionArgumentsInvalid", "The arguments stored for this function no longer match its input pins. Use Update Arguments to rebuild them.");
	    }
	case EBindingValidationResult::FunctionNestingTooDeep:
	    {
		    return FText::Format(LOCTEXT("StatusFunctionNestingTooDeep", "Bound function nests function calls more than {0} deep."), FText::AsNumber(FUAFFunctionCall::MaxCallDepth));
	    }
	case EBindingValidationResult::FunctionNotCallableCrossAsset:
	    {
		    return LOCTEXT("StatusFunctionCrossAsset", "Bound private function is not callable from another asset");
	    }
	case EBindingValidationResult::VariableNotFound:
	    {
		    return LOCTEXT("StatusVariableNotFound", "Bound variable no longer exists");
	    }
	case EBindingValidationResult::VariableIncompatible:
	    {
		    return LOCTEXT("StatusVariableIncompatible", "Bound variable's type is incompatible with this property");
	    }
	case EBindingValidationResult::VariableNotVisibleCrossAsset:
	    {
		    return LOCTEXT("StatusVariableCrossAsset", "Bound Local-scope variable is not visible from another asset");
	    }
	case EBindingValidationResult::SubPropertyNotFound:
	    {
		    return LOCTEXT("StatusSubPropertyNotFound", "Bound sub-property path could not be resolved");
	    }
	case EBindingValidationResult::VariableNotWritable:
		{
			return LOCTEXT("StatusVariableNotWritable", "Input variables are read-only inside UAF; choose an Output, Internal, or Local destination.");
		}
	case EBindingValidationResult::MissingSharedVariableDependency:
		{
			return LOCTEXT("StatusMissingSharedVariableDependency", "Variable provider is not declared in this asset's Shared Variables dependencies; add a Shared Variables entry for the provider.");
		}
	case EBindingValidationResult::CircularSharedVariableDependency:
		{
			return LOCTEXT("StatusCircularSharedVariableDependency", "Variable provider already depends on this asset through its Shared Variables, so an entry for it would be circular; move the variable or break the cycle.");
		}
	}

	return FText::GetEmpty();
}

EMessageSeverity::Type BindingPropertyUtils::Validation::GetSeverity(EBindingValidationResult InResult)
{
	switch (InResult)
	{
	case EBindingValidationResult::Valid:
		{
			return EMessageSeverity::Info;
		}
	// A function call whose arguments don't match its function's inputs, or that nests past the runtime limit, can't run as authored.
	case EBindingValidationResult::FunctionArgumentsInvalid:
	case EBindingValidationResult::FunctionNestingTooDeep:
		{
			return EMessageSeverity::Error;
		}
	case EBindingValidationResult::FunctionNotFound:
	case EBindingValidationResult::FunctionIncompatible:
	case EBindingValidationResult::FunctionNotCallableCrossAsset:
	case EBindingValidationResult::VariableNotFound:
	case EBindingValidationResult::VariableIncompatible:
	case EBindingValidationResult::VariableNotVisibleCrossAsset:
	case EBindingValidationResult::SubPropertyNotFound:
	case EBindingValidationResult::VariableNotWritable:
	case EBindingValidationResult::MissingSharedVariableDependency:
	case EBindingValidationResult::CircularSharedVariableDependency:
		{
			return EMessageSeverity::Warning;
		}
	}

	return EMessageSeverity::Warning;
}

#undef LOCTEXT_NAMESPACE

}
