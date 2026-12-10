// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ActorEditorUtils.h"
#include "Bindings/MovieSceneSpawnableBinding.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Internationalization/Internationalization.h"
#include "ISequencer.h"
#include "IUniversalObjectLocatorEditorModule.h"
#include "LevelEditorSequencerIntegration.h"
#include "LevelSequence.h"
#include "Math/Transform.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "Misc/StringBuilder.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneSpawnable.h"
#include "RHIGlobals.h"
#include "Selection.h"
#include "SequencerUtilities.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Templates/Function.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UniversalObjectLocator.h"
#include "UniversalObjectLocatorEditor.h"
#include "UniversalObjectLocatorStringParams.h"
#include "UObject/UObjectIterator.h"

#include "UnrealCanvasSpatialAnnotationActor.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationEditorSubsystem.h"
#include "UnrealCanvasSpatialAnnotationLabels.h"
#include "UnrealCanvasSpatialAnnotationOps.h"
#include "UnrealCanvasSpatialAnnotationsSettings.h"
#include "UnrealCanvasSpatialAnnotationTargetActor.h"
#include "UnrealCanvasProxyTypes.h"
#include "SceneCaptureService.h"
#include "Materials/MaterialInterface.h"

namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasSpatialAnnotationEditorSubsystem>() : nullptr;
	}

	/** Runs Call in a script frame, where RaiseScriptError reports as it does from Python or MCP, and returns what it raised. */
	FString CaptureErrors(TFunctionRef<void()> Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext([&Call]() { Call(); });
		return Capture.GetCapturedMessage();
	}

	/**
	 * Makes new annotations scratch work, and puts back every setting, display state and selection a test may change.
	 * Removes what the test created, then restores the level's dirty flag: persisting and removing a persisted
	 * annotation both dirty it.
	 * The test's undo steps never reach the user's undo history.
	 */
	class FScratchScope
	{
	public:
		FScratchScope()
			: Settings(*GetMutableDefault<UUnrealCanvasSpatialAnnotationsSettings>())
			, SavedSettings{ Settings.bPersistNewAnnotationsToLevel, Settings.bAnnotatedAlwaysOnTop, Settings.CaptureStage }
			, SavedGroups(UnrealCanvasSpatialAnnotation::GroupState())
			, bSavedLabels(UnrealCanvasSpatialAnnotation::AreLabelsVisible())
			, bSavedOverlay(FSceneCaptureService::Get().IsShowAnnotationsInViewport())
		{
			// Every undo step of the test joins this transaction, which the destructor cancels.
			if (GEditor)
			{
				TransactionIndex = GEditor->BeginTransaction(TEXT("UnrealCanvasAnnotationsTests"), INVTEXT("Unreal Canvas Annotations Test"), nullptr);
			}
			Settings.bPersistNewAnnotationsToLevel = false;
			UnrealCanvasSpatialAnnotation::SetAllAnnotationGroupsVisible(true);
			if (const UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld(); World && World->PersistentLevel)
			{
				LevelPackage = World->PersistentLevel->GetPackage();
				bLevelWasDirty = LevelPackage->IsDirty();
			}
			if (GEditor && GEditor->GetSelectedActors())
			{
				TArray<AActor*> Selected;
				GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Selected);
				SavedSelection.Append(Selected);
			}
		}

		~FScratchScope()
		{
			for (const TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>& Annotation : Annotations)
			{
				if (Annotation.IsValid())
				{
					UnrealCanvasSpatialAnnotation::RemoveAnnotation(Annotation.Get());
				}
			}
			for (const TWeakObjectPtr<AActor>& Actor : Actors)
			{
				if (Actor.IsValid())
				{
					Actor->Destroy();
				}
			}
			Settings.bPersistNewAnnotationsToLevel = SavedSettings.bPersist;
			Settings.bAnnotatedAlwaysOnTop = SavedSettings.bAlwaysOnTop;
			Settings.CaptureStage = SavedSettings.CaptureStage;
			UnrealCanvasSpatialAnnotation::GroupState() = SavedGroups;
			UnrealCanvasSpatialAnnotation::SetLabelsVisible(bSavedLabels);
			FSceneCaptureService::Get().SetShowAnnotationsInViewport(bSavedOverlay);
			if (GEditor)
			{
				GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
				for (const TWeakObjectPtr<AActor>& Actor : SavedSelection)
				{
					if (Actor.IsValid())
					{
						GEditor->SelectActor(Actor.Get(), /*bInSelected*/ true, /*bNotify*/ false);
					}
				}
				GEditor->NoteSelectionChange();
			}
			if (UPackage* Package = LevelPackage.Get())
			{
				Package->SetDirtyFlag(bLevelWasDirty);
			}
			if (GEditor && TransactionIndex != INDEX_NONE)
			{
				GEditor->CancelTransaction(TransactionIndex);
			}
		}

		void Track(const FUnrealCanvasSpatialAnnotationInfo& Info)
		{
			Track(Info.Annotation.Get());
		}

		void Track(UUnrealCanvasSpatialAnnotationComponent* Annotation)
		{
			Annotations.Add(Annotation);
		}

		void TrackActor(AActor* Actor)
		{
			Actors.Add(Actor);
		}

		/** A transient cube actor, so the level stays clean. A null Level spawns it in the current level. */
		AStaticMeshActor* SpawnCube(UWorld* World, ULevel* Level = nullptr)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			Params.OverrideLevel = Level;
			AStaticMeshActor* Cube = World->SpawnActor<AStaticMeshActor>(FVector(400.0, 0.0, 100.0), FRotator::ZeroRotator, Params);
			Cube->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Actors.Add(Cube);
			return Cube;
		}

		AActor* SpawnEmptyActor(UWorld* World)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
			Actors.Add(Actor);
			return Actor;
		}

	private:
		struct FSavedSettings
		{
			bool bPersist;
			bool bAlwaysOnTop;
			EUnrealCanvasAnnotationCaptureStage CaptureStage;
		};

		UUnrealCanvasSpatialAnnotationsSettings& Settings;
		FSavedSettings SavedSettings;
		UnrealCanvasSpatialAnnotation::FGroupState SavedGroups;
		bool bSavedLabels;
		bool bSavedOverlay;
		TWeakObjectPtr<UPackage> LevelPackage;
		bool bLevelWasDirty = false;
		TArray<TWeakObjectPtr<AActor>> SavedSelection;
		TArray<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>> Annotations;
		TArray<TWeakObjectPtr<AActor>> Actors;

		/** Index of the transaction that holds the test's undo steps, or INDEX_NONE. */
		int32 TransactionIndex = INDEX_NONE;
	};

	bool ContainsAnnotation(const TArray<FUnrealCanvasSpatialAnnotationInfo>& Infos, const UUnrealCanvasSpatialAnnotationComponent* Annotation)
	{
		return Infos.ContainsByPredicate([Annotation](const FUnrealCanvasSpatialAnnotationInfo& Info) { return Info.Annotation == Annotation; });
	}

	/** Returns the annotations that mark Target or one of its components. */
	TArray<UUnrealCanvasSpatialAnnotationComponent*> AnnotationsOf(UWorld* World, const AActor* Target)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> Annotations;
		UnrealCanvasSpatialAnnotation::FindAnnotationsTargeting(World, Target, Annotations);
		return Annotations;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSubsystemProxyTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.ProxyLifecycle",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSubsystemProxyTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	FScratchScope Scratch;

	FUnrealCanvasSpatialAnnotationInfo Placed;
	const FTransform Transform(FRotator(0.0, 45.0, 0.0), FVector(100.0, 200.0, 50.0), FVector(2.0));
	TestEqual(TEXT("Place raises nothing"), CaptureErrors([Subsystem, &Placed, &Transform]()
	{
		Placed = Subsystem->PlaceAnnotation(TEXT("make it bronze"), Transform, 3, EUnrealCanvasAnnotationShape::Cube);
	}), FString());
	if (!TestNotNull(TEXT("Placed annotation"), Placed.Annotation.Get()))
	{
		return false;
	}
	Scratch.Track(Placed);

	TestTrue(TEXT("A placed annotation is a proxy"), Placed.bIsProxy);
	TestFalse(TEXT("Scratch work is not persisted"), Placed.bPersisted);
	TestEqual(TEXT("Group"), Placed.Group, 3);
	TestEqual(TEXT("Prompt"), Placed.Prompt, FString(TEXT("make it bronze")));
	TestTrue(TEXT("Scale applied"), Placed.AnnotationActor->GetActorScale3D().Equals(FVector(2.0)));
	TestTrue(TEXT("No target"), Placed.Target == nullptr && Placed.TargetLocator.IsEmpty());
	TestTrue(TEXT("Listed"), ContainsAnnotation(Subsystem->GetAnnotations(), Placed.Annotation));

	FUnrealCanvasSpatialAnnotationInfo Found;
	CaptureErrors([Subsystem, &Found, &Placed]() { Found = Subsystem->FindAnnotation(Placed.Id); });
	TestTrue(TEXT("Found by id"), Found.Annotation == Placed.Annotation);

	const FTransform Moved(FRotator::ZeroRotator, FVector(-50.0, 10.0, 0.0), FVector(1.0));
	TestEqual(TEXT("Edits raise nothing"), CaptureErrors([Subsystem, &Placed, &Moved]()
	{
		Subsystem->SetAnnotationPrompt(Placed.Annotation, TEXT("make it gold"));
		Subsystem->SetAnnotationGroup(Placed.Annotation, 5);
		Subsystem->SetAnnotationShape(Placed.Annotation, EUnrealCanvasAnnotationShape::Sphere);
		Subsystem->SetAnnotationFillOpacity(Placed.Annotation, 0.25f);
		Subsystem->SetAnnotationLabelVisible(Placed.Annotation, false);
		Subsystem->SetAnnotationDepthMode(Placed.Annotation, EUnrealCanvasAnnotationDepthMode::AlwaysOnTop);
		Subsystem->SetAnnotationTransform(Placed.Annotation, Moved);
	}), FString());
	TestEqual(TEXT("Prompt updated"), Placed.Annotation->Prompt, FString(TEXT("make it gold")));
	TestTrue(TEXT("Group updated"), Placed.Annotation->Group == EUnrealCanvasAnnotationGroup::Group5);
	TestTrue(TEXT("Recoloured"), Placed.Annotation->Color.Equals(UnrealCanvasAnnotationGroups::GroupColorLinear(EUnrealCanvasAnnotationGroup::Group5)));
	TestEqual(TEXT("Fill opacity"), Placed.Annotation->FillOpacity, 0.25f);
	TestFalse(TEXT("Label hidden"), Placed.Annotation->bShowLabel);
	TestTrue(TEXT("Depth mode"), Placed.Annotation->DepthMode == EUnrealCanvasAnnotationDepthMode::AlwaysOnTop);
	TestTrue(TEXT("Moved"), Placed.AnnotationActor->GetActorLocation().Equals(Moved.GetLocation()));
	const AUnrealCanvasSpatialAnnotationActor* Proxy = Cast<AUnrealCanvasSpatialAnnotationActor>(Placed.AnnotationActor.Get());
	TestTrue(TEXT("Shape changed"), Proxy && Proxy->ProxyMesh->GetStaticMesh() && Proxy->ProxyMesh->GetStaticMesh()->GetName() == TEXT("Sphere"));

	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	TestEqual(TEXT("Mesh raises nothing"), CaptureErrors([Subsystem, &Placed, Cone]() { Subsystem->SetAnnotationMesh(Placed.Annotation, Cone); }), FString());
	TestTrue(TEXT("Mesh changed"), Proxy && Proxy->ProxyMesh->GetStaticMesh() == Cone);

	AActor* AnnotationActor = Placed.AnnotationActor.Get();
	TestEqual(TEXT("Remove raises nothing"), CaptureErrors([Subsystem, &Placed]() { Subsystem->RemoveAnnotation(Placed.Annotation); }), FString());
	TestFalse(TEXT("The proxy actor is gone"), IsValid(AnnotationActor));
	TestFalse(TEXT("No longer listed"), ContainsAnnotation(Subsystem->GetAnnotations(), Placed.Annotation));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSubsystemActorTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.AnnotateActor",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSubsystemActorTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);
	UStaticMeshComponent* Mesh = Cube->GetStaticMeshComponent();
	// The user's own custom depth must come back once the annotation is gone.
	Mesh->SetRenderCustomDepth(true);
	Mesh->SetCustomDepthStencilValue(7);

	FUnrealCanvasSpatialAnnotationInfo Annotated;
	TestEqual(TEXT("Annotate raises nothing"), CaptureErrors([Subsystem, &Annotated, Cube]()
	{
		Annotated = Subsystem->AnnotateActor(Cube, TEXT("make it marble"), 2, /*bShowLabel*/ false);
	}), FString());
	if (!TestNotNull(TEXT("Annotation"), Annotated.Annotation.Get()))
	{
		return false;
	}
	Scratch.Track(Annotated);

	TestFalse(TEXT("Not a proxy"), Annotated.bIsProxy);
	TestTrue(TEXT("Targets the cube"), Annotated.Target == Cube && Annotated.bTargetResolved);
	TestFalse(TEXT("Locator recorded"), Annotated.TargetLocator.IsEmpty());
	TestTrue(TEXT("The annotation is its own actor"), Annotated.AnnotationActor && Annotated.AnnotationActor != Cube
		&& Annotated.AnnotationActor->IsA<AUnrealCanvasSpatialAnnotationTargetActor>());
	TestTrue(TEXT("In the cube's level"), Annotated.AnnotationActor && Annotated.AnnotationActor->GetLevel() == Cube->GetLevel());
	TestNull(TEXT("The cube gained no component"), Cube->FindComponentByClass<UUnrealCanvasSpatialAnnotationComponent>());
	TestTrue(TEXT("Marked in custom depth"), Mesh->bRenderCustomDepth);
	TestEqual(TEXT("Stencil is group + 1"), Mesh->CustomDepthStencilValue, UnrealCanvasAnnotationGroups::StencilValue(EUnrealCanvasAnnotationGroup::Group2));

	// The annotation must never get in the way of picking its target.
	TestTrue(TEXT("The cube is still selectable"), GEditor->CanSelectActor(Cube, /*bInSelected*/ true));
	GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
	GEditor->SelectActor(Cube, /*bInSelected*/ true, /*bNotify*/ false);
	TestTrue(TEXT("The cube selects"), Cube->IsSelected());
	TestTrue(TEXT("Selecting the cube finds its annotation"),
		ContainsAnnotation(Subsystem->GetSelectedAnnotations(), Annotated.Annotation));

	FUnrealCanvasSpatialAnnotationInfo Again;
	CaptureErrors([Subsystem, &Again, Cube]() { Again = Subsystem->AnnotateActor(Cube, TEXT("make it granite")); });
	TestTrue(TEXT("Annotating again reuses the annotation"), Again.Annotation == Annotated.Annotation);
	TestEqual(TEXT("Prompt replaced"), Annotated.Annotation->Prompt, FString(TEXT("make it granite")));

	int32 Removed = 0;
	const TArray<AActor*> Targets = { Cube };
	AActor* AnnotationActor = Annotated.AnnotationActor.Get();
	TestEqual(TEXT("Remove raises nothing"), CaptureErrors([Subsystem, &Removed, &Targets]()
	{
		Removed = Subsystem->RemoveAnnotationsFromActors(Targets);
	}), FString());
	TestEqual(TEXT("One removed"), Removed, 1);
	TestFalse(TEXT("The annotation actor is gone"), IsValid(AnnotationActor));
	TestTrue(TEXT("Original custom depth restored"), Mesh->bRenderCustomDepth);
	TestEqual(TEXT("Original stencil restored"), Mesh->CustomDepthStencilValue, 7);
	TestTrue(TEXT("The cube stays"), IsValid(Cube));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationTargetGizmoTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.TargetAnnotationHidesGizmo",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationTargetGizmoTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);
	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Annotated, Cube]() { Annotated = Subsystem->AnnotateActor(Cube, TEXT("gizmo"), 1); });
	Scratch.Track(Annotated);
	AActor* AnnotationActor = Annotated.AnnotationActor.Get();
	if (!TestNotNull(TEXT("Annotation actor"), AnnotationActor))
	{
		return false;
	}

	// Selects Actors as the level editor does, runs the module tick's step, and returns whether the gizmo shows.
	const auto SelectAndCheckGizmo = [](TConstArrayView<AActor*> Actors)
	{
		GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
		for (AActor* Actor : Actors)
		{
			GEditor->SelectActor(Actor, /*bInSelected*/ true, /*bNotify*/ false);
		}
		GEditor->NoteSelectionChange();
		UnrealCanvasSpatialAnnotation::HideGizmoForTargetAnnotations();
		return GLevelEditorModeTools().SelectionHasSceneComponent();
	};
	TestTrue(TEXT("The annotation actor is locked, so the transform tools leave it out"), AnnotationActor->IsLockLocation());
	TestTrue(TEXT("The cube alone shows the gizmo"), SelectAndCheckGizmo({ Cube }));
	TestFalse(TEXT("The annotation actor alone shows no gizmo"), SelectAndCheckGizmo({ AnnotationActor }));
	TestTrue(TEXT("The annotation actor with the cube shows the gizmo"), SelectAndCheckGizmo({ AnnotationActor, Cube }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSubsystemGroupsTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.Groups",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSubsystemGroupsTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	FScratchScope Scratch;

	TestEqual(TEXT("Group calls raise nothing"), CaptureErrors([Subsystem]()
	{
		Subsystem->SetActiveGroup(1);
		Subsystem->SetVisibleGroups({ 4, 2 });
	}), FString());
	TestTrue(TEXT("Visible groups, ascending"), Subsystem->GetVisibleGroups() == TArray<int32>({ 2, 4 }));
	TestEqual(TEXT("A hidden active group moves to the lowest visible one"), Subsystem->GetActiveGroup(), 2);

	CaptureErrors([Subsystem]() { Subsystem->IsolateGroup(6); });
	TestTrue(TEXT("Isolated"), Subsystem->GetVisibleGroups() == TArray<int32>({ 6 }));
	TestEqual(TEXT("Isolating activates"), Subsystem->GetActiveGroup(), 6);

	TestTrue(TEXT("A hidden group cannot be active"),
		CaptureErrors([Subsystem]() { Subsystem->SetActiveGroup(1); }).Contains(TEXT("[InvalidArgument:Group] Group 1 is hidden")));
	TestEqual(TEXT("Active unchanged"), Subsystem->GetActiveGroup(), 6);

	CaptureErrors([Subsystem]() { Subsystem->ShowAllGroups(); Subsystem->SetActiveGroup(1); });
	TestTrue(TEXT("All shown"), Subsystem->GetVisibleGroups() == TArray<int32>({ 1, 2, 3, 4, 5, 6, 7, 8 }));
	TestEqual(TEXT("Active set"), Subsystem->GetActiveGroup(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSubsystemErrorsTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.Errors",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSubsystemErrorsTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);
	AActor* Empty = Scratch.SpawnEmptyActor(World);
	const int32 AnnotationsBefore = Subsystem->GetAnnotations().Num();

	const auto ExpectRaise = [this](const TCHAR* What, const FString& Raised, const TCHAR* Expected)
	{
		TestTrue(*FString::Printf(TEXT("%s raises '%s' (got '%s')"), What, Expected, *Raised), Raised.Contains(Expected));
	};

	ExpectRaise(TEXT("Group 9"), CaptureErrors([Subsystem]() { Subsystem->PlaceAnnotation(TEXT("x"), FTransform::Identity, 9); }), TEXT("[InvalidArgument:Group] Group 9 is out of range"));
	ExpectRaise(TEXT("Negative group"), CaptureErrors([Subsystem, Cube]() { Subsystem->AnnotateActor(Cube, TEXT("x"), -1); }), TEXT("[InvalidArgument:Group]"));
	ExpectRaise(TEXT("Empty visible groups"), CaptureErrors([Subsystem]() { Subsystem->SetVisibleGroups({}); }), TEXT("[InvalidArgument:Groups] Groups is empty"));
	ExpectRaise(TEXT("Visible group 0"), CaptureErrors([Subsystem]() { Subsystem->SetVisibleGroups({ 0 }); }), TEXT("[InvalidArgument:Groups]"));
	ExpectRaise(TEXT("Unknown id"), CaptureErrors([Subsystem]() { Subsystem->FindAnnotation(FGuid::NewGuid()); }), TEXT("[NotFound:Id] No annotation has id"));
	ExpectRaise(TEXT("Null annotation"), CaptureErrors([Subsystem]() { Subsystem->SetAnnotationPrompt(nullptr, TEXT("x")); }), TEXT("[NotFound:Annotation]"));
	ExpectRaise(TEXT("Null actor"), CaptureErrors([Subsystem]() { Subsystem->AnnotateActor(nullptr, TEXT("x")); }), TEXT("[NotFound:Actor] The actor is null"));
	ExpectRaise(TEXT("Actor without primitives"), CaptureErrors([Subsystem, Empty]() { Subsystem->AnnotateActor(Empty, TEXT("x")); }), TEXT("no primitive component"));
	ExpectRaise(TEXT("Null in actor list"), CaptureErrors([Subsystem]() { Subsystem->RemoveAnnotationsFromActors({ nullptr }); }), TEXT("[NotFound:Actors]"));
	ExpectRaise(TEXT("Null in selection"), CaptureErrors([Subsystem]() { Subsystem->SelectAnnotations({ nullptr }); }), TEXT("[NotFound:Annotation]"));
	TestEqual(TEXT("Refused calls create nothing"), Subsystem->GetAnnotations().Num(), AnnotationsBefore);

	FUnrealCanvasSpatialAnnotationInfo Placed;
	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Placed, &Annotated, Cube]()
	{
		Placed = Subsystem->PlaceAnnotation(TEXT("region"), FTransform::Identity);
		Annotated = Subsystem->AnnotateActor(Cube, TEXT("object"));
	});
	Scratch.Track(Placed);
	Scratch.Track(Annotated);
	ExpectRaise(TEXT("Annotating an annotation"),
		CaptureErrors([Subsystem, &Placed]() { Subsystem->AnnotateActor(Placed.AnnotationActor, TEXT("x")); }), TEXT("[InvalidArgument:Actor]"));
	ExpectRaise(TEXT("Shape on a scene annotation"),
		CaptureErrors([Subsystem, &Annotated]() { Subsystem->SetAnnotationShape(Annotated.Annotation, EUnrealCanvasAnnotationShape::Cone); }), TEXT("Only a proxy region has its own shape"));
	ExpectRaise(TEXT("Transform on a scene annotation"),
		CaptureErrors([Subsystem, &Annotated]() { Subsystem->SetAnnotationTransform(Annotated.Annotation, FTransform::Identity); }), TEXT("[InvalidArgument:Annotation]"));
	ExpectRaise(TEXT("Depth mode on a scene annotation"),
		CaptureErrors([Subsystem, &Annotated]() { Subsystem->SetAnnotationDepthMode(Annotated.Annotation, EUnrealCanvasAnnotationDepthMode::AlwaysOnTop); }), TEXT("depth mode"));
	ExpectRaise(TEXT("Null mesh"),
		CaptureErrors([Subsystem, &Placed]() { Subsystem->SetAnnotationMesh(Placed.Annotation, nullptr); }), TEXT("[NotFound:Mesh]"));
	ExpectRaise(TEXT("Target on a proxy"),
		CaptureErrors([Subsystem, &Placed, Cube]() { Subsystem->SetAnnotationTarget(Placed.Annotation, Cube); }), TEXT("marks no scene actor"));
	ExpectRaise(TEXT("Opacity out of range"),
		CaptureErrors([Subsystem, &Placed]() { Subsystem->SetAnnotationFillOpacity(Placed.Annotation, 2.0f); }), TEXT("[InvalidArgument:FillOpacity]"));
	ExpectRaise(TEXT("Group 0 on an existing annotation"),
		CaptureErrors([Subsystem, &Placed]() { Subsystem->SetAnnotationGroup(Placed.Annotation, 0); }), TEXT("[InvalidArgument:Group]"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSubsystemDisplayTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.DisplayAndSettings",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSubsystemDisplayTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;

	for (const bool bValue : { false, true })
	{
		Subsystem->SetLabelsVisible(bValue);
		TestEqual(TEXT("Labels"), Subsystem->AreLabelsVisible(), bValue);
		Subsystem->SetOverlayVisible(bValue);
		TestEqual(TEXT("Overlay"), Subsystem->IsOverlayVisible(), bValue);
		Subsystem->SetPersistNewAnnotations(bValue);
		TestEqual(TEXT("Persist new annotations"), Subsystem->ShouldPersistNewAnnotations(), bValue);
		Subsystem->SetAnnotatedActorsAlwaysOnTop(bValue);
		TestEqual(TEXT("Annotated actors always on top"), Subsystem->AreAnnotatedActorsAlwaysOnTop(), bValue);
	}
	Subsystem->SetCaptureStage(EUnrealCanvasAnnotationCaptureStage::PrePostProcess);
	TestTrue(TEXT("Capture stage"), Subsystem->GetCaptureStage() == EUnrealCanvasAnnotationCaptureStage::PrePostProcess);

	// PersistAnnotations commits every scratch annotation in the level, and any the test did not
	// create are the user's work.
	const bool bLevelHasScratch = Subsystem->GetAnnotations().ContainsByPredicate(
		[](const FUnrealCanvasSpatialAnnotationInfo& Info) { return !Info.bPersisted; });
	if (bLevelHasScratch)
	{
		AddInfo(TEXT("PersistAnnotations not run: the level holds scratch annotations this test did not create."));
		return true;
	}

	// Back to scratch work before anything is created, so the level stays clean.
	Subsystem->SetPersistNewAnnotations(false);
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);
	FUnrealCanvasSpatialAnnotationInfo Placed;
	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Placed, &Annotated, Cube]()
	{
		Placed = Subsystem->PlaceAnnotation(TEXT("region"), FTransform::Identity);
		Annotated = Subsystem->AnnotateActor(Cube, TEXT("object"));
	});
	Scratch.Track(Placed);
	Scratch.Track(Annotated);
	TestFalse(TEXT("Scratch until persisted"), Placed.bPersisted || Annotated.bPersisted);
	int32 Persisted = 0;
	CaptureErrors([Subsystem, &Persisted]() { Persisted = Subsystem->PersistAnnotations(); });
	TestEqual(TEXT("Only the test's annotations were scratch work"), Persisted, 2);
	for (const FUnrealCanvasSpatialAnnotationInfo* Info : { &Placed, &Annotated })
	{
		FUnrealCanvasSpatialAnnotationInfo After;
		CaptureErrors([Subsystem, &After, Info]() { After = Subsystem->FindAnnotation(Info->Id); });
		TestTrue(TEXT("Persisted now"), After.bPersisted);
		const AActor* AnnotationActor = After.AnnotationActor.Get();
		const ULevel* Level = AnnotationActor ? AnnotationActor->GetLevel() : nullptr;
		if (AnnotationActor && Level && Level->IsUsingExternalActors())
		{
			TestTrue(TEXT("A One File Per Actor level gives it an actor package"), AnnotationActor->IsPackageExternal());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationHiddenTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.HiddenFromOutliner",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationHiddenTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);

	FUnrealCanvasSpatialAnnotationInfo Placed;
	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Placed, &Annotated, Cube]()
	{
		Placed = Subsystem->PlaceAnnotation(TEXT("region"), FTransform::Identity);
		Annotated = Subsystem->AnnotateActor(Cube, TEXT("object"));
	});
	Scratch.Track(Placed);
	Scratch.Track(Annotated);
	for (const AActor* AnnotationActor : { Placed.AnnotationActor.Get(), Annotated.AnnotationActor.Get() })
	{
		if (TestNotNull(TEXT("Annotation actor"), AnnotationActor))
		{
			TestFalse(TEXT("Not listed in the Scene Outliner"), AnnotationActor->IsListedInSceneOutliner());
			TestFalse(TEXT("Not displayable in outliner views"), FActorEditorUtils::IsActorDisplayable(AnnotationActor));
		}
	}
	TestTrue(TEXT("The target stays listed"), Cube->IsListedInSceneOutliner());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationTargetLocatorTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.TargetLocator",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationTargetLocatorTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);
	AStaticMeshActor* OtherCube = Scratch.SpawnCube(World);
	UStaticMeshComponent* Mesh = Cube->GetStaticMeshComponent();

	FUnrealCanvasSpatialAnnotationInfo OnActor;
	TestEqual(TEXT("Annotating an actor raises nothing"), CaptureErrors([Subsystem, &OnActor, Cube]()
	{
		OnActor = Subsystem->AnnotateActor(Cube, TEXT("the cube"), 4);
	}), FString());
	if (!TestNotNull(TEXT("Actor annotation"), OnActor.Annotation.Get()))
	{
		return false;
	}
	Scratch.Track(OnActor);
	TestTrue(TEXT("Resolves to the actor"), OnActor.Target == Cube);
	TestNull(TEXT("Marks the whole actor"), OnActor.TargetComponent.Get());
	TestEqual(TEXT("Marks the mesh"), Mesh->CustomDepthStencilValue, UnrealCanvasAnnotationGroups::StencilValue(EUnrealCanvasAnnotationGroup::Group4));

	TestEqual(TEXT("Retargeting raises nothing"), CaptureErrors([Subsystem, &OnActor, OtherCube]()
	{
		Subsystem->SetAnnotationTarget(OnActor.Annotation, OtherCube);
	}), FString());
	TestTrue(TEXT("Now marks the other cube"), OnActor.Annotation->GetResolvedTarget() == OtherCube);
	TestFalse(TEXT("The first cube is unmarked"), Mesh->bRenderCustomDepth);
	TestTrue(TEXT("The other cube is marked"), OtherCube->GetStaticMeshComponent()->bRenderCustomDepth);

	// Deleting the target keeps the annotation, which resolves again if the target comes back.
	OtherCube->Destroy();
	OnActor.Annotation->MarkTargetDirty();
	FUnrealCanvasSpatialAnnotationInfo AfterDelete;
	CaptureErrors([Subsystem, &AfterDelete, &OnActor]() { AfterDelete = Subsystem->FindAnnotation(OnActor.Id); });
	TestTrue(TEXT("Still listed"), AfterDelete.Annotation == OnActor.Annotation);
	TestFalse(TEXT("Unresolved"), AfterDelete.bTargetResolved);
	TestFalse(TEXT("The locator stays"), AfterDelete.TargetLocator.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSaveScrubTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.SaveScrub",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSaveScrubTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);
	const UStaticMeshComponent* Mesh = Cube->GetStaticMeshComponent();

	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Annotated, Cube]() { Annotated = Subsystem->AnnotateActor(Cube, TEXT("object"), 3); });
	Scratch.Track(Annotated);
	TestTrue(TEXT("Marked before the save"), Mesh->bRenderCustomDepth);

	// Nested like a One File Per Actor save around a world save; only the outer pair puts it back.
	UnrealCanvasSpatialAnnotation::ScrubAnnotationsForSave(World);
	UnrealCanvasSpatialAnnotation::ScrubAnnotationsForSave(World);
	TestFalse(TEXT("Unmarked while saving"), Mesh->bRenderCustomDepth);
	UnrealCanvasSpatialAnnotation::RestoreAnnotationsAfterSave();
	TestFalse(TEXT("Still unmarked after the inner save"), Mesh->bRenderCustomDepth);
	UnrealCanvasSpatialAnnotation::RestoreAnnotationsAfterSave();
	TestTrue(TEXT("Marked again after the save"), Mesh->bRenderCustomDepth);
	TestEqual(TEXT("Same stencil"), Mesh->CustomDepthStencilValue, UnrealCanvasAnnotationGroups::StencilValue(EUnrealCanvasAnnotationGroup::Group3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationLegacyConversionTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.LegacyConversion",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationLegacyConversionTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);
	UStaticMeshComponent* Mesh = Cube->GetStaticMeshComponent();

	// The old form: an annotation component added to the scene actor, with its stencil on the actor's meshes.
	UUnrealCanvasSpatialAnnotationComponent* Legacy = NewObject<UUnrealCanvasSpatialAnnotationComponent>(Cube, NAME_None, RF_Transactional | RF_Transient);
	Legacy->SetupAttachment(Cube->GetRootComponent());
	Legacy->RegisterComponent();
	Cube->AddInstanceComponent(Legacy);
	Legacy->Prompt = TEXT("legacy");
	Legacy->Group = EUnrealCanvasAnnotationGroup::Group6;
	Legacy->RenderPath = EUnrealCanvasAnnotationRenderPath::SceneStencil;
	const FGuid LegacyId = Legacy->Id;
	Mesh->SetRenderCustomDepth(true);
	Mesh->SetCustomDepthStencilValue(UnrealCanvasAnnotationGroups::StencilValue(Legacy->Group));

	TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
	UnrealCanvasSpatialAnnotation::CollectAnnotations(World, All);
	TestTrue(TEXT("Converted"), UnrealCanvasSpatialAnnotation::ConvertLegacyAnnotations(All) >= 1);
	TestNull(TEXT("The cube lost its annotation component"), Cube->FindComponentByClass<UUnrealCanvasSpatialAnnotationComponent>());
	TestFalse(TEXT("The baked stencil is gone"), Mesh->bRenderCustomDepth);

	const TArray<UUnrealCanvasSpatialAnnotationComponent*> Converted = AnnotationsOf(World, Cube);
	if (!TestEqual(TEXT("One annotation marks the cube"), Converted.Num(), 1))
	{
		return false;
	}
	Scratch.Track(Converted[0]);
	TestEqual(TEXT("Same id"), Converted[0]->Id, LegacyId);
	TestEqual(TEXT("Same prompt"), Converted[0]->Prompt, FString(TEXT("legacy")));
	TestTrue(TEXT("Same group"), Converted[0]->Group == EUnrealCanvasAnnotationGroup::Group6);
	TestTrue(TEXT("Its own actor"), Converted[0]->GetOwner() && Converted[0]->GetOwner()->IsA<AUnrealCanvasSpatialAnnotationTargetActor>());
	Converted[0]->RefreshTargetMarking();
	TestTrue(TEXT("Marked by the new form"), Mesh->bRenderCustomDepth);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationDuplicateTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.DuplicateCarriesAnnotation",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationDuplicateTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	UEditorActorSubsystem* ActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Actor subsystem"), ActorSubsystem))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);

	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Annotated, Cube]() { Annotated = Subsystem->AnnotateActor(Cube, TEXT("copy me"), 7); });
	Scratch.Track(Annotated);

	GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
	GEditor->SelectActor(Cube, /*bInSelected*/ true, /*bNotify*/ true);
	ActorSubsystem->DuplicateSelectedActors(World);

	TArray<AActor*> Selected;
	GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Selected);
	AActor* Duplicate = Selected.Num() == 1 && Selected[0] != Cube ? Selected[0] : nullptr;
	if (!TestNotNull(TEXT("The duplicate is selected"), Duplicate) || !Duplicate)
	{
		return false;
	}
	Scratch.TrackActor(Duplicate);

	const TArray<UUnrealCanvasSpatialAnnotationComponent*> Copies = AnnotationsOf(World, Duplicate);
	if (!TestEqual(TEXT("The duplicate has its own annotation"), Copies.Num(), 1))
	{
		return false;
	}
	Scratch.Track(Copies[0]);
	TestTrue(TEXT("A different annotation"), Copies[0] != Annotated.Annotation);
	TestEqual(TEXT("Same prompt"), Copies[0]->Prompt, FString(TEXT("copy me")));
	TestTrue(TEXT("Same group"), Copies[0]->Group == EUnrealCanvasAnnotationGroup::Group7);
	TestTrue(TEXT("In the duplicate's level"), Copies[0]->GetOwner() && Copies[0]->GetOwner()->GetLevel() == Duplicate->GetLevel());
	TestEqual(TEXT("The original keeps one"), AnnotationsOf(World, Cube).Num(), 1);
	TestTrue(TEXT("No copy-paste id is left behind"), Cube->CopyPasteId == INDEX_NONE && Duplicate->CopyPasteId == INDEX_NONE);

	// The copy's annotation must record the cube's own custom depth, not the marking the cube had when it was copied.
	const UStaticMeshComponent* CopyMesh = CastChecked<AStaticMeshActor>(Duplicate)->GetStaticMeshComponent();
	Copies[0]->RefreshTargetMarking();
	TestTrue(TEXT("The copy's annotation marks it"), CopyMesh->bRenderCustomDepth);
	Copies[0]->RestoreTargetMarking();
	TestFalse(TEXT("The copy gets back its own custom depth"), CopyMesh->bRenderCustomDepth);
	TestEqual(TEXT("The copy gets back its own stencil"), CopyMesh->CustomDepthStencilValue, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationDuplicateUnselectedTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.DuplicateUnselectedCarriesAnnotation",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationDuplicateUnselectedTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	UEditorActorSubsystem* ActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Actor subsystem"), ActorSubsystem))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);

	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Annotated, Cube]() { Annotated = Subsystem->AnnotateActor(Cube, TEXT("copy me by list"), 3); });
	Scratch.Track(Annotated);

	// A script duplicates by list, with nothing selected.
	GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
	const TArray<AActor*> ToDuplicate = { Cube };
	const TArray<AActor*> Duplicates = ActorSubsystem->DuplicateActors(ToDuplicate, World);
	AActor* Duplicate = Duplicates.Num() == 1 ? Duplicates[0] : nullptr;
	if (!TestNotNull(TEXT("Duplicated"), Duplicate) || !Duplicate)
	{
		return false;
	}
	Scratch.TrackActor(Duplicate);

	const TArray<UUnrealCanvasSpatialAnnotationComponent*> Copies = AnnotationsOf(World, Duplicate);
	if (!TestEqual(TEXT("The duplicate has its own annotation"), Copies.Num(), 1))
	{
		return false;
	}
	Scratch.Track(Copies[0]);
	TestEqual(TEXT("Same prompt"), Copies[0]->Prompt, FString(TEXT("copy me by list")));
	TestTrue(TEXT("No copy-paste id is left behind"), Cube->CopyPasteId == INDEX_NONE && Duplicate->CopyPasteId == INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationDeleteTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.DeleteRemovesAnnotation",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationDeleteTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	UEditorActorSubsystem* ActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Actor subsystem"), ActorSubsystem))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Deleted = Scratch.SpawnCube(World);
	AStaticMeshActor* Destroyed = Scratch.SpawnCube(World);

	FUnrealCanvasSpatialAnnotationInfo OnDeleted;
	FUnrealCanvasSpatialAnnotationInfo OnDestroyed;
	CaptureErrors([Subsystem, &OnDeleted, &OnDestroyed, Deleted, Destroyed]()
	{
		OnDeleted = Subsystem->AnnotateActor(Deleted, TEXT("deleted"));
		OnDestroyed = Subsystem->AnnotateActor(Destroyed, TEXT("destroyed"));
	});
	Scratch.Track(OnDeleted);
	Scratch.Track(OnDestroyed);

	// A scripted delete runs in a transaction between the delete events, as a delete in the viewport does.
	const TArray<AActor*> ToDelete = { Deleted };
	TestTrue(TEXT("Deleted"), ActorSubsystem->DestroyActors(ToDelete));
	TestFalse(TEXT("The annotation goes with its target"), IsValid(OnDeleted.Annotation.Get()));
	TestFalse(TEXT("No longer listed"), ContainsAnnotation(Subsystem->GetAnnotations(), OnDeleted.Annotation));
	TestTrue(TEXT("Another target keeps its annotation"), IsValid(OnDestroyed.Annotation.Get()));

	// Level unload, a sequence closing or a Blueprint compile destroy actors outside a delete. The annotation stays and resolves again later.
	Destroyed->Destroy();
	TestTrue(TEXT("A destroy outside a delete keeps the annotation"), IsValid(OnDestroyed.Annotation.Get()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationActorNotCopiedTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.AnnotationActorNotCopied",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationActorNotCopiedTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	UEditorActorSubsystem* ActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Actor subsystem"), ActorSubsystem))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);

	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Annotated, Cube]() { Annotated = Subsystem->AnnotateActor(Cube, TEXT("only one"), 2); });
	Scratch.Track(Annotated);
	if (!TestNotNull(TEXT("Annotation actor"), Annotated.AnnotationActor.Get()))
	{
		return false;
	}

	// The annotation list selects an annotation through its hidden actor, which Ctrl+D would then copy.
	const TArray<UUnrealCanvasSpatialAnnotationComponent*> ToSelect = { Annotated.Annotation.Get() };
	UnrealCanvasSpatialAnnotation::SelectAnnotations(ToSelect);
	ActorSubsystem->DuplicateSelectedActors(World);
	TArray<AActor*> Selected;
	GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Selected);
	for (AActor* Actor : Selected)
	{
		// Removed with the scratch actors if the duplicate made something after all.
		if (Actor != Annotated.AnnotationActor)
		{
			Scratch.TrackActor(Actor);
		}
	}

	TestEqual(TEXT("The duplicate adds no second annotation on the cube"), AnnotationsOf(World, Cube).Num(), 1);
	TestTrue(TEXT("The original stays"), IsValid(Annotated.Annotation.Get()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationConvertToSpawnableTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.ConvertToSpawnableFollows",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationConvertToSpawnableTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	UClass* SpawnableActorBinding = FindObject<UClass>(nullptr, TEXT("/Script/MovieSceneTracks.MovieSceneSpawnableActorBinding"));
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Asset editors"), AssetEditors)
		|| !TestNotNull(TEXT("Spawnable actor binding class"), SpawnableActorBinding))
	{
		return false;
	}
	FScratchScope Scratch;

	UPackage* Package = CreatePackage(TEXT("/Temp/UnrealCanvasAnnotationsTests/ConvertSequence"));
	const FName SequenceName = MakeUniqueObjectName(Package, ULevelSequence::StaticClass(), TEXT("ConvertSequence"));
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(Package, SequenceName, RF_Public | RF_Transactional));
	Sequence->Initialize();
	Sequence->GetMovieScene()->SetPlaybackRange(0, 120);
	ON_SCOPE_EXIT
	{
		AssetEditors->CloseAllEditorsForAsset(Sequence.Get());
		Sequence->ClearFlags(RF_Public | RF_Standalone);
		Package->SetDirtyFlag(false);
	};

	AssetEditors->OpenEditorForAsset(Sequence.Get());
	TSharedPtr<ISequencer> Sequencer;
	for (const TWeakPtr<ISequencer>& WeakSequencer : FLevelEditorSequencerIntegration::Get().GetSequencers())
	{
		const TSharedPtr<ISequencer> Open = WeakSequencer.Pin();
		if (Open && Open->GetRootMovieSceneSequence() == Sequence.Get())
		{
			Sequencer = Open;
		}
	}
	if (!TestNotNull(TEXT("Sequencer"), Sequencer.Get()))
	{
		return false;
	}

	// Annotates a new cube, converts its binding to a spawnable with Convert, and checks that the annotation follows the spawn.
	// Then converts the binding back to a possessable, and checks that the annotation follows the new level actor.
	const auto ConvertAndCheck = [this, Subsystem, World, &Scratch, &Sequencer](const TCHAR* Path, TFunctionRef<FGuid(FGuid)> Convert,
		TFunctionRef<UObject*(FGuid)> FindTemplate)
	{
		AStaticMeshActor* Cube = Scratch.SpawnCube(World);
		// The template keeps this label, which is how the copy is told apart from the other test's.
		Cube->SetActorLabel(FString::Printf(TEXT("Cube for %s"), Path));
		FUnrealCanvasSpatialAnnotationInfo Annotated;
		CaptureErrors([Subsystem, &Annotated, Cube]() { Annotated = Subsystem->AnnotateActor(Cube, TEXT("spawnable"), 3); });
		Scratch.Track(Annotated);
		UUnrealCanvasSpatialAnnotationComponent* Annotation = Annotated.Annotation.Get();
		if (!TestNotNull(FString::Printf(TEXT("%s: annotation"), Path), Annotation))
		{
			return;
		}
		Annotation->RefreshTargetMarking();

		const FGuid Binding = Convert(Sequencer->GetHandleToObject(Cube));
		if (!TestTrue(FString::Printf(TEXT("%s: converted"), Path), Binding.IsValid()))
		{
			return;
		}
		Sequencer->ForceEvaluate();

		if (const AStaticMeshActor* Template = Cast<AStaticMeshActor>(FindTemplate(Binding)); TestNotNull(FString::Printf(TEXT("%s: template"), Path), Template))
		{
			TestFalse(FString::Printf(TEXT("%s: the template gets back the cube's own custom depth"), Path),
				static_cast<bool>(Template->GetStaticMeshComponent()->bRenderCustomDepth));
			TestEqual(FString::Printf(TEXT("%s: the template gets back the cube's own stencil"), Path),
				Template->GetStaticMeshComponent()->CustomDepthStencilValue, 0);
		}

		const TArrayView<TWeakObjectPtr<>> Bound = Sequencer->FindObjectsInCurrentSequence(Binding);
		AStaticMeshActor* Spawned = Bound.Num() > 0 ? Cast<AStaticMeshActor>(Bound[0].Get()) : nullptr;
		if (!TestNotNull(FString::Printf(TEXT("%s: the sequence spawns a copy"), Path), Spawned) || !Spawned)
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("%s: the annotation follows the spawn"), Path), Annotation->GetResolvedTargetActor() == Spawned);
		Annotation->RefreshTargetMarking();
		TestTrue(FString::Printf(TEXT("%s: the annotation marks the spawn"), Path), static_cast<bool>(Spawned->GetStaticMeshComponent()->bRenderCustomDepth));
		Annotation->RestoreTargetMarking();
		TestFalse(FString::Printf(TEXT("%s: unmarked, the spawn has the cube's own custom depth"), Path),
			static_cast<bool>(Spawned->GetStaticMeshComponent()->bRenderCustomDepth));

		// The spawn is marked while Convert to Possessable makes a level actor in its place.
		Annotation->RefreshTargetMarking();
		const FMovieScenePossessable* Possessable = FSequencerUtilities::ConvertToPossessable(Sequencer.ToSharedRef(), Binding);
		if (!TestNotNull(FString::Printf(TEXT("%s: converted back"), Path), Possessable))
		{
			return;
		}
		Sequencer->ForceEvaluate();

		const TArrayView<TWeakObjectPtr<>> Possessed = Sequencer->FindObjectsInCurrentSequence(Possessable->GetGuid());
		AStaticMeshActor* LevelActor = Possessed.Num() > 0 ? Cast<AStaticMeshActor>(Possessed[0].Get()) : nullptr;
		if (!TestNotNull(FString::Printf(TEXT("%s: the sequence possesses a new level actor"), Path), LevelActor) || !LevelActor)
		{
			return;
		}
		Scratch.TrackActor(LevelActor);
		TestTrue(FString::Printf(TEXT("%s: the annotation follows the level actor"), Path), Annotation->GetResolvedTargetActor() == LevelActor);
		TestFalse(FString::Printf(TEXT("%s: the level actor starts with the cube's own custom depth"), Path),
			static_cast<bool>(LevelActor->GetStaticMeshComponent()->bRenderCustomDepth));
		Annotation->RefreshTargetMarking();
		TestTrue(FString::Printf(TEXT("%s: the annotation marks the level actor"), Path), static_cast<bool>(LevelActor->GetStaticMeshComponent()->bRenderCustomDepth));
		Annotation->RestoreTargetMarking();
		TestFalse(FString::Printf(TEXT("%s: unmarked, the level actor has the cube's own custom depth"), Path),
			static_cast<bool>(LevelActor->GetStaticMeshComponent()->bRenderCustomDepth));
	};

	// What Convert to Spawnable and Convert Selected Bindings To > Spawnable run in the level editor's Sequencer.
	ConvertAndCheck(TEXT("Custom binding"),
		[&Sequencer, SpawnableActorBinding](FGuid Possessable)
		{
			const FMovieScenePossessable* Converted = FSequencerUtilities::ConvertToCustomBinding(Sequencer.ToSharedRef(), Possessable, SpawnableActorBinding);
			return Converted ? Converted->GetGuid() : FGuid();
		},
		[&Sequence](FGuid Binding)
		{
			const FMovieSceneBindingReferences* References = Sequence->GetBindingReferences();
			const TArrayView<const FMovieSceneBindingReference> ForBinding = References ? References->GetReferences(Binding) : TArrayView<const FMovieSceneBindingReference>();
			UMovieSceneSpawnableBindingBase* Spawnable = ForBinding.Num() > 0 ? Cast<UMovieSceneSpawnableBindingBase>(ForBinding[0].CustomBinding.Get()) : nullptr;
			return Spawnable ? Spawnable->GetObjectTemplate() : nullptr;
		});

	// What Sequencers outside the level editor run.
	ConvertAndCheck(TEXT("Old-style spawnable"),
		[&Sequencer](FGuid Possessable)
		{
			const TArray<FGuid> Spawnables = Sequencer->ConvertToSpawnable(Possessable);
			return Spawnables.Num() == 1 ? Spawnables[0] : FGuid();
		},
		[&Sequence](FGuid Binding)
		{
			FMovieSceneSpawnable* Spawnable = Sequence->GetMovieScene()->FindSpawnable(Binding);
			return Spawnable ? Spawnable->GetObjectTemplate() : nullptr;
		});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSpawnableTextTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.SpawnableLocatorTextRoundTrip",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSpawnableTextTest::RunTest(const FString& Parameters)
{
	// Copy and paste of an annotation actor writes its target as text and reads it back.
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage()));
	TStrongObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Annotation(NewObject<UUnrealCanvasSpatialAnnotationComponent>(GetTransientPackage()));
	for (const int32 BindingIndex : { 0, 7, 11, 123 })
	{
		Annotation->SetSpawnableTarget(*Sequence, FGuid::NewGuid(), BindingIndex, TEXT("StaticMeshComponent0"));
		TStringBuilder<512> Text;
		Annotation->Target.ToString(Text);
		FUniversalObjectLocator Parsed;
		TestTrue(FString::Printf(TEXT("Index %d: the text parses"), BindingIndex),
			static_cast<bool>(Parsed.TryParseString(Text.ToView(), UE::UniversalObjectLocator::FParseStringParams())));
		TestTrue(FString::Printf(TEXT("Index %d: the parsed locator matches"), BindingIndex), Parsed == Annotation->Target);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationDuplicateRegionTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.DuplicateRegionMatchesOriginal",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationDuplicateRegionTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	UEditorActorSubsystem* ActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Actor subsystem"), ActorSubsystem))
	{
		return false;
	}
	FScratchScope Scratch;

	FUnrealCanvasSpatialAnnotationInfo Placed;
	CaptureErrors([Subsystem, &Placed]()
	{
		Placed = Subsystem->PlaceAnnotation(TEXT("region"), FTransform(FVector(300.0, 0.0, 100.0)), 2);
	});
	Scratch.Track(Placed);
	if (!TestNotNull(TEXT("Placed"), Placed.AnnotationActor.Get()))
	{
		return false;
	}

	GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
	GEditor->SelectActor(Placed.AnnotationActor, /*bInSelected*/ true, /*bNotify*/ true);
	ActorSubsystem->DuplicateSelectedActors(World);

	TArray<AActor*> Selected;
	GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Selected);
	AUnrealCanvasSpatialAnnotationActor* Copy = Selected.Num() == 1 ? Cast<AUnrealCanvasSpatialAnnotationActor>(Selected[0]) : nullptr;
	if (!TestNotNull(TEXT("The copy is a region"), Copy) || !Copy)
	{
		return false;
	}
	if (!TestTrue(TEXT("The copy is a new region"), Copy != Placed.AnnotationActor))
	{
		return false;
	}
	Scratch.TrackActor(Copy);
	const AUnrealCanvasSpatialAnnotationActor* Original = CastChecked<AUnrealCanvasSpatialAnnotationActor>(Placed.AnnotationActor.Get());

	const UUnrealCanvasSpatialAnnotationComponent* A = Original->Annotation;
	const UUnrealCanvasSpatialAnnotationComponent* B = Copy->Annotation;
	TestTrue(TEXT("Same group"), A->Group == B->Group);
	TestTrue(TEXT("Same color"), A->Color.Equals(B->Color));
	TestEqual(TEXT("Same fill opacity"), A->FillOpacity, B->FillOpacity);
	TestTrue(TEXT("Same depth mode"), A->DepthMode == B->DepthMode);
	TestTrue(TEXT("Same render path"), A->RenderPath == B->RenderPath);
	TestTrue(TEXT("A new id"), A->Id != B->Id);
	TestTrue(TEXT("Same mesh"), Original->ProxyMesh->GetStaticMesh() == Copy->ProxyMesh->GetStaticMesh());
	TestEqual(TEXT("Same main pass"), static_cast<bool>(Original->ProxyMesh->bRenderInMainPass), static_cast<bool>(Copy->ProxyMesh->bRenderInMainPass));
	TestEqual(TEXT("Same custom depth"), static_cast<bool>(Original->ProxyMesh->bRenderCustomDepth), static_cast<bool>(Copy->ProxyMesh->bRenderCustomDepth));
	TestTrue(TEXT("Same scale"), Original->GetActorScale3D().Equals(Copy->GetActorScale3D()));
	TestTrue(TEXT("The copy has its own material instance"), Copy->ProxyMesh->GetMaterial(0) != Original->ProxyMesh->GetMaterial(0));
	// An opaque proxy writes scene depth, which hides its own back faces from the overlay.
	UMaterialInterface* OriginalMaterial = Original->ProxyMesh->GetMaterial(0);
	UMaterialInterface* CopyMaterial = Copy->ProxyMesh->GetMaterial(0);
	TestTrue(TEXT("The original is translucent"), OriginalMaterial && OriginalMaterial->GetBlendMode() == BLEND_Translucent);
	TestTrue(TEXT("The copy is translucent"), CopyMaterial && CopyMaterial->GetBlendMode() == BLEND_Translucent);
	TestTrue(TEXT("Same base material"), OriginalMaterial && CopyMaterial && OriginalMaterial->GetBaseMaterial() == CopyMaterial->GetBaseMaterial());
	TestTrue(TEXT("The copy is selectable"), GEditor->CanSelectActor(Copy, /*bInSelected*/ true));

	TArray<FUnrealCanvasProxyInstance> Instances;
	UnrealCanvasSpatialAnnotation::CollectProxyInstances({ Original->Annotation.Get(), Copy->Annotation.Get() }, Instances);
	// Without an RHI the meshes have no GPU buffers, so neither region is drawn.
	if (GUsingNullRHI)
	{
		AddInfo(TEXT("Draw parameters not compared: running without an RHI."));
	}
	else if (TestEqual(TEXT("Both are drawn"), Instances.Num(), 2))
	{
		TestTrue(TEXT("Same draw color"), FVector4f(Instances[0].ColorAlpha).Equals(Instances[1].ColorAlpha));
		TestTrue(TEXT("Same matte color"), FVector4f(Instances[0].MatteColor).Equals(Instances[1].MatteColor));
		TestEqual(TEXT("Same depth flag"), Instances[0].Params.Y, Instances[1].Params.Y);
		TestEqual(TEXT("Same index count"), Instances[0].NumIndices, Instances[1].NumIndices);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationMoveSelectedToGroupTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.MoveSelectedToGroup",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationMoveSelectedToGroupTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);
	AStaticMeshActor* Unselected = Scratch.SpawnCube(World);

	FUnrealCanvasSpatialAnnotationInfo Placed;
	FUnrealCanvasSpatialAnnotationInfo Annotated;
	FUnrealCanvasSpatialAnnotationInfo Other;
	CaptureErrors([Subsystem, &Placed, &Annotated, &Other, Cube, Unselected]()
	{
		Placed = Subsystem->PlaceAnnotation(TEXT("region"), FTransform::Identity, 1);
		Annotated = Subsystem->AnnotateActor(Cube, TEXT("object"), 2);
		Other = Subsystem->AnnotateActor(Unselected, TEXT("other"), 3);
	});
	Scratch.Track(Placed);
	Scratch.Track(Annotated);
	Scratch.Track(Other);

	// A region is picked through its own actor, an annotated actor through the actor itself.
	GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
	GEditor->SelectActor(Placed.AnnotationActor, /*bInSelected*/ true, /*bNotify*/ false);
	GEditor->SelectActor(Cube, /*bInSelected*/ true, /*bNotify*/ true);

	TestEqual(TEXT("Both selected annotations move"),
		UnrealCanvasSpatialAnnotation::MoveSelectedAnnotationsToGroup(EUnrealCanvasAnnotationGroup::Group8), 2);
	TestTrue(TEXT("The region moved"), Placed.Annotation->Group == EUnrealCanvasAnnotationGroup::Group8);
	TestTrue(TEXT("The region is recoloured"), Placed.Annotation->Color.Equals(UnrealCanvasAnnotationGroups::GroupColorLinear(EUnrealCanvasAnnotationGroup::Group8)));
	TestTrue(TEXT("The actor's annotation moved"), Annotated.Annotation->Group == EUnrealCanvasAnnotationGroup::Group8);
	TestEqual(TEXT("The actor's stencil follows"), Cube->GetStaticMeshComponent()->CustomDepthStencilValue,
		UnrealCanvasAnnotationGroups::StencilValue(EUnrealCanvasAnnotationGroup::Group8));
	TestTrue(TEXT("An unselected annotation stays"), Other.Annotation->Group == EUnrealCanvasAnnotationGroup::Group3);
	TestEqual(TEXT("Nothing left to move"),
		UnrealCanvasSpatialAnnotation::MoveSelectedAnnotationsToGroup(EUnrealCanvasAnnotationGroup::Group8), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationTagActorsTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.TagActors",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationTagActorsTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Annotated = Scratch.SpawnCube(World);
	AStaticMeshActor* Plain = Scratch.SpawnCube(World);

	FUnrealCanvasSpatialAnnotationInfo Existing;
	CaptureErrors([Subsystem, &Existing, Annotated]()
	{
		Existing = Subsystem->AnnotateActor(Annotated, TEXT("chair"), 2);
	});
	Scratch.Track(Existing);
	if (!TestNotNull(TEXT("Annotated"), Existing.Annotation.Get()))
	{
		return false;
	}

	UnrealCanvasSpatialAnnotation::GroupState().ActiveGroup = EUnrealCanvasAnnotationGroup::Group5;
	const TArray<AActor*> Actors = { Annotated, Plain, Existing.AnnotationActor.Get() };
	TestEqual(TEXT("Both scene actors are tagged, the annotation actor is not"), UnrealCanvasSpatialAnnotation::TagActors(Actors), 2);

	TestEqual(TEXT("The annotated actor keeps its prompt"), Existing.Annotation->Prompt, FString(TEXT("chair")));
	TestTrue(TEXT("The annotated actor joins the active group"), Existing.Annotation->Group == EUnrealCanvasAnnotationGroup::Group5);

	UUnrealCanvasSpatialAnnotationComponent* Tag = UnrealCanvasSpatialAnnotation::FindAnnotationForTarget(World, Plain);
	if (TestNotNull(TEXT("The plain actor is tagged"), Tag))
	{
		Scratch.Track(Tag);
		TestTrue(TEXT("A new tag has no prompt"), Tag->Prompt.IsEmpty());
		TestTrue(TEXT("A new tag shows its label"), static_cast<bool>(Tag->bShowLabel));
		TestTrue(TEXT("A new tag joins the active group"), Tag->Group == EUnrealCanvasAnnotationGroup::Group5);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSequencerKeyableTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.SequencerKeyable",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSequencerKeyableTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	// Sequencer only keys properties marked Interp.
	const FProperty* PromptProperty = UUnrealCanvasSpatialAnnotationComponent::StaticClass()->FindPropertyByName(
		GET_MEMBER_NAME_CHECKED(UUnrealCanvasSpatialAnnotationComponent, Prompt));
	TestTrue(TEXT("The prompt is keyable"), PromptProperty && PromptProperty->HasAnyPropertyFlags(CPF_Interp));

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);

	FUnrealCanvasSpatialAnnotationInfo Placed;
	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Placed, &Annotated, Cube]()
	{
		Placed = Subsystem->PlaceAnnotation(TEXT("region"), FTransform::Identity, 1);
		Annotated = Subsystem->AnnotateActor(Cube, TEXT("object"), 2);
	});
	Scratch.Track(Placed);
	Scratch.Track(Annotated);
	if (!TestNotNull(TEXT("Region actor"), Placed.AnnotationActor.Get()) || !TestNotNull(TEXT("Target annotation actor"), Annotated.AnnotationActor.Get()))
	{
		return false;
	}

	// The actor's Transform track drives its root component.
	const USceneComponent* Root = Placed.AnnotationActor->GetRootComponent();
	TestTrue(TEXT("A region's root can move"), Root && Root->Mobility == EComponentMobility::Movable);

	// Sequencer names a binding after the actor's label.
	TestEqual(TEXT("A region is labeled with its number"), Placed.AnnotationActor->GetActorLabel(), FString::Printf(TEXT("3D Annotation #%d"), Placed.ObjectId));
	TestEqual(TEXT("An actor annotation is labeled with its number"), Annotated.AnnotationActor->GetActorLabel(), FString::Printf(TEXT("3D Annotation #%d"), Annotated.ObjectId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationRenameTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.RenameKeepsTarget",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationRenameTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	FScratchScope Scratch;
	AStaticMeshActor* Cube = Scratch.SpawnCube(World);

	FUnrealCanvasSpatialAnnotationInfo Annotated;
	CaptureErrors([Subsystem, &Annotated, Cube]() { Annotated = Subsystem->AnnotateActor(Cube, TEXT("rename me")); });
	Scratch.Track(Annotated);

	const FName NewName = MakeUniqueObjectName(Cube->GetOuter(), Cube->GetClass(), TEXT("UnrealCanvasRenamedCube"));
	Cube->Rename(*NewName.ToString());
	Annotated.Annotation->MarkTargetDirty();
	TestTrue(TEXT("Still resolves after the rename"), Annotated.Annotation->GetResolvedTarget() == Cube);

	TStringBuilder<256> Locator;
	Annotated.Annotation->Target.ToString(Locator);
	TestTrue(TEXT("The locator names the new object"), FStringView(Locator).Contains(NewName.ToString()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSpawnableTargetTest,
	"System.Editor.UnrealCanvasAnnotations.Storage.SpawnableTarget",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSpawnableTargetTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	UUnrealCanvasSpatialAnnotationEditorSubsystem* Subsystem = GetSubsystem();
	UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
	UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Asset editors"), AssetEditors))
	{
		return false;
	}
	FScratchScope Scratch;

	UPackage* Package = CreatePackage(TEXT("/Temp/UnrealCanvasAnnotationsTests/SpawnableSequence"));
	const FName SequenceName = MakeUniqueObjectName(Package, ULevelSequence::StaticClass(), TEXT("SpawnableSequence"));
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(Package, SequenceName, RF_Public | RF_Transactional));
	Sequence->Initialize();
	Sequence->GetMovieScene()->SetPlaybackRange(0, 120);
	ON_SCOPE_EXIT
	{
		AssetEditors->CloseAllEditorsForAsset(Sequence.Get());
		Sequence->ClearFlags(RF_Public | RF_Standalone);
		Package->SetDirtyFlag(false);
	};

	// Opens the sequence and returns the actor its spawnable spawns. Adds the spawnable when InOutBinding is not set.
	const auto OpenAndSpawn = [AssetEditors, &Sequence](FGuid& InOutBinding) -> AActor*
	{
		AssetEditors->OpenEditorForAsset(Sequence.Get());
		for (const TWeakPtr<ISequencer>& WeakSequencer : FLevelEditorSequencerIntegration::Get().GetSequencers())
		{
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (!Sequencer || Sequencer->GetRootMovieSceneSequence() != Sequence.Get())
			{
				continue;
			}
			if (!InOutBinding.IsValid())
			{
				InOutBinding = Sequencer->MakeNewSpawnable(*AStaticMeshActor::StaticClass());
			}
			Sequencer->ForceEvaluate();
			const TArrayView<TWeakObjectPtr<>> Bound = Sequencer->FindObjectsInCurrentSequence(InOutBinding);
			return Bound.Num() > 0 ? Cast<AActor>(Bound[0].Get()) : nullptr;
		}
		return nullptr;
	};

	FGuid Binding;
	AActor* Spawned = OpenAndSpawn(Binding);
	if (!TestNotNull(TEXT("The sequence spawns its actor"), Spawned) || !Spawned)
	{
		return false;
	}

	FUnrealCanvasSpatialAnnotationInfo Annotated;
	TestEqual(TEXT("Annotating a spawned actor raises nothing"), CaptureErrors([Subsystem, &Annotated, Spawned]()
	{
		Annotated = Subsystem->AnnotateActor(Spawned, TEXT("spawned"));
	}), FString());
	Scratch.Track(Annotated);
	if (!TestNotNull(TEXT("Annotation"), Annotated.Annotation.Get()))
	{
		return false;
	}
	TestTrue(TEXT("Resolves to the spawned actor"), Annotated.Annotation->GetResolvedTarget() == Spawned);
	TStringBuilder<256> Locator;
	Annotated.Annotation->Target.ToString(Locator);
	TestTrue(TEXT("The locator goes through the sequence"), FStringView(Locator).Contains(TEXT("unrealcanvasspawnable")));

	// The Details panel shows a fragment through its type's editor, if the property's AllowedLocators lets it through.
	const FUniversalObjectLocatorFragment* Fragment = Annotated.Annotation->Target.GetLastFragment();
	const FName EditorName = Fragment && Fragment->GetFragmentType() ? Fragment->GetFragmentType()->PrimaryEditorType : NAME_None;
	const TSharedPtr<UE::UniversalObjectLocator::ILocatorFragmentEditor> LocatorEditor =
		FModuleManager::LoadModuleChecked<UE::UniversalObjectLocator::IUniversalObjectLocatorEditorModule>("UniversalObjectLocatorEditor").FindLocatorEditor(EditorName);
	if (TestTrue(TEXT("The fragment has an editor"), LocatorEditor.IsValid()))
	{
		const FProperty* TargetProperty = UUnrealCanvasSpatialAnnotationComponent::StaticClass()->FindPropertyByName(
			GET_MEMBER_NAME_CHECKED(UUnrealCanvasSpatialAnnotationComponent, Target));
		TestTrue(TEXT("The Target property allows the editor"), TargetProperty && TargetProperty->GetMetaData(TEXT("AllowedLocators")).Contains(EditorName.ToString()));
		const FString Expected = FString::Printf(TEXT("%s (%s)"), *Sequence->GetMovieScene()->GetObjectDisplayName(Binding).ToString(), *SequenceName.ToString());
		TestEqual(TEXT("Shows the binding and its sequence"), LocatorEditor->GetDisplayText(Fragment).ToString(), Expected);
	}

	// Closing the sequence destroys the spawned actor, and opening it again spawns a new one.
	const TWeakObjectPtr<AActor> FirstSpawn = Spawned;
	AssetEditors->CloseAllEditorsForAsset(Sequence.Get());
	TestFalse(TEXT("Closing the sequence destroys the spawn"), FirstSpawn.IsValid());
	TestNull(TEXT("Unresolved while the sequence is closed"), Annotated.Annotation->GetResolvedTarget());

	AActor* Respawned = OpenAndSpawn(Binding);
	if (!TestNotNull(TEXT("The sequence spawns its actor again"), Respawned))
	{
		return false;
	}
	TestTrue(TEXT("Resolves to the new spawn"), Annotated.Annotation->GetResolvedTarget() == Respawned);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationSurfaceTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.ScriptSurface",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationSurfaceTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests;

	const UUnrealCanvasSpatialAnnotationEditorSubsystem* Defaults = GetDefault<UUnrealCanvasSpatialAnnotationEditorSubsystem>();
	TestTrue(TEXT("Uses instance dispatch"), Defaults->UsesInstanceDispatch());
	TestTrue(TEXT("Dispatches to the live subsystem"), Defaults->ResolveToolDispatchTarget() == GetSubsystem());

#if WITH_METADATA
	// Reviewed lists, so a new tool cannot slip in without a matching access mode.
	const TSet<FString> ReadTools = {
		TEXT("GetAnnotations"), TEXT("FindAnnotation"), TEXT("GetSelectedAnnotations"), TEXT("GetVisibleGroups"),
		TEXT("GetActiveGroup"), TEXT("AreLabelsVisible"), TEXT("IsOverlayVisible"), TEXT("ShouldPersistNewAnnotations"),
		TEXT("AreAnnotatedActorsAlwaysOnTop"), TEXT("GetCaptureStage"),
	};
	const TSet<FString> WriteTools = {
		TEXT("PlaceAnnotation"), TEXT("AnnotateActor"), TEXT("SelectAnnotations"),
		TEXT("SetAnnotationPrompt"), TEXT("SetAnnotationGroup"), TEXT("SetAnnotationFillOpacity"), TEXT("SetAnnotationLabelVisible"),
		TEXT("SetAnnotationDepthMode"), TEXT("SetAnnotationShape"), TEXT("SetAnnotationMesh"), TEXT("SetAnnotationTransform"),
		TEXT("SetAnnotationTarget"), TEXT("RemoveAnnotation"), TEXT("RemoveAnnotationsFromActors"), TEXT("RemoveAllAnnotations"),
		TEXT("SetVisibleGroups"), TEXT("ShowAllGroups"), TEXT("IsolateGroup"), TEXT("SetActiveGroup"), TEXT("SetLabelsVisible"),
		TEXT("SetOverlayVisible"), TEXT("PersistAnnotations"), TEXT("SetPersistNewAnnotations"), TEXT("SetAnnotatedActorsAlwaysOnTop"),
		TEXT("SetCaptureStage"),
	};
	int32 NumTools = 0;
	for (TFieldIterator<UFunction> It(UUnrealCanvasSpatialAnnotationEditorSubsystem::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		const UFunction* Function = *It;
		const FString Name = Function->GetName();
		TestFalse(*FString::Printf(TEXT("%s is not BlueprintCallable"), *Name), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		if (!Function->HasMetaData(TEXT("AICallable")))
		{
			continue;
		}
		++NumTools;
		TestTrue(*FString::Printf(TEXT("%s is PythonCallable"), *Name), Function->HasMetaData(TEXT("PythonCallable")));
		const FString& AccessMode = Function->GetMetaData(TEXT("AIAccessMode"));
		const TSet<FString>& Expected = AccessMode == TEXT("Read") ? ReadTools : WriteTools;
		TestTrue(*FString::Printf(TEXT("%s is reviewed as %s"), *Name, *AccessMode),
			(AccessMode == TEXT("Read") || AccessMode == TEXT("Write")) && Expected.Contains(Name));
	}
	TestEqual(TEXT("Every reviewed tool exists"), NumTools, ReadTools.Num() + WriteTools.Num());
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasSpatialAnnotationRegistryRoundTripTest,
	"System.Editor.UnrealCanvasAnnotations.EditorSubsystem.RegistryRoundTrip",
	UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Tests::TestFlags)

bool FUnrealCanvasSpatialAnnotationRegistryRoundTripTest::RunTest(const FString& Parameters)
{
	UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		return false;
	}
	TFuture<TValueOrError<FString, FString>> Result = Registry->ExecuteTool(
		UE::ToolsetRegistry::FToolDescriptor{ TEXT("UnrealCanvasAnnotationsEditor.UnrealCanvasSpatialAnnotationEditorSubsystem"), TEXT("GetAnnotations") },
		TEXT("{}"));
	if (!TestTrue(TEXT("A read completes synchronously"), Result.IsReady()))
	{
		return false;
	}
	const TValueOrError<FString, FString> Value = Result.Get();
	if (!Value.HasValue())
	{
		AddError(FString::Printf(TEXT("GetAnnotations failed over the registry: %s"), *Value.GetError()));
		Registry->ForEachToolset([this](const FString& Name, const UE::ToolsetRegistry::FToolset&)
		{
			if (Name.Contains(TEXT("Annotation")))
			{
				AddInfo(FString::Printf(TEXT("Registered toolset: %s"), *Name));
			}
		});
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
