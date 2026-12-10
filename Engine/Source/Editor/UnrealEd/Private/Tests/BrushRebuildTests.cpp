// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Builders/CubeBuilder.h"
#include "Components/BrushComponent.h"
#include "Engine/Brush.h"
#include "Engine/PostProcessVolume.h"
#include "Editor.h"
#include "Engine/Polys.h"
#include "Engine/TriggerVolume.h"
#include "Engine/World.h"
#include "Model.h"
#include "Misc/ScopeExit.h"
#include "PhysicsEngine/BodySetup.h"
#include "ScopedTransaction.h"
#include "Settings/LevelEditorMiscSettings.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBrushRebuildUndoTest, "System.Editor.UnrealEd.BrushRebuild.Undo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBrushRebuildUndoTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTEST_NOT_NULL(TEXT("Created world"), World);

	APostProcessVolume* Volume = World->SpawnActor<APostProcessVolume>();
	UTEST_NOT_NULL(TEXT("Created volume"), Volume);
	Volume->SetFlags(RF_Transactional);
	Volume->Settings.bOverride_ColorSaturation = true;
	Volume->Settings.ColorSaturation = FVector4(0.5, 0.6, 0.7, 1.0);
	Volume->Priority = 7.0f;

	UModel* Model = NewObject<UModel>(Volume, NAME_None, RF_Transactional);
	Model->Initialize(Volume);
	UBrushComponent* Component = Volume->GetBrushComponent();
	Component->Brush = Model;

	UCubeBuilder* Builder = NewObject<UCubeBuilder>();
	Builder->X = 100.0f;
	Builder->Y = 100.0f;
	Builder->Z = 100.0f;
	UEditorActorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();

	UTEST_TRUE(TEXT("Built initial volume"), Subsystem->RebuildBrush(Volume, Builder));
	TestTrue(TEXT("Template remains external"), Builder->GetOuter() != Volume);
	TestTrue(TEXT("Installed an actor-owned copy"), Volume->BrushBuilder != Builder && Volume->BrushBuilder->GetOuter() == Volume);
	TestEqual(TEXT("Template working geometry unchanged"), Builder->GetVertexCount(), 0);
	TestEqual(TEXT("Preserved volume priority"), Volume->Priority, 7.0f);
	TestTrue(TEXT("Preserved color grading override"), Volume->Settings.bOverride_ColorSaturation);
	TestEqual(TEXT("Preserved color grading"), Volume->Settings.ColorSaturation, FVector4(0.5, 0.6, 0.7, 1.0));

	UTEST_NOT_NULL(TEXT("Created polys"), Model->Polys.Get());
	UTEST_TRUE(TEXT("Created polygon geometry"), !Model->Polys->Element.IsEmpty());
	UTEST_NOT_NULL(TEXT("Created collision"), Component->BrushBodySetup.Get());
	UTEST_TRUE(TEXT("Created convex hull"), !Component->BrushBodySetup->AggGeom.ConvexElems.IsEmpty());

	UPackage* Package = Volume->GetPackage();
	Builder->X = 300.0f;
	Volume->SetHidden(true);
	Volume->bHiddenEdLayer = true;
	const FTransform OriginalTransform(FRotator(10, 20, 30), FVector(123, 234, 345), FVector(1.5, 2.0, 0.5));
	Volume->SetActorTransform(OriginalTransform);
	Volume->SetPivotOffset(FVector(11, 22, 33));
	Package->SetDirtyFlag(false);

	UTEST_TRUE(TEXT("Rebuilt geometry"), Subsystem->RebuildBrush(Volume, Builder));
	TestTrue(TEXT("Rebuild preserved hidden state"), Volume->IsHidden() && Volume->bHiddenEdLayer);
	TestTrue(TEXT("Rebuild preserved transform"), Volume->GetActorTransform().Equals(OriginalTransform));
	TestEqual(TEXT("Rebuild preserved pivot offset"), Volume->GetPivotOffset(), FVector(11, 22, 33));

	UTEST_TRUE(TEXT("Undid geometry"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo preserved hidden state"), Volume->IsHidden());
	TestTrue(TEXT("Undo preserved transform"), Volume->GetActorTransform().Equals(OriginalTransform));
	TestEqual(TEXT("Undo preserved pivot offset"), Volume->GetPivotOffset(), FVector(11, 22, 33));

	TestEqual(TEXT("Undo bounds"), Model->Bounds.BoxExtent.X, 50.0);
	UTEST_TRUE(TEXT("Undo retained a convex hull"), !Component->BrushBodySetup->AggGeom.ConvexElems.IsEmpty());
	TestTrue(TEXT("Undo collision matches geometry"), FMath::IsNearlyEqual(Component->BrushBodySetup->AggGeom.ConvexElems[0].ElemBox.GetExtent().X, 50.0, 0.01));
	TestFalse(TEXT("Undo restored clean package"), Package->IsDirty());

	UTEST_TRUE(TEXT("Redid geometry"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redo preserved hidden state"), Volume->IsHidden());

	TestEqual(TEXT("Redo bounds"), Model->Bounds.BoxExtent.X, 150.0);
	UTEST_TRUE(TEXT("Redo retained a convex hull"), !Component->BrushBodySetup->AggGeom.ConvexElems.IsEmpty());
	TestTrue(TEXT("Redo collision matches geometry"), FMath::IsNearlyEqual(Component->BrushBodySetup->AggGeom.ConvexElems[0].ElemBox.GetExtent().X, 150.0, 0.01));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBrushRebuildCallerTransactionTest, "System.Editor.UnrealEd.BrushRebuild.CallerTransaction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBrushRebuildCallerTransactionTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTEST_NOT_NULL(TEXT("Created world"), World);

	APostProcessVolume* Volume = World->SpawnActor<APostProcessVolume>();
	UTEST_NOT_NULL(TEXT("Created volume"), Volume);
	Volume->SetFlags(RF_Transactional);
	Volume->Priority = 7.0f;
	Volume->SetHidden(true);

	UModel* Model = NewObject<UModel>(Volume, NAME_None, RF_Transactional);
	Model->Initialize(Volume);
	Volume->GetBrushComponent()->Brush = Model;

	UCubeBuilder* Builder = NewObject<UCubeBuilder>();
	Builder->X = 300.0f;
	Builder->Y = 100.0f;
	Builder->Z = 100.0f;
	UEditorActorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
	UTEST_TRUE(TEXT("Built initial volume"), Subsystem->RebuildBrush(Volume, Builder));

	// The documented in-place workflow must restore both the builder parameters and geometry.
	UCubeBuilder* OwnedBuilder = CastChecked<UCubeBuilder>(Volume->BrushBuilder);
	{
		FScopedTransaction Transaction(NSLOCTEXT("BrushRebuildTests", "OwnedBuilder", "Edit owned builder"));
		OwnedBuilder->Modify();
		OwnedBuilder->X = 500.0f;

		UTEST_TRUE(TEXT("Rebuilt with owned builder"), Subsystem->RebuildBrush(Volume, OwnedBuilder));
	}

	UTEST_TRUE(TEXT("Undid owned builder edit"), GEditor->UndoTransaction());

	TestEqual(TEXT("Restored builder parameter"), OwnedBuilder->X, 300.0f);
	TestEqual(TEXT("Restored matching geometry"), Model->Bounds.BoxExtent.X, 150.0);

	// Without a caller transaction the parameter edit cannot be recorded, so the rebuild warns instead.
	if (GEditor->CanTransact())
	{
		AddExpectedMessage(TEXT("outside a transaction"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		OwnedBuilder->X = 700.0f;
		UTEST_TRUE(TEXT("Rebuilt with owned builder outside a transaction"), Subsystem->RebuildBrush(Volume, OwnedBuilder));
		TestEqual(TEXT("Rebuilt geometry outside a transaction"), Model->Bounds.BoxExtent.X, 350.0);
		UTEST_TRUE(TEXT("Undid rebuild outside a transaction"), GEditor->UndoTransaction());
		TestEqual(TEXT("Restored geometry outside a transaction"), Model->Bounds.BoxExtent.X, 150.0);
	}

	// A rejected rebuild must not cancel edits already made by the caller.
	// Layer visibility is transient and recomputed by the layer subsystem during undo.
	Volume->bHiddenEdLayer = true;
	{
		FScopedTransaction Transaction(NSLOCTEXT("BrushRebuildTests", "RejectedBuild", "Edit volume with rejected rebuild"));
		Volume->Modify();
		Volume->Priority = 9.0f;
		Builder->X = -1.0f;
		TestFalse(TEXT("Rejected build in caller transaction"), Subsystem->RebuildBrush(Volume, Builder));
		TestEqual(TEXT("Rejected build retained geometry"), Model->Bounds.BoxExtent.X, 150.0);
		TestTrue(TEXT("Rejected build retained visibility"), Volume->IsHidden() && Volume->bHiddenEdLayer);
	}
	UTEST_TRUE(TEXT("Undid caller transaction after rejected build"), GEditor->UndoTransaction());
	TestEqual(TEXT("Restored caller edit"), Volume->Priority, 7.0f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBrushRebuildScriptGuardsTest, "System.Editor.UnrealEd.BrushRebuild.ScriptGuards", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBrushRebuildScriptGuardsTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTEST_NOT_NULL(TEXT("Created world"), World);

	ABrush* Brush = World->GetDefaultBrush();
	UTEST_NOT_NULL(TEXT("Found builder brush"), Brush);

	UCubeBuilder* Builder = NewObject<UCubeBuilder>();
	UEditorActorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();

	UTEST_TRUE(TEXT("Script rebuilt brush"), Subsystem->RebuildBrush(Brush, Builder));

	// RaiseScriptError is a no-op for native calls; failures still preserve the caller's state.
	{
		TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, false);

		TestFalse(TEXT("Script rejected invalid actor"), Subsystem->RebuildBrush(nullptr, Builder));
		TestFalse(TEXT("Restored unattended state after invalid actor"), GIsRunningUnattendedScript);

		const float OriginalX = Builder->X;
		Builder->X = -1.0f;

		TestFalse(TEXT("Script rejected invalid parameters"), Subsystem->RebuildBrush(Brush, Builder));
		TestFalse(TEXT("Restored unattended state after rejected build"), GIsRunningUnattendedScript);

		Builder->X = OriginalX;
	}

	// Exercise the active-play guard without starting a PIE session in the automation runner.
	{
		TGuardValue<TObjectPtr<UWorld>> PlayWorldGuard(GEditor->PlayWorld, World);
		AddExpectedError(TEXT("The Editor is currently in a play mode."), EAutomationExpectedErrorFlags::Contains, 1);

		TestFalse(TEXT("Scripting remains blocked during play"), Subsystem->RebuildBrush(Brush, Builder));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBrushRebuildInvalidModelTest, "System.Editor.UnrealEd.BrushRebuild.InvalidModel", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBrushRebuildInvalidModelTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTEST_NOT_NULL(TEXT("Created world"), World);

	ATriggerVolume* Volume = World->SpawnActor<ATriggerVolume>();
	UTEST_NOT_NULL(TEXT("Created volume"), Volume);
	Volume->SetFlags(RF_Transactional);
	Volume->GetBrushComponent()->Brush = nullptr;
	Volume->SetHidden(true);

	// Invalid input is rejected by the API without touching the actor or builder.
	UCubeBuilder* Builder = NewObject<UCubeBuilder>();
	TestFalse(TEXT("Rejected missing model"), GEditor->GetEditorSubsystem<UEditorActorSubsystem>()->RebuildBrush(Volume, Builder));
	TestTrue(TEXT("Retained hidden state"), Volume->IsHidden());
	TestEqual(TEXT("Retained template working geometry"), Builder->GetVertexCount(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBrushRebuildDeferredBSPTest, "System.Editor.UnrealEd.BrushRebuild.DeferredBSP", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBrushRebuildDeferredBSPTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTEST_NOT_NULL(TEXT("Created world"), World);
	ULevelEditorMiscSettings* Settings = GetMutableDefault<ULevelEditorMiscSettings>();
	const bool bWasBSPAutoUpdate = Settings->bBSPAutoUpdate;
	Settings->bBSPAutoUpdate = true;
	ON_SCOPE_EXIT
	{
		Settings->bBSPAutoUpdate = bWasBSPAutoUpdate;
	};
	GEditor->SelectNone(false, true);

	ABrush* Brush = World->SpawnActor<ABrush>();
	UTEST_NOT_NULL(TEXT("Created static brush"), Brush);
	Brush->SetFlags(RF_Transactional);
	Brush->BrushType = Brush_Add;
	UModel* BrushModel = NewObject<UModel>(Brush, NAME_None, RF_Transactional);
	BrushModel->Initialize(Brush);
	Brush->GetBrushComponent()->Brush = BrushModel;

	APostProcessVolume* Volume = World->SpawnActor<APostProcessVolume>();
	UTEST_NOT_NULL(TEXT("Created volume"), Volume);
	Volume->SetFlags(RF_Transactional);
	UModel* VolumeModel = NewObject<UModel>(Volume, NAME_None, RF_Transactional);
	VolumeModel->Initialize(Volume);
	Volume->GetBrushComponent()->Brush = VolumeModel;
	UTEST_FALSE(TEXT("Volume does not rebuild static BSP through property changes"), Volume->IsStaticBrush());

	UCubeBuilder* Builder = NewObject<UCubeBuilder>();
	UEditorActorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
	UTEST_TRUE(TEXT("Deferred static brush rebuild"), Subsystem->RebuildBrush(Brush, Builder, EBrushBSPRebuild::Deferred));
	TestTrue(TEXT("Deferred BSP remains pending"), ABrush::NeedsRebuild());
	TestEqual(TEXT("Deferred rebuild leaves level BSP empty"), World->GetModel()->Nodes.Num(), 0);

	// An immediate volume rebuild must flush the preceding static brush even with no selection.
	UTEST_TRUE(TEXT("Finished batch with volume"), Subsystem->RebuildBrush(Volume, Builder));
	TestFalse(TEXT("Volume flushed deferred BSP"), ABrush::NeedsRebuild());
	TestTrue(TEXT("Static brush contributed level BSP"), World->GetModel()->Nodes.Num() > 0);

	UTEST_TRUE(TEXT("Deferred another static brush rebuild"), Subsystem->RebuildBrush(Brush, Builder, EBrushBSPRebuild::Deferred));
	const bool bWasBSPRegenerationSuppressed = ABrush::GetSuppressBSPRegeneration();
	ABrush::SetSuppressBSPRegeneration(true);
	const bool bRebuiltWhileSuppressed = Subsystem->RebuildBrush(Volume, Builder);
	TestTrue(TEXT("Preserved caller BSP suppression"), ABrush::GetSuppressBSPRegeneration());
	ABrush::SetSuppressBSPRegeneration(bWasBSPRegenerationSuppressed);
	TestTrue(TEXT("Rebuilt volume while BSP was suppressed"), bRebuiltWhileSuppressed);
	TestTrue(TEXT("Suppressed BSP remains pending"), ABrush::NeedsRebuild());
	UTEST_TRUE(TEXT("Flushed after restoring suppression"), Subsystem->RebuildBrush(Volume, Builder));
	TestFalse(TEXT("No pending BSP remains"), ABrush::NeedsRebuild());

	return true;
}

#endif // WITH_AUTOMATION_TESTS

