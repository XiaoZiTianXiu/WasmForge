// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeBindingQuery.h"

#include "StateTreeBindingQueryPrivate.h"

#include "Algo/StableSort.h"
#include "EdGraph/EdGraphPin.h"
#include "Misc/StringBuilder.h"
#include "PropertyBindingBindableStructDescriptor.h"
#include "PropertyBindingExtension.h"
#include "PropertyBindingPath.h"
#include "PropertyBindingBindingCollectionOwner.h"
#include "StateTreeAnyEnum.h"
#include "StateTreeCompiler.h"
#include "StateTreeDelegate.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorPropertyBindings.h"
#include "StateTreeNodeBase.h"
#include "StateTreePropertyRef.h"
#include "StateTreePropertyRefHelpers.h"
#include "StateTreeState.h"
#include "StateTreeTaskBase.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "StructUtils/SharedStruct.h"
#include "UObject/EnumProperty.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeBindingQuery)

#define LOCTEXT_NAMESPACE "StateTreeEditor"

namespace UE::StateTree::Editor::Bindings
{

bool IsDelegateDispatcherProperty(const FProperty* InProperty)
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty))
	{
		return StructProperty->Struct == FStateTreeDelegateDispatcher::StaticStruct();
	}

	return false;
}

bool IsDelegateListenerProperty(const FProperty* InProperty)
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty))
	{
		return StructProperty->Struct == FStateTreeDelegateListener::StaticStruct()
			|| StructProperty->Struct == FStateTreeTransitionDelegateListener::StaticStruct();
	}

	return false;
}

namespace Private
{

const FLazyName AllowAnyBindingName(TEXT("AllowAnyBinding"));

bool NeedsSourceValue(const FProperty& InSourceProperty, const FProperty& InTargetProperty, const void* InSourceValue);

FStateTreeBindingCompatibilityResult MakePropertyCompatibilityResult(
	const EPropertyCompatibility InCompatibility,
	const FProperty& InSourceProperty,
	const FProperty& InTargetProperty,
	const bool bExplainIncompatibility)
{
	if (InCompatibility != EPropertyCompatibility::Incompatible)
	{
		return FStateTreeBindingCompatibilityResult::MakeCompatible(InCompatibility);
	}

	if (!bExplainIncompatibility)
	{
		return {};
	}

	return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
		LOCTEXT("BindingPropertyTypesIncompatible", "'{0}' ({1}) cannot be copied into '{2}' ({3})."),
		InSourceProperty.GetDisplayNameText(), FText::AsCultureInvariant(InSourceProperty.GetCPPType()),
		InTargetProperty.GetDisplayNameText(), FText::AsCultureInvariant(InTargetProperty.GetCPPType())));
}

/** Node struct values can be swapped at runtime, so a binding may not point through one. */
bool IsNodeStructProperty(const FProperty* InProperty, const void* InValue)
{
	const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty);
	if (StructProperty == nullptr)
	{
		return false;
	}

	const UScriptStruct* Struct = StructProperty->Struct;
	if (InValue != nullptr)
	{
		if (StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get())
		{
			Struct = static_cast<const FInstancedStruct*>(InValue)->GetScriptStruct();
		}
		else if (StructProperty->Struct == TBaseStructure<FSharedStruct>::Get())
		{
			Struct = static_cast<const FSharedStruct*>(InValue)->GetScriptStruct();
		}
	}

	return Struct != nullptr && Struct->IsChildOf<FStateTreeNodeBase>();
}

bool ResolvePath(
	const IPropertyBindingBindingCollectionOwner& InBindingsOwner,
	const FPropertyBindingPath& InPath,
	FPropertyBindingDataView& OutDataView,
	TArray<FPropertyBindingPathIndirection>& OutIndirections,
	FString* OutError)
{
	if (!InBindingsOwner.GetBindingDataViewByID(InPath.GetStructID(), OutDataView))
	{
		if (OutError != nullptr)
		{
			*OutError = FString::Printf(TEXT("No data found for ID %s."), *LexToString(InPath.GetStructID()));
		}

		return false;
	}

	return InPath.ResolveIndirectionsWithValue(OutDataView, OutIndirections, OutError, /*bHandleRedirects*/ true);
}

/** Mirrors the details panel's NoPromoteToParameter check, which looks at the property and at its struct or class. */
static bool HasNoPromoteToParameterMetaData(const FProperty& InProperty)
{
	const FName MetaData = UE::PropertyBinding::MetaDataNoPromoteToParameter;
	if (InProperty.HasMetaData(MetaData))
	{
		return true;
	}

	if (const FStructProperty* StructProperty = CastField<FStructProperty>(&InProperty))
	{
		return StructProperty->Struct != nullptr && StructProperty->Struct->HasMetaData(MetaData);
	}

	if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&InProperty))
	{
		return ObjectProperty->PropertyClass != nullptr && ObjectProperty->PropertyClass->HasMetaData(MetaData);
	}

	return false;
}

TArray<FEdGraphPinType, TInlineAllocator<1>> GetPropertyRefParameterTypes(const FProperty& InPropertyRef, const void* InPropertyRefAddress, const bool bInCanRefToArray)
{
	TArray<FEdGraphPinType, TInlineAllocator<1>> PinTypes;
	const FStructProperty* StructProperty = CastField<const FStructProperty>(&InPropertyRef);
	if (!StructProperty || !StructProperty->Struct || !StructProperty->Struct->IsChildOf(FStateTreePropertyRef::StaticStruct()))
	{
		return PinTypes;
	}

	if (StructProperty->Struct->IsChildOf(FStateTreeBlueprintPropertyRef::StaticStruct()))
	{
		if (InPropertyRefAddress)
		{
			PinTypes.Add(PropertyRefHelpers::GetBlueprintPropertyRefInternalTypeAsPin(*static_cast<const FStateTreeBlueprintPropertyRef*>(InPropertyRefAddress)));
		}
	}
	else
	{
		PinTypes = PropertyRefHelpers::GetPropertyRefInternalTypesAsPins(InPropertyRef);
	}

	if (bInCanRefToArray)
	{
		const int32 PinTypeNum = PinTypes.Num();
		for (int32 Index = 0; Index < PinTypeNum; ++Index)
		{
			// Copied before adding: the add can reallocate the array the source element lives in.
			FEdGraphPinType PinType = PinTypes[Index];
			if (!PinType.IsArray())
			{
				PinType.ContainerType = EPinContainerType::Array;
				PinTypes.Add(MoveTemp(PinType));
			}
		}
	}

	return PinTypes;
}

} // namespace Private

static FStateTreeEditorResult CanBeResolvedBindingTarget(const FPropertyBindingPath& InTargetPath,
	const FPropertyBindingDataView& DataView, TConstArrayView<FPropertyBindingPathIndirection> Indirections, const bool bExplainIncompatibility = true)
{
	if (Indirections.IsEmpty())
	{
		return bExplainIncompatibility ? FStateTreeEditorResult::MakeFailure(
			LOCTEXT("BindingTargetIsStruct", "The path points at a struct rather than a property.")) : FStateTreeEditorResult();
	}

	// The ID-bearing property handle represents the first property in the path, not its leaf.
	const FProperty* RootProperty = Indirections[0].GetProperty();
	const bool bIsPropertyRef = PropertyRefHelpers::IsPropertyRef(*RootProperty);
	const bool bIsDelegateListener = IsDelegateListenerProperty(RootProperty);

	// Property refs and listeners do not depend on a node definition's value staying constant.
	if (!bIsPropertyRef && !bIsDelegateListener)
	{
		if (DataView.GetStruct()->IsChildOf<FStateTreeNodeBase>())
		{
			return bExplainIncompatibility ? FStateTreeEditorResult::MakeFailure(
				LOCTEXT("BindingTargetOnNodeStruct", "Node definition properties only support property reference and delegate listener bindings.")) : FStateTreeEditorResult();
		}

		for (const FPropertyBindingPathIndirection& Indirection : Indirections)
		{
			const void* PropertyValue = Indirection.GetContainerAddress() != nullptr ? Indirection.GetPropertyAddress() : nullptr;
			if (Private::IsNodeStructProperty(Indirection.GetProperty(), PropertyValue))
			{
				return bExplainIncompatibility ? FStateTreeEditorResult::MakeFailure(FText::Format(
					LOCTEXT("BindingTargetBehindNodeStruct", "'{0}' is reached through a node struct, whose value is not constant at runtime."),
					FText::AsCultureInvariant(InTargetPath.ToString()))) : FStateTreeEditorResult();
			}
		}
	}

	const EStateTreePropertyUsage Usage = UE::StateTree::GetUsageFromMetaData(RootProperty);
	if (Usage == EStateTreePropertyUsage::Input || Usage == EStateTreePropertyUsage::Context)
	{
		if (InTargetPath.NumSegments() != 1)
		{
			return bExplainIncompatibility ? FStateTreeEditorResult::MakeFailure(FText::Format(
				LOCTEXT("BindingTargetNotTopLevel", "'{0}' is a property with usage {1}, which can only be bound at the top level."),
				FText::AsCultureInvariant(InTargetPath.ToString()), UEnum::GetDisplayValueAsText(Usage))) : FStateTreeEditorResult();
		}
	}

	return FStateTreeEditorResult::MakeSuccess();
}

FStateTreeEditorResult CanBeBindingTarget(const IPropertyBindingBindingCollectionOwner& InBindingsOwner, const FPropertyBindingPath& InTargetPath)
{
	FString ResolveError;
	FPropertyBindingDataView DataView;
	TArray<FPropertyBindingPathIndirection> Indirections;
	if (!Private::ResolvePath(InBindingsOwner, InTargetPath, DataView, Indirections, &ResolveError))
	{
		return FStateTreeEditorResult::MakeFailure(FText::AsCultureInvariant(ResolveError));
	}

	return CanBeResolvedBindingTarget(InTargetPath, DataView, Indirections);
}

namespace Private
{

FStateTreeBindingCompatibilityResult EvaluatePropertiesCompatibility(
	const FProperty& InSourceProperty,
	const FProperty& InTargetProperty,
	const void* InSourceValue,
	const void* InTargetValue,
	const bool bExplainIncompatibility)
{
	if (const FStructProperty* TargetStructProperty = CastField<FStructProperty>(&InTargetProperty))
	{
		// FStateTreeAnyEnum is a struct that stands in for an enum, and which enum it accepts depends
		// on its value, so it cannot be settled by GetPropertyCompatibility on type alone.
		if (TargetStructProperty->Struct == FStateTreeAnyEnum::StaticStruct())
		{
			const bool bAllowAnyBinding = InTargetProperty.HasMetaData(Private::AllowAnyBindingName);
			if (InTargetValue == nullptr)
			{
				if (!bExplainIncompatibility)
				{
					return {};
				}

				return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
					LOCTEXT("BindingEnumValueUnavailable", "Cannot check '{0}' because its enum value is unavailable."),
					InTargetProperty.GetDisplayNameText()));
			}

			const FStateTreeAnyEnum* TargetAnyEnum = static_cast<const FStateTreeAnyEnum*>(InTargetValue);
			auto CheckEnumCompatibility = [bAllowAnyBinding, TargetAnyEnum, &InTargetProperty, bExplainIncompatibility](const UEnum* InSourceEnum)
			{
				if (bAllowAnyBinding || TargetAnyEnum->Enum == InSourceEnum)
				{
					return FStateTreeBindingCompatibilityResult::MakeCompatible();
				}

				if (!bExplainIncompatibility)
				{
					return FStateTreeBindingCompatibilityResult();
				}

				const FText SourceEnumName = InSourceEnum
					? FText::AsCultureInvariant(InSourceEnum->GetName())
					: LOCTEXT("BindingEnumUnset", "unset");
				const FText TargetEnumName = TargetAnyEnum->Enum
					? FText::AsCultureInvariant(TargetAnyEnum->Enum->GetName())
					: LOCTEXT("BindingEnumUnset", "unset");
				return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
					LOCTEXT("BindingEnumMismatch", "Enum '{0}' cannot bind to '{1}', which expects enum '{2}'."),
					SourceEnumName, InTargetProperty.GetDisplayNameText(), TargetEnumName));
			};

			if (const FByteProperty* SourceByteProperty = CastField<FByteProperty>(&InSourceProperty))
			{
				if (UEnum* Enum = SourceByteProperty->GetIntPropertyEnum())
				{
					return CheckEnumCompatibility(Enum);
				}
			}
			else if (const FEnumProperty* SourceEnumProperty = CastField<FEnumProperty>(&InSourceProperty))
			{
				return CheckEnumCompatibility(SourceEnumProperty->GetEnum());
			}
		}
		else if (TargetStructProperty->Struct == FStateTreeStructRef::StaticStruct())
		{
			FString BaseStructName;
			const UScriptStruct* TargetBaseStruct = Compiler::GetBaseStructFromMetaData(&InTargetProperty, BaseStructName);

			if (const FStructProperty* SourceStructProperty = CastField<FStructProperty>(&InSourceProperty))
			{
				const UScriptStruct* SourceStruct = SourceStructProperty->Struct;
				if (SourceStruct == TBaseStructure<FStateTreeStructRef>::Get())
				{
					FString SourceBaseStructName;
					SourceStruct = Compiler::GetBaseStructFromMetaData(SourceStructProperty, SourceBaseStructName);
				}

				if (SourceStruct != nullptr && TargetBaseStruct != nullptr && SourceStruct->IsChildOf(TargetBaseStruct))
				{
					return FStateTreeBindingCompatibilityResult::MakeCompatible();
				}

				if (!bExplainIncompatibility)
				{
					return {};
				}

				if (TargetBaseStruct == nullptr)
				{
					return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
						LOCTEXT("BindingTargetBaseStructUnavailable", "Cannot resolve the base struct for reference '{0}'."),
						InTargetProperty.GetDisplayNameText()));
				}

				if (SourceStruct == nullptr)
				{
					return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
						LOCTEXT("BindingSourceBaseStructUnavailable", "Cannot resolve the source struct for '{0}'."),
						InSourceProperty.GetDisplayNameText()));
				}

				return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
					LOCTEXT("BindingStructRefMismatch", "Struct '{0}' is not derived from '{1}', required by reference '{2}'."),
					FText::AsCultureInvariant(SourceStruct->GetName()),
					FText::AsCultureInvariant(TargetBaseStruct->GetName()), InTargetProperty.GetDisplayNameText()));
			}
		}
		else if (PropertyRefHelpers::IsPropertyRef(*TargetStructProperty))
		{
			if (InTargetValue == nullptr)
			{
				if (!bExplainIncompatibility)
				{
					return {};
				}

				return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
					LOCTEXT("BindingPropertyRefValueUnavailable", "Cannot check '{0}' because its property-reference value is unavailable."),
					InTargetProperty.GetDisplayNameText()));
			}

			if (PropertyRefHelpers::IsPropertyRefCompatibleWithProperty(*TargetStructProperty, InSourceProperty, InTargetValue, InSourceValue))
			{
				return FStateTreeBindingCompatibilityResult::MakeCompatible();
			}

			if (!bExplainIncompatibility)
			{
				return {};
			}

			return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
				LOCTEXT("BindingPropertyRefMismatch", "'{0}' ({1}) does not match the reference type declared by '{2}'."),
				InSourceProperty.GetDisplayNameText(), FText::AsCultureInvariant(InSourceProperty.GetCPPType()),
				InTargetProperty.GetDisplayNameText()));
		}
		else if (IsDelegateListenerProperty(TargetStructProperty))
		{
			if (IsDelegateDispatcherProperty(&InSourceProperty))
			{
				return FStateTreeBindingCompatibilityResult::MakeCompatible();
			}

			if (!bExplainIncompatibility)
			{
				return {};
			}

			return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
				LOCTEXT("BindingDelegateDispatcherRequired", "Listener '{0}' requires a delegate dispatcher; '{1}' is not a dispatcher."),
				InTargetProperty.GetDisplayNameText(), InSourceProperty.GetDisplayNameText()));
		}
	}

	return Private::MakePropertyCompatibilityResult(
		UE::PropertyBinding::GetPropertyCompatibility(&InSourceProperty, &InTargetProperty), InSourceProperty, InTargetProperty, bExplainIncompatibility);
}

FStateTreeBindingCompatibilityResult EvaluateOutputPropertiesCompatibility(
	const FProperty& InOutputProperty,
	const FProperty& InDestinationProperty,
	const bool bExplainIncompatibility)
{
	auto IsUnsupportedStructType = [](const FProperty& InProperty)
	{
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(&InProperty))
		{
			return StructProperty->Struct->IsChildOf<FStateTreeDelegateDispatcher>()
				|| StructProperty->Struct->IsChildOf<FStateTreeDelegateListener>()
				|| StructProperty->Struct->IsChildOf<FStateTreePropertyRef>();
		}

		return false;
	};

	if (IsUnsupportedStructType(InOutputProperty))
	{
		if (!bExplainIncompatibility)
		{
			return {};
		}

		return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
			LOCTEXT("BindingOutputTypeUnsupported", "'{0}' cannot be an output source: delegate and property-reference structs are unsupported."),
			InOutputProperty.GetDisplayNameText()));
	}

	if (IsUnsupportedStructType(InDestinationProperty))
	{
		if (!bExplainIncompatibility)
		{
			return {};
		}

		return FStateTreeBindingCompatibilityResult::MakeIncompatible(FText::Format(
			LOCTEXT("BindingOutputDestinationUnsupported", "'{0}' cannot be an output destination: delegate and property-reference structs are unsupported."),
			InDestinationProperty.GetDisplayNameText()));
	}

	return Private::MakePropertyCompatibilityResult(
		UE::PropertyBinding::GetPropertyCompatibility(&InOutputProperty, &InDestinationProperty), InOutputProperty, InDestinationProperty, bExplainIncompatibility);
}

} // namespace Private

EPropertyCompatibility GetPropertyCompatibility(
	const FProperty& InSourceProperty,
	const FProperty& InTargetProperty,
	const void* InSourceValue,
	const void* InTargetValue)
{
	if (Private::NeedsSourceValue(InSourceProperty, InTargetProperty, InSourceValue))
	{
		return EPropertyCompatibility::Incompatible;
	}

	return Private::EvaluatePropertiesCompatibility(InSourceProperty, InTargetProperty, InSourceValue, InTargetValue, false).Compatibility;
}

EPropertyCompatibility GetOutputPropertyCompatibility(const FProperty& InOutputProperty, const FProperty& InDestinationProperty)
{
	return Private::EvaluateOutputPropertiesCompatibility(InOutputProperty, InDestinationProperty, false).Compatibility;
}

FStateTreeBindingCompatibilityResult ArePropertiesCompatible(
	const FProperty& InSourceProperty,
	const FProperty& InTargetProperty,
	const void* InSourceValue,
	const void* InTargetValue)
{
	return Private::EvaluatePropertiesCompatibility(InSourceProperty, InTargetProperty, InSourceValue, InTargetValue, true);
}

FStateTreeBindingCompatibilityResult AreOutputPropertiesCompatible(const FProperty& InOutputProperty, const FProperty& InDestinationProperty)
{
	return Private::EvaluateOutputPropertiesCompatibility(InOutputProperty, InDestinationProperty, true);
}

namespace Private
{

const UScriptStruct* FindPropertyFunction(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FGuid InID, FStateTreeBindableStructDesc& OutDesc)
{
	const UScriptStruct* Result = nullptr;
	InEditorData.EnumerateBindablePropertyFunctionNodes(
		[InID, &Result, &OutDesc](const UScriptStruct* Node, const FStateTreeBindableStructDesc& Desc, const FStateTreeDataView)
		{
			if (Desc.ID == InID)
			{
				Result = Node;
				OutDesc = Desc;
				return EStateTreeVisitor::Break;
			}

			return EStateTreeVisitor::Continue;
		});
	return Result;
}

bool FindStructDesc(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FGuid InID, FStateTreeBindableStructDesc& OutDesc)
{
	TInstancedStruct<FPropertyBindingBindableStructDescriptor> Descriptor;
	if (InEditorData.GetBindableStructByID(InID, Descriptor) && Descriptor.IsValid())
	{
		OutDesc = Descriptor.Get<FStateTreeBindableStructDesc>();
		return true;
	}

	return FindPropertyFunction(InEditorData, InID, OutDesc) != nullptr;
}

bool ResolveSourcePath(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InPath,
	FPropertyBindingDataView& OutDataView, TArray<FPropertyBindingPathIndirection>& OutIndirections, const FPropertyBindingDataView* InSourceOverride = nullptr)
{
	if (InSourceOverride != nullptr)
	{
		OutDataView = *InSourceOverride;
		return InPath.ResolveIndirectionsWithValue(OutDataView, OutIndirections);
	}

	FStateTreeBindableStructDesc Desc;
	if (FindPropertyFunction(InEditorData, InPath.GetStructID(), Desc) != nullptr)
	{
		OutDataView = FPropertyBindingDataView(Desc.Struct, nullptr);
		return InPath.ResolveIndirectionsWithValue(OutDataView, OutIndirections);
	}

	return ResolvePath(InEditorData, InPath, OutDataView, OutIndirections, nullptr);
}

FPropertyBindingPath NormalizeSourcePath(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InPath)
{
	FPropertyBindingPath Result = InPath;
	FStateTreeBindableStructDesc Desc;
	if (Result.IsPathEmpty() && FindPropertyFunction(InEditorData, Result.GetStructID(), Desc) != nullptr && Desc.Struct != nullptr)
	{
		if (const FProperty* Output = GetStructSingleOutputProperty(*Desc.Struct))
		{
			Result.AddPathSegment(Output->GetFName());
		}
	}

	return Result;
}

void GatherProperties(const UStruct& InStruct, const void* InValue, const FGuid InID, const TOptional<int32> InMaxDepth,
	TArray<FPropertyBindingPathSegment>& InOutSegments, TArray<FPropertyBindingPath>& OutPaths)
{
	if (InMaxDepth.IsSet() && InOutSegments.Num() >= InMaxDepth.GetValue())
	{
		return;
	}

	for (TFieldIterator<FProperty> PropertyIt(&InStruct); PropertyIt; ++PropertyIt)
	{
		const FProperty* Property = *PropertyIt;
		if (!UE::PropertyBinding::IsPropertyBindable(*Property))
		{
			continue;
		}

		FPropertyBindingPathSegment& Segment = InOutSegments.Emplace_GetRef(Property->GetFName());
		Segment.SetDisplayName(FName(*Property->GetDisplayNameText().ToString()));
		OutPaths.Emplace(InID, InOutSegments);
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			const void* Value = InValue != nullptr ? Property->ContainerPtrToValuePtr<void>(InValue) : nullptr;
			if (StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get())
			{
				// Like the bind menu, descend into an instanced struct (e.g. an event payload) only when its value type is known.
				const FInstancedStruct* InstancedValue = static_cast<const FInstancedStruct*>(Value);
				const UScriptStruct* InstancedStruct = InstancedValue != nullptr ? InstancedValue->GetScriptStruct() : nullptr;
				if (InstancedStruct != nullptr && !IsNodeStructProperty(Property, Value))
				{
					InOutSegments.Last().SetInstanceStruct(InstancedStruct, EPropertyBindingPropertyAccessType::StructInstance);
					GatherProperties(*InstancedStruct, InstancedValue->GetMemory(), InID, InMaxDepth, InOutSegments, OutPaths);
				}
			}
			else if (StructProperty->Struct != nullptr && !IsNodeStructProperty(Property, Value)
				&& StructProperty->Struct != TBaseStructure<FSharedStruct>::Get())
			{
				GatherProperties(*StructProperty->Struct, Value, InID, InMaxDepth, InOutSegments, OutPaths);
			}
		}

		InOutSegments.Pop();
	}
}

bool NeedsSourceValue(const FProperty& InSourceProperty, const FProperty& InTargetProperty, const void* InSourceValue)
{
	const FStructProperty* SourceStruct = CastField<FStructProperty>(&InSourceProperty);
	return InSourceValue == nullptr && PropertyRefHelpers::IsPropertyRef(InTargetProperty)
		&& SourceStruct != nullptr && SourceStruct->Struct == FStateTreeBlueprintPropertyRef::StaticStruct();
}

FStateTreeEditorResult ToEditorResult(FStateTreeBindingCompatibilityResult InCompatibility)
{
	FStateTreeEditorResult Result;
	Result.bSuccess = InCompatibility.IsCompatible();
	Result.Messages = MoveTemp(InCompatibility.Messages);
	return Result;
}

} // namespace Private

bool AreStructAndPropertyCompatible(const UStruct* InSourceStruct, const FProperty& InTargetProperty)
{
	if (IsDelegateListenerProperty(&InTargetProperty) && InSourceStruct != nullptr
		&& InSourceStruct->IsChildOf(FStateTreeTaskBase::StaticStruct()))
	{
		return true;
	}

	return UE::PropertyBinding::IsStructCompatibleWithProperty(InSourceStruct, &InTargetProperty);
}

static const FProperty* ResolveLeafPropertyWithData(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InPath, const void** OutValue, const FPropertyBindingDataView* InSourceOverride)
{
	if (OutValue != nullptr)
	{
		*OutValue = nullptr;
	}

	FPropertyBindingDataView DataView;
	TArray<FPropertyBindingPathIndirection> Indirections;
	if (!Private::ResolveSourcePath(InEditorData, InPath, DataView, Indirections, InSourceOverride) || Indirections.IsEmpty())
	{
		return nullptr;
	}

	const FPropertyBindingPathIndirection& Leaf = Indirections.Last();
	if (OutValue != nullptr && Leaf.GetContainerAddress() != nullptr)
	{
		*OutValue = Leaf.GetPropertyAddress();
	}

	return Leaf.GetProperty();
}

const FProperty* ResolveLeafProperty(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InPath, const void** OutValue)
{
	return ResolveLeafPropertyWithData(InEditorData, InPath, OutValue, nullptr);
}

bool IsOutputBindingTarget(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InTargetPath)
{
	FPropertyBindingDataView DataView;
	TArray<FPropertyBindingPathIndirection> Indirections;
	return Private::ResolvePath(InEditorData, InTargetPath, DataView, Indirections, nullptr) && !Indirections.IsEmpty()
		&& GetUsageFromMetaData(Indirections[0].GetProperty()) == EStateTreePropertyUsage::Output;
}

FString PathToScriptString(const FPropertyBindingPath& InPath)
{
	TStringBuilder<256> Builder;
	for (const FPropertyBindingPathSegment& Segment : InPath.GetSegments())
	{
		if (Builder.Len() > 0)
		{
			Builder << TEXT('.');
		}

		Builder << Segment.GetName();
		if (Segment.GetArrayIndex() != INDEX_NONE)
		{
			Builder << TEXT('[') << Segment.GetArrayIndex() << TEXT(']');
		}
	}

	return FString(Builder);
}

FStateTreeBindingEndpoint MakeEndpoint(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InPath)
{
	FStateTreeBindableStructDesc Desc;
	Private::FindStructDesc(InEditorData, InPath.GetStructID(), Desc);
	FStateTreeBindingEndpoint Result(InPath.GetStructID(), PathToScriptString(InPath), Desc);
	Result.BindingPath = InPath;
	FPropertyBindingDataView DataView;
	TArray<FPropertyBindingPathIndirection> Indirections;
	if (Private::ResolveSourcePath(InEditorData, InPath, DataView, Indirections) && !Indirections.IsEmpty())
	{
		Result.Usage = GetUsageFromMetaData(Indirections[0].GetProperty());
	}

	return Result;
}

FStateTreeBindingInfo MakeBindingInfo(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FStateTreePropertyPathBinding& InBinding)
{
	FStateTreeBindingInfo Result;
	Result.Binding = InBinding;
	Result.CompletionCondition = InBinding.GetCompletionBinding();
	Result.Source = MakeEndpoint(InEditorData, InBinding.GetSourcePath());
	Result.Target = MakeEndpoint(InEditorData, InBinding.GetTargetPath());
	const void* SourceValue = nullptr;
	const void* TargetValue = nullptr;
	const FProperty* Source = ResolveLeafProperty(InEditorData, InBinding.GetSourcePath(), &SourceValue);
	const FProperty* Target = ResolveLeafProperty(InEditorData, InBinding.GetTargetPath(), &TargetValue);
	EPropertyCompatibility Compatibility = EPropertyCompatibility::Incompatible;
	if (Source != nullptr && Target != nullptr)
	{
		if (InBinding.IsOutputBinding())
		{
			Compatibility = GetOutputPropertyCompatibility(*Target, *Source);
		}
		else if (!Private::NeedsSourceValue(*Source, *Target, SourceValue))
		{
			Compatibility = GetPropertyCompatibility(*Source, *Target, SourceValue, TargetValue);
		}
	}
	else if (Target != nullptr && InBinding.GetSourcePath().IsPathEmpty() && !InBinding.IsOutputBinding()
		&& AreStructAndPropertyCompatible(Result.Source.Owner.Struct, *Target))
	{
		Compatibility = EPropertyCompatibility::Compatible;
	}

	Result.Source.Compatibility = Compatibility;
	Result.Target.Compatibility = Compatibility;
	Result.Description = FStateTreeBindingLookup(&InEditorData).GetBindingSourceDisplayName(InBinding.GetTargetPath(), EStateTreeNodeFormatting::Text).ToString();
	return Result;
}

TArray<FPropertyBindingPath> GetBindableProperties(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FGuid InStructID, const TOptional<int32> InMaxDepth)
{
	TArray<FPropertyBindingPath> Result;
	FPropertyBindingDataView DataView;
	FStateTreeBindableStructDesc Desc;
	if (!InEditorData.GetBindingDataViewByID(InStructID, DataView) && Private::FindPropertyFunction(InEditorData, InStructID, Desc) != nullptr)
	{
		DataView = FPropertyBindingDataView(Desc.Struct, nullptr);
	}

	if (DataView.GetStruct() != nullptr)
	{
		TArray<FPropertyBindingPathSegment> Segments;
		const TOptional<int32> Depth = InMaxDepth.IsSet() ? TOptional<int32>(FMath::Max(1, InMaxDepth.GetValue())) : InMaxDepth;
		Private::GatherProperties(*DataView.GetStruct(), DataView.GetMemory(), InStructID, Depth, Segments, Result);
	}

	return Result;
}

static bool CanUseSourceIndirections(const FStateTreeBindableStructDesc& Desc, TConstArrayView<FPropertyBindingPathIndirection> Indirections,
	const bool bIsFunctionTemplate, const FProperty& Target, const bool bIsOutput)
{
	TArray<const FProperty*, TInlineAllocator<8>> Properties;
	for (const FPropertyBindingPathIndirection& Indirection : Indirections)
	{
		Properties.Add(Indirection.GetProperty());
	}

	const bool bIsAccessibleForPropertyRef = PropertyRefHelpers::IsPropertyRef(Target) && !Indirections.IsEmpty()
		&& PropertyRefHelpers::IsPropertyAccessibleForPropertyRef(Indirections, Desc);
	return Private::CanUseSource({Desc, Properties, bIsFunctionTemplate, bIsAccessibleForPropertyRef}, Target, bIsOutput);
}

TArray<FStateTreeBindingEndpoint> GetBindingOptions(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InTargetPath,
	const bool bInExactOnly, const TOptional<int32> InMaxDepth)
{
	TArray<FStateTreeBindingEndpoint> Result;
	FPropertyBindingDataView TargetDataView;
	TArray<FPropertyBindingPathIndirection> TargetIndirections;
	if (!Private::ResolvePath(InEditorData, InTargetPath, TargetDataView, TargetIndirections, nullptr)
		|| !CanBeResolvedBindingTarget(InTargetPath, TargetDataView, TargetIndirections, false).bSuccess)
	{
		return Result;
	}

	const FPropertyBindingPathIndirection& TargetLeaf = TargetIndirections.Last();
	const FProperty& Target = *TargetLeaf.GetProperty();
	const void* TargetValue = TargetLeaf.GetContainerAddress() != nullptr ? TargetLeaf.GetPropertyAddress() : nullptr;
	const bool bIsOutput = GetUsageFromMetaData(TargetIndirections[0].GetProperty()) == EStateTreePropertyUsage::Output;
	TArray<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> Descriptors;
	InEditorData.GetBindableStructs(InTargetPath.GetStructID(), Descriptors);
	InEditorData.AppendBindablePropertyFunctionStructs(Descriptors);
	for (const TInstancedStruct<FPropertyBindingBindableStructDescriptor>& Descriptor : Descriptors)
	{
		const FStateTreeBindableStructDesc& Desc = Descriptor.Get<FStateTreeBindableStructDesc>();
		FPropertyBindingDataView SourceDataView;
		const bool bHasInstance = InEditorData.GetBindingDataViewByID(Desc.ID, SourceDataView);
		const bool bIsFunctionTemplate = Desc.DataSource == EStateTreeBindableStructSource::PropertyFunction;
		if (bIsFunctionTemplate)
		{
			if (bHasInstance)
			{
				continue;
			}

			SourceDataView = FPropertyBindingDataView(Desc.Struct, nullptr);
		}

		if (SourceDataView.GetStruct() == nullptr)
		{
			continue;
		}

		TArray<FPropertyBindingPath> Paths;
		TArray<FPropertyBindingPathSegment> Segments;
		const TOptional<int32> Depth = InMaxDepth.IsSet() ? TOptional<int32>(FMath::Max(1, InMaxDepth.GetValue())) : InMaxDepth;
		Private::GatherProperties(*SourceDataView.GetStruct(), SourceDataView.GetMemory(), Desc.ID, Depth, Segments, Paths);
		if (!bIsFunctionTemplate)
		{
			Paths.Insert(FPropertyBindingPath(Desc.ID), 0);
		}

		for (const FPropertyBindingPath& SourcePath : Paths)
		{
			TArray<FPropertyBindingPathIndirection> SourceIndirections;
			if (!SourcePath.ResolveIndirectionsWithValue(SourceDataView, SourceIndirections)
				|| !CanUseSourceIndirections(Desc, SourceIndirections, bIsFunctionTemplate, Target, bIsOutput))
			{
				continue;
			}

			EPropertyCompatibility Compatibility = EPropertyCompatibility::Compatible;
			if (SourcePath.IsPathEmpty())
			{
				const bool bTaskCompletion = IsDelegateListenerProperty(&Target) && Desc.Struct != nullptr && Desc.Struct->IsChildOf(FStateTreeTaskBase::StaticStruct());
				if (!Private::CanBindToWholeSource(Desc, Target, bIsOutput, bTaskCompletion))
				{
					continue;
				}
			}
			else
			{
				const FPropertyBindingPathIndirection& SourceLeaf = SourceIndirections.Last();
				const FProperty& Source = *SourceLeaf.GetProperty();
				const void* SourceValue = SourceLeaf.GetContainerAddress() != nullptr ? SourceLeaf.GetPropertyAddress() : nullptr;
				Compatibility = bIsOutput
					? GetOutputPropertyCompatibility(Target, Source)
					: GetPropertyCompatibility(Source, Target, SourceValue, TargetValue);
			}

			if (Compatibility != EPropertyCompatibility::Incompatible && (!bInExactOnly || Compatibility == EPropertyCompatibility::Compatible))
			{
				FStateTreeBindingEndpoint& Option = Result.Emplace_GetRef(Desc.ID, PathToScriptString(SourcePath), Desc);
				Option.BindingPath = SourcePath;
				if (!SourceIndirections.IsEmpty())
				{
					Option.Usage = GetUsageFromMetaData(SourceIndirections[0].GetProperty());
				}

				Option.Compatibility = Compatibility;
			}
		}
	}

	Algo::StableSortBy(Result, [](const FStateTreeBindingEndpoint& Endpoint)
		{
			return Endpoint.Compatibility == EPropertyCompatibility::Compatible ? 0 : 1;
		});
	return Result;
}

struct FResolvedBindingSource
{
	FStateTreeBindableStructDesc Desc;
	FPropertyBindingDataView DataView;
	TArray<FPropertyBindingPathIndirection> Indirections;
	bool bIsFunctionTemplate = false;
	bool bResolved = false;
};

static bool ResolveBindingSource(const IStateTreeEditorPropertyBindingsOwner& InEditorData, FPropertyBindingPath& InOutSourcePath,
	const FPropertyBindingDataView* InSourceOverride, const bool bNormalize, FResolvedBindingSource& OutSource)
{
	OutSource.bIsFunctionTemplate = Private::FindPropertyFunction(InEditorData, InOutSourcePath.GetStructID(), OutSource.Desc) != nullptr;
	if (!OutSource.bIsFunctionTemplate)
	{
		TInstancedStruct<FPropertyBindingBindableStructDescriptor> Descriptor;
		if (!InEditorData.GetBindableStructByID(InOutSourcePath.GetStructID(), Descriptor) || !Descriptor.IsValid())
		{
			return false;
		}

		OutSource.Desc = Descriptor.Get<FStateTreeBindableStructDesc>();
	}

	if (bNormalize && InOutSourcePath.IsPathEmpty() && OutSource.bIsFunctionTemplate && OutSource.Desc.Struct != nullptr)
	{
		if (const FProperty* Output = GetStructSingleOutputProperty(*OutSource.Desc.Struct))
		{
			InOutSourcePath.AddPathSegment(Output->GetFName());
		}
	}

	if (InSourceOverride != nullptr || OutSource.bIsFunctionTemplate)
	{
		OutSource.DataView = InSourceOverride != nullptr ? *InSourceOverride : FPropertyBindingDataView(OutSource.Desc.Struct, nullptr);
		OutSource.bResolved = InOutSourcePath.ResolveIndirectionsWithValue(OutSource.DataView, OutSource.Indirections);
	}
	else
	{
		OutSource.bResolved = Private::ResolvePath(InEditorData, InOutSourcePath, OutSource.DataView, OutSource.Indirections, nullptr);
	}

	return true;
}

bool Private::CanUseSource(const FBindingSourceData& InSource, const FProperty& InTarget, const bool bIsOutput)
{
	const FStateTreeBindableStructDesc& Desc = InSource.Descriptor;
	if (Desc.DataSource == EStateTreeBindableStructSource::PropertyFunction && !InSource.bIsFunctionTemplate)
	{
		return false;
	}

	if (bIsOutput && Desc.DataSource != EStateTreeBindableStructSource::Parameter && Desc.DataSource != EStateTreeBindableStructSource::StateParameter)
	{
		return false;
	}

	if (InSource.bIsFunctionTemplate && (PropertyRefHelpers::IsPropertyRef(InTarget) || InSource.Properties.IsEmpty()
		|| GetUsageFromMetaData(InSource.Properties[0]) != EStateTreePropertyUsage::Output))
	{
		return false;
	}

	const FProperty* PreviousProperty = nullptr;
	for (const FProperty* Property : InSource.Properties)
	{
		const FArrayProperty* PreviousArray = CastField<FArrayProperty>(PreviousProperty);
		if (!(PreviousArray != nullptr && PreviousArray->Inner == Property) && !UE::PropertyBinding::IsPropertyBindable(*Property))
		{
			return false;
		}

		PreviousProperty = Property;
	}

	return !PropertyRefHelpers::IsPropertyRef(InTarget) || InSource.bIsAccessibleForPropertyRef;
}

bool Private::CanBindToWholeSource(const FStateTreeBindableStructDesc& InSource, const FProperty& InTarget, const bool bIsOutput, const bool bTaskCompletion)
{
	const bool bRequiresCompletion = IsDelegateListenerProperty(&InTarget) && InSource.Struct != nullptr && InSource.Struct->IsChildOf(FStateTreeTaskBase::StaticStruct());
	const bool bWholeSourceAllowed = InSource.DataSource == EStateTreeBindableStructSource::Context
		|| InSource.DataSource == EStateTreeBindableStructSource::Parameter
		|| InSource.DataSource == EStateTreeBindableStructSource::TransitionEvent
		|| InSource.DataSource == EStateTreeBindableStructSource::StateEvent
		|| bRequiresCompletion;
	return !bIsOutput && bWholeSourceAllowed && AreStructAndPropertyCompatible(InSource.Struct, InTarget) && bRequiresCompletion == bTaskCompletion;
}

static bool CanUseResolvedBindingSource(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InSourcePath,
	const FPropertyBindingPath& InTargetPath, const FProperty& Target, const bool bIsOutput, const FResolvedBindingSource& Source)
{
	const FStateTreeBindableStructDesc& Desc = Source.Desc;
	if (!Source.bIsFunctionTemplate)
	{
		TArray<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> Descriptors;
		InEditorData.GetBindableStructs(InTargetPath.GetStructID(), Descriptors);
		if (!Descriptors.ContainsByPredicate([&InSourcePath](const TInstancedStruct<FPropertyBindingBindableStructDescriptor>& Descriptor)
			{
				return Descriptor.Get<FStateTreeBindableStructDesc>().ID == InSourcePath.GetStructID();
			}))
		{
			return false;
		}
	}

	if (!Source.bResolved)
	{
		return false;
	}

	return CanUseSourceIndirections(Desc, Source.Indirections, Source.bIsFunctionTemplate, Target, bIsOutput);
}

bool CanUseBindingSource(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InSourcePath, const FPropertyBindingPath& InTargetPath)
{
	FPropertyBindingDataView TargetDataView;
	TArray<FPropertyBindingPathIndirection> TargetIndirections;
	if (!Private::ResolvePath(InEditorData, InTargetPath, TargetDataView, TargetIndirections, nullptr) || TargetIndirections.IsEmpty())
	{
		return false;
	}

	const FProperty* Target = TargetIndirections.Last().GetProperty();
	const bool bIsOutput = GetUsageFromMetaData(TargetIndirections[0].GetProperty()) == EStateTreePropertyUsage::Output;
	FPropertyBindingPath SourcePath = InSourcePath;
	FResolvedBindingSource Source;
	if (!ResolveBindingSource(InEditorData, SourcePath, nullptr, false, Source))
	{
		return false;
	}

	return CanUseResolvedBindingSource(InEditorData, SourcePath, InTargetPath, *Target, bIsOutput, Source);
}

static FStateTreeEditorResult CanBindWithSourceData(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FStateTreePropertyPathBinding& InBinding,
	const FPropertyBindingDataView* InSourceOverride)
{
	const FPropertyBindingPath& TargetPath = InBinding.GetTargetPath();
	FPropertyBindingDataView TargetDataView;
	TArray<FPropertyBindingPathIndirection> TargetIndirections;
	FString ResolveError;
	if (!Private::ResolvePath(InEditorData, TargetPath, TargetDataView, TargetIndirections, &ResolveError))
	{
		return FStateTreeEditorResult::MakeFailure(FText::AsCultureInvariant(ResolveError));
	}

	FStateTreeEditorResult Eligibility = CanBeResolvedBindingTarget(TargetPath, TargetDataView, TargetIndirections);
	if (!Eligibility.bSuccess)
	{
		return Eligibility;
	}

	const FPropertyBindingPathIndirection& TargetLeaf = TargetIndirections.Last();
	const FProperty* Target = TargetLeaf.GetProperty();
	const void* TargetValue = TargetLeaf.GetContainerAddress() != nullptr ? TargetLeaf.GetPropertyAddress() : nullptr;
	const bool bIsOutput = GetUsageFromMetaData(TargetIndirections[0].GetProperty()) == EStateTreePropertyUsage::Output;
	FPropertyBindingPath SourcePath = InBinding.GetSourcePath();
	FResolvedBindingSource ResolvedSource;
	if (!ResolveBindingSource(InEditorData, SourcePath, InSourceOverride, true, ResolvedSource))
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("BindingSourceMissing", "The source does not exist in this asset. Cleared property-function instances must be replaced using a function template."));
	}

	const FStateTreeBindableStructDesc& Desc = ResolvedSource.Desc;
	if (!CanUseResolvedBindingSource(InEditorData, SourcePath, TargetPath, *Target, bIsOutput, ResolvedSource))
	{
		bool bReapplyingExistingFunction = false;
		if (Desc.DataSource == EStateTreeBindableStructSource::PropertyFunction && !bIsOutput && !InBinding.IsTaskCompletionBinding())
		{
			const FStateTreePropertyPathBinding* Existing = FindBinding(InEditorData, TargetPath);
			bReapplyingExistingFunction = ResolvedSource.bResolved && Existing != nullptr
				&& Existing->GetPropertyFunctionNode().IsValid() && Existing->GetSourcePath() == SourcePath;
		}

		if (!bReapplyingExistingFunction)
		{
			return FStateTreeEditorResult::MakeFailure(Desc, LOCTEXT("BindingSourceInaccessible", "The source is not accessible for this binding target."));
		}
	}

	if (SourcePath.IsPathEmpty())
	{
		if (!Private::CanBindToWholeSource(Desc, *Target, bIsOutput, InBinding.IsTaskCompletionBinding()))
		{
			return FStateTreeEditorResult::MakeFailure(Desc, LOCTEXT("BindingWholeSourceInvalid", "The whole source is incompatible, or its task-completion condition is missing."));
		}

		return FStateTreeEditorResult::MakeSuccess();
	}

	if (InBinding.IsTaskCompletionBinding())
	{
		return FStateTreeEditorResult::MakeFailure(Desc, LOCTEXT("BindingCompletionRequiresTask", "Task completion requires a whole task-node source."));
	}

	const FProperty* Source = !ResolvedSource.Indirections.IsEmpty() ? ResolvedSource.Indirections.Last().GetProperty() : nullptr;
	if (Source == nullptr)
	{
		return FStateTreeEditorResult::MakeFailure(Desc, LOCTEXT("BindingSourcePathInvalid", "The source path does not resolve to a property."));
	}

	const FPropertyBindingPathIndirection& SourceLeaf = ResolvedSource.Indirections.Last();
	const void* SourceValue = SourceLeaf.GetContainerAddress() != nullptr ? SourceLeaf.GetPropertyAddress() : nullptr;
	if (!bIsOutput && Private::NeedsSourceValue(*Source, *Target, SourceValue))
	{
		return FStateTreeEditorResult::MakeFailure(Desc, LOCTEXT("BindingSourceRefUnavailable", "The source Blueprint property-reference value is unavailable."));
	}

	return Private::ToEditorResult(bIsOutput
		? Private::EvaluateOutputPropertiesCompatibility(*Target, *Source, true)
		: Private::EvaluatePropertiesCompatibility(*Source, *Target, SourceValue, TargetValue, true));
}

FStateTreeEditorResult CanBind(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FStateTreePropertyPathBinding& InBinding)
{
	return CanBindWithSourceData(InEditorData, InBinding, nullptr);
}

FStateTreeEditorResult CanBindToNewParameter(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FGuid InParameterID,
	const UE::PropertyBinding::FPropertyCreationDescriptor& InProperty, const FPropertyBindingPath& InTargetPath)
{
	if (!InEditorData.CanCreateParameter(InParameterID))
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("BindingParameterCreationUnavailable", "This source cannot create a parameter."));
	}

	FInstancedPropertyBag ProposedParameters;
	UE::PropertyBinding::FPropertyCreationDescriptor ProposedProperty = InProperty;
	UE::PropertyBinding::CreateUniquelyNamedPropertiesInPropertyBag(MakeArrayView(&ProposedProperty, 1), ProposedParameters);
	const FPropertyBindingDataView ProposedValue(ProposedParameters.GetMutableValue());
	const FStateTreePropertyPathBinding ProposedBinding(FPropertyBindingPath(InParameterID, ProposedProperty.PropertyDesc.Name), InTargetPath, false);
	return CanBindWithSourceData(InEditorData, ProposedBinding, &ProposedValue);
}

FStateTreeEditorResult PromoteToParameter(IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InTargetPath,
	const FGuid InParameterID, const FName InParameterName, FPropertyBindingPath& OutParameterPath)
{
	OutParameterPath = FPropertyBindingPath();

	FPropertyBindingDataView TargetDataView;
	TArray<FPropertyBindingPathIndirection> TargetIndirections;
	if (!Private::ResolvePath(InEditorData, InTargetPath, TargetDataView, TargetIndirections, nullptr) || TargetIndirections.IsEmpty())
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("PromoteTargetUnresolved", "The target address does not resolve."));
	}

	if (!InParameterName.IsNone() && !FInstancedPropertyBag::IsPropertyNameValid(InParameterName))
	{
		return FStateTreeEditorResult::MakeFailure(FText::Format(LOCTEXT("PromoteNameInvalid", "'{0}' is not a valid parameter name."), FText::FromName(InParameterName)));
	}

	if (!InEditorData.CanCreateParameter(InParameterID))
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("PromoteParametersFixed",
			"These parameters cannot receive new properties. Use the tree's global parameters or the parameters of a state that is not linked."));
	}

	const FPropertyBindingPathIndirection& TargetLeaf = TargetIndirections.Last();
	const FProperty& TargetProperty = *TargetLeaf.GetProperty();
	const FName ParameterName = InParameterName.IsNone() ? TargetProperty.GetFName() : InParameterName;

	// Checked before the property-reference case too: the details panel lets any reference through, but the metadata is an explicit opt-out.
	for (const FPropertyBindingPathIndirection& Indirection : TargetIndirections)
	{
		if (Private::HasNoPromoteToParameterMetaData(*Indirection.GetProperty()))
		{
			return FStateTreeEditorResult::MakeFailure(LOCTEXT("PromoteDisallowed", "The target is marked as not promotable to a parameter."));
		}
	}

	TArray<FEdGraphPinType, TInlineAllocator<1>> RefParameterTypes;
	if (PropertyRefHelpers::IsPropertyRef(TargetProperty))
	{
		// As in the details panel, a reference is promoted to a parameter of the referenced type, which the reference can then point at.
		RefParameterTypes = Private::GetPropertyRefParameterTypes(TargetProperty, TargetLeaf.GetContainerAddress() != nullptr ? TargetLeaf.GetPropertyAddress() : nullptr,
			TargetProperty.HasMetaData(PropertyRefHelpers::CanRefToArrayName));
		if (RefParameterTypes.Num() != 1)
		{
			return FStateTreeEditorResult::MakeFailure(LOCTEXT("PromoteRefTypeAmbiguous",
				"The property reference does not name exactly one type, so the parameter type is ambiguous. Promote it from the details panel, which offers each type."));
		}
	}
	else if (!UE::PropertyBinding::IsPropertyTypePromotableToParameter(TargetProperty))
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("PromoteTypeUnsupported", "The target's type cannot be a parameter."));
	}

	UE::PropertyBinding::FPropertyCreationDescriptor Parameter;
	if (!UE::PropertyBinding::MakePromotedParameter(InEditorData, InTargetPath, TargetProperty, ParameterName,
		RefParameterTypes.IsEmpty() ? nullptr : &RefParameterTypes[0], Parameter))
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("PromoteNoBindings", "The editor data has no bindings to record the promotion in."));
	}

	FStateTreeEditorResult Result = CanBindToNewParameter(InEditorData, InParameterID, Parameter, InTargetPath);
	if (!Result.bSuccess)
	{
		return Result;
	}

	const FPropertyBindingPath ParameterPath = UE::PropertyBinding::AddPromotedParameter(InEditorData, InParameterID, Parameter);
	Result = SetBinding(InEditorData, FStateTreePropertyPathBinding(ParameterPath, InTargetPath, false));
	ensureMsgf(Result.bSuccess, TEXT("Promotion passed CanBindToNewParameter but binding to the created parameter '%s' failed: %s"),
		*ParameterPath.ToString(), *Result.ToString());
	if (Result.bSuccess)
	{
		OutParameterPath = ParameterPath;
	}

	return Result;
}

const FStateTreePropertyPathBinding* FindBinding(const IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InTargetPath)
{
	const FStateTreeEditorPropertyBindings* Bindings = InEditorData.GetPropertyEditorBindings();
	return Bindings != nullptr ? static_cast<const FStateTreePropertyPathBinding*>(Bindings->FindBinding(InTargetPath, FPropertyBindingBindingCollection::ESearchMode::Exact)) : nullptr;
}

TArray<FStateTreePropertyPathBinding> GetBindings(const UStateTreeEditorData& InEditorData, const UStateTreeState* InState)
{
	TArray<FStateTreePropertyPathBinding> Result;
	if (InState != nullptr)
	{
		InEditorData.VisitStateBindings(InState, [&Result](TNotNull<const UStateTreeState*>, const FStateTreePropertyPathBinding& Binding, const FStateTreeBindableStructDesc&, const FStateTreeDataView)
			{
				Result.Add(Binding);
				return EStateTreeVisitor::Continue;
			});
	}
	else if (const FStateTreeEditorPropertyBindings* Bindings = InEditorData.GetPropertyEditorBindings())
	{
		Result.Append(Bindings->GetBindings());
	}

	return Result;
}

FStateTreeEditorResult SetBinding(IStateTreeEditorPropertyBindingsOwner& InEditorData, const FStateTreePropertyPathBinding& InBinding)
{
	FStateTreeEditorResult Result = CanBind(InEditorData, InBinding);
	if (!Result.bSuccess)
	{
		return Result;
	}

	FStateTreeEditorPropertyBindings* Bindings = InEditorData.GetPropertyEditorBindings();
	if (Bindings == nullptr)
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("BindingCollectionMissing", "The asset has no editor binding collection."));
	}

	Private::ApplyValidatedBinding(InEditorData, InBinding);
	return FStateTreeEditorResult::MakeSuccess();
}

void Private::ApplyValidatedBinding(IStateTreeEditorPropertyBindingsOwner& InEditorData, const FStateTreePropertyPathBinding& InBinding)
{
	FStateTreeEditorPropertyBindings* Bindings = InEditorData.GetPropertyEditorBindings();
	check(Bindings);

	// The caller may have passed a reference into the collection being changed.
	const FStateTreePropertyPathBinding DesiredBinding = InBinding;
	const FPropertyBindingPath TargetPath = DesiredBinding.GetTargetPath();
	FPropertyBindingPath SourcePath = Private::NormalizeSourcePath(InEditorData, DesiredBinding.GetSourcePath());
	const bool bIsOutput = IsOutputBindingTarget(InEditorData, TargetPath);
	if (FStateTreePropertyPathBinding* Existing = Bindings->GetMutableBindings().FindByPredicate([&TargetPath](const FStateTreePropertyPathBinding& Binding)
		{
			return Binding.GetTargetPath() == TargetPath;
		}))
	{
		if (Existing->GetSourcePath() == SourcePath && Existing->IsOutputBinding() == bIsOutput
			&& Existing->GetCompletionBinding() == DesiredBinding.GetCompletionBinding())
		{
			return;
		}

		if (Existing->GetSourcePath() == SourcePath && Existing->GetPropertyFunctionNode().IsValid())
		{
			// Correct stale metadata without removing the function that owns this source identity.
			CastChecked<UObject>(&InEditorData)->Modify();
			*Existing = FStateTreePropertyPathBinding(Existing->GetPropertyFunctionNode(), SourcePath, TargetPath);
			InEditorData.OnPropertyBindingChanged(SourcePath, TargetPath);
			return;
		}
	}

	CastChecked<UObject>(&InEditorData)->Modify();
	// The collection's address-only no-op check does not account for a changed completion condition.
	Bindings->RemoveBindings(TargetPath, FPropertyBindingBindingCollection::ESearchMode::Exact);
	FStateTreeBindableStructDesc Desc;
	if (const UScriptStruct* Function = Private::FindPropertyFunction(InEditorData, SourcePath.GetStructID(), Desc))
	{
		SourcePath = Bindings->AddFunctionBinding(Function, SourcePath.GetSegments(), TargetPath);
	}
	else if (bIsOutput)
	{
		Bindings->AddOutputBinding(SourcePath, TargetPath);
	}
	else if (DesiredBinding.IsTaskCompletionBinding())
	{
		Bindings->AddTaskCompletionBinding(SourcePath.GetStructID(), TargetPath, DesiredBinding.GetCompletionBinding().GetValue());
	}
	else
	{
		Bindings->AddBinding(SourcePath, TargetPath);
	}

	InEditorData.OnPropertyBindingChanged(SourcePath, TargetPath);
}

FStateTreeEditorResult ImportBindings(UStateTreeEditorData& InEditorData, TConstArrayView<FStateTreePropertyPathBinding> InBindings, const FPropertyBindingPath& InTargetPath)
{
	if (InBindings.IsEmpty())
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("BindingImportEmpty", "There is no binding to import."));
	}

	// Own the records before replacing a collection the caller may have passed by reference.
	const FPropertyBindingPath TargetPath = InTargetPath;
	TArray<FStateTreePropertyPathBinding> ImportedBindings(InBindings);
	FStateTreePropertyPathBinding ProposedBinding = ImportedBindings[0];
	ProposedBinding.GetMutableTargetPath() = TargetPath;
	if (const FStateTreeEditorNode* Function = ProposedBinding.GetPropertyFunctionNode().GetPtr<const FStateTreeEditorNode>())
	{
		InEditorData.EnumerateBindablePropertyFunctionNodes(
			[Function, &ProposedBinding](const UScriptStruct* Node, const FStateTreeBindableStructDesc& Desc, const FStateTreeDataView)
			{
				if (Node == Function->GetNode().GetScriptStruct())
				{
					ProposedBinding.GetMutableSourcePath().SetStructID(Desc.ID);
					return EStateTreeVisitor::Break;
				}

				return EStateTreeVisitor::Continue;
			});
	}

	FStateTreeEditorResult Validation = CanBind(InEditorData, ProposedBinding);
	if (!Validation.bSuccess)
	{
		return Validation;
	}

	FStateTreeEditorPropertyBindings* Bindings = InEditorData.GetPropertyEditorBindings();
	if (Bindings == nullptr)
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("BindingCollectionMissing", "The asset has no editor binding collection."));
	}

	ImportedBindings[0].GetMutableTargetPath() = TargetPath;
	ImportedBindings[0].SetIsOutputBinding(IsOutputBindingTarget(InEditorData, TargetPath));
	for (const FStateTreePropertyPathBinding& Imported : ImportedBindings)
	{
		const FStateTreeEditorNode* ImportedFunction = Imported.GetPropertyFunctionNode().GetPtr<FStateTreeEditorNode>();
		if (ImportedFunction == nullptr)
		{
			continue;
		}

		for (const FStateTreePropertyPathBinding& Existing : Bindings->GetBindings())
		{
			const FStateTreeEditorNode* ExistingFunction = Existing.GetPropertyFunctionNode().GetPtr<FStateTreeEditorNode>();
			if (ExistingFunction != nullptr && ExistingFunction->GetInstanceDataID() == ImportedFunction->GetInstanceDataID()
				&& Existing.GetTargetPath() != Imported.GetTargetPath())
			{
				return FStateTreeEditorResult::MakeFailure(LOCTEXT("BindingImportFunctionInUse", "A function in this clipboard graph is already bound to another target. Process the clipboard again before importing it."));
			}
		}
	}

	InEditorData.Modify();
	Bindings->RemoveBindings(TargetPath, FPropertyBindingBindingCollection::ESearchMode::Exact);
	for (const FStateTreePropertyPathBinding& Binding : ImportedBindings)
	{
		FStateTreePropertyPathBinding StoredBinding = Binding;
		Bindings->AddStateTreeBinding(MoveTemp(StoredBinding));
	}

	// Publish only after all function inputs are present.
	for (const FStateTreePropertyPathBinding& Binding : ImportedBindings)
	{
		InEditorData.OnPropertyBindingChanged(Binding.GetSourcePath(), Binding.GetTargetPath());
	}

	return FStateTreeEditorResult::MakeSuccess();
}

FStateTreeEditorResult ClearBinding(IStateTreeEditorPropertyBindingsOwner& InEditorData, const FPropertyBindingPath& InTargetPath, const FPropertyBindingBindingCollection::ESearchMode InSearchMode)
{
	FStateTreeEditorPropertyBindings* Bindings = InEditorData.GetPropertyEditorBindings();
	if (Bindings == nullptr || !Bindings->HasBinding(InTargetPath, InSearchMode))
	{
		return FStateTreeEditorResult::MakeFailure(LOCTEXT("BindingTargetUnbound", "The target has no binding to remove."));
	}

	const FPropertyBindingPath TargetPath = InTargetPath;
	CastChecked<UObject>(&InEditorData)->Modify();
	Bindings->RemoveBindings(TargetPath, InSearchMode);
	InEditorData.OnPropertyBindingChanged(FPropertyBindingPath(), TargetPath);
	return FStateTreeEditorResult::MakeSuccess();
}

} // namespace UE::StateTree::Editor::Bindings

#undef LOCTEXT_NAMESPACE
