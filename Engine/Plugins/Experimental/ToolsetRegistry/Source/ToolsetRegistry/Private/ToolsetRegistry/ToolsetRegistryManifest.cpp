// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetRegistryManifest.h"

#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Templates/SharedPointer.h"

#include "ToolsetRegistry/FunctionLibraryToolset.h"
#include "ToolsetRegistry/Module.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetJsonSchema.h"
#include "ToolsetRegistry/ToolsetManifestPaths.h"
#include "ToolsetRegistry/ToolsetRegistry.h"

#if WITH_EDITOR
#include "Containers/StringView.h"
#include "Cooker/CookDependency.h"
#include "Cooker/CookDependencyContext.h"
#include "Cooker/CookEvents.h"
#include "Serialization/CompactBinary.h"
#include "Serialization/CompactBinaryWriter.h"
#include "ToolsetRegistry/ManifestBaker.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(ToolsetRegistryManifest)

namespace UE::ToolsetRegistry
{
	bool IsBakedParamNullable(const UFunction* OwningFunction, FName ParamName)
	{
		check(OwningFunction);
		const UClass* OwningClass = OwningFunction->GetOwnerClass();
		check(OwningClass);

		const FString ToolsetName = FFunctionLibraryToolset::GetToolsetClassName(OwningClass);
		check(!ToolsetName.IsEmpty());

		FToolsetRegistry* Registry = FToolsetRegistry::Get();
		check(Registry);

		const TSharedPtr<FToolset> Toolset = Registry->Find(ToolsetName);
		check(Toolset);

		// Subclasses of FToolset that dispatch UFunctions must override GetManifestEntry; the
		// reference converter's null check assumes a manifest-driven dispatch path.
		const FToolsetManifestEntry* Entry = Toolset->GetManifestEntry();
		check(Entry);

		const FToolsetToolManifestEntry* Tool = Entry->Tools.Find(OwningFunction->GetFName());
		check(Tool);
		return Tool->NullableParams.Contains(ParamName);
	}

	FName GetManifestModuleForClass(TNotNull<const UClass*> ToolsetClass)
	{
		const FString PackageName = ToolsetClass->GetPackage()->GetName();
		static const FString ScriptPrefix(TEXT("/Script/"));
		if (!PackageName.StartsWith(ScriptPrefix))
		{
			return NAME_None;
		}
		return FName(*PackageName.RightChop(ScriptPrefix.Len()));
	}

	void FilterEntryToRuntimeCallable(FToolsetManifestEntry& Entry, const FString& ToolsetName)
	{
		TSet<FString> SurvivingFullNames;
		for (auto It = Entry.Tools.CreateIterator(); It; ++It)
		{
			if (!It->Value.bRuntimeCallable)
			{
				It.RemoveCurrent();
				continue;
			}
			SurvivingFullNames.Add(
				FString::Printf(TEXT("%s.%s"), *ToolsetName, *It->Key.ToString()));
		}

		if (!ensureMsgf(!Entry.JsonSchema.IsEmpty(),
			TEXT("Entry for toolset '%s' has empty JsonSchema; skipping schema rewrite"),
			*ToolsetName))
		{
			return;
		}

		// Held by value: the Set below drops Entry's reference, and CatalogTools points into this tree.
		const TSharedPtr<FJsonObject> SchemaObject = Entry.JsonSchema.Get().GetJsonObject();
		const TArray<TSharedPtr<FJsonValue>>* CatalogTools = nullptr;
		if (!ensureMsgf(SchemaObject.IsValid() &&
				SchemaObject->TryGetArrayField(TEXT("tools"), CatalogTools),
			TEXT("Entry for toolset '%s' has malformed JsonSchema (missing 'tools' array); skipping schema rewrite"),
			*ToolsetName))
		{
			return;
		}

		TArray<TSharedPtr<FJsonValue>> Filtered;
		Filtered.Reserve(SurvivingFullNames.Num());
		for (const TSharedPtr<FJsonValue>& ToolValue : *CatalogTools)
		{
			const TSharedPtr<FJsonObject>* ToolObject = nullptr;
			FString CatalogName;
			if (ToolValue.IsValid() &&
				ToolValue->TryGetObject(ToolObject) &&
				(*ToolObject)->TryGetStringField(TEXT("name"), CatalogName) &&
				SurvivingFullNames.Contains(CatalogName))
			{
				Filtered.Add(ToolValue);
			}
		}
		// Copy rather than mutate: Entry is routinely a copy of the manifest asset's entry, and a
		// copy shares its schema, so editing in place would filter the asset's own catalog too.
		const TSharedRef<FJsonObject> FilteredSchema = MakeShared<FJsonObject>(*SchemaObject);
		FilteredSchema->SetArrayField(TEXT("tools"), Filtered);
		Entry.JsonSchema.Set(FToolsetJsonSchema(FilteredSchema));
	}
}

#if WITH_EDITOR
namespace UE::ToolsetRegistry::CookDependenciesPrivate
{
	constexpr int32 ManifestArgsVersion = 1;

	void HashString(UE::Cook::FCookDependencyContext& InOutContext, FStringView InValue)
	{
		const int32 Len = InValue.Len();
		InOutContext.Update(&Len, sizeof(Len));
		InOutContext.Update(InValue.GetData(), Len * sizeof(TCHAR));
	}

	// Hashes what BakeManifestForModule bakes from the toolset classes, their reflection metadata and the schema generator.
	void HashManifestForCook(FCbFieldViewIterator InArgs, UE::Cook::FCookDependencyContext& InOutContext)
	{
		FCbFieldViewIterator ArgField(InArgs);
		const int32 Version = (ArgField++).AsInt32();
		if (Version != ManifestArgsVersion)
		{
			InOutContext.LogError(FString::Printf(TEXT("Unsupported arguments version %d."), Version));
			return;
		}
		const FName ModuleName(FString((ArgField++).AsString()));

		const TArray<UClass*> ToolsetClasses = CollectToolsetClassesForModule(ModuleName);
		const int32 NumClasses = ToolsetClasses.Num();
		InOutContext.Update(&NumClasses, sizeof(NumClasses));
		for (UClass* ToolsetClass : ToolsetClasses)
		{
			const FToolsetManifestEntry Entry = BakeEntryForToolsetClass(ToolsetClass);
			FString EntryText;
			FToolsetManifestEntry::StaticStruct()->ExportText(EntryText, &Entry, nullptr, nullptr, PPF_None, nullptr);
			HashString(InOutContext, FFunctionLibraryToolset::GetToolsetClassName(ToolsetClass));
			HashString(InOutContext, EntryText);
		}
	}

	UE_COOK_DEPENDENCY_FUNCTION(ToolsetRegistryManifest, HashManifestForCook);
}

void UToolsetRegistryManifest::OnCookEvent(UE::Cook::ECookEvent CookEvent, UE::Cook::FCookEventContext& CookContext)
{
	Super::OnCookEvent(CookEvent, CookContext);
	if (CookEvent == UE::Cook::ECookEvent::PlatformCookDependencies && CookContext.IsCooking())
	{
		using namespace UE::ToolsetRegistry::CookDependenciesPrivate;

		FCbWriter Writer;
		Writer << ManifestArgsVersion;
		Writer.AddString(ModuleName.ToString());
		CookContext.AddLoadBuildDependency(UE::Cook::FCookDependency::Function(UE_COOK_DEPENDENCY_FUNCTION_CALL(ToolsetRegistryManifest), Writer.Save()));
	}
}
#endif // WITH_EDITOR
