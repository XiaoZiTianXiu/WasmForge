// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDomain.h"
#include "BlueprintDslDomainInternal.h"
#include "BlueprintDslErrorCodes.h"
#include "BlueprintDslOps.h"
#include "BlueprintDslTestBlueprint.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/Actor.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "K2Node_FunctionEntry.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"

namespace BlueprintDslAnimBlueprintTestScope
{
	using namespace UE::GraphDsl;
	using namespace UE::GraphDsl::BlueprintDsl;

	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	struct FAnimBlueprintFixture : TestKit::TGraphDslAssetFixture<UAnimBlueprint>
	{
		explicit FAnimBlueprintFixture(const FString& PackageName)
			: TGraphDslAssetFixture<UAnimBlueprint>(*PackageName, TEXT("ABP_BlueprintDomainTest"),
				[](UPackage* OuterPackage, const TCHAR* Name)
				{
					UAnimBlueprint* Blueprint = CastChecked<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(
						UAnimInstance::StaticClass(), OuterPackage, FName(Name), BPTYPE_Normal,
						UAnimBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()));
					Blueprint->bIsTemplate = true;
					Blueprint->TargetSkeleton = nullptr;
					return Blueprint;
				})
		{
			Package->ClearFlags(RF_Transient);
		}
	};

	FString ErrorText(const TValueOrError<FGraphDslResult, FGraphDslError>& Result)
	{
		return Result.HasError() ? Result.GetError().FormatForModel() : FString();
	}

	TArray<FString> GraphNames(UObject* Asset)
	{
		TArray<FString> Names;
		for (const FBlueprintDslGraphInfo& Info : NativeOps().GetGraphInfos(Asset))
		{
			Names.Add(Info.Name);
		}
		return Names;
	}

	// A graph that the Blueprint holds as an event page, with a schema that is not exactly the Blueprint schema.
	UEdGraph* AddPageWithSchema(UBlueprint& Blueprint, const TCHAR* Name, TSubclassOf<UEdGraphSchema> Schema)
	{
		UEdGraph* Page = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, FName(Name), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		if (Page)
		{
			Page->Schema = Schema;
			Blueprint.UbergraphPages.Add(Page);
		}
		return Page;
	}
}

BEGIN_DEFINE_SPEC(FBlueprintDslAnimBlueprintSpec, "GraphDsl.Blueprint.AnimBlueprint", BlueprintDslAnimBlueprintTestScope::SpecFlags)
	TUniquePtr<BlueprintDslAnimBlueprintTestScope::FAnimBlueprintFixture> Fixture;
END_DEFINE_SPEC(FBlueprintDslAnimBlueprintSpec)

void FBlueprintDslAnimBlueprintSpec::Define()
{
	using namespace BlueprintDslAnimBlueprintTestScope;

	BeforeEach([this]()
	{
		Fixture = MakeUnique<FAnimBlueprintFixture>(FString::Printf(TEXT("/Temp/BlueprintDslAnimTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	});
	AfterEach([this]()
	{
		if (Fixture.IsValid())
		{
			FGraphDslService::Get().GetSessionManager().InvalidateAsset(Fixture->Path);
			if (Fixture->Asset)
			{
				Fixture->Asset->ClearFlags(RF_Standalone);
			}
			if (Fixture->Package)
			{
				Fixture->Package->SetFlags(RF_Transient);
			}
		}
		Fixture.Reset();
	});

	It("reads an Animation Blueprint", [this]()
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(BlueprintDsl::FBlueprintDslDomain::Get(), Fixture->Path, FString(), false);
		TestFalse(*FString::Printf(TEXT("the asset reads (%s)"), *ErrorText(Read)), Read.HasError());
	});

	It("lists the event graph and a function graph of an Animation Blueprint", [this]()
	{
		UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(Fixture->Asset, TEXT("AbpHelper"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		if (!TestNotNull(TEXT("the function graph"), Function))
		{
			return;
		}
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Fixture->Asset, Function, /*bIsUserCreated*/ true, nullptr);

		const TArray<FString> Names = GraphNames(Fixture->Asset);
		TestTrue(TEXT("the event graph is listed"), Names.Contains(UEdGraphSchema_K2::GN_EventGraph.ToString()));
		TestTrue(TEXT("the function graph is listed"), Names.Contains(TEXT("AbpHelper")));
	});

	It("refuses to delete a function of an Animation Blueprint", [this]()
	{
		UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(Fixture->Asset, TEXT("AbpDeleted"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		if (!TestNotNull(TEXT("the function graph"), Function))
		{
			return;
		}
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Fixture->Asset, Function, /*bIsUserCreated*/ true, nullptr);
		FGraphDslError Error;
		TestTrue(TEXT("the delete is refused"), BlueprintDsl::FBlueprintDslDomain::Get().DeleteEntry(Fixture->Asset, FString(), TEXT("fn"), TEXT("AbpDeleted"), Error) == EGraphDslDeleteEntry::Failed);
		TestTrue(TEXT("with the graph-delete-failed code"), !Error.Items.IsEmpty() && Error.Items[0].ErrorCode == FName(BlueprintDsl::ErrorCodes::GraphDeleteFailed));
		TestTrue(TEXT("and the function is still listed"), GraphNames(Fixture->Asset).Contains(TEXT("AbpDeleted")));
	});

	It("refuses to change the signature of a function of an Animation Blueprint", [this]()
	{
		UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(Fixture->Asset, TEXT("AbpSignature"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		if (!TestNotNull(TEXT("the function graph"), Function))
		{
			return;
		}
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Fixture->Asset, Function, /*bIsUserCreated*/ true, nullptr);
		TArray<UK2Node_FunctionEntry*> Entries;
		Function->GetNodesOfClass(Entries);
		if (!TestEqual(TEXT("the function has one entry"), Entries.Num(), 1))
		{
			return;
		}

		TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(BlueprintDsl::FBlueprintDslDomain::Get(), Fixture->Path,
			TEXT("(fn `AbpSignature`\n  (params (Count :type \"Integer\")))\n"), TEXT("AbpSignature"));
		if (TestTrue(TEXT("the write is refused"), Write.HasError()))
		{
			TestTrue(*FString::Printf(TEXT("with the signature-edit-failed code (%s)"), *ErrorText(Write)),
				TestKit::HasErrorCode(Write.GetError().FormatForModel(), BlueprintDsl::ErrorCodes::SignatureEditFailed));
		}
		TestTrue(TEXT("and no parameter was added"), Entries[0]->UserDefinedPins.IsEmpty());

		Write = FGraphDslService::Get().Write(BlueprintDsl::FBlueprintDslDomain::Get(), Fixture->Path, TEXT("(fn `AbpSignature`)\n"), TEXT("AbpSignature"));
		TestFalse(*FString::Printf(TEXT("a write that leaves the signature alone goes through (%s)"), *ErrorText(Write)), Write.HasError());
	});

	It("skips graphs of an Animation Blueprint whose schema is not the Blueprint schema", [this]()
	{
		// A graph with no schema counts as one that is not the Blueprint schema.
		UEdGraph* NoSchemaPage = AddPageWithSchema(*Fixture->Asset, TEXT("NoSchemaPage"), nullptr);
		UEdGraph* PlainPage = AddPageWithSchema(*Fixture->Asset, TEXT("PlainPage"), UEdGraphSchema_K2::StaticClass());
		if (!TestTrue(TEXT("the pages are made"), NoSchemaPage != nullptr && PlainPage != nullptr))
		{
			return;
		}

		const TArray<FString> Names = GraphNames(Fixture->Asset);
		TestTrue(TEXT("a page with the Blueprint schema is listed"), Names.Contains(TEXT("PlainPage")));
		TestFalse(TEXT("a page with no schema is skipped"), Names.Contains(TEXT("NoSchemaPage")));

		// A class that derives from the Blueprint schema is not the Blueprint schema either. The animation schema is one when its module is loaded.
		UClass* DerivedSchema = FindObject<UClass>(nullptr, TEXT("/Script/AnimGraph.AnimationGraphSchema"));
		if (DerivedSchema != nullptr && TestTrue(TEXT("the animation schema derives from the Blueprint schema"), DerivedSchema->IsChildOf(UEdGraphSchema_K2::StaticClass())))
		{
			UEdGraph* DerivedPage = AddPageWithSchema(*Fixture->Asset, TEXT("DerivedSchemaPage"), DerivedSchema);
			if (TestNotNull(TEXT("the derived-schema page"), DerivedPage))
			{
				TestFalse(TEXT("a page with a class derived from the Blueprint schema is skipped"), GraphNames(Fixture->Asset).Contains(TEXT("DerivedSchemaPage")));
			}
		}
		else
		{
			AddInfo(TEXT("The animation schema class is not loaded, so the derived-schema case did not run."));
		}
	});

	It("refuses an asset that is not a Blueprint", [this]()
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(BlueprintDsl::FBlueprintDslDomain::Get(), TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"), FString(), false);
		if (TestTrue(TEXT("a material is refused"), Read.HasError()))
		{
			TestTrue(*FString::Printf(TEXT("with the wrong-asset-class code (%s)"), *ErrorText(Read)),
				TestKit::HasErrorCode(Read.GetError().FormatForModel(), BlueprintDsl::ErrorCodes::WrongAssetClass));
		}
	});

	It("refuses a Blueprint class that is not listed and accepts an Animation Blueprint", [this]()
	{
		UBlueprintDslUnlistedTestBlueprint* Unlisted = NewObject<UBlueprintDslUnlistedTestBlueprint>(GetTransientPackage(), NAME_None, RF_Transient);
		if (!TestNotNull(TEXT("the unlisted Blueprint"), Unlisted))
		{
			return;
		}
		FGraphDslError Error;
		TestNull(TEXT("it is refused"), RequireBlueprint(Unlisted, Error));
		if (TestEqual(TEXT("with one error item"), Error.Items.Num(), 1))
		{
			TestEqual(TEXT("with the unsupported-asset-class code"), Error.Items[0].ErrorCode, FName(BlueprintDsl::ErrorCodes::UnsupportedAssetClass));
		}
		TestEqual(TEXT("and it has no graphs to list"), NativeOps().GetGraphInfos(Unlisted).Num(), 0);

		FGraphDslError AnimError;
		TestNotNull(TEXT("an Animation Blueprint is accepted"), RequireBlueprint(Fixture->Asset, AnimError));
		TestTrue(TEXT("with no error"), AnimError.Items.IsEmpty());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
