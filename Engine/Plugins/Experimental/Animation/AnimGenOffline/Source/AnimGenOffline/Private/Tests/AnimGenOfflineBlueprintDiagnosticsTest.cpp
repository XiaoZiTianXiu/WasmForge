// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterSource.h"
#include "SAnimGenOfflineAddCharacterDialog.h"

#include "Components/ChildActorComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "IMessageLogListing.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "PreviewScene.h"
#include "Tests/AnimGenOfflineCharacterPlaybackFixtures.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGenOffline
{
	static UBlueprint* CreateCompilationTestBlueprint(UClass* ParentClass)
	{
		UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(ParentClass, GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), "CompilationDiagnosticsFixture"), BPTYPE_Normal);
		if (!Blueprint)
		{
			return nullptr;
		}
		Blueprint->ClearFlags(RF_Public | RF_Standalone);
		Blueprint->SetFlags(RF_Transient);
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		return Blueprint;
	}

	static UEdGraphNode* AddCompilationTestDiagnostic(UBlueprint& Blueprint)
	{
		UEdGraph* Graph = NewObject<UEdGraph>(&Blueprint, "DiagnosticGraph");
		UEdGraphNode* Node = NewObject<UEdGraphNode>(Graph, "DiagnosticNode");
		Node->bHasCompilerMessage = true;
		Node->ErrorType = EMessageSeverity::Error;
		Node->ErrorMsg = TEXT("The fixture variable must use Input scope.");
		Graph->Nodes.Add(Node);
		Blueprint.UbergraphPages.Add(Graph);
		Blueprint.Status = BS_Error;
		return Node;
	}

	// 1. Prepare healthy and faulty parent and child Blueprints with retained, missing, and cached compiler diagnostics.
	// 2. Verify construction rejection, precise errors, recovery, and that stale cached errors do not reject healthy sources.
	// 3. Clear compiler log messages and check a meshless actor remains unsupported.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineBlueprintCompilationDiagnosticsTest,
		"Animation.AnimGenOffline.Core.Character.Source.BlueprintCompilationDiagnostics",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineBlueprintCompilationDiagnosticsTest::RunTest(const FString& Parameters)
	{
		const TStrongObjectPtr<UBlueprint> BlueprintGuard(CreateCompilationTestBlueprint(AAnimGenOfflineCharacterTestActor::StaticClass()));
		UBlueprint* Blueprint = BlueprintGuard.Get();
		UClass* ActorClass = Blueprint ? Blueprint->GeneratedClass.Get() : nullptr;
		if (!Blueprint || !ActorClass || Blueprint->Status == BS_Error)
		{
			AddError(TEXT("Compilation diagnostics require a valid transient Blueprint fixture."));
			return false;
		}
		const TStrongObjectPtr<UBlueprint> DerivedGuard(CreateCompilationTestBlueprint(ActorClass));
		UBlueprint* DerivedBlueprint = DerivedGuard.Get();
		UClass* DerivedClass = DerivedBlueprint ? DerivedBlueprint->GeneratedClass.Get() : nullptr;
		if (!DerivedBlueprint || !DerivedClass || DerivedBlueprint->Status == BS_Error)
		{
			AddError(TEXT("Compilation diagnostics require a valid transient derived Blueprint fixture."));
			return false;
		}
		FPreviewScene PreviewScene{FPreviewScene::ConstructionValues().SetEditor(true).ShouldSimulatePhysics(false)};
		UWorld* World = PreviewScene.GetWorld();
		if (!World)
		{
			AddError(TEXT("Compilation diagnostics require a preview world."));
			return false;
		}
		AActor* LiveActor = World->SpawnActor<AActor>(ActorClass);
		AActor* RootActor = World->SpawnActor<AActor>();
		if (!LiveActor || !RootActor)
		{
			AddError(TEXT("Compilation diagnostics require live actor fixtures."));
			return false;
		}
		UChildActorComponent* ChildComponent = NewObject<UChildActorComponent>(RootActor, "ConfiguredChild");
		RootActor->AddInstanceComponent(ChildComponent);
		RootActor->SetRootComponent(ChildComponent);
		ChildComponent->SetChildActorClass(ActorClass);
		ChildComponent->RegisterComponent();
		if (!ChildComponent->GetChildActor())
		{
			AddError(TEXT("Compilation diagnostics require an instantiated child actor."));
			return false;
		}
		FAnimGenOfflineCharacterSettings Settings;
		Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		Settings.ActorClassPath = FSoftClassPath(ActorClass);
		FAnimGenOfflinePreparedCharacter Prepared;
		TestTrue(TEXT("Healthy Blueprint actor has discoverable skeletal mesh components"), Prepared.PrepareExisting(*LiveActor, Settings));
		TestEqual(TEXT("Healthy preparation has one mesh choice"), Prepared.GetMeshChoices().Num(), 1);
		const uint64 HealthyRevision = Prepared.GetPreparationRevision();
		UEdGraphNode* ErrorNode = AddCompilationTestDiagnostic(*Blueprint);
		Prepared.Refresh();
		TestTrue(TEXT("Compilation errors invalidate a previously ready character"), Prepared.GetState() == EAnimGenOfflinePreparationState::Failed);
		TestTrue(TEXT("Compilation errors clear previous mesh choices"), Prepared.GetMeshChoices().IsEmpty());
		const FString Diagnostic = Prepared.GetError().ToString();
		TestTrue(TEXT("Error identifies the faulty Blueprint"), Diagnostic.Contains(Blueprint->GetPathName()));
		TestTrue(TEXT("Error includes the graph context"), Diagnostic.Contains(TEXT("DiagnosticGraph")));
		TestTrue(TEXT("Error includes retained node detail"), Diagnostic.Contains(ErrorNode->ErrorMsg));
		TestTrue(TEXT("Error points to Compiler Results"), Diagnostic.Contains(TEXT("Compiler Results")));
		TestTrue(TEXT("Validation leaves the authoritative Blueprint error status unchanged"), Blueprint->Status == BS_Error);
		FAnimGenOfflinePreparedCharacter NewPreparation;
		TestFalse(TEXT("An erroneous Blueprint is rejected before actor construction"), NewPreparation.Prepare(Settings));
		TestNull(TEXT("Rejected Blueprint has no placeholder preview actor"), NewPreparation.GetActor());
		Settings.ActorClassPath = FSoftClassPath(DerivedClass);
		TestFalse(TEXT("A healthy child class cannot hide its parent's compile error"), NewPreparation.Prepare(Settings));
		TestTrue(TEXT("Inherited errors identify the parent Blueprint"), NewPreparation.GetError().ToString().Contains(Blueprint->GetPathName()));
		Settings.ActorClassPath = FSoftClassPath(AActor::StaticClass());
		TestFalse(TEXT("Configured child compile errors block live actor preparation"), NewPreparation.PrepareExisting(*RootActor, Settings));
		Blueprint->Status = BS_UpToDate;
		Prepared.Refresh();
		TestTrue(TEXT("Refresh recovers after Blueprint errors are repaired"), Prepared.GetState() == EAnimGenOfflinePreparationState::Ready);
		TestTrue(TEXT("Recovery clears the previous diagnostic"), Prepared.GetError().IsEmpty());
		TestEqual(TEXT("Recovery restores component choices"), Prepared.GetMeshChoices().Num(), 1);
		TestTrue(TEXT("Recovery advances preparation revision"), Prepared.GetPreparationRevision() > HealthyRevision);
		NewPreparation.Refresh();
		TestTrue(TEXT("Repaired child restores mesh inspection"), NewPreparation.GetState() == EAnimGenOfflinePreparationState::Ready);
		Blueprint->Status = BS_Error;
		ErrorNode->bHasCompilerMessage = false;
		const FScopedBlueprintMessageLog RegisteredCompilerLog(Blueprint);
		const TSharedRef<IMessageLogListing> CompilerLog = FCompilerResultsLog::GetBlueprintMessageLog(Blueprint);
		CompilerLog->ClearMessages();
		Settings.ActorClassPath = FSoftClassPath(ActorClass);
		TestFalse(TEXT("Unavailable retained detail still reports compilation failure"), NewPreparation.Prepare(Settings));
		TestTrue(TEXT("Missing diagnostic still gives a compile action"), NewPreparation.GetError().ToString().Contains(TEXT("compile it")));
		CompilerLog->AddMessage(FTokenizedMessage::Create(EMessageSeverity::Error, FText::FromString(TEXT("Cached fixture compiler error"))), false);
		TestFalse(TEXT("Cached compiler detail accompanies a known compile failure"), NewPreparation.Prepare(Settings));
		TestTrue(TEXT("Cached detail is explicitly labeled"), NewPreparation.GetError().ToString().Contains(TEXT("Cached compiler messages")));
		TestTrue(TEXT("Cached diagnostic text is preserved"), NewPreparation.GetError().ToString().Contains(TEXT("Cached fixture compiler error")));
		Blueprint->Status = BS_UpToDate;
		TestTrue(TEXT("Stale cached errors do not reject a healthy Blueprint"), NewPreparation.PrepareExisting(*LiveActor, Settings));
		TestTrue(TEXT("Healthy Blueprint does not display stale diagnostics"), NewPreparation.GetError().IsEmpty());
		CompilerLog->ClearMessages();
		FAnimGenOfflineCharacterSettings MeshlessSettings;
		MeshlessSettings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		MeshlessSettings.ActorClassPath = FSoftClassPath(AActor::StaticClass());
		TestFalse(TEXT("A genuinely meshless actor is unsupported"), NewPreparation.Prepare(MeshlessSettings));
		TestTrue(TEXT("Meshless error names the missing editor component setup"), NewPreparation.GetError().ToString().Contains(TEXT("No Skeletal Mesh components were created")));
		return true;
	}

	// 1. Select a Blueprint with a retained compile error, repair its status, and select it again.
	// 2. Verify readiness and issues UI diagnostics recover, component choices return, and errors remain advisory to Add.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineBlueprintCompilationDialogTest,
		"Animation.AnimGenOffline.Core.Character.Source.BlueprintCompilationDialog",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineBlueprintCompilationDialogTest::RunTest(const FString& Parameters)
	{
		const TStrongObjectPtr<UBlueprint> BlueprintGuard(CreateCompilationTestBlueprint(AAnimGenOfflineCharacterTestActor::StaticClass()));
		UBlueprint* Blueprint = BlueprintGuard.Get();
		UClass* ActorClass = Blueprint ? Blueprint->GeneratedClass.Get() : nullptr;
		if (!Blueprint || !ActorClass || Blueprint->Status == BS_Error)
		{
			AddError(TEXT("Compilation dialog requires a valid transient Blueprint fixture."));
			return false;
		}
		UEdGraphNode* ErrorNode = AddCompilationTestDiagnostic(*Blueprint);
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog).AsyncInitialize(true);
		Dialog->CancelInitialization();
		Dialog->bClosing = false;
		Dialog->bAsyncInitialization = false;
		Dialog->Options.bSetupLayeredControlRig = false;
		Dialog->Options.ForwardRetargeterPath.Reset();
		Dialog->Options.ReverseRetargeterPath.Reset();
		Dialog->Options.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		Dialog->Options.ActorClassPath = FSoftClassPath(ActorClass);
		Dialog->PrepareCharacterSource();
		const FString Issues = Dialog->GetCharacterValidationError().ToString();
		TestFalse(TEXT("The dialog is interactive during the validation check"), Dialog->bInitializing || Dialog->bClosing);
		TestFalse(TEXT("Compilation failure blocks the source readiness gate"), Dialog->IsCharacterSourceReady());
		TestTrue(TEXT("Selection exposes an error in the issues UI"), Issues.StartsWith(TEXT("Error:")));
		TestTrue(TEXT("Issues UI displays the exact retained compiler diagnostic"), Issues.Contains(ErrorNode->ErrorMsg));
		TestTrue(TEXT("Blueprint diagnostics do not gate the Add request"), Dialog->IsOkEnabled());
		Blueprint->Status = BS_UpToDate;
		Dialog->PrepareCharacterSource();
		TestFalse(TEXT("Recovery is not hidden by initialization"), Dialog->bInitializing || Dialog->bClosing);
		TestTrue(TEXT("Reselection prepares the repaired Blueprint"), Dialog->Options.PreparedCharacter && Dialog->Options.PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Ready);
		TestEqual(TEXT("A repaired Blueprint restores animation target choices"), Dialog->CharacterMeshChoices.Num(), 1);
		TestFalse(TEXT("Reselection removes stale compilation issues"), Dialog->GetCharacterValidationError().ToString().Contains(ErrorNode->ErrorMsg));
		return true;
	}
}

#endif
