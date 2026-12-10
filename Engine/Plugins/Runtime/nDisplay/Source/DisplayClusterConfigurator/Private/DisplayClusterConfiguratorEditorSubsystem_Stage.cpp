// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterScriptErrors.h"

#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Upscaler.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterRootActor.h"
#include "ScopedTransaction.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "DisplayClusterConfiguratorEditorSubsystem_Stage"

namespace UE::DisplayClusterConfigurator::StageConfig
{
	/** A config property path resolved on one config object tree. */
	struct FResolvedConfigPath
	{
		/** The config object (root config or one of its subobjects) whose member the path ends in. */
		UObject* Owner = nullptr;

		/** Properties from Owner's member property down to Property; a container element adds no entry. */
		TArray<FProperty*> Chain;

		/** The property (or container element property) the path ends at, and its value. */
		FProperty* Property = nullptr;
		void* Value = nullptr;
	};

	/** Recursion limit of the override walk; the config is far shallower. */
	static constexpr int32 MaxDepth = 32;

	/** Editor-only properties (Output Mapping layout, details panel state) don't affect rendering and aren't reported as overrides. */
	static bool IsComparedProperty(const FProperty* Property);

	/** Whether a property is compared and resolved: not transient, per-user config, deprecated or the export list. */
	static bool IsConfigDataProperty(const FProperty* Property)
	{
		return Property != nullptr
			&& !Property->HasAnyPropertyFlags(CPF_Transient | CPF_Config | CPF_Deprecated)
			&& Property->GetFName() != UDisplayClusterConfigurationData_Base::GetExportedObjectsMemberName();
	}

	/** A C++ property name compared to a path segment, which may be snake_case ("enable_inner_frustums" for bEnableInnerFrustums). */
	static bool DoesPropertyNameMatch(const FProperty* Property, const FString& Segment)
	{
		const FString Name = Property->GetName();
		if (Name.Equals(Segment, ESearchCase::IgnoreCase))
		{
			return true;
		}

		auto Normalize = [](FString InName, bool bStripBoolPrefix)
		{
			if (bStripBoolPrefix && InName.Len() > 1 && InName[0] == TCHAR('b') && FChar::IsUpper(InName[1]))
			{
				InName.RightChopInline(1);
			}

			InName.ReplaceInline(TEXT("_"), TEXT(""));
			return InName.ToLower();
		};

		const bool bIsBool = Property->IsA<FBoolProperty>();
		return Normalize(Name, bIsBool) == Normalize(Segment, false);
	}

	/** Splits "A.B[2].C" into A, B, 2, C. */
	static TArray<FString> SplitPath(const FString& Path)
	{
		FString Normalized = Path;
		Normalized.ReplaceInline(TEXT("["), TEXT("."));
		Normalized.ReplaceInline(TEXT("]"), TEXT(""));

		TArray<FString> Segments;
		Normalized.ParseIntoArray(Segments, TEXT("."), false);
		return Segments;
	}

	/** The text of a map key as a path segment: the string itself for FString and FName keys. */
	static FString GetMapKeyText(const FProperty* KeyProperty, const void* KeyValue)
	{
		if (CastField<FStrProperty>(KeyProperty))
		{
			return *static_cast<const FString*>(KeyValue);
		}

		if (CastField<FNameProperty>(KeyProperty))
		{
			return static_cast<const FName*>(KeyValue)->ToString();
		}

		FString KeyText;
		KeyProperty->ExportTextItem_Direct(KeyText, KeyValue, nullptr, nullptr, PPF_None);
		return KeyText;
	}

	/** The subobject of the config tree under Root that an object property value points to, or null. */
	static UObject* GetConfigSubobject(const FProperty* Property, const void* Value, const UObject* Root)
	{
		const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property);
		UObject* Object = ObjectProperty ? ObjectProperty->GetObjectPropertyValue(Value) : nullptr;
		return (Object && Root && Object->IsIn(Root)) ? Object : nullptr;
	}

	/**
	 * Resolves Path on the config tree under Root. Segments are property names (C++ or snake_case), map keys and array
	 * indices; object properties that point to subobjects of Root (Cluster, nodes, viewports) are followed.
	 * The path must end at a value, not at a subobject. On failure, OutError names the segment that failed.
	 */
	static bool ResolveConfigPath(UObject* Root, const FString& Path, FResolvedConfigPath& OutResolved, FString& OutError)
	{
		OutResolved = FResolvedConfigPath();

		const TArray<FString> Segments = SplitPath(Path);
		if (Root == nullptr || Segments.IsEmpty())
		{
			OutError = TEXT("the path is empty");
			return false;
		}

		UObject* Owner = Root;
		void* Container = Root;
		const UStruct* Struct = Root->GetClass();
		TArray<FProperty*> Chain;
		FProperty* Property = nullptr;
		void* Value = nullptr;

		for (const FString& Segment : Segments)
		{
			if (Segment.IsEmpty())
			{
				OutError = TEXT("it has an empty segment");
				return false;
			}

			// A subobject value: continue in the subobject
			if (Property != nullptr)
			{
				if (UObject* Subobject = GetConfigSubobject(Property, Value, Root))
				{
					Owner = Subobject;
					Container = Subobject;
					Struct = Subobject->GetClass();
					Chain.Reset();
					Property = nullptr;
					Value = nullptr;
				}
			}

			if (Property == nullptr || CastField<FStructProperty>(Property))
			{
				// A property of the current class or struct
				FProperty* FoundProperty = nullptr;
				for (TFieldIterator<FProperty> It(Struct); It; ++It)
				{
					if (IsConfigDataProperty(*It) && DoesPropertyNameMatch(*It, Segment))
					{
						FoundProperty = *It;
						break;
					}
				}

				if (FoundProperty == nullptr)
				{
					OutError = FString::Printf(TEXT("'%s' is not a property of %s"), *Segment, *Struct->GetName());
					return false;
				}

				Property = FoundProperty;
				Value = Property->ContainerPtrToValuePtr<void>(Container);
				Chain.Add(Property);
			}
			else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
			{
				FScriptArrayHelper ArrayHelper(ArrayProperty, Value);
				const int32 Index = Segment.IsNumeric() ? FCString::Atoi(*Segment) : INDEX_NONE;
				if (!ArrayHelper.IsValidIndex(Index))
				{
					OutError = FString::Printf(TEXT("'%s' is not an index of %s (%d elements)"), *Segment, *ArrayProperty->GetName(), ArrayHelper.Num());
					return false;
				}

				Property = ArrayProperty->Inner;
				Value = ArrayHelper.GetRawPtr(Index);
			}
			else if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
			{
				FScriptMapHelper MapHelper(MapProperty, Value);
				void* ElementValue = nullptr;
				for (int32 Index = 0; Index < MapHelper.GetMaxIndex(); ++Index)
				{
					if (MapHelper.IsValidIndex(Index) && GetMapKeyText(MapProperty->KeyProp, MapHelper.GetKeyPtr(Index)) == Segment)
					{
						ElementValue = MapHelper.GetValuePtr(Index);
						break;
					}
				}

				if (ElementValue == nullptr)
				{
					OutError = FString::Printf(TEXT("'%s' is not a key of %s"), *Segment, *MapProperty->GetName());
					return false;
				}

				Property = MapProperty->ValueProp;
				Value = ElementValue;
			}
			else
			{
				OutError = FString::Printf(TEXT("'%s' follows %s, which has no fields, keys or indices"), *Segment, *Property->GetName());
				return false;
			}

			// Descend into a struct value for the next segment
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				Container = Value;
				Struct = StructProperty->Struct;
			}
		}

		if (Property == nullptr || Value == nullptr)
		{
			OutError = TEXT("it doesn't name a property");
			return false;
		}

		// Copying a subobject pointer (or a container of them) would make the stage share the asset's objects.
		// Structs holding instanced media objects are copied shallowly, as the root actor's construction script does.
		const bool bIsSubobjectValue = GetConfigSubobject(Property, Value, Root) != nullptr
			|| Property->HasAnyPropertyFlags(CPF_InstancedReference)
			|| (!Property->IsA<FStructProperty>() && Property->HasAnyPropertyFlags(CPF_ContainsInstancedReference));
		if (bIsSubobjectValue || Chain.IsEmpty())
		{
			OutError = FString::Printf(TEXT("it ends at a config object, not a value; add the name of one of its properties"));
			return false;
		}

		OutResolved.Owner = Owner;
		OutResolved.Chain = MoveTemp(Chain);
		OutResolved.Property = Property;
		OutResolved.Value = Value;
		return true;
	}

	static bool IsComparedProperty(const FProperty* Property)
	{
		return IsConfigDataProperty(Property) && !Property->HasAnyPropertyFlags(CPF_EditorOnly);
	}

	/** Compares the values of Property in the stage (Instance) and asset (Archetype) config trees and adds differing paths. */
	static void CollectOverrides(const FProperty* Property, const void* InstanceValue, const void* ArchetypeValue,
		const UObject* InstanceRoot, const UObject* ArchetypeRoot, const FString& Path, int32 Depth, TArray<FString>& OutPaths);

	/** Adds the paths of the properties of Instance that differ from Archetype (both of the same class). */
	static void CollectObjectOverrides(const UObject* Instance, const UObject* Archetype,
		const UObject* InstanceRoot, const UObject* ArchetypeRoot, const FString& Prefix, int32 Depth, TArray<FString>& OutPaths)
	{
		if (Instance == nullptr || Archetype == nullptr || Instance->GetClass() != Archetype->GetClass() || Depth > MaxDepth)
		{
			return;
		}

		for (TFieldIterator<FProperty> It(Instance->GetClass()); It; ++It)
		{
			if (IsComparedProperty(*It))
			{
				CollectOverrides(*It, It->ContainerPtrToValuePtr<void>(Instance), It->ContainerPtrToValuePtr<void>(Archetype),
					InstanceRoot, ArchetypeRoot, Prefix + It->GetName(), Depth + 1, OutPaths);
			}
		}
	}

	static void CollectOverrides(const FProperty* Property, const void* InstanceValue, const void* ArchetypeValue,
		const UObject* InstanceRoot, const UObject* ArchetypeRoot, const FString& Path, int32 Depth, TArray<FString>& OutPaths)
	{
		if (Depth > MaxDepth)
		{
			return;
		}

		// The same object (e.g. media objects the construction script shares with the asset) is no override
		if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
		{
			if (ObjectProperty->GetObjectPropertyValue(InstanceValue) == ObjectProperty->GetObjectPropertyValue(ArchetypeValue))
			{
				return;
			}
		}

		// Subobjects (cluster, nodes, viewports): compare their properties
		const UObject* InstanceSubobject = GetConfigSubobject(Property, InstanceValue, InstanceRoot);
		const UObject* ArchetypeSubobject = GetConfigSubobject(Property, ArchetypeValue, ArchetypeRoot);
		if (InstanceSubobject || ArchetypeSubobject)
		{
			if (InstanceSubobject && ArchetypeSubobject && InstanceSubobject->GetClass() == ArchetypeSubobject->GetClass())
			{
				CollectObjectOverrides(InstanceSubobject, ArchetypeSubobject, InstanceRoot, ArchetypeRoot, Path + TEXT("."), Depth, OutPaths);
			}
			else
			{
				OutPaths.Add(Path);
			}
			return;
		}

		if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
		{
			// Compare elements by key when both maps have the same keys (node and viewport maps always do)
			FScriptMapHelper InstanceMap(MapProperty, InstanceValue);
			FScriptMapHelper ArchetypeMap(MapProperty, ArchetypeValue);

			TMap<FString, int32> ArchetypeIndices;
			for (int32 Index = 0; Index < ArchetypeMap.GetMaxIndex(); ++Index)
			{
				if (ArchetypeMap.IsValidIndex(Index))
				{
					ArchetypeIndices.Add(GetMapKeyText(MapProperty->KeyProp, ArchetypeMap.GetKeyPtr(Index)), Index);
				}
			}

			bool bSameKeys = InstanceMap.Num() == ArchetypeMap.Num();
			TArray<TPair<FString, TPair<int32, int32>>> Elements;
			for (int32 Index = 0; bSameKeys && Index < InstanceMap.GetMaxIndex(); ++Index)
			{
				if (InstanceMap.IsValidIndex(Index))
				{
					const FString Key = GetMapKeyText(MapProperty->KeyProp, InstanceMap.GetKeyPtr(Index));
					const int32* ArchetypeIndex = ArchetypeIndices.Find(Key);
					bSameKeys = ArchetypeIndex != nullptr;
					if (ArchetypeIndex)
					{
						Elements.Emplace(Key, TPair<int32, int32>(Index, *ArchetypeIndex));
					}
				}
			}

			if (!bSameKeys)
			{
				OutPaths.Add(Path);
				return;
			}

			for (const TPair<FString, TPair<int32, int32>>& Element : Elements)
			{
				CollectOverrides(MapProperty->ValueProp, InstanceMap.GetValuePtr(Element.Value.Key), ArchetypeMap.GetValuePtr(Element.Value.Value),
					InstanceRoot, ArchetypeRoot, Path + TEXT(".") + Element.Key, Depth + 1, OutPaths);
			}
			return;
		}

		if (Property->Identical(InstanceValue, ArchetypeValue, PPF_DeepComparison))
		{
			return;
		}

		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper InstanceArray(ArrayProperty, InstanceValue);
			FScriptArrayHelper ArchetypeArray(ArrayProperty, ArchetypeValue);
			if (InstanceArray.Num() != ArchetypeArray.Num() || !ArrayProperty->Inner->IsA<FStructProperty>())
			{
				OutPaths.Add(Path);
				return;
			}

			for (int32 Index = 0; Index < InstanceArray.Num(); ++Index)
			{
				CollectOverrides(ArrayProperty->Inner, InstanceArray.GetRawPtr(Index), ArchetypeArray.GetRawPtr(Index),
					InstanceRoot, ArchetypeRoot, FString::Printf(TEXT("%s[%d]"), *Path, Index), Depth + 1, OutPaths);
			}
			return;
		}

		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			// Report the differing fields, or the whole struct when every field differs (or none is reflected)
			TArray<FString> FieldPaths;
			int32 NumFields = 0;
			int32 NumDifferentFields = 0;
			for (TFieldIterator<FProperty> It(StructProperty->Struct); It; ++It)
			{
				if (!IsComparedProperty(*It))
				{
					continue;
				}

				++NumFields;
				const int32 NumPathsBefore = FieldPaths.Num();
				CollectOverrides(*It, It->ContainerPtrToValuePtr<void>(InstanceValue), It->ContainerPtrToValuePtr<void>(ArchetypeValue),
					InstanceRoot, ArchetypeRoot, Path + TEXT(".") + It->GetName(), Depth + 1, FieldPaths);
				NumDifferentFields += FieldPaths.Num() > NumPathsBefore ? 1 : 0;
			}

			// A difference only in fields that aren't compared (editor-only, transient) isn't an override
			if (NumFields == 0 || (NumFields > 1 && NumDifferentFields == NumFields))
			{
				OutPaths.Add(Path);
			}
			else
			{
				OutPaths.Append(FieldPaths);
			}
			return;
		}

		OutPaths.Add(Path);
	}

	/** The stage's config and its asset's config, or null with an error raised. */
	static bool GetStageAndAssetConfigs(const TCHAR* FunctionName, ADisplayClusterRootActor* RootActor, UDisplayClusterConfigurationData*& OutStageConfig, UDisplayClusterConfigurationData*& OutAssetConfig)
	{
		using UE::DisplayCluster::Script::RaiseError;

		OutStageConfig = nullptr;
		OutAssetConfig = nullptr;

		if (RootActor == nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: RootActor is null"), FunctionName));
			return false;
		}

		if (Cast<UDisplayClusterBlueprintGeneratedClass>(RootActor->GetClass()) == nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: %s is not an instance of an nDisplay asset"), FunctionName, *RootActor->GetName()));
			return false;
		}

		if (RootActor->IsTemplate())
		{
			RaiseError(FString::Printf(TEXT("%s: %s is the asset's default object, not a placed stage"), FunctionName, *RootActor->GetName()));
			return false;
		}

		OutStageConfig = RootActor->GetConfigData();
		OutAssetConfig = RootActor->GetDefaultConfigDataFromAsset();
		if (OutStageConfig == nullptr || OutAssetConfig == nullptr || OutStageConfig == OutAssetConfig)
		{
			RaiseError(FString::Printf(TEXT("%s: %s has no config of its own (recompile its nDisplay asset)"), FunctionName, *RootActor->GetName()));
			return false;
		}

		return true;
	}
}

TArray<FString> UDisplayClusterConfiguratorEditorSubsystem::GetStageConfigOverrides(ADisplayClusterRootActor* RootActor)
{
	using namespace UE::DisplayClusterConfigurator::StageConfig;

	UDisplayClusterConfigurationData* StageConfig = nullptr;
	UDisplayClusterConfigurationData* AssetConfig = nullptr;
	if (!GetStageAndAssetConfigs(TEXT("GetStageConfigOverrides"), RootActor, StageConfig, AssetConfig))
	{
		return {};
	}

	TArray<FString> Paths;
	CollectObjectOverrides(StageConfig, AssetConfig, StageConfig, AssetConfig, FString(), 0, Paths);
	return Paths;
}

void UDisplayClusterConfiguratorEditorSubsystem::ResetStageConfigToAsset(ADisplayClusterRootActor* RootActor, const TArray<FString>& PropertyPaths)
{
	using namespace UE::DisplayClusterConfigurator::StageConfig;
	using UE::DisplayCluster::Script::RaiseError;

	UDisplayClusterConfigurationData* StageConfig = nullptr;
	UDisplayClusterConfigurationData* AssetConfig = nullptr;
	if (!GetStageAndAssetConfigs(TEXT("ResetStageConfigToAsset"), RootActor, StageConfig, AssetConfig))
	{
		return;
	}

	if (PropertyPaths.IsEmpty())
	{
		RaiseError(TEXT("ResetStageConfigToAsset: PropertyPaths is empty"));
		return;
	}

	// Resolve every path on both sides before changing anything
	for (const FString& Path : PropertyPaths)
	{
		FResolvedConfigPath StagePath;
		FResolvedConfigPath AssetPath;
		FString Error;
		if (!ResolveConfigPath(StageConfig, Path, StagePath, Error))
		{
			RaiseError(FString::Printf(TEXT("ResetStageConfigToAsset: path '%s' doesn't resolve on the stage: %s"), *Path, *Error));
			return;
		}

		if (!ResolveConfigPath(AssetConfig, Path, AssetPath, Error))
		{
			RaiseError(FString::Printf(TEXT("ResetStageConfigToAsset: path '%s' doesn't resolve on the asset: %s"), *Path, *Error));
			return;
		}

		if (StagePath.Property != AssetPath.Property)
		{
			RaiseError(FString::Printf(TEXT("ResetStageConfigToAsset: path '%s' resolves to different properties on the stage and the asset"), *Path));
			return;
		}

	}

	FScopedTransaction Transaction(LOCTEXT("ResetStageConfigToAsset", "Reset Stage Config to Asset"), !GIsTransacting);

	for (const FString& Path : PropertyPaths)
	{
		// Resolve again: an earlier write (or its PostEditChange) may have reallocated container memory
		FResolvedConfigPath StagePath;
		FResolvedConfigPath AssetPath;
		FString Error;
		if (!ResolveConfigPath(StageConfig, Path, StagePath, Error) || !ResolveConfigPath(AssetConfig, Path, AssetPath, Error)
			|| StagePath.Owner == nullptr || StagePath.Property == nullptr || StagePath.Chain.IsEmpty() || StagePath.Property != AssetPath.Property)
		{
			continue;
		}

		FEditPropertyChain PropertyChain;
		for (FProperty* ChainProperty : StagePath.Chain)
		{
			PropertyChain.AddTail(ChainProperty);
		}
		PropertyChain.SetActiveMemberPropertyNode(StagePath.Chain[0]);
		PropertyChain.SetActivePropertyNode(StagePath.Chain.Last());

		StagePath.Owner->Modify();
		StagePath.Owner->PreEditChange(PropertyChain);

		StagePath.Property->CopyCompleteValue(StagePath.Value, AssetPath.Value);

		FPropertyChangedEvent ChangedEvent(StagePath.Chain.Last(), EPropertyChangeType::ValueSet);
		FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangedEvent);
		StagePath.Owner->PostEditChangeChainProperty(ChainEvent);
	}
}

TArray<FName> UDisplayClusterConfiguratorEditorSubsystem::GetUpscalerMethods()
{
	TArray<FName> Methods;
	FDisplayClusterConfigurationUpscalerSettings::ForEachUpscalingMethod([&Methods](const FName& InName, const FText& InDisplayName, const FText& InTooltip)
	{
		Methods.Add(InName);
	});

	return Methods;
}

namespace UE::DisplayClusterConfigurator::UpscalerOverrides
{
	/** The parameter names of an upscaler settings bag, for error messages. */
	static FString JoinParameterNames(const FInstancedPropertyBag& EditingData)
	{
		TArray<FString> Names;
		if (const UPropertyBag* BagStruct = EditingData.GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
			{
				Names.Add(Desc.Name.ToString());
			}
		}

		return Names.IsEmpty() ? FString(TEXT("none")) : FString::Join(Names, TEXT(", "));
	}

	/** The chain from a viewport down to its upscaler override list, as the details panel reports an override change. */
	static bool BuildOverridesChain(FEditPropertyChain& OutChain)
	{
		FProperty* RenderSettingsProperty = FindFProperty<FProperty>(UDisplayClusterConfigurationViewport::StaticClass(),
			GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationViewport, RenderSettings));
		FProperty* UpscalerSettingsProperty = FindFProperty<FProperty>(FDisplayClusterConfigurationViewport_RenderSettings::StaticStruct(),
			GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationViewport_RenderSettings, UpscalerSettings));
		FProperty* OverridesProperty = FindFProperty<FProperty>(FDisplayClusterConfigurationUpscalerSettings::StaticStruct(),
			GET_MEMBER_NAME_CHECKED(FDisplayClusterConfigurationUpscalerSettings, ParameterOverrideGuids));
		if (RenderSettingsProperty == nullptr || UpscalerSettingsProperty == nullptr || OverridesProperty == nullptr)
		{
			return false;
		}

		OutChain.AddHead(RenderSettingsProperty);
		OutChain.AddTail(UpscalerSettingsProperty);
		OutChain.AddTail(OverridesProperty);
		OutChain.SetActiveMemberPropertyNode(RenderSettingsProperty);
		OutChain.SetActivePropertyNode(OverridesProperty);
		return true;
	}
}

TArray<FName> UDisplayClusterConfiguratorEditorSubsystem::GetUpscalerParameterOverrides(UDisplayClusterConfigurationViewport* Viewport)
{
	TArray<FName> ParameterNames;
	if (Viewport == nullptr)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("GetUpscalerParameterOverrides: Viewport is null"));
		return ParameterNames;
	}

	// IDs left over from another upscaling method match no parameter and aren't reported
	const FDisplayClusterConfigurationUpscalerSettings& UpscalerSettings = Viewport->RenderSettings.UpscalerSettings;
	for (const FGuid& ParameterId : UpscalerSettings.ParameterOverrideGuids)
	{
		if (const FPropertyBagPropertyDesc* ParameterDesc = UpscalerSettings.EditingData.FindPropertyDescByID(ParameterId))
		{
			ParameterNames.Add(ParameterDesc->Name);
		}
	}

	return ParameterNames;
}

void UDisplayClusterConfiguratorEditorSubsystem::SetUpscalerParameterOverride(UDisplayClusterConfigurationViewport* Viewport, FName ParameterName, bool bOverride)
{
	using namespace UE::DisplayClusterConfigurator::UpscalerOverrides;
	using UE::DisplayCluster::Script::RaiseError;

	if (Viewport == nullptr)
	{
		RaiseError(TEXT("SetUpscalerParameterOverride: Viewport is null"));
		return;
	}

	const UDisplayClusterConfigurationData* Config = Viewport->GetTypedOuter<UDisplayClusterConfigurationData>();
	if (Config == nullptr)
	{
		RaiseError(FString::Printf(TEXT("SetUpscalerParameterOverride: %s isn't part of an nDisplay config"), *Viewport->GetPathName()));
		return;
	}

	FDisplayClusterConfigurationUpscalerSettings& UpscalerSettings = Viewport->RenderSettings.UpscalerSettings;
	const FPropertyBagPropertyDesc* ParameterDesc = UpscalerSettings.EditingData.FindPropertyDescByName(ParameterName);
	if (ParameterDesc == nullptr)
	{
		RaiseError(FString::Printf(TEXT("SetUpscalerParameterOverride: the upscaling method '%s' of viewport %s has no parameter '%s' (its parameters: %s)"),
			*UpscalerSettings.MethodName.ToString(), *Viewport->GetName(), *ParameterName.ToString(), *JoinParameterNames(UpscalerSettings.EditingData)));
		return;
	}

	const FGuid ParameterId = ParameterDesc->ID;
	if (UpscalerSettings.ParameterOverrideGuids.Contains(ParameterId) == bOverride)
	{
		return;
	}

	FEditPropertyChain PropertyChain;
	if (!BuildOverridesChain(PropertyChain))
	{
		RaiseError(TEXT("SetUpscalerParameterOverride: the upscaler settings properties weren't found"));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetUpscalerParameterOverride", "Set Upscaler Parameter Override"), !GIsTransacting);

	// PreEditChange calls Modify() and records the old value for the asset's placed stages
	Viewport->PreEditChange(PropertyChain);

	if (bOverride)
	{
		UpscalerSettings.ParameterOverrideGuids.AddUnique(ParameterId);
	}
	else
	{
		UpscalerSettings.ParameterOverrideGuids.Remove(ParameterId);

		// The parameter follows the stage again; the other overridden parameters keep their values
		const FDisplayClusterConfigurationUpscalerSettings& StageUpscalerSettings = Config->StageSettings.OuterViewportUpscalerSettings;
		if (StageUpscalerSettings.MethodName == UpscalerSettings.MethodName)
		{
			UpscalerSettings.EditingData.MigrateToNewBagInstanceWithOverrides(StageUpscalerSettings.EditingData, UpscalerSettings.ParameterOverrideGuids);
		}
	}

	FPropertyChangedEvent ChangedEvent(PropertyChain.GetActiveNode()->GetValue(), EPropertyChangeType::ValueSet);
	FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangedEvent);
	Viewport->PostEditChangeChainProperty(ChainEvent);
}

#undef LOCTEXT_NAMESPACE
