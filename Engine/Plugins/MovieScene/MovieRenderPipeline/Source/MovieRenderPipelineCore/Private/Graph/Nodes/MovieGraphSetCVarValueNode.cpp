// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Nodes/MovieGraphSetCVarValueNode.h"

#include "Algo/AllOf.h"
#include "Graph/MovieGraphConfig.h"
#include "Internationalization/FastDecimalFormat.h"
#include "Math/BasicMathExpressionEvaluator.h"
#include "MoviePipelineTelemetry.h"
#include "MovieRenderPipelineCoreObjectVersion.h"
#include "Styling/AppStyle.h"

#if WITH_EDITOR
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphSetCVarValueNode)

namespace UE::MovieGraph::Private
{
constexpr TCHAR CompactCVarPropertyPrefix[] = TEXT("CVarId_");
constexpr TCHAR OverridePropertyPrefix[] = TEXT("bOverride_");

FString GetNormalizedCVarName(const FString& InName)
{
	return InName.TrimStartAndEnd();
}

bool TryMakeCVarFName(const FString& InName, FName& OutName)
{
	const FString NormalizedName = GetNormalizedCVarName(InName);
	if (NormalizedName.IsEmpty() || NormalizedName.Len() >= NAME_SIZE)
	{
		OutName = NAME_None;
		return false;
	}

	OutName = FName(NormalizedName);
	return !OutName.IsNone();
}

EPropertyBagPropertyType GetPropertyBagType(const EMoviePipelineConsoleVariableType InType)
{
	switch (InType)
	{
	case EMoviePipelineConsoleVariableType::Float:
		return EPropertyBagPropertyType::Float;
	case EMoviePipelineConsoleVariableType::Int:
		return EPropertyBagPropertyType::Int32;
	case EMoviePipelineConsoleVariableType::Bool:
		return EPropertyBagPropertyType::Bool;
	case EMoviePipelineConsoleVariableType::String:
		return EPropertyBagPropertyType::String;
	default:
		checkNoEntry();
		return EPropertyBagPropertyType::Float;
	}
}

EMovieGraphValueType GetMovieGraphValueType(const EMoviePipelineConsoleVariableType InType)
{
	return static_cast<EMovieGraphValueType>(GetPropertyBagType(InType));
}

FName GetCompactCVarPropertyStorageName(const uint64 InId)
{
	check(InId != 0);
	return FName(FString::Printf(TEXT("%s%016llX"), CompactCVarPropertyPrefix, static_cast<unsigned long long>(InId)));
}

TOptional<FName> GetLegacyCVarPropertyStorageName(const FName& InExposedName)
{
	// Legacy storage encoded every UTF-16 code unit as five characters. Check the final size before constructing the
	// FName so malformed or newly-created long names cannot trigger the FName length assertion during migration.
	constexpr int32 LegacyPrefixLength = 4; // "CVar"
	constexpr int32 EncodedCodeUnitLength = 5; // "_XXXX"
	const FString ExposedName = InExposedName.ToString();
	if (ExposedName.Len() > (NAME_SIZE - 1 - LegacyPrefixLength) / EncodedCodeUnitLength)
	{
		return TOptional<FName>();
	}

	FString StorageName(TEXT("CVar"));
	StorageName.Reserve(LegacyPrefixLength + ExposedName.Len() * EncodedCodeUnitLength);
	for (const TCHAR Character : ExposedName)
	{
		StorageName += FString::Printf(TEXT("_%04X"), static_cast<uint16>(Character));
	}
	return FName(StorageName);
}

FName GetLegacyCVarPropertyExposedName(const FName& InStorageName)
{
	FString RemainingName = InStorageName.ToString();
	if (!RemainingName.RemoveFromStart(TEXT("CVar"), ESearchCase::CaseSensitive))
	{
		return InStorageName;
	}

	FString ExposedName;
	while (!RemainingName.IsEmpty())
	{
		if (RemainingName.Len() < 5 || RemainingName[0] != TEXT('_'))
		{
			return InStorageName;
		}

		const FStringView HexCodeUnit(RemainingName.GetCharArray().GetData() + 1, 4);
		if (!Algo::AllOf(HexCodeUnit, [](const TCHAR Character) { return FChar::IsHexDigit(Character); }))
		{
			return InStorageName;
		}

		ExposedName.AppendChar(static_cast<TCHAR>(FParse::HexNumber(*FString(HexCodeUnit))));
		RemainingName.RightChopInline(5, EAllowShrinking::No);
	}

	return FName(ExposedName);
}
}

UMovieGraphSetCVarValueNode::UMovieGraphSetCVarValueNode()
	: bOverride_Name(false)
	, bOverride_Value(false)
{
}

FString UMovieGraphSetCVarValueNode::GetNodeInstanceName() const
{
	// Unlike the old single-CVar node, each multi-CVar node must remain a separate flattened setting to prevent collisions from other cvar nodes.
	return GetGuid().IsValid() ? GetGuid().ToString(EGuidFormats::DigitsWithHyphens) : GetPathName();
}

EMovieGraphBranchRestriction UMovieGraphSetCVarValueNode::GetBranchRestriction() const
{
	return EMovieGraphBranchRestriction::Globals;
}

void UMovieGraphSetCVarValueNode::UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const
{
	InTelemetry->bSetsConsoleVariables |= GetConsoleVariablesForEvaluation().ContainsByPredicate([](const FMoviePipelineConsoleVariableEntry& Entry)
	{
		return Entry.bIsEnabled && !UE::MovieGraph::Private::GetNormalizedCVarName(Entry.Name).IsEmpty();
	});
}

TArray<FMovieGraphPropertyInfo> UMovieGraphSetCVarValueNode::GetOverrideablePropertyInfo() const
{
	TArray<FMovieGraphPropertyInfo> PropertyInfo = Super::GetOverrideablePropertyInfo();

	PropertyInfo.RemoveAll([](const FMovieGraphPropertyInfo& Info)
	{
		return !Info.bIsDynamicProperty;
	});

	for (FMovieGraphPropertyInfo& Info : PropertyInfo)
	{
		Info.ContextMenuName = FText::Format(
			NSLOCTEXT("MovieGraphNodes", "SetCvarValueNode_ValuePromotionContextMenuName", "Value ({0})"),
			FText::FromName(Info.Name));
		Info.PromotionName = Info.Name;
	}

	return PropertyInfo;
}

TArray<FPropertyBagPropertyDesc> UMovieGraphSetCVarValueNode::GetDynamicPropertyDescriptions() const
{
	static const FName HideInActiveRenderSettingsMetaDataKey(TEXT("HideInActiveRenderSettings"));
	TArray<FPropertyBagPropertyDesc> Descriptions;
	TSet<FName> AddedNames;

	for (const FMoviePipelineConsoleVariableEntry& Entry : GetConsoleVariablesForEvaluation())
	{
		FName CVarName;
		if (!UE::MovieGraph::Private::TryMakeCVarFName(Entry.Name, CVarName) || AddedNames.Contains(CVarName))
		{
			continue;
		}

		AddedNames.Add(CVarName);

		const FMoviePipelineConsoleVariableEntry DefaultEntry = GetDefaultEntryForCVar(CVarName);
		FPropertyBagPropertyDesc ValueDesc(CVarName, UE::MovieGraph::Private::GetPropertyBagType(DefaultEntry.ValueType));
#if WITH_EDITOR
		ValueDesc.MetaData.Add(FPropertyBagPropertyDescMetaData(HideInActiveRenderSettingsMetaDataKey, FString()));
#endif
		Descriptions.Add(MoveTemp(ValueDesc));

		// Use the compact name for the internal override descriptor so the paired name always fits in FName. The base
		// schema conversion maps the suffix back to its exposed name before resolving the final storage name.
		const FName StorageName = GetDynamicPropertyStorageName(CVarName);
		Descriptions.Emplace(
			FName(FString(UE::MovieGraph::Private::OverridePropertyPrefix) + StorageName.ToString()),
			EPropertyBagPropertyType::Bool);
	}

	return Descriptions;
}

uint64 UMovieGraphSetCVarValueNode::FindOrAddCVarPropertyStorageId(const FName CVarName) const
{
	if (const uint64* ExistingId = CVarPropertyStorageIds.Find(CVarName))
	{
		return *ExistingId;
	}

	NextCVarPropertyStorageId = FMath::Max<uint64>(NextCVarPropertyStorageId, 1);
	while (CVarPropertyStorageIds.FindKey(NextCVarPropertyStorageId))
	{
		checkf(NextCVarPropertyStorageId != MAX_uint64, TEXT("Exhausted compact CVar property storage IDs."));
		++NextCVarPropertyStorageId;
	}

	const uint64 NewId = NextCVarPropertyStorageId++;
	CVarPropertyStorageIds.Add(CVarName, NewId);
	return NewId;
}

FName UMovieGraphSetCVarValueNode::GetDynamicPropertyStorageName(const FName& InExposedName) const
{
	return UE::MovieGraph::Private::GetCompactCVarPropertyStorageName(FindOrAddCVarPropertyStorageId(InExposedName));
}

FName UMovieGraphSetCVarValueNode::GetDynamicPropertyExposedName(const FName& InStorageName) const
{
	for (const TPair<FName, uint64>& Pair : CVarPropertyStorageIds)
	{
		if (UE::MovieGraph::Private::GetCompactCVarPropertyStorageName(Pair.Value) == InStorageName)
		{
			return Pair.Key;
		}
	}

	// Retain decoding for callers inspecting pre-migration serialized names.
	return UE::MovieGraph::Private::GetLegacyCVarPropertyExposedName(InStorageName);
}

FMoviePipelineConsoleVariableEntry UMovieGraphSetCVarValueNode::GetDefaultEntryForCVar(const FName CVarName) const
{
	const TArray<FMoviePipelineConsoleVariableEntry> EvaluationConsoleVariables = GetConsoleVariablesForEvaluation();
	const FMoviePipelineConsoleVariableEntry* LastMatchingEntry = nullptr;
	for (int32 Index = EvaluationConsoleVariables.Num() - 1; Index >= 0; --Index)
	{
		const FMoviePipelineConsoleVariableEntry& Entry = EvaluationConsoleVariables[Index];
		FName EntryName;
		if (!UE::MovieGraph::Private::TryMakeCVarFName(Entry.Name, EntryName) || EntryName != CVarName)
		{
			continue;
		}

		LastMatchingEntry = LastMatchingEntry ? LastMatchingEntry : &Entry;
		if (Entry.bIsEnabled)
		{
			return Entry;
		}
	}

	// Disabled-only names remain exposable; use the last row as their editor/promotion default.
	return LastMatchingEntry ? *LastMatchingEntry : FMoviePipelineConsoleVariableEntry();
}

bool UMovieGraphSetCVarValueNode::GetDynamicPropertyValue(const FName PropertyName, FString& OutValue)
{
	if (GetDynamicPropertyDescriptions().ContainsByPredicate([PropertyName](const FPropertyBagPropertyDesc& Desc)
		{ return Desc.Name == PropertyName; }))
	{
		if (IsDynamicPropertyOverridden(PropertyName))
		{
			return Super::GetDynamicPropertyValue(PropertyName, OutValue);
		}
		OutValue = GetDefaultEntryForCVar(PropertyName).GetValueAsString();
		return true;
	}

	return false;
}

bool UMovieGraphSetCVarValueNode::GetCustomPromotionDefaultValue(
	const FMovieGraphPropertyInfo& InPropertyInfo, FString& OutSerializedValue) const
{
	if (InPropertyInfo.bIsDynamicProperty)
	{
		OutSerializedValue = GetDefaultEntryForCVar(InPropertyInfo.Name).GetValueAsString();
		return true;
	}

	return Super::GetCustomPromotionDefaultValue(InPropertyInfo, OutSerializedValue);
}

void UMovieGraphSetCVarValueNode::PrepareForFlattening(const UMovieGraphSettingNode* InSourceNode)
{
	Super::PrepareForFlattening(InSourceNode);

	if (const UMovieGraphSetCVarValueNode* SourceNode = Cast<UMovieGraphSetCVarValueNode>(InSourceNode))
	{
		// Dynamic property declarations depend on the array, so prime it before the flattened property bag is initialized.
		ConsoleVariables = SourceNode->GetConsoleVariablesForEvaluation();
		CVarPropertyStorageIds = SourceNode->CVarPropertyStorageIds;
		NextCVarPropertyStorageId = SourceNode->NextCVarPropertyStorageId;
		ReconcileConsoleVariableTypes();
	}
}

bool UMovieGraphSetCVarValueNode::GetNodeValidationErrors(
	const FName& InBranchName,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	TArray<FText>& OutValidationErrors) const
{
	bool bHasValidationErrors = Super::GetNodeValidationErrors(InBranchName, InEvaluatedConfig, OutValidationErrors);
	for (const FMoviePipelineConsoleVariableEntry& Entry : GetConsoleVariablesForEvaluation())
	{
		const FString CVarName = UE::MovieGraph::Private::GetNormalizedCVarName(Entry.Name);
		if (CVarName.Len() >= NAME_SIZE)
		{
			OutValidationErrors.Add(FText::Format(
				NSLOCTEXT("MovieGraphNodes", "SetCVarNameTooLong", "Console variable name exceeds the maximum supported length of {0} characters."),
				FText::AsNumber(NAME_SIZE - 1)));
			bHasValidationErrors = true;
		}
	}

	return bHasValidationErrors;
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
TArray<FMoviePipelineConsoleVariableEntry> UMovieGraphSetCVarValueNode::GetConsoleVariablesForEvaluation() const
{
	TArray<FMoviePipelineConsoleVariableEntry> Result = ConsoleVariables;
	if (bOverride_Name && !UE::MovieGraph::Private::GetNormalizedCVarName(Name).IsEmpty())
	{
		// Keep the deprecated source API functional even when the node also contains new-style entries. Appending the
		// legacy entry gives it the same last-entry precedence that a single-CVar caller historically expected.
		Result.Emplace(Name, bOverride_Value ? Value : 0.f, true);
	}
	return Result;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

TArray<TPair<FString, float>> UMovieGraphSetCVarValueNode::GetConsoleVariableValues() const
{
	TArray<TPair<FString, float>> Values;

	for (const FMoviePipelineConsoleVariableEntry& Entry : GetResolvedConsoleVariables())
	{
		float NumericValue = 0.f;
		switch (Entry.ValueType)
		{
		case EMoviePipelineConsoleVariableType::Float:
			NumericValue = Entry.Value;
			break;
		case EMoviePipelineConsoleVariableType::Int:
			NumericValue = static_cast<float>(Entry.IntValue);
			break;
		case EMoviePipelineConsoleVariableType::Bool:
			NumericValue = Entry.bBoolValue ? 1.f : 0.f;
			break;
		case EMoviePipelineConsoleVariableType::String:
			continue;
		default:
			checkNoEntry();
			continue;
		}

		Values.Emplace(Entry.Name, NumericValue);
	}

	return Values;
}

TArray<FMoviePipelineConsoleVariableEntry> UMovieGraphSetCVarValueNode::GetResolvedConsoleVariables() const
{
	TArray<FMoviePipelineConsoleVariableEntry> Values;

	for (const FMoviePipelineConsoleVariableEntry& Entry : GetConsoleVariablesForEvaluation())
	{
		const FString CVarName = UE::MovieGraph::Private::GetNormalizedCVarName(Entry.Name);
		FName NormalizedName;
		if (!Entry.bIsEnabled || !UE::MovieGraph::Private::TryMakeCVarFName(CVarName, NormalizedName))
		{
			continue;
		}

		FMoviePipelineConsoleVariableEntry ResolvedEntry = Entry;
		ResolvedEntry.Name = CVarName;
		if (FMoviePipelineConsoleVariableEntry* ExistingValue = Values.FindByPredicate([NormalizedName](const FMoviePipelineConsoleVariableEntry& Pair)
			{
				FName PairName;
				return UE::MovieGraph::Private::TryMakeCVarFName(Pair.Name, PairName) && PairName == NormalizedName;
			}))
		{
			*ExistingValue = MoveTemp(ResolvedEntry);
		}
		else
		{
			Values.Add(MoveTemp(ResolvedEntry));
		}
	}

	for (FMoviePipelineConsoleVariableEntry& Entry : Values)
	{
		FName PropertyName;
		if (!UE::MovieGraph::Private::TryMakeCVarFName(Entry.Name, PropertyName))
		{
			continue;
		}
		if (!IsDynamicPropertyOverridden(PropertyName))
		{
			continue;
		}

		const FName StorageName = GetDynamicPropertyStorageName(PropertyName);
		switch (Entry.ValueType)
		{
		case EMoviePipelineConsoleVariableType::Float:
			if (const TValueOrError<float, EPropertyBagResult> PropertyValue = GetMutableDynamicProperties_Unsafe()->GetValueFloat(StorageName); PropertyValue.IsValid())
			{
				Entry.Value = PropertyValue.GetValue();
			}
			break;
		case EMoviePipelineConsoleVariableType::Int:
			if (const TValueOrError<int32, EPropertyBagResult> PropertyValue = GetMutableDynamicProperties_Unsafe()->GetValueInt32(StorageName); PropertyValue.IsValid())
			{
				Entry.IntValue = PropertyValue.GetValue();
			}
			break;
		case EMoviePipelineConsoleVariableType::Bool:
			if (const TValueOrError<bool, EPropertyBagResult> PropertyValue = GetMutableDynamicProperties_Unsafe()->GetValueBool(StorageName); PropertyValue.IsValid())
			{
				Entry.bBoolValue = PropertyValue.GetValue();
			}
			break;
		case EMoviePipelineConsoleVariableType::String:
			if (const TValueOrError<FString, EPropertyBagResult> PropertyValue = GetMutableDynamicProperties_Unsafe()->GetValueString(StorageName); PropertyValue.IsValid())
			{
				Entry.StringValue = PropertyValue.GetValue();
			}
			break;
		default:
			checkNoEntry();
			break;
		}
	}

	return Values;
}

bool UMovieGraphSetCVarValueNode::SetConsoleVariableFloat(const FString& InName, const float InValue, const bool bInIsEnabled)
{
	FMoviePipelineConsoleVariableEntry Entry(InName, InValue, bInIsEnabled);
	return SetConsoleVariableEntry(MoveTemp(Entry));
}

bool UMovieGraphSetCVarValueNode::SetConsoleVariableInt(const FString& InName, const int32 InValue, const bool bInIsEnabled)
{
	FMoviePipelineConsoleVariableEntry Entry(InName, 0.f, bInIsEnabled);
	Entry.ValueType = EMoviePipelineConsoleVariableType::Int;
	Entry.IntValue = InValue;
	return SetConsoleVariableEntry(MoveTemp(Entry));
}

bool UMovieGraphSetCVarValueNode::SetConsoleVariableBool(const FString& InName, const bool bInValue, const bool bInIsEnabled)
{
	FMoviePipelineConsoleVariableEntry Entry(InName, 0.f, bInIsEnabled);
	Entry.ValueType = EMoviePipelineConsoleVariableType::Bool;
	Entry.bBoolValue = bInValue;
	return SetConsoleVariableEntry(MoveTemp(Entry));
}

bool UMovieGraphSetCVarValueNode::SetConsoleVariableString(const FString& InName, const FString& InValue, const bool bInIsEnabled)
{
	FMoviePipelineConsoleVariableEntry Entry(InName, 0.f, bInIsEnabled);
	Entry.ValueType = EMoviePipelineConsoleVariableType::String;
	Entry.StringValue = InValue;
	return SetConsoleVariableEntry(MoveTemp(Entry));
}

bool UMovieGraphSetCVarValueNode::SetConsoleVariableEntry(FMoviePipelineConsoleVariableEntry&& InEntry)
{
	InEntry.Name = UE::MovieGraph::Private::GetNormalizedCVarName(InEntry.Name);
	FName EntryName;
	if (!UE::MovieGraph::Private::TryMakeCVarFName(InEntry.Name, EntryName))
	{
		return false;
	}

#if WITH_EDITOR
	Modify();
#endif

	const int32 ExistingIndex = ConsoleVariables.FindLastByPredicate([EntryName](const FMoviePipelineConsoleVariableEntry& Entry)
	{
		FName ExistingName;
		return UE::MovieGraph::Private::TryMakeCVarFName(Entry.Name, ExistingName) && ExistingName == EntryName;
	});
	if (ExistingIndex != INDEX_NONE)
	{
		ConsoleVariables[ExistingIndex] = MoveTemp(InEntry);
	}
	else
	{
		ConsoleVariables.Add(MoveTemp(InEntry));
	}

#if WITH_EDITOR
	ReconcileConsoleVariableNames(false);
#endif
	ReconcileConsoleVariableTypes();
	RefreshDynamicProperties();
#if WITH_EDITOR
	UpdateCachedConsoleVariableNames();
#endif
	OnNodeChangedDelegate.Broadcast(this);
	return true;
}

void UMovieGraphSetCVarValueNode::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	Ar.UsingCustomVersion(FMovieRenderPipelineCoreObjectVersion::GUID);
}

void UMovieGraphSetCVarValueNode::PostLoad()
{
	Super::PostLoad();

	const bool bNeedsCompactStorageMigration = !HasAnyFlags(RF_ClassDefaultObject)
		&& GetLinkerCustomVersion(FMovieRenderPipelineCoreObjectVersion::GUID)
			< FMovieRenderPipelineCoreObjectVersion::SetCVarNodeUsesCompactPropertyIds;
	MigrateLegacyProperties();
	ReconcileConsoleVariableTypes();
	if (bNeedsCompactStorageMigration)
	{
		MigrateLegacyDynamicPropertyStorage();
	}
	else
	{
		RefreshDynamicProperties();
	}

#if WITH_EDITOR
	UpdateCachedConsoleVariableNames();
#endif
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
void UMovieGraphSetCVarValueNode::MigrateLegacyProperties()
{
	if (HasAnyFlags(RF_ClassDefaultObject)
		|| GetLinkerCustomVersion(FMovieRenderPipelineCoreObjectVersion::GUID) >= FMovieRenderPipelineCoreObjectVersion::SetCVarNodeUsesArray)
	{
		return;
	}

	const FString MigratedName = UE::MovieGraph::Private::GetNormalizedCVarName(Name);
	const bool bShouldMigrateLegacyEntry = bOverride_Name && !MigratedName.IsEmpty();
	FName MigratedPropertyName;
	const bool bCanExposeMigratedEntry = UE::MovieGraph::Private::TryMakeCVarFName(MigratedName, MigratedPropertyName);
	if (bShouldMigrateLegacyEntry)
	{
		ConsoleVariables.Emplace(MigratedName, bOverride_Value ? Value : 0.f, true);
	}

	// The old Name pin has no equivalent. Remove it and its runtime connection.
	if (UMovieGraphPin* LegacyNamePin = GetInputPin(TEXT("Name")))
	{
		LegacyNamePin->BreakAllEdges();
		InputPins.Remove(LegacyNamePin);
	}
	ExposedPropertyInfo.RemoveAll([](const FMovieGraphPropertyInfo& Info)
	{
		return Info.Name == TEXT("Name");
	});

	UMovieGraphPin* LegacyValuePin = GetInputPin(TEXT("Value"));
	FMovieGraphPropertyInfo* LegacyValueInfo = ExposedPropertyInfo.FindByPredicate([](const FMovieGraphPropertyInfo& Info)
	{
		return Info.Name == TEXT("Value");
	});

	if (!bShouldMigrateLegacyEntry || !bCanExposeMigratedEntry)
	{
		if (LegacyValuePin)
		{
			LegacyValuePin->BreakAllEdges();
			InputPins.Remove(LegacyValuePin);
		}
		ExposedPropertyInfo.RemoveAll([](const FMovieGraphPropertyInfo& Info) { return Info.Name == TEXT("Value"); });
	}
	else if (LegacyValueInfo)
	{
		LegacyValueInfo->Name = MigratedPropertyName;
		LegacyValueInfo->ContextMenuName = FText::Format(
			NSLOCTEXT("MovieGraphNodes", "SetCvarValueNode_ValuePromotionContextMenuName", "Value ({0})"), FText::FromName(MigratedPropertyName));
		LegacyValueInfo->PromotionName = MigratedPropertyName;
		LegacyValueInfo->bIsDynamicProperty = true;
		LegacyValueInfo->ValueType = EMovieGraphValueType::Float;
		LegacyValueInfo->ValueTypeObject = nullptr;
		if (LegacyValuePin)
		{
			LegacyValuePin->Properties.Label = MigratedPropertyName;
		}
	}

#if WITH_EDITOR
	// The above migration handled the data model; now handle the graph-side changes
	if (GraphNode)
	{
		if (UEdGraphPin* LegacyNameEditorPin = GraphNode->FindPin(TEXT("Name"), EGPD_Input))
		{
			LegacyNameEditorPin->BreakAllPinLinks();
			GraphNode->Pins.Remove(LegacyNameEditorPin);
			LegacyNameEditorPin->MarkAsGarbage();
		}

		if (UEdGraphPin* LegacyValueEditorPin = GraphNode->FindPin(TEXT("Value"), EGPD_Input))
		{
			if (!bShouldMigrateLegacyEntry || !bCanExposeMigratedEntry)
			{
				LegacyValueEditorPin->BreakAllPinLinks();
				GraphNode->Pins.Remove(LegacyValueEditorPin);
				LegacyValueEditorPin->MarkAsGarbage();
			}
			else
			{
				LegacyValueEditorPin->PinName = MigratedPropertyName;
			}
		}
	}
#endif

	// ConsoleVariables is canonical after migration. Keeping the serialized values supports legacy readers while
	// clearing the toggles prevents the migrated pair from being applied a second time.
	bOverride_Name = false;
	bOverride_Value = false;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void UMovieGraphSetCVarValueNode::MigrateLegacyDynamicPropertyStorage()
{
	const FInstancedPropertyBag LegacyDynamicProperties = DynamicProperties;
	RefreshDynamicProperties();

	TSet<FName> MigratedNames;
	for (const FMoviePipelineConsoleVariableEntry& Entry : GetConsoleVariablesForEvaluation())
	{
		FName CVarName;
		if (!UE::MovieGraph::Private::TryMakeCVarFName(Entry.Name, CVarName) || MigratedNames.Contains(CVarName))
		{
			continue;
		}
		MigratedNames.Add(CVarName);

		const TOptional<FName> LegacyStorageName = UE::MovieGraph::Private::GetLegacyCVarPropertyStorageName(CVarName);
		if (!LegacyStorageName.IsSet())
		{
			continue;
		}

		const FName CompactStorageName = GetDynamicPropertyStorageName(CVarName);
		const TValueOrError<FString, EPropertyBagResult> LegacyValue =
			LegacyDynamicProperties.GetValueSerializedString(LegacyStorageName.GetValue());
		if (LegacyValue.IsValid())
		{
			DynamicProperties.SetValueSerializedString(CompactStorageName, LegacyValue.GetValue());
		}

		const FString LegacyOverrideName = FString(UE::MovieGraph::Private::OverridePropertyPrefix)
			+ LegacyStorageName.GetValue().ToString();
		if (LegacyOverrideName.Len() >= NAME_SIZE)
		{
			continue;
		}

		const TValueOrError<bool, EPropertyBagResult> LegacyOverride =
			LegacyDynamicProperties.GetValueBool(FName(LegacyOverrideName));
		if (LegacyOverride.IsValid())
		{
			DynamicProperties.SetValueBool(
				FName(FString(UE::MovieGraph::Private::OverridePropertyPrefix) + CompactStorageName.ToString()),
				LegacyOverride.GetValue());
		}
	}
}

void UMovieGraphSetCVarValueNode::RefreshDynamicProperties()
{
	UpdateDynamicProperties();
	UpdatePins();
}

void UMovieGraphSetCVarValueNode::RenameCVarPropertyStorageId(const FName OldName, const FName NewName)
{
	if (OldName == NewName)
	{
		return;
	}

	const uint64* OldId = CVarPropertyStorageIds.Find(OldName);
	if (!OldId)
	{
		return;
	}

	const uint64 IdToTransfer = *OldId;
	CVarPropertyStorageIds.Remove(OldName);
	if (!CVarPropertyStorageIds.Contains(NewName))
	{
		CVarPropertyStorageIds.Add(NewName, IdToTransfer);
	}
}

void UMovieGraphSetCVarValueNode::ReconcileConsoleVariableTypes()
{
	for (FMovieGraphPropertyInfo& Info : ExposedPropertyInfo)
	{
		if (!Info.bIsDynamicProperty)
		{
			continue;
		}

		const EMovieGraphValueType DesiredType = UE::MovieGraph::Private::GetMovieGraphValueType(GetDefaultEntryForCVar(Info.Name).ValueType);
		if (Info.ValueType == DesiredType)
		{
			continue;
		}

		if (UMovieGraphPin* Pin = GetInputPin(Info.Name))
		{
			Pin->BreakAllEdges();
		}

#if WITH_EDITOR
		if (GraphNode)
		{
			if (UEdGraphPin* EditorPin = GraphNode->FindPin(Info.Name, EGPD_Input))
			{
				EditorPin->BreakAllPinLinks();
			}
		}
#endif

		Info.ValueType = DesiredType;
		Info.ValueTypeObject = nullptr;
	}
}

#if WITH_EDITOR
FString UMovieGraphSetCVarValueNode::GetNodeInstanceNameForDisplay() const
{
	const TArray<FMoviePipelineConsoleVariableEntry> EffectiveValues = GetResolvedConsoleVariables();
	if (EffectiveValues.Num() == 1)
	{
		return EffectiveValues[0].Name;
	}
	if (EffectiveValues.Num() > 1)
	{
		return FString::Printf(TEXT("%d CVARs"), EffectiveValues.Num());
	}

	return FString();
}

void UMovieGraphSetCVarValueNode::RemoveExposedProperty(const FName PropertyName)
{
	if (UMovieGraphPin* Pin = GetInputPin(PropertyName))
	{
		Pin->BreakAllEdges();
	}
	ExposedPropertyInfo.RemoveAll([PropertyName](const FMovieGraphPropertyInfo& Info) { return Info.Name == PropertyName; });
}

void UMovieGraphSetCVarValueNode::RenameExposedProperty(const FName OldPropertyName, const FName NewPropertyName)
{
	FMovieGraphPropertyInfo* OldInfo = ExposedPropertyInfo.FindByPredicate([OldPropertyName](const FMovieGraphPropertyInfo& Info)
	{
		return Info.Name == OldPropertyName;
	});
	if (!OldInfo)
	{
		return;
	}

	const bool bDestinationIsExposed = ExposedPropertyInfo.ContainsByPredicate([NewPropertyName](const FMovieGraphPropertyInfo& Info)
	{
		return Info.Name == NewPropertyName;
	});
	if (bDestinationIsExposed)
	{
		// Coalescing exposed duplicates keeps the destination pin and intentionally drops the redundant source connection.
		RemoveExposedProperty(OldPropertyName);
		return;
	}

	OldInfo->Name = NewPropertyName;
	OldInfo->ContextMenuName = FText::Format(
		NSLOCTEXT("MovieGraphNodes", "SetCvarValueNode_ValuePromotionContextMenuName", "Value ({0})"), FText::FromName(NewPropertyName));
	OldInfo->PromotionName = NewPropertyName;

	if (UMovieGraphPin* Pin = GetInputPin(OldPropertyName))
	{
		Pin->Modify();
		Pin->Properties.Label = NewPropertyName;
	}

#if WITH_EDITOR
	if (GraphNode)
	{
		if (UEdGraphPin* EditorPin = GraphNode->FindPin(OldPropertyName, EGPD_Input))
		{
			EditorPin->Modify();
			EditorPin->PinName = NewPropertyName;
		}
	}
#endif
}

void UMovieGraphSetCVarValueNode::ReconcileConsoleVariableNames(const bool bAllowRenames)
{
	TArray<FString> CurrentNames;
	CurrentNames.Reserve(ConsoleVariables.Num());
	for (const FMoviePipelineConsoleVariableEntry& Entry : GetConsoleVariablesForEvaluation())
	{
		CurrentNames.Add(UE::MovieGraph::Private::GetNormalizedCVarName(Entry.Name));
	}

	TSet<FName> OldUniqueNames;
	TSet<FName> NewUniqueNames;
	for (const FString& CachedName : CachedConsoleVariableNames)
	{
		FName OldName;
		if (UE::MovieGraph::Private::TryMakeCVarFName(CachedName, OldName))
		{
			OldUniqueNames.Add(OldName);
		}
	}
	for (const FString& CurrentName : CurrentNames)
	{
		FName NewName;
		if (UE::MovieGraph::Private::TryMakeCVarFName(CurrentName, NewName))
		{
			NewUniqueNames.Add(NewName);
		}
	}

	// Pair index-aligned removed/added names as renames. This preserves the old pin object and its connection.
	const int32 CommonCount = bAllowRenames ? FMath::Min(CachedConsoleVariableNames.Num(), CurrentNames.Num()) : 0;
	TSet<FName> RenamedOldNames;
	for (int32 Index = 0; Index < CommonCount; ++Index)
	{
		FName OldName;
		FName NewName;
		if (!UE::MovieGraph::Private::TryMakeCVarFName(CachedConsoleVariableNames[Index], OldName)
			|| !UE::MovieGraph::Private::TryMakeCVarFName(CurrentNames[Index], NewName)
			|| OldName == NewName
			|| NewUniqueNames.Contains(OldName))
		{
			continue;
		}

		RenameCVarPropertyStorageId(OldName, NewName);
		RenameExposedProperty(OldName, NewName);
		RenamedOldNames.Add(OldName);
	}

	for (const FName OldName : OldUniqueNames)
	{
		if (!NewUniqueNames.Contains(OldName) && !RenamedOldNames.Contains(OldName))
		{
			CVarPropertyStorageIds.Remove(OldName);
			RemoveExposedProperty(OldName);
		}
	}
}

void UMovieGraphSetCVarValueNode::UpdateCachedConsoleVariableNames()
{
	CachedConsoleVariableNames.Reset(ConsoleVariables.Num());
	for (const FMoviePipelineConsoleVariableEntry& Entry : ConsoleVariables)
	{
		CachedConsoleVariableNames.Add(UE::MovieGraph::Private::GetNormalizedCVarName(Entry.Name));
	}
}

FText UMovieGraphSetCVarValueNode::GetNodeTitle(const bool bGetDescriptive) const
{
	static const FText SetCVarNodeName = NSLOCTEXT("MovieGraphNodes", "NodeName_SetCVar", "Set Console Variable");
	static const FText SetCVarNodeDescription = NSLOCTEXT("MovieGraphNodes", "NodeDescription_SetCVar", "Set Console Variable\n{0} ({1})");
	static const FText SetCVarNodeCountDescription = NSLOCTEXT("MovieGraphNodes", "NodeDescription_SetCVarCount", "Set Console Variable\n{0} CVARs");

	if (!bGetDescriptive)
	{
		return SetCVarNodeName;
	}

	const TArray<FMoviePipelineConsoleVariableEntry> EffectiveValues = GetResolvedConsoleVariables();

	if (EffectiveValues.Num() >= 2)
	{
		return FText::Format(SetCVarNodeCountDescription, FText::AsNumber(EffectiveValues.Num()));
	}

	if (EffectiveValues.Num() == 1)
	{
		const FMoviePipelineConsoleVariableEntry DisplayEntry = GetDefaultEntryForCVar(FName(EffectiveValues[0].Name));
		FString CVarValue = DisplayEntry.GetValueAsString();
		if (DisplayEntry.ValueType == EMoviePipelineConsoleVariableType::Float)
		{
			const FNumberFormattingOptions NumberFormattingOptions = FNumberFormattingOptions()
				.SetUseGrouping(false)
				.SetMinimumFractionalDigits(0)
				.SetMaximumFractionalDigits(4);
			CVarValue = FastDecimalFormat::NumberToString(
				DisplayEntry.Value, ExpressionParser::GetLocalizedNumberFormattingRules(), NumberFormattingOptions);
		}
		return FText::Format(SetCVarNodeDescription, FText::FromString(EffectiveValues[0].Name), FText::FromString(CVarValue));
	}

	return SetCVarNodeName;
}

FText UMovieGraphSetCVarValueNode::GetMenuCategory() const
{
	return NSLOCTEXT("MovieGraphNodes", "SetCVarGraphNode_Category", "Utility");
}

FText UMovieGraphSetCVarValueNode::GetKeywords() const
{
	return NSLOCTEXT("MovieGraphNodes", "SetCVarGraphNode_Keywords", "cvar console variable");
}

FLinearColor UMovieGraphSetCVarValueNode::GetNodeTitleColor() const
{
	return FLinearColor(0.04f, 0.22f, 0.36f);
}

FSlateIcon UMovieGraphSetCVarValueNode::GetIconAndTint(FLinearColor& OutColor) const
{
	static const FSlateIcon SetCVarValueIcon(FAppStyle::GetAppStyleSetName(), "MainFrame.BrowseCVars");
	OutColor = FLinearColor::White;
	return SetCVarValueIcon;
}

void UMovieGraphSetCVarValueNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.ChangeType == EPropertyChangeType::Interactive)
	{
		return;
	}

	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UMovieGraphSetCVarValueNode, ConsoleVariables))
	{
		const bool bNameWasEdited = PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(FMoviePipelineConsoleVariableEntry, Name);
		ReconcileConsoleVariableNames(bNameWasEdited);
		ReconcileConsoleVariableTypes();
		RefreshDynamicProperties();
		UpdateCachedConsoleVariableNames();
		OnNodeChangedDelegate.Broadcast(this);
	}
}

void UMovieGraphSetCVarValueNode::PostEditUndo()
{
	Super::PostEditUndo();
	ReconcileConsoleVariableTypes();
	RefreshDynamicProperties();
	UpdateCachedConsoleVariableNames();
	OnNodeChangedDelegate.Broadcast(this);
}
#endif // WITH_EDITOR
