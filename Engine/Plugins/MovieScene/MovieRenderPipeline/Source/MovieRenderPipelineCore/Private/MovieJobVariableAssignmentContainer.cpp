// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieJobVariableAssignmentContainer.h"

#include "Containers/BitArray.h"
#include "Containers/Map.h"
#include "Graph/MovieGraphCommon.h"
#include "Graph/MovieGraphConfig.h"

// The prefix for property descriptions that are in charge of variable assignment EditCondition enable/disable state

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieJobVariableAssignmentContainer)
static const TCHAR* EditConditionPrefix = TEXT("bOverride_");

void UMovieJobVariableAssignmentContainer::SetGraphConfig(const TSoftObjectPtr<UMovieGraphConfig>& InGraphConfig)
{
	GraphPreset = InGraphConfig;
}

TSoftObjectPtr<UMovieGraphConfig> UMovieJobVariableAssignmentContainer::GetGraphConfig() const
{
	return GraphPreset;
}

uint32 UMovieJobVariableAssignmentContainer::GetNumAssignments() const
{
	uint32 NumAssignments = 0;
	
	if (const UPropertyBag* PropertyBag = Value.GetPropertyBagStruct())
	{
		// Only count the descs that aren't in charge of the enable/disable state of a variable assignment
		for (const FPropertyBagPropertyDesc& Desc : PropertyBag->GetPropertyDescs())
		{
			if (!Desc.Name.ToString().StartsWith(EditConditionPrefix))
			{
				NumAssignments++;
			}
		}
	}

	return NumAssignments;
}

bool UMovieJobVariableAssignmentContainer::GetValueBool(const UMovieGraphVariable* InGraphVariable, bool& bOutValue) const
{
	TValueOrError<bool, EPropertyBagResult> Result = Value.GetValueBool(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<bool>(Result, bOutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueByte(const UMovieGraphVariable* InGraphVariable, uint8& OutValue) const
{
	TValueOrError<uint8, EPropertyBagResult> Result = Value.GetValueByte(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<uint8>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueInt32(const UMovieGraphVariable* InGraphVariable, int32& OutValue) const
{
	TValueOrError<int32, EPropertyBagResult> Result = Value.GetValueInt32(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<int32>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueInt64(const UMovieGraphVariable* InGraphVariable, int64& OutValue) const
{
	TValueOrError<int64, EPropertyBagResult> Result = Value.GetValueInt64(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<int64>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueFloat(const UMovieGraphVariable* InGraphVariable, float& OutValue) const
{
	TValueOrError<float, EPropertyBagResult> Result = Value.GetValueFloat(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<float>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueDouble(const UMovieGraphVariable* InGraphVariable, double& OutValue) const
{
	TValueOrError<double, EPropertyBagResult> Result = Value.GetValueDouble(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<double>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueName(const UMovieGraphVariable* InGraphVariable, FName& OutValue) const
{
	TValueOrError<FName, EPropertyBagResult> Result = Value.GetValueName(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<FName>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueString(const UMovieGraphVariable* InGraphVariable, FString& OutValue) const
{
	TValueOrError<FString, EPropertyBagResult> Result = Value.GetValueString(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<FString>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueText(const UMovieGraphVariable* InGraphVariable, FText& OutValue) const
{
	TValueOrError<FText, EPropertyBagResult> Result = Value.GetValueText(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<FText>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueEnum(const UMovieGraphVariable* InGraphVariable, uint8& OutValue, const UEnum* RequestedEnum) const
{
	TValueOrError<uint8, EPropertyBagResult> Result = Value.GetValueEnum(ConvertVariableToInternalName(InGraphVariable), RequestedEnum);
	return UE::MovieGraph::Private::GetOptionalValue<uint8>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueStruct(const UMovieGraphVariable* InGraphVariable, FStructView& OutValue, const UScriptStruct* RequestedStruct) const
{
	TValueOrError<FStructView, EPropertyBagResult> Result = Value.GetValueStruct(ConvertVariableToInternalName(InGraphVariable), RequestedStruct);
	return UE::MovieGraph::Private::GetOptionalValue<FStructView>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueObject(const UMovieGraphVariable* InGraphVariable, UObject*& OutValue, const UClass* RequestedClass) const
{
	TValueOrError<UObject*, EPropertyBagResult> Result = Value.GetValueObject(ConvertVariableToInternalName(InGraphVariable), RequestedClass);
	return UE::MovieGraph::Private::GetOptionalValue<UObject*>(Result, OutValue);
}

bool UMovieJobVariableAssignmentContainer::GetValueClass(const UMovieGraphVariable* InGraphVariable, UClass*& OutValue) const
{
	TValueOrError<UClass*, EPropertyBagResult> Result = Value.GetValueClass(ConvertVariableToInternalName(InGraphVariable));
	return UE::MovieGraph::Private::GetOptionalValue<UClass*>(Result, OutValue);
}

FString UMovieJobVariableAssignmentContainer::GetValueSerializedString(const UMovieGraphVariable* InGraphVariable)
{
	TValueOrError<FString, EPropertyBagResult> Result = Value.GetValueSerializedString(ConvertVariableToInternalName(InGraphVariable));
	FString ResultString;
	UE::MovieGraph::Private::GetOptionalValue<FString>(Result, ResultString);
	return ResultString;
}

bool UMovieJobVariableAssignmentContainer::SetValueBool(const UMovieGraphVariable* InGraphVariable, const bool bInValue)
{
	return Value.SetValueBool(ConvertVariableToInternalName(InGraphVariable), bInValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueByte(const UMovieGraphVariable* InGraphVariable, const uint8 InValue)
{
	return Value.SetValueByte(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueInt32(const UMovieGraphVariable* InGraphVariable, const int32 InValue)
{
	return Value.SetValueInt32(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueInt64(const UMovieGraphVariable* InGraphVariable, const int64 InValue)
{
	return Value.SetValueInt64(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueFloat(const UMovieGraphVariable* InGraphVariable, const float InValue)
{
	return Value.SetValueFloat(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueDouble(const UMovieGraphVariable* InGraphVariable, const double InValue)
{
	return Value.SetValueDouble(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueName(const UMovieGraphVariable* InGraphVariable, const FName InValue)
{
	return Value.SetValueName(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueString(const UMovieGraphVariable* InGraphVariable, const FString& InValue)
{
	return Value.SetValueString(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueText(const UMovieGraphVariable* InGraphVariable, const FText& InValue)
{
	return Value.SetValueText(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueEnum(const UMovieGraphVariable* InGraphVariable, const uint8 InValue, const UEnum* Enum)
{
	return Value.SetValueEnum(ConvertVariableToInternalName(InGraphVariable), InValue, Enum) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueStruct(const UMovieGraphVariable* InGraphVariable, FConstStructView InValue)
{
	return Value.SetValueStruct(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueObject(const UMovieGraphVariable* InGraphVariable, UObject* InValue)
{
	return Value.SetValueObject(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueClass(const UMovieGraphVariable* InGraphVariable, UClass* InValue)
{
	return Value.SetValueClass(ConvertVariableToInternalName(InGraphVariable), InValue) == EPropertyBagResult::Success;
}

bool UMovieJobVariableAssignmentContainer::SetValueSerializedString(const UMovieGraphVariable* InGraphVariable, const FString& NewValue)
{
	return Value.SetValueSerializedString(ConvertVariableToInternalName(InGraphVariable), NewValue) == EPropertyBagResult::Success;
}

EMovieGraphValueType UMovieJobVariableAssignmentContainer::GetValueType(const UMovieGraphVariable* InGraphVariable) const
{
	if (const FPropertyBagPropertyDesc* Desc = Value.FindPropertyDescByName(ConvertVariableToInternalName(InGraphVariable)))
	{
		return static_cast<EMovieGraphValueType>(Desc->ValueType);
	}

	return EMovieGraphValueType::None;
}

const UObject* UMovieJobVariableAssignmentContainer::GetValueTypeObject(const UMovieGraphVariable* InGraphVariable) const
{
	if (const FPropertyBagPropertyDesc* Desc = Value.FindPropertyDescByName(ConvertVariableToInternalName(InGraphVariable)))
	{
		return Desc->ValueTypeObject;
	}
	
	return nullptr;
}

EMovieGraphContainerType UMovieJobVariableAssignmentContainer::GetValueContainerType(const UMovieGraphVariable* InGraphVariable) const
{
	if (const FPropertyBagPropertyDesc* Desc = Value.FindPropertyDescByName(ConvertVariableToInternalName(InGraphVariable)))
	{
		return static_cast<EMovieGraphContainerType>(Desc->ContainerTypes.GetFirstContainerType());
	}

	return EMovieGraphContainerType::None;
}

bool UMovieJobVariableAssignmentContainer::GetValueContainer(const UMovieGraphVariable* InGraphVariable, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer)
{
	const FName PropertyName = ConvertVariableToInternalName(InGraphVariable);
	if (const FPropertyBagPropertyDesc* Desc = Value.FindPropertyDescByName(PropertyName))
	{
		// TODO: This object allocation is unfortunate -- it would be nice to find a way to avoid it
		OutValueContainer = NewObject<UMovieGraphValueContainer>();
		OutValueContainer->SetFromDesc(Desc, GetValueSerializedString(InGraphVariable));
		return true;
	}

	return false;
}

bool UMovieJobVariableAssignmentContainer::FindOrGenerateVariableOverride(
	const UMovieGraphVariable* InGraphVariable, FPropertyBagPropertyDesc* OutPropDesc, FPropertyBagPropertyDesc* OutEditConditionPropDesc, bool bGenerateIfNotExists)
{
	if (InGraphVariable)
	{
		if (const FPropertyBagPropertyDesc* Desc = Value.FindPropertyDescByName(FName(InGraphVariable->GetMemberName())))
		{
			if (OutPropDesc)
			{
				*OutPropDesc = *Desc;
			}

			if (OutEditConditionPropDesc)
			{
				const FString EditCondPropName = FString::Format(TEXT("{0}{1}"), {EditConditionPrefix, Desc->ID.ToString()});
				if (const FPropertyBagPropertyDesc* EditCondPropDesc = Value.FindPropertyDescByName(FName(EditCondPropName)))
				{
					*OutEditConditionPropDesc = *EditCondPropDesc;
				}
			}
			
			return true;
		}

		// Didn't find an existing one; add a new assignment
		if (bGenerateIfNotExists)
		{
			return GenerateVariableOverride(InGraphVariable, OutPropDesc, OutEditConditionPropDesc);
		}
	}

	return false;
}

bool UMovieJobVariableAssignmentContainer::GenerateVariableOverride(const UMovieGraphVariable* InGraphVariable,
	FPropertyBagPropertyDesc* OutPropDesc, FPropertyBagPropertyDesc* OutEditConditionPropDesc)
{
	// Create the description for the variable override
	FPropertyBagPropertyDesc NewProperty = FPropertyBagPropertyDesc();
	NewProperty.ValueType = static_cast<EPropertyBagPropertyType>(InGraphVariable->GetValueType());
	NewProperty.ValueTypeObject = InGraphVariable->GetValueTypeObject();
	NewProperty.ContainerTypes = { static_cast<EPropertyBagContainerType>(InGraphVariable->GetValueContainerType()) };
	NewProperty.Name = FName(InGraphVariable->GetMemberName());
	NewProperty.ID = FGuid::NewGuid();
#if WITH_EDITOR
	NewProperty.MetaData.Add(FPropertyBagPropertyDescMetaData(VariableGuidMetaDataKey, InGraphVariable->GetGuid().ToString()));
	NewProperty.MetaData.Add(FPropertyBagPropertyDescMetaData(ToolTipMetaDataKey, InGraphVariable->Description));
	NewProperty.MetaData.Add(FPropertyBagPropertyDescMetaData(CategoryMetaDataKey, InGraphVariable->GetCategory()));
	NewProperty.MetaData.Add(FPropertyBagPropertyDescMetaData(EnableCategoriesMetaDataKey, FString()));
	NewProperty.MetaData.Add(FPropertyBagPropertyDescMetaData(DisplayNameMetaDataKey, InGraphVariable->GetMemberName()));	// Display the raw variable name, not the "friendly" name
#endif

	// Track a separate EditCondition property that can enable/disable the above property. Since the variable can be
	// renamed, base this property's name on the guid rather than the desc name.
	const FString EditCondPropName = FString::Format(TEXT("{0}{1}"), {EditConditionPrefix, NewProperty.ID.ToString()});
	FPropertyBagPropertyDesc NewPropertyEditCondition = FPropertyBagPropertyDesc(FName(EditCondPropName), EPropertyBagPropertyType::Bool);
	NewPropertyEditCondition.ID = FGuid::NewGuid();
#if WITH_EDITOR
	NewPropertyEditCondition.MetaData.Add(FPropertyBagPropertyDescMetaData(VariableGuidMetaDataKey, InGraphVariable->GetGuid().ToString()));
#endif

#if WITH_EDITOR
	NewPropertyEditCondition.MetaData.Add(FPropertyBagPropertyDescMetaData("InlineEditConditionToggle", "true"));
	NewProperty.MetaData.Add(FPropertyBagPropertyDescMetaData("EditCondition", EditCondPropName));
#endif

	*OutPropDesc = NewProperty;
	*OutEditConditionPropDesc = NewPropertyEditCondition;
	
	return true;
}

#if WITH_EDITOR
void UMovieJobVariableAssignmentContainer::UpdateGraphVariableOverrides(const bool bExcludeJobOnlyVariables)
{
	auto GetVariableGuidFromDesc = [](const FPropertyBagPropertyDesc& Desc) -> FGuid
	{
		const FPropertyBagPropertyDescMetaData* Meta = Desc.MetaData.FindByPredicate([](const FPropertyBagPropertyDescMetaData& MetaData)
		{
			return MetaData.Key == VariableGuidMetaDataKey;
		});
		
		if (Meta)
		{
			FGuid VariableGUID;
			if (FGuid::Parse(Meta->Value, VariableGUID))
			{
				return VariableGUID;
			}
		}
		
		return FGuid();
	};
	
	UMovieGraphConfig* LoadedPreset = GraphPreset.LoadSynchronous();
	if (!LoadedPreset)
	{
		return;
	}

	// The set of graph variables this container should track overrides for. When the container holds a shot's override
	// of a higher-level (job) graph, variables restricted to the job level are excluded so they aren't presented as
	// shot overrides. Excluding them here also causes the removal sweep below to drop any override that was
	// previously stored for them.
	TArray<UMovieGraphVariable*> GraphVariables = LoadedPreset->GetVariables();
	if (bExcludeJobOnlyVariables)
	{
		GraphVariables.RemoveAll([](const UMovieGraphVariable* Variable)
		{
			return Variable && Variable->IsRestrictedToJob();
		});
	}

	// Get the existing property descs. Modify (update, add, remove) the descs as needed to reflect the variables in the
	// graph preset. If the descs were changed, flag bNeedsToRegenerate to trigger rebuilding the property bag.
	const UPropertyBag* PropertyBag = Value.GetPropertyBagStruct();

	// Assignments are fetched far more often than a graph's variables change, so first check whether the bag already matches the
	// variables. This reaches the same conclusion as the full update below, but without copying or re-sorting the descs, and it
	// only parses each desc's variable GUID once.
	auto DoesDescMatchVariable = [](const FPropertyBagPropertyDesc& Desc, const UMovieGraphVariable* Variable) -> bool
	{
		if ((Desc.Name != FName(Variable->GetMemberName()))
			|| (static_cast<uint8>(Desc.ValueType) != static_cast<uint8>(Variable->GetValueType()))
			|| (Desc.ValueTypeObject != Variable->GetValueTypeObject())
			|| (static_cast<uint8>(Desc.ContainerTypes.GetFirstContainerType()) != static_cast<uint8>(Variable->GetValueContainerType())))
		{
			return false;
		}

		auto FindMetaData = [&Desc](const FName InKey) -> const FPropertyBagPropertyDescMetaData*
		{
			return Desc.MetaData.FindByPredicate([InKey](const FPropertyBagPropertyDescMetaData& InMetaDataEntry)
			{
				return InMetaDataEntry.Key == InKey;
			});
		};

		const FPropertyBagPropertyDescMetaData* ToolTipMetaDataEntry = FindMetaData(ToolTipMetaDataKey);
		if (ToolTipMetaDataEntry && (ToolTipMetaDataEntry->Value != Variable->Description))
		{
			return false;
		}

		const FPropertyBagPropertyDescMetaData* DisplayNameMetaDataEntry = FindMetaData(DisplayNameMetaDataKey);
		if (DisplayNameMetaDataEntry && (DisplayNameMetaDataEntry->Value != Variable->GetMemberName()))
		{
			return false;
		}

		const FPropertyBagPropertyDescMetaData* CategoryMetaDataEntry = FindMetaData(CategoryMetaDataKey);
		if (CategoryMetaDataEntry && (CategoryMetaDataEntry->Value != FName(Variable->GetCategory())))
		{
			return false;
		}

		return true;
	};

	auto IsPropertyBagUpToDate = [&GetVariableGuidFromDesc, &DoesDescMatchVariable, &GraphVariables, PropertyBag]() -> bool
	{
		// Variables which share a GUID with an earlier variable are represented by that earlier variable's descs.
		TMap<FGuid, int32> VariableIndexByGuid;
		VariableIndexByGuid.Reserve(GraphVariables.Num());
		TBitArray<> VariablesWithDesc(false, GraphVariables.Num());
		for (int32 VariableIndex = 0; VariableIndex < GraphVariables.Num(); ++VariableIndex)
		{
			const UMovieGraphVariable* Variable = GraphVariables[VariableIndex];
			if (!Variable)
			{
				return false;
			}

			if (VariableIndexByGuid.Contains(Variable->GetGuid()))
			{
				VariablesWithDesc[VariableIndex] = true;
			}
			else
			{
				VariableIndexByGuid.Add(Variable->GetGuid(), VariableIndex);
			}
		}

		if (!PropertyBag)
		{
			return GraphVariables.IsEmpty();
		}

		int32 PreviousVariableIndex = 0;
		for (const FPropertyBagPropertyDesc& Desc : PropertyBag->GetPropertyDescs())
		{
			// Every desc has to belong to a variable, and the descs have to be in the same order as the variables.
			const int32* VariableIndex = VariableIndexByGuid.Find(GetVariableGuidFromDesc(Desc));
			if (!VariableIndex || (*VariableIndex < PreviousVariableIndex))
			{
				return false;
			}

			PreviousVariableIndex = *VariableIndex;
			VariablesWithDesc[*VariableIndex] = true;

			// The descs responsible for the override checkmark carry nothing else that can go out of date
			if (!Desc.Name.ToString().StartsWith(EditConditionPrefix) && !DoesDescMatchVariable(Desc, GraphVariables[*VariableIndex]))
			{
				return false;
			}
		}

		// Every variable needs a desc
		return !VariablesWithDesc.Contains(false);
	};

	if (IsPropertyBagUpToDate())
	{
		return;
	}

	bool bNeedsToRegenerate = false;
	TArray<FPropertyBagPropertyDesc> ModifiedDescs;
	if (PropertyBag)
	{
		ModifiedDescs = PropertyBag->GetPropertyDescs();
	}

	// First, do a sweep to remove any variable overrides which no longer correspond to a tracked graph variable. Bag
	// migration will not remove properties from the bag, so this needs to be done as another step.
	if (PropertyBag)
	{
		const int32 NumDescsRemoved = ModifiedDescs.RemoveAll([&GetVariableGuidFromDesc, &GraphVariables](const FPropertyBagPropertyDesc& Desc)
		{
			const FGuid VariableGUID = GetVariableGuidFromDesc(Desc);

			const bool bVariableExists = GraphVariables.ContainsByPredicate([&VariableGUID](const UMovieGraphVariable* Variable)
				{ return Variable && (Variable->GetGuid() == VariableGUID); });

			return !bVariableExists;
		});

		if (NumDescsRemoved > 0)
		{
			bNeedsToRegenerate = true;
		}
	}

	// Second, ensure all variables in the bag match all variables in the graph; if something doesn't match,
	// update the desc and flag that the bag needs to be regenerated.
	if (PropertyBag)
	{		
		for (FPropertyBagPropertyDesc& Desc : ModifiedDescs)
		{
			// Skip descs that are responsible for the override checkmark; nothing about them will need to be updated
			if (Desc.Name.ToString().StartsWith(EditConditionPrefix))
			{
				continue;
			}
		
			const FGuid VariableGUID = GetVariableGuidFromDesc(Desc);
		
			UMovieGraphVariable** FoundVariable = GraphVariables.FindByPredicate([&VariableGUID](const UMovieGraphVariable* Variable)
				{ return Variable && (Variable->GetGuid() == VariableGUID); });

			// This shouldn't happen since descs that don't correspond to a real variable were removed above
			if (!ensure(FoundVariable != nullptr))
			{
				continue;
			}

			const UMovieGraphVariable* Variable = *FoundVariable;

			if (Desc.Name != FName(Variable->GetMemberName()))
			{
				bNeedsToRegenerate = true;
				Desc.Name = FName(Variable->GetMemberName());
			}

			if ((uint8)Desc.ValueType != (uint8)(Variable->GetValueType()))
			{
				bNeedsToRegenerate = true;
				Desc.ValueType = static_cast<EPropertyBagPropertyType>(Variable->GetValueType());
			}

			if (Desc.ValueTypeObject != Variable->GetValueTypeObject())
			{
				bNeedsToRegenerate = true;
				Desc.ValueTypeObject = Variable->GetValueTypeObject();
			}

			if ((uint8)Desc.ContainerTypes.GetFirstContainerType() != (uint8)(Variable->GetValueContainerType()))
			{
				bNeedsToRegenerate = true;
				Desc.ContainerTypes = { static_cast<EPropertyBagContainerType>(Variable->GetValueContainerType()) };
			}

			// Check the ToolTip metadata
			FPropertyBagPropertyDescMetaData* ToolTipMetaDataEntry =
				Desc.MetaData.FindByPredicate([](const FPropertyBagPropertyDescMetaData& InMetaDataEntry)
				{
					return InMetaDataEntry.Key == ToolTipMetaDataKey;
				});
			if (ToolTipMetaDataEntry && (ToolTipMetaDataEntry->Value != Variable->Description))
			{
				bNeedsToRegenerate = true;
				ToolTipMetaDataEntry->Value = Variable->Description;
			}

			// Check the DisplayName metadata
			FPropertyBagPropertyDescMetaData* DisplayNameMetaDataEntry =
				Desc.MetaData.FindByPredicate([](const FPropertyBagPropertyDescMetaData& InMetaDataEntry)
				{
					return InMetaDataEntry.Key == DisplayNameMetaDataKey;
				});
			if (DisplayNameMetaDataEntry && (DisplayNameMetaDataEntry->Value != Variable->GetMemberName()))
			{
				bNeedsToRegenerate = true;
				DisplayNameMetaDataEntry->Value = Variable->GetMemberName();
			}

			// Check the Category metadata
			FPropertyBagPropertyDescMetaData* CategoryMetaDataEntry =
				Desc.MetaData.FindByPredicate([](const FPropertyBagPropertyDescMetaData& InMetaDataEntry)
				{
					return InMetaDataEntry.Key == CategoryMetaDataKey;
				});
			if (CategoryMetaDataEntry && (CategoryMetaDataEntry->Value != FName(Variable->GetCategory())))
			{
				bNeedsToRegenerate = true;
				CategoryMetaDataEntry->Value = Variable->GetCategory();
			}
		}
	}

	// Third, ensure that each variable has a corresponding property in the bag. If not, generate one and flag that the
	// bag needs to be regenerated. Any new job variables will get a default value assigned to them that matches the default
	// for the associated graph variable.
	TMap<UMovieGraphVariable*, FName> VariablesThatNeedDefaultAssigned;
	for (UMovieGraphVariable* Variable : GraphVariables)
	{
		bool bFoundMatchingDesc = false;
		
		for (const FPropertyBagPropertyDesc& Desc : ModifiedDescs)
		{
			if (Variable->GetGuid() == GetVariableGuidFromDesc(Desc))
			{
				bFoundMatchingDesc = true;
				break;
			}
		}

		if (!bFoundMatchingDesc)
		{
			// Generate the desc for both the property and the associated EditCondition
			FPropertyBagPropertyDesc NewPropertyDesc;
			FPropertyBagPropertyDesc EditConditionPropertyDesc;
			if (GenerateVariableOverride(Variable, &NewPropertyDesc, &EditConditionPropertyDesc))
			{
				ModifiedDescs.Add(NewPropertyDesc);
				ModifiedDescs.Add(EditConditionPropertyDesc);
				bNeedsToRegenerate = true;

				// Mark this variable as needing a default assigned (property descs do not contain the property value)
				VariablesThatNeedDefaultAssigned.Add({Variable, NewPropertyDesc.Name});
			}
		}
	}

	// Fourth, make sure that the variables are in the correct order. They should reflect the exact order that they're defined within the graph.
	TArray<FGuid> OriginalOrder;
	Algo::Transform(ModifiedDescs, OriginalOrder, [&GetVariableGuidFromDesc](const FPropertyBagPropertyDesc& Desc) { return GetVariableGuidFromDesc(Desc); });
	Algo::SortBy(ModifiedDescs, [&GraphVariables, &GetVariableGuidFromDesc](const FPropertyBagPropertyDesc& Desc)
	{
		// Sort the descs by the order of variable GUIDs within the graph
		return GraphVariables.IndexOfByPredicate([&Desc, &GetVariableGuidFromDesc](const UMovieGraphVariable* Variable)
		{
			return Variable->GetGuid() == GetVariableGuidFromDesc(Desc);
		});
	});
	TArray<FGuid> ChangedOrder;
	Algo::Transform(ModifiedDescs, ChangedOrder, [&GetVariableGuidFromDesc](const FPropertyBagPropertyDesc& Desc) { return GetVariableGuidFromDesc(Desc); });

	if (OriginalOrder != ChangedOrder)
	{
		bNeedsToRegenerate = true;
	}

	if (bNeedsToRegenerate)
	{
		const UPropertyBag* NewBagStruct = UPropertyBag::GetOrCreateFromDescs(ModifiedDescs);
		Value.MigrateToNewBagStruct(NewBagStruct);

		// Also update the default for newly-added job variables to match the associated graph variables
		for (const TPair<UMovieGraphVariable*, FName>& VariableNeedingDefault : VariablesThatNeedDefaultAssigned)
		{
			UMovieGraphVariable* GraphVariable = VariableNeedingDefault.Key;
			const FName VariableName = VariableNeedingDefault.Value;
			
			// Not ideal that this is being set by string, but it's the most universal method of setting all variable types and we don't need
			// to special-case for each variable type
			Value.SetValueSerializedString(VariableName, GraphVariable->GetValueSerializedString());
		}
	}
}
#endif

bool UMovieJobVariableAssignmentContainer::AddVariableAssignment(const UMovieGraphVariable* InGraphVariable)
{
	return InGraphVariable && FindOrGenerateVariableOverride(InGraphVariable);
}

bool UMovieJobVariableAssignmentContainer::SetVariableAssignmentEnableState(const UMovieGraphVariable* InGraphVariable, bool bIsEnabled)
{
	FPropertyBagPropertyDesc PropDesc;
	FPropertyBagPropertyDesc EditConditionPropDesc;
	const bool bAddIfNotExists = false;
	if (FindOrGenerateVariableOverride(InGraphVariable, &PropDesc, &EditConditionPropDesc, bAddIfNotExists))
	{
		const EPropertyBagResult Result = Value.SetValueBool(EditConditionPropDesc.Name, bIsEnabled);
		
		return Result == EPropertyBagResult::Success;
	}

	return false;
}

bool UMovieJobVariableAssignmentContainer::GetVariableAssignmentEnableState(const UMovieGraphVariable* InGraphVariable, bool& bOutIsEnabled)
{
	FPropertyBagPropertyDesc* PropDesc = nullptr;
	FPropertyBagPropertyDesc EditConditionPropDesc;
	const bool bAddIfNotExists = false;
	if (FindOrGenerateVariableOverride(InGraphVariable, PropDesc, &EditConditionPropDesc, bAddIfNotExists))
	{
		TValueOrError<bool, EPropertyBagResult> Result = Value.GetValueBool(EditConditionPropDesc.Name);
		if (Result.HasValue())
		{
			bOutIsEnabled = Result.GetValue();
		}
		
		return Result.HasValue();
	}

	return false;
}

FName UMovieJobVariableAssignmentContainer::ConvertVariableToInternalName(const UMovieGraphVariable* InGraphVariable) const
{
	FPropertyBagPropertyDesc PropDesc;
	FPropertyBagPropertyDesc EditConditionPropDesc;
	const bool bAddIfNotExists = false;

	// FindOrGenerateVariableOverride is non-const (because of the bAddIfNotExists option), but since we never add,
	// we're going to const-cast it so that we can call it from here.
	UMovieJobVariableAssignmentContainer* NonConstThis = const_cast<UMovieJobVariableAssignmentContainer*>(this);
	if (NonConstThis->FindOrGenerateVariableOverride(InGraphVariable, &PropDesc, &EditConditionPropDesc, bAddIfNotExists))
	{
		return PropDesc.Name;
	}

	return NAME_None;
}
