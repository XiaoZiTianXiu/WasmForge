// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslOps.h"
#include "BlueprintDslShared.h"
#include "BlueprintDslTestFixture.h"

#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Internationalization/StringTableRegistry.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "K2Node_DynamicCast.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

namespace BlueprintDslLocaleTest
{
	constexpr EAutomationTestFlags SpecFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;
}

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslLocaleTestScope
{

using namespace UE::GraphDsl::BlueprintDsl;

// Locale-independent type IDs, tested with injected translations.
BEGIN_DEFINE_SPEC(FBlueprintDslLocaleSpec, "GraphDsl.Blueprint.Locale", BlueprintDslLocaleTest::SpecFlags)
	// Injects a translation for one localization entry; call again with the source to restore.
	static void SetTranslation(const TCHAR* Namespace, const TCHAR* Key, const FString& Source, const FString& Translation)
	{
		FTextLocalizationResource Resource;
		Resource.AddEntry(Namespace, Key, Source, Translation, /*InPriority=*/0);
		FTextLocalizationManager::Get().UpdateFromLocalizationResource(Resource);
	}

	// Tests that inspect live nodes use this temporary Blueprint and clear RF_Standalone afterward.
	UBlueprint* MakeScratch()
	{
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("GraphDslLocaleBP"));
		UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
			AActor::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (Blueprint)
		{
			Blueprint->SetFlags(RF_Transient);
		}
		return Blueprint;
	}
END_DEFINE_SPEC(FBlueprintDslLocaleSpec)

void FBlueprintDslLocaleSpec::Define()
{
	BeforeAll([]()
	{
		LOCTABLE_NEW("DslLocaleTestTable", "DslLocaleTestTable");
		LOCTABLE_SETSTRING("DslLocaleTestTable", "Greeting", "Hello");
	});
	AfterAll([]() { FStringTableRegistry::Get().UnregisterStringTable(TEXT("DslLocaleTestTable")); });

	It(TEXT("reads string-table text by its table and key while the entry is localized"), [this]()
	{
		// A translated entry must not leak into the read, which names the entry rather than its text.
		BlueprintDslTest::FTempBlueprints Temps;
		ON_SCOPE_EXIT { Temps.Release(); };
		UBlueprint* Blueprint = Temps.Make(TEXT("DslLocale"), TEXT("LocTable"));
		if (!TestNotNull(TEXT("fixture"), Blueprint))
		{
			return;
		}
		const FString Doc = TEXT(
			"(event `DslText`\n"
			"  (`KismetSystemLibrary.PrintText` (loctable \"DslLocaleTestTable\" \"Greeting\")))\n");
		const FString Scope = BlueprintDslTest::EntryScope(TEXT("DslText"));
		const TValueOrError<UE::GraphDsl::FGraphDslResult, UE::GraphDsl::FGraphDslError> Write = BlueprintDslTest::WriteDoc(*Blueprint, Doc, Scope);
		if (!TestFalse(FString::Printf(TEXT("the write succeeds (%s)"), Write.HasError() ? *Write.GetError().FormatForModel() : TEXT("")), Write.HasError()))
		{
			return;
		}
		const FString Source = TEXT("Hello");
		SetTranslation(TEXT("DslLocaleTestTable"), TEXT("Greeting"), Source, TEXT("LOCTEST Hello"));
		ON_SCOPE_EXIT { SetTranslation(TEXT("DslLocaleTestTable"), TEXT("Greeting"), Source, Source); };
		TestTrue(TEXT("the injected translation resolves"),
			FText::FromStringTable(TEXT("DslLocaleTestTable"), TEXT("Greeting")).ToString().Contains(TEXT("LOCTEST"), ESearchCase::CaseSensitive));
		const TValueOrError<UE::GraphDsl::FGraphDslResult, UE::GraphDsl::FGraphDslError> Read = UE::GraphDsl::FGraphDslService::Get().Read(
			FBlueprintDslDomain::Get(), Blueprint->GetPathName(), Scope, /*bIncludePositions*/ false);
		if (TestFalse(TEXT("the read succeeds"), Read.HasError()))
		{
			TestEqual(TEXT("the read names the table entry"), Read.GetValue().Dsl, Doc);
		}
	});

	It(TEXT("keeps pin type ids English while the exec category is localized"), [this]()
	{
		// PinTypeDisplay drives exec classification, so a localized "Exec" must not leak.
		FBlueprintDslOps Ops;
		UBlueprint* Blueprint = MakeScratch();
		if (!TestNotNull(TEXT("scratch Blueprint"), Blueprint))
		{
			return;
		}
		ON_SCOPE_EXIT { Blueprint->ClearFlags(RF_Standalone); };
		const TArray<FBlueprintDslGraphInfo> Infos = Ops.GetGraphInfos(Blueprint);
		if (!TestTrue(TEXT("target graphs"), Infos.Num() > 0))
		{
			return;
		}
		const FBlueprintDslNodeResult Node = Ops.CreateNode(
			Infos[0].Graph, TEXT("KismetSystemLibrary.PrintString"), FIntPoint::ZeroValue);
		if (!TestTrue(FString::Printf(TEXT("node created (%s)"), *Node.Error), Node.bSuccess))
		{
			return;
		}
		const FString Source = TEXT("Exec");
		SetTranslation(TEXT("KismetSchema"), TEXT("Exec"), Source, TEXT("LOCTEST Exec"));
		ON_SCOPE_EXIT { SetTranslation(TEXT("KismetSchema"), TEXT("Exec"), Source, Source); };
		const FText Fresh = FText::AsLocalizable_Advanced(TEXT("KismetSchema"), TEXT("Exec"), *Source);
		TestTrue(TEXT("the injected translation resolves"),
			Fresh.ToString().Contains(TEXT("LOCTEST"), ESearchCase::CaseSensitive));
		bool bHasExec = false;
		for (const FBlueprintDslPinInfo& Pin : Ops.GetNodeInfo(Node.Node).InputPins)
		{
			bHasExec |= Pin.TypeId.Equals(TEXT("Exec"), ESearchCase::CaseSensitive);
		}
		TestTrue(TEXT("the exec pin type id stays English"), bHasExec);
	});

	It(TEXT("keeps variable type ids English while the Default category is localized"), [this]()
	{
		// The default variable category ships translated; the type id must read its source.
		FBlueprintDslOps Ops;
		UBlueprint* Blueprint = MakeScratch();
		if (!TestNotNull(TEXT("scratch Blueprint"), Blueprint))
		{
			return;
		}
		ON_SCOPE_EXIT { Blueprint->ClearFlags(RF_Standalone); };
		const TArray<FBlueprintDslGraphInfo> Infos = Ops.GetGraphInfos(Blueprint);
		if (!TestTrue(TEXT("target graphs"), Infos.Num() > 0))
		{
			return;
		}
		FEdGraphPinType BoolType;
		BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
		if (!TestTrue(TEXT("member variable added"),
			FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("LocaleVar"), BoolType)))
		{
			return;
		}
		const FBlueprintDslNodeResult Node = Ops.CreateNode(
			Infos[0].Graph, TEXT("self.LocaleVar"), FIntPoint::ZeroValue);
		if (!TestTrue(FString::Printf(TEXT("getter created (%s)"), *Node.Error), Node.bSuccess))
		{
			return;
		}
		const FString Source = TEXT("Default");
		SetTranslation(TEXT("KismetSchema"), TEXT("Default"), Source, TEXT("LOCTEST Default"));
		ON_SCOPE_EXIT { SetTranslation(TEXT("KismetSchema"), TEXT("Default"), Source, Source); };
		const FText Fresh = FText::AsLocalizable_Advanced(TEXT("KismetSchema"), TEXT("Default"), *Source);
		TestTrue(TEXT("the injected translation resolves"),
			Fresh.ToString().Contains(TEXT("LOCTEST"), ESearchCase::CaseSensitive));
		TestEqual(TEXT("the getter's type id keeps the English category"),
			Ops.GetNodeInfo(Node.Node).TypeId, FString(TEXT("self.LocaleVar")));
	});

	It(TEXT("names a cast's result pin in English while the target class name is localized"), [this]()
	{
		// The engine names the pin from the translated class name, so the read must rebuild it.
		FBlueprintDslOps Ops;
		UBlueprint* Blueprint = MakeScratch();
		if (!TestNotNull(TEXT("scratch Blueprint"), Blueprint))
		{
			return;
		}
		ON_SCOPE_EXIT { Blueprint->ClearFlags(RF_Standalone); };
		const TArray<FBlueprintDslGraphInfo> Infos = Ops.GetGraphInfos(Blueprint);
		if (!TestTrue(TEXT("target graphs"), Infos.Num() > 0))
		{
			return;
		}
		const FString Source = APawn::StaticClass()->GetDisplayNameText().BuildSourceString();
		const FString Key = APawn::StaticClass()->GetFullGroupName(false);
		// Restore the current language's name, so a run in another language keeps its translation.
		const FString Previous = APawn::StaticClass()->GetDisplayNameText().ToString();
		SetTranslation(TEXT("UObjectDisplayNames"), *Key, Source, TEXT("LOCTEST Pawn"));
		ON_SCOPE_EXIT { SetTranslation(TEXT("UObjectDisplayNames"), *Key, Source, Previous); };
		TestTrue(TEXT("the injected translation resolves"),
			APawn::StaticClass()->GetDisplayNameText().ToString().Contains(TEXT("LOCTEST"), ESearchCase::CaseSensitive));
		// Placed after the translation, so the engine's pin name carries it.
		FGraphNodeCreator<UK2Node_DynamicCast> Creator(*Infos[0].Graph);
		UK2Node_DynamicCast* CastNode = Creator.CreateNode();
		CastNode->TargetType = APawn::StaticClass();
		Creator.Finalize();
		const UEdGraphPin* Result = CastNode->GetCastResultPin();
		if (!TestNotNull(TEXT("the cast has a result pin"), Result))
		{
			return;
		}
		TestTrue(TEXT("the engine's pin name is localized"),
			Result->PinName.ToString().Contains(TEXT("LOCTEST"), ESearchCase::CaseSensitive));
		TArray<FString> Names;
		for (const FBlueprintDslPinInfo& Pin : Ops.GetNodeInfo(CastNode).OutputPins)
		{
			Names.Add(Pin.Name);
		}
		TestTrue(FString::Printf(TEXT("the read names it AsPawn (got: %s)"), *FString::Join(Names, TEXT(", "))),
			Names.Contains(TEXT("AsPawn")));
	});

}
} // namespace BlueprintDslLocaleTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
