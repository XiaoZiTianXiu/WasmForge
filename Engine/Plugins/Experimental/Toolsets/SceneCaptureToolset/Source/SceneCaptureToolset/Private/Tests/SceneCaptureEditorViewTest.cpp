// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneCaptureToolset.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "SceneView.h"
#include "SceneViewExtension.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Containers/Ticker.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "Engine/BoxReflectionCapture.h"
#include "Engine/SphereReflectionCapture.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "HAL/PlatformTime.h"
#include "LevelEditorViewport.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "UnrealClient.h"
#include "Slate/SceneViewport.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/AutomationEditorCommon.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "UObject/Class.h"


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSceneCaptureEditorToolCatalogTest, "AIAssistant.Toolsets.SceneCaptureToolset.EditorView.ToolCatalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSceneCaptureEditorToolCatalogTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("SceneCapture_Registered"), UToolsetRegistry::IsToolsetClassRegistered(USceneCaptureToolset::StaticClass()));
	const FString Schema = UToolsetRegistry::GetToolsetJsonSchema(USceneCaptureToolset::StaticClass());
	TestTrue(TEXT("EditorSnapshot_InUnifiedToolset"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.GetActiveEditorView")));
	TestTrue(TEXT("EditorCapture_InUnifiedToolset"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.CaptureActiveEditorView")));
	TestTrue(TEXT("EditorFramebuffer_InUnifiedToolset"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.CaptureEditorViewport")));
	const UFunction* EditorCapture = USceneCaptureToolset::StaticClass()->FindFunctionByName(TEXT("CaptureEditorViewport"));
	TestTrue(TEXT("EditorFramebuffer_ReturnsCommonResult"), EditorCapture && EditorCapture->GetReturnProperty()
		&& EditorCapture->GetReturnProperty()->IsA<FStructProperty>()
		&& CastFieldChecked<FStructProperty>(EditorCapture->GetReturnProperty())->Struct == FSceneCaptureResult::StaticStruct());
	TestFalse(TEXT("SeparateEditorToolset_NotAdvertised"), Schema.Contains(TEXT("SceneCaptureEditorToolset")));
	// A default is what lets a tool call leave ViewportId out.
	for (const TCHAR* ViewportIdTool : { TEXT("CaptureEditorViewport"), TEXT("GetActiveEditorView") })
	{
		const UFunction* Function = USceneCaptureToolset::StaticClass()->FindFunctionByName(ViewportIdTool);
		TestTrue(FString::Printf(TEXT("ViewportIdIsOptional: %s"), ViewportIdTool), Function && Function->FindPropertyByName(TEXT("ViewportId"))
			&& Function->HasMetaData(TEXT("CPP_Default_ViewportId")));
	}
	TestTrue(TEXT("StartRecording_Advertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.StartViewportRecording")));
	TestTrue(TEXT("StopRecording_Advertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.StopViewportRecording")));
	TestTrue(TEXT("RecordViewport_Advertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.RecordViewport")));
	TestTrue(TEXT("ListRecordings_Advertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.ListViewportRecordings")));
	TestTrue(TEXT("ListEditorViewports_Advertised"), Schema.Contains(TEXT("SceneCaptureToolset.SceneCaptureToolset.ListEditorViewports")));
	return true;
}

namespace
{
	class FViewportDrawCounter : public FSceneViewExtensionBase
	{
	public:
		FViewportDrawCounter(const FAutoRegister& AutoRegister, FViewport* InViewport)
			: FSceneViewExtensionBase(AutoRegister), Viewport(InViewport)
		{
		}
		virtual void BeginRenderViewFamily(FSceneViewFamily& Family) override
		{
			if (bActive && Family.RenderTarget == Viewport && !Family.EngineShowFlags.HitProxies)
			{
				++DrawCount;
			}
		}
		int32 DrawCount = 0;
		bool bActive = true;
	protected:
		virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override
		{
			return bActive && Context.Viewport == Viewport;
		}
	private:
		FViewport* Viewport;
	};
	class FViewportProjectionOffset : public FSceneViewExtensionBase
	{
	public:
		FViewportProjectionOffset(const FAutoRegister& AutoRegister, FViewport* InViewport)
			: FSceneViewExtensionBase(AutoRegister), Viewport(InViewport)
		{
		}

		virtual void SetupView(FSceneViewFamily& Family, FSceneView& View) override
		{
			if (bActive && Family.RenderTarget == Viewport && !Family.EngineShowFlags.HitProxies)
			{
				// Editor view modifiers do not propagate projection offsets. Modify the rendered view itself.
				FMatrix Projection = View.ProjectionMatrixUnadjustedForRHI;
				const int32 OffsetRow = View.IsPerspectiveProjection() ? 2 : 3;
				Projection.M[OffsetRow][0] = -Offset.X;
				Projection.M[OffsetRow][1] = -Offset.Y;
				View.UpdateProjectionMatrix(Projection);
			}
		}

		FVector2D Offset = FVector2D::ZeroVector;
		bool bActive = true;

	protected:
		virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override
		{
			return bActive && Context.Viewport == Viewport;
		}

	private:
		FViewport* Viewport;
	};
	class FScopedWidgetModeRestore
	{
	public:
		FScopedWidgetModeRestore()
			: SavedMode(GLevelEditorModeTools().GetWidgetModeWithoutOverride())
		{
		}

		~FScopedWidgetModeRestore()
		{
			GLevelEditorModeTools().SetWidgetMode(SavedMode);
		}

	private:
		UE::Widget::EWidgetMode SavedMode;
	};
	// Camera extraction needs a viewport rectangle, not a visible Slate window or framebuffer.
	class FSceneCaptureTestViewport : public FSceneViewport
	{
	public:
		FSceneCaptureTestViewport()
			: FSceneViewport(nullptr)
		{
		}

		virtual FIntPoint GetSizeXY() const override
		{
			return FIntPoint(640, 480);
		}

		virtual void InvalidateDisplay() override
		{
			++InvalidationCount;
			FSceneViewport::InvalidateDisplay();
		}

		int32 InvalidationCount = 0;
	};
}

BEGIN_DEFINE_SPEC(FSceneCaptureEditorViewSpec, "AIAssistant.Toolsets.SceneCaptureToolset.EditorView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TUniquePtr<FScopedWidgetModeRestore> WidgetModeRestore;
	TSharedPtr<FLevelEditorViewportClient> Client;
	TUniquePtr<FSceneCaptureTestViewport> Viewport;
	FLevelEditorViewportClient* PreviousClient = nullptr;
	TWeakObjectPtr<ACameraActor> LockedCamera;
	FTSTicker::FDelegateHandle CameraReadyHandle;
END_DEFINE_SPEC(FSceneCaptureEditorViewSpec)

void FSceneCaptureEditorViewSpec::Define()
{
	BeforeEach([this]()
	{
		PreviousClient = GCurrentLevelEditingViewportClient;
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipped: rendering not available."));
			return;
		}
		WidgetModeRestore = MakeUnique<FScopedWidgetModeRestore>();
		Client = MakeShared<FLevelEditorViewportClient>(nullptr);
		Viewport = MakeUnique<FSceneCaptureTestViewport>();
		Viewport->SetViewportClient(Client);
		Client->Viewport = Viewport.Get();
		Client->SetViewportType(LVT_Perspective);
		Client->SetViewLocation(FVector(-400.0, 100.0, 200.0));
		Client->SetViewRotation(FRotator(-10.0, 25.0, 0.0));
		Client->ViewFOV = 67.0f;
		GCurrentLevelEditingViewportClient = Client.Get();
	});

	AfterEach([this]()
	{
		FTSTicker::RemoveTicker(CameraReadyHandle);
		CameraReadyHandle.Reset();
		if (ACameraActor* CameraActor = LockedCamera.Get())
		{
			Client->SetActorLock(nullptr);
			CameraActor->Destroy();
		}
		LockedCamera.Reset();
		GCurrentLevelEditingViewportClient = PreviousClient;
		if (Client)
		{
			Client->Viewport = nullptr;
		}
		Viewport.Reset();
		Client.Reset();
		WidgetModeRestore.Reset();
	});

	It(TEXT("SnapshotsCameraWithoutFollowingMovement"), [this]()
	{
		if (!Client)
		{
			return;
		}
		const FSceneCaptureCameraInfo Snapshot = USceneCaptureToolset::GetActiveEditorView();
		TestEqual(TEXT("Snapshot_World"), Snapshot.World.Get(), Client->GetWorld());
		TestTrue(TEXT("Snapshot_Source"), Snapshot.Source == ESceneCaptureViewSource::EditorViewport);
		TestEqual(TEXT("Snapshot_Dimensions"), Snapshot.SourceDimensions, FIntPoint(640, 480));
		TestTrue(TEXT("Snapshot_Perspective"), Snapshot.Camera.ProjectionMode == ECameraProjectionMode::Perspective);
		TestTrue(TEXT("Snapshot_FOV"), FMath::IsNearlyEqual(Snapshot.Camera.FOV, 67.0f, 0.001f));
		TestEqual(TEXT("Snapshot_Position"), Snapshot.Camera.Location, Client->GetViewLocation());
		TestTrue(TEXT("Snapshot_Rotation"), Snapshot.Camera.Rotation.Equals(Client->GetViewRotation(), 0.001));
		TestTrue(TEXT("Snapshot_NearClip"), Snapshot.Camera.PerspectiveNearClipPlane.IsSet());

		const FVector NewLocation(-800.0, 300.0, 100.0);
		Client->SetViewLocation(NewLocation);
		const FSceneCaptureCameraInfo Updated = USceneCaptureToolset::GetActiveEditorView();
		TestEqual(TEXT("LiveQuery_UsesCurrentPosition"), Updated.Camera.Location, NewLocation);
		TestNotEqual(TEXT("OldSnapshot_Unchanged"), Snapshot.Camera.Location, Updated.Camera.Location);
	});

	It(TEXT("SnapshotsAxisAlignedOrthographicViews"), [this]()
	{
		if (!Client)
		{
			return;
		}
		const ELevelViewportType Types[] = {
			LVT_OrthoXY, LVT_OrthoXZ, LVT_OrthoYZ,
			LVT_OrthoNegativeXY, LVT_OrthoNegativeXZ, LVT_OrthoNegativeYZ
		};
		for (ELevelViewportType Type : Types)
		{
			Client->SetViewportType(Type);
			const FSceneCaptureCameraInfo Snapshot = USceneCaptureToolset::GetActiveEditorView();
			TestNotNull(TEXT("OrthoSnapshot_World"), Snapshot.World.Get());
			TestTrue(TEXT("OrthoSnapshot_Projection"), Snapshot.Camera.ProjectionMode == ECameraProjectionMode::Orthographic);
			TestTrue(TEXT("OrthoSnapshot_Direction"), Snapshot.Camera.Rotation.Vector().Equals(Client->GetForwardVector(), 0.001));
			TestTrue(TEXT("OrthoSnapshot_Width"), FMath::IsNearlyEqual(
				Snapshot.Camera.OrthoWidth, Client->GetOrthoUnitsPerPixel(Viewport.Get()) * 640.0f, 0.001f));
			if (TestTrue(TEXT("OrthoSnapshot_ClipPlanes"), Snapshot.Camera.OrthographicClipPlanes.IsSet()))
			{
				TestTrue(TEXT("OrthoSnapshot_OrderedPlanes"), Snapshot.Camera.OrthographicClipPlanes->Y > Snapshot.Camera.OrthographicClipPlanes->X);
			}
		}
	});

	It(TEXT("LiveCaptureResolvesCameraWithoutChangingViewport"), [this]()
	{
		if (!Client)
		{
			return;
		}
		FSceneCaptureOptions Options;
		Options.Width = 64;
		Options.Height = 48;
		const FVector Location = Client->GetViewLocation();
		const FRotator Rotation = Client->GetViewRotation();
		const EViewModeIndex ViewMode = Client->GetViewMode();
		const FSceneCaptureResult Result = USceneCaptureToolset::CaptureActiveEditorView(TEXT("Unlit"), Options);
		TestFalse(TEXT("LiveSceneCapture_Image"), Result.Image.Data.IsEmpty());
		TestTrue(TEXT("LiveSceneCapture_Offscreen"), Result.Metadata.Path == ESceneCapturePath::Offscreen);
		TestEqual(TEXT("LiveSceneCapture_Source"), Result.Metadata.ViewSource, FString(TEXT("Active editor level viewport")));
		TestEqual(TEXT("LiveSceneCapture_PositionPreserved"), Client->GetViewLocation(), Location);
		TestTrue(TEXT("LiveSceneCapture_RotationPreserved"), Client->GetViewRotation().Equals(Rotation));
		TestTrue(TEXT("LiveSceneCapture_ViewModePreserved"), Client->GetViewMode() == ViewMode);
		if (TestTrue(TEXT("LiveSceneCapture_CameraMetadata"), Result.Metadata.Camera.IsSet()))
		{
			TestEqual(TEXT("LiveSceneCapture_ResolvedPosition"), Result.Metadata.Camera->Location, Location);
		}

		Client->SetViewLocation(Location + FVector(100.0, 0.0, 0.0));
		const FSceneCaptureResult Moved = USceneCaptureToolset::CaptureActiveEditorView(TEXT("Unlit"), Options);
		if (TestTrue(TEXT("LiveSceneCapture_MovedCameraMetadata"), Moved.Metadata.Camera.IsSet()))
		{
			TestEqual(TEXT("LiveSceneCapture_FollowsMovement"), Moved.Metadata.Camera->Location, Client->GetViewLocation());
		}
	});

	LatentIt(TEXT("RejectsOffCentreOrthographicCamera"), [this](const FDoneDelegate& Done)
	{
		if (!Client)
		{
			Done.Execute();
			return;
		}
		ACameraActor* CameraActor = Client->GetWorld()->SpawnActor<ACameraActor>();
		if (!TestNotNull(TEXT("OffCentre_CameraActor"), CameraActor))
		{
			Done.Execute();
			return;
		}
		LockedCamera = CameraActor;
		CameraActor->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
		Client->bLockedCameraView = true;
		Client->SetActorLock(CameraActor);
		const double StartTime = FPlatformTime::Seconds();
		// Actor-lock resolution waits for deferred TEDS registration.
		CameraReadyHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done, StartTime](float)
		{
			if (!Client->GetActorLock().HasValidLockedElement() && FPlatformTime::Seconds() - StartTime < 5.0)
			{
				return true;
			}
			ACameraActor* CameraActor = LockedCamera.Get();
			if (!TestNotNull(TEXT("OffCentre_LiveCamera"), CameraActor)
				|| !TestTrue(TEXT("OffCentre_ActorLockReady"), Client->GetActorLock().HasValidLockedElement()))
			{
				Done.Execute();
				return false;
			}
			Client->UpdateViewForLockedActor();
			const FSceneCaptureCameraInfo Centered = USceneCaptureToolset::GetActiveEditorView();
			TestNotNull(TEXT("OffCentre_CenteredControlAccepted"), Centered.World.Get());
			if (!TestTrue(TEXT("OffCentre_UsesCameraProjection"), Centered.Camera.ProjectionMode == ECameraProjectionMode::Orthographic))
			{
				Done.Execute();
				return false;
			}
			CameraActor->GetCameraComponent()->SetAsymmetricOverscan(FVector4f(0.0f, 1.0f, 0.0f, 0.0f));
			Client->UpdateViewForLockedActor();
			FSceneCaptureCameraInfo Snapshot;
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn([&Snapshot]()
			{
				Snapshot = USceneCaptureToolset::GetActiveEditorView();
			});
			TestTrue(TEXT("OffCentre_ProjectionRejected"), Handler.GetException().Contains(TEXT("asymmetric")));
			TestNull(TEXT("OffCentre_NoMisleadingSnapshot"), Snapshot.World.Get());
			Done.Execute();
			return false;
		}));
	});

	It(TEXT("ErrorsWithoutActiveViewport"), [this]()
	{
		TGuardValue<FLevelEditorViewportClient*> NoViewport(GCurrentLevelEditingViewportClient, nullptr);
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureCameraInfo Snapshot;
		Handler.CaptureErrorsIn([&Snapshot]()
		{
			Snapshot = USceneCaptureToolset::GetActiveEditorView();
		});
		TestFalse(TEXT("NoViewport_Error"), Handler.GetException().IsEmpty());
		TestNull(TEXT("NoViewport_NoSnapshotWorld"), Snapshot.World.Get());
	});

	It(TEXT("CaptureErrorsWithoutActiveViewport"), [this]()
	{
		TGuardValue<FLevelEditorViewportClient*> NoViewport(GCurrentLevelEditingViewportClient, nullptr);
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&Result]()
		{
			Result = USceneCaptureToolset::CaptureActiveEditorView(TEXT("Unlit"), FSceneCaptureOptions{});
		});
		TestFalse(TEXT("NoViewport_CaptureError"), Handler.GetException().IsEmpty());
		TestTrue(TEXT("NoViewport_NoImage"), Result.Image.Data.IsEmpty());
	});

	It(TEXT("ErrorsOutsideEditorSession"), [this]()
	{
		TGuardValue<bool> NotEditor(GIsEditor, false);
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureCameraInfo Snapshot;
		Handler.CaptureErrorsIn([&Snapshot]()
		{
			Snapshot = USceneCaptureToolset::GetActiveEditorView();
		});
		TestFalse(TEXT("NonEditorSession_Error"), Handler.GetException().IsEmpty());
		TestNull(TEXT("NonEditorSession_NoSnapshotWorld"), Snapshot.World.Get());
	});
}


BEGIN_DEFINE_SPEC(FSceneCaptureEditorFramebufferSpec, "AIAssistant.Toolsets.SceneCaptureToolset.EditorFramebuffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	FTSTicker::FDelegateHandle CameraReadyHandle;
	TFunction<void()> RestoreCamera;
END_DEFINE_SPEC(FSceneCaptureEditorFramebufferSpec)

void FSceneCaptureEditorFramebufferSpec::Define()
{
	AfterEach([this]()
	{
		FTSTicker::RemoveTicker(CameraReadyHandle);
		CameraReadyHandle.Reset();
		if (RestoreCamera)
		{
			RestoreCamera();
			RestoreCamera = nullptr;
		}
	});

	It(TEXT("ExcludesAllReflectionCaptureShapesFromAnnotations"), [this]()
	{
		if (GIsBuildMachine || !FApp::CanEverRender() || !GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport."));
			return;
		}

		UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
		if (!TestNotNull(TEXT("ReflectionLabels_TestWorld"), World))
		{
			return;
		}

		const FVector ActorLocation(1000.0, 0.0, 0.0);
		TArray<AActor*> Actors;
		ON_SCOPE_EXIT
		{
			for (AActor* Actor : Actors)
			{
				Actor->Destroy();
			}
		};
		for (UClass* ActorClass : { AStaticMeshActor::StaticClass(), ASphereReflectionCapture::StaticClass(),
			ABoxReflectionCapture::StaticClass() })
		{
			AActor* Actor = World->SpawnActor<AActor>(ActorClass, ActorLocation, FRotator::ZeroRotator);
			if (!TestNotNull(TEXT("ReflectionLabels_ActorCreated"), Actor))
			{
				return;
			}
			Actors.Add(Actor);
			TestFalse(TEXT("ReflectionLabels_ActorNotTransient"), Actor->HasAnyFlags(RF_Transient));
			TestFalse(TEXT("ReflectionLabels_ActorNotHidden"), Actor->IsHiddenEd());
			TestEqual(TEXT("ReflectionLabels_ActorAtVisiblePosition"), Actor->GetActorLocation(), ActorLocation);
		}

		FViewportAnnotationConfig Config;
		Config.GridSpacing = 0.0f;
		Config.MaxLabelDistance = 2000.0f;
		Config.MaxLabels = 4;
		const FSceneCaptureResult Result = USceneCaptureToolset::CaptureEditorViewport(FTransform::Identity, Config);
		TestFalse(TEXT("ReflectionLabels_HasImage"), Result.Image.Data.IsEmpty());
		if (!TestTrue(TEXT("ReflectionLabels_HasAnnotations"), Result.Annotations.IsSet()))
		{
			return;
		}
		const TArray<FViewportLabel>& Labels = Result.Annotations->LabeledActors;
		for (AActor* Actor : Actors)
		{
			const bool bLabeled = Labels.ContainsByPredicate([Actor](const FViewportLabel& Label)
			{
				return Label.Name == Actor->GetName();
			});
			TestEqual(*FString::Printf(TEXT("ReflectionLabels_%s"), *Actor->GetClass()->GetName()),
				bLabeled, Actor->IsA<AStaticMeshActor>());
		}
	});

	LatentIt(TEXT("LockedCameraPoseAndModifiersMatchTheRenderedFrame"), [this](const FDoneDelegate& Done)
	{
		FLevelEditorViewportClient* Client = GCurrentLevelEditingViewportClient;
		if (GIsBuildMachine || !FApp::CanEverRender() || !Client || !Client->Viewport)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport."));
			Done.Execute();
			return;
		}
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.ObjectFlags |= RF_Transient;
		ACameraActor* Camera = Client->GetWorld()->SpawnActor<ACameraActor>(SpawnParameters);
		if (!TestNotNull(TEXT("LockedCapture_CameraCreated"), Camera))
		{
			Done.Execute();
			return;
		}
		const FLevelViewportActorLock SavedLock = Client->GetActorLock();
		const FLevelViewportActorLock SavedCinematicLock = Client->GetCinematicActorLock();
		const bool bSavedLockedView = Client->bLockedCameraView;
		const bool bSavedCinematicControl = Client->AllowsCinematicControl();
		const FVector SavedLookAt = Client->GetLookAtLocation();
		const FVector SavedLocation = Client->GetViewLocation();
		const FRotator SavedRotation = Client->GetViewRotation();
		const float SavedFOV = Client->ViewFOV;
		const float SavedAspectRatio = Client->AspectRatio;
		RestoreCamera = [Client, Camera, SavedLock, SavedCinematicLock, bSavedLockedView, bSavedCinematicControl,
			SavedLocation, SavedRotation, SavedLookAt, SavedFOV, SavedAspectRatio]()
		{
			Client->SetActorLock(SavedLock);
			Client->SetCinematicActorLock(SavedCinematicLock);
			Client->bLockedCameraView = bSavedLockedView;
			Client->SetAllowCinematicControl(bSavedCinematicControl);
			Client->UpdateViewForLockedActor();
			Client->SetViewLocation(SavedLocation);
			Client->SetViewRotation(SavedRotation);
			Client->SetLookAtLocation(SavedLookAt);
			Client->ViewFOV = SavedFOV;
			Client->AspectRatio = SavedAspectRatio;
			Camera->Destroy();
		};
		Camera->SetActorLocation(FVector(-400.0, 100.0, 200.0));
		Camera->SetActorRotation(FRotator(-10.0, 25.0, 0.0));
		Camera->GetCameraComponent()->SetFieldOfView(60.0f);
		Camera->GetCameraComponent()->SetConstraintAspectRatio(true);
		Camera->GetCameraComponent()->SetAspectRatio(1.5f);
		Client->SetAllowCinematicControl(false);
		Client->bLockedCameraView = true;
		Client->SetActorLock(Camera);
		const double StartTime = FPlatformTime::Seconds();
		CameraReadyHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done, Client, Camera, StartTime](float)
		{
			if (!Client->GetActorLock().HasValidLockedElement() && FPlatformTime::Seconds() - StartTime < 5.0)
			{
				return true;
			}
			if (!TestTrue(TEXT("LockedCapture_LockReady"), Client->GetActorLock().HasValidLockedElement()))
			{
				Done.Execute();
				return false;
			}
			const FTransform ActorTransform = Camera->GetActorTransform();
			const FVector RequestedLocation(1234.5, -678.9, 250.0);
			const FRotator RequestedRotation(-15.0, 45.0, 0.0);
			int32 ModifierCalls = 0;
			const FDelegateHandle Modifier = Client->ViewModifiers.AddLambda([&ModifierCalls](FEditorViewportViewModifierParams& Params)
			{
				++ModifierCalls;
				Params.ViewInfo.FOV += 7.0f;
				Params.ViewInfo.Location.Z += 12.0;
			});
			ON_SCOPE_EXIT { Client->ViewModifiers.Remove(Modifier); };
			TGuardValue<bool> ApplyModifiers(Client->bShouldApplyViewModifiers, true);
			for (bool bAnnotated : { false, true })
			{
				Client->UpdateViewForLockedActor();
				const FVector BeforeLocation = Client->GetViewLocation();
				const FRotator BeforeRotation = Client->GetViewRotation();
				ModifierCalls = 0;
				TOptional<FViewportAnnotationConfig> Annotations;
				if (bAnnotated)
				{
					FViewportAnnotationConfig Config;
					Config.GridSpacing = 0.0f;
					Config.MaxLabelDistance = 0.0f;
					Annotations = Config;
				}
				const FSceneCaptureResult Result = USceneCaptureToolset::CaptureEditorViewport(
					FTransform(RequestedRotation, RequestedLocation), Annotations);
				TestFalse(TEXT("LockedCapture_Image"), Result.Image.Data.IsEmpty());
				TestTrue(TEXT("LockedCapture_ObservedCamera"), Result.Metadata.Camera.IsSet());
				TestEqual(TEXT("LockedCapture_ImageCamera"), Result.Image.CameraPosition.Get(FVector::ZeroVector), Result.Metadata.Camera.Get(FSceneCaptureCamera()).Location);
				TestEqual(TEXT("LockedCapture_ModifiersEvaluatedOnce"), ModifierCalls, 1);
				TestTrue(TEXT("LockedCapture_RenderedFOV"), FMath::IsNearlyEqual(Result.Metadata.Camera.Get(FSceneCaptureCamera()).FOV, 67.0f, 0.001f));
				TestTrue(TEXT("LockedCapture_RenderedLocation"), Result.Metadata.Camera.Get(FSceneCaptureCamera()).Location.Equals(RequestedLocation + FVector(0.0, 0.0, 12.0), 0.001));
				TestTrue(TEXT("LockedCapture_RenderedRotation"), Result.Metadata.Camera.Get(FSceneCaptureCamera()).Rotation.Equals(RequestedRotation, 0.001));
				TestEqual(TEXT("LockedCapture_LocationRestored"), Client->GetViewLocation(), BeforeLocation);
				TestTrue(TEXT("LockedCapture_RotationRestored"), Client->GetViewRotation().Equals(BeforeRotation));
				TestTrue(TEXT("LockedCapture_ActorUnchanged"), Camera->GetActorTransform().Equals(ActorTransform));
				TestTrue(TEXT("LockedCapture_LockPreserved"), Client->GetActorLock().GetLockedActor() == Camera);
			}

			const auto ProjectionModifier = FSceneViewExtensions::NewExtension<FViewportProjectionOffset>(Client->Viewport);
			ON_SCOPE_EXIT { ProjectionModifier->bActive = false; };
			for (ECameraProjectionMode::Type ProjectionMode : { ECameraProjectionMode::Perspective, ECameraProjectionMode::Orthographic })
			{
				Camera->GetCameraComponent()->SetProjectionMode(ProjectionMode);
				for (const FVector2D& Offset : { FVector2D(0.2, 0.0), FVector2D(0.0, -0.15) })
				{
					ProjectionModifier->Offset = Offset;
					for (bool bAnnotated : { false, true })
					{
						Client->UpdateViewForLockedActor();
						const FVector BeforeLocation = Client->GetViewLocation();
						const FRotator BeforeRotation = Client->GetViewRotation();
						TOptional<FViewportAnnotationConfig> Annotations;
						if (bAnnotated)
						{
							FViewportAnnotationConfig Config;
							Config.GridSpacing = 0.0f;
							Config.MaxLabelDistance = 0.0f;
							Annotations = Config;
						}
						const FSceneCaptureResult Result = USceneCaptureToolset::CaptureEditorViewport({}, Annotations);
						TestFalse(TEXT("AsymmetricCapture_Image"), Result.Image.Data.IsEmpty());
						TestTrue(TEXT("AsymmetricCapture_Dimensions"), Result.Width > 0 && Result.Height > 0);
						TestFalse(TEXT("AsymmetricCapture_NoCameraSnapshot"), Result.Metadata.Camera.IsSet());
						TestFalse(TEXT("AsymmetricCapture_NoImageFOV"), Result.Image.FOVDegrees.IsSet());
						TestTrue(TEXT("AsymmetricCapture_PoseAvailable"), Result.Image.CameraPosition.IsSet() && Result.Image.CameraRotation.IsSet());
						TestTrue(TEXT("AsymmetricCapture_Warning"), Result.Warnings.ContainsByPredicate([](const FString& Warning)
						{
							return Warning.Contains(TEXT("asymmetric viewport projection"));
						}));
						TestEqual(TEXT("AsymmetricCapture_Annotations"), Result.Annotations.IsSet(), bAnnotated);
						TestEqual(TEXT("AsymmetricCapture_LocationRestored"), Client->GetViewLocation(), BeforeLocation);
						TestTrue(TEXT("AsymmetricCapture_RotationRestored"), Client->GetViewRotation().Equals(BeforeRotation));
						TestTrue(TEXT("AsymmetricCapture_ActorUnchanged"), Camera->GetActorTransform().Equals(ActorTransform));
					}
				}
			}
			Done.Execute();
			return false;
		}));
	});
	It(TEXT("CaptureEditorViewport returns a PNG with no annotations when no config is provided"), [this]()
	{
		// Reads from the current level viewport client. Skip on build machines / headless
		// runs where GCurrentLevelEditingViewportClient is not set up.
		if (GIsBuildMachine || !FApp::CanEverRender() || !GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport (GCurrentLevelEditingViewportClient)."));
			return;
		}

		FSceneCaptureResult Result = USceneCaptureToolset::CaptureEditorViewport({}, {});

		TestFalse("Has image data", Result.Image.Data.IsEmpty());
		TestEqual("MIME type", Result.Image.MimeType, FString(TEXT("image/png")));
		TestTrue("Camera FOV matches projection type", GCurrentLevelEditingViewportClient->IsPerspective()
			? Result.Metadata.Camera.Get(FSceneCaptureCamera()).FOV > 0.f
			: Result.Metadata.Camera.Get(FSceneCaptureCamera()).ProjectionMode == ECameraProjectionMode::Orthographic);
		TestFalse("No annotation payload", Result.Annotations.IsSet());
		TestTrue("Observed camera available", Result.Metadata.Camera.IsSet());
		TestEqual("Reported output width", Result.Width, GCurrentLevelEditingViewportClient->Viewport->GetSizeXY().X);
		TestEqual("Reported output height", Result.Height, GCurrentLevelEditingViewportClient->Viewport->GetSizeXY().Y);
		TestTrue("Editor viewport provenance", Result.Metadata.Path == ESceneCapturePath::EditorViewport);
		TestTrue("View rectangle minimum", Result.Metadata.ViewRectMin.X >= 0 && Result.Metadata.ViewRectMin.Y >= 0);
		TestTrue("View rectangle within source", Result.Metadata.ViewRectMax.X <= Result.Width
			&& Result.Metadata.ViewRectMax.Y <= Result.Height);
		TestEqual("Source dimensions", Result.Metadata.SourceDimensions, FIntPoint(Result.Width, Result.Height));
	});

	It(TEXT("RejectsInvalidCameraTransformBeforeDraw"), [this]()
	{
		const FTransform InvalidPose(FQuat(0.0, 0.0, 0.0, 0.0), FVector::ZeroVector);
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&]()
		{
			Result = USceneCaptureToolset::CaptureEditorViewport(InvalidPose, {});
		});
		TestTrue(TEXT("InvalidPose_PreciseError"), Handler.GetException().Contains(TEXT("CaptureTransform must be finite with a normalized rotation")));
		TestTrue(TEXT("InvalidPose_DefaultResult"), Result.Image.Data.IsEmpty() && Result.Width == 0);
	});

	It(TEXT("CaptureEditorViewport echoes grid metadata when annotations are configured"), [this]()
	{
		// Reads from the current level viewport client. Skip on build machines / headless
		// runs where GCurrentLevelEditingViewportClient is not set up.
		if (GIsBuildMachine || !FApp::CanEverRender() || !GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport (GCurrentLevelEditingViewportClient)."));
			return;
		}

		FViewportAnnotationConfig Config;
		Config.GridSpacing = 500.f;
		Config.GridExtent = 5000.f;
		Config.GridHeight = 0.f;
		Config.MaxLabelDistance = 5000.f;

		FSceneCaptureResult Result = USceneCaptureToolset::CaptureEditorViewport({}, Config);

		TestFalse("Has image data", Result.Image.Data.IsEmpty());
		TestEqual("MIME type", Result.Image.MimeType, FString(TEXT("image/png")));
		TestTrue("Annotation payload available", Result.Annotations.IsSet());
		// Grid parameters are echoed back unchanged.
		TestEqual("Grid spacing echoed", Result.Annotations.Get(FViewportAnnotations()).Grid.SpacingCm, 500.f);
		TestEqual("Grid extent echoed", Result.Annotations.Get(FViewportAnnotations()).Grid.ExtentCm, 5000.f);
		TestEqual("Grid Height echoed", Result.Annotations.Get(FViewportAnnotations()).Grid.Height, 0.f);

	});

	It(TEXT("CaptureEditorViewport with CaptureTransform reflects the requested pose and restores the viewport camera"), [this]()
	{
		// Reads from the current level viewport client. Skip on build machines / headless
		// runs where GCurrentLevelEditingViewportClient is not set up.
		if (GIsBuildMachine || !FApp::CanEverRender() || !GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport (GCurrentLevelEditingViewportClient)."));
			return;
		}

		if (!GCurrentLevelEditingViewportClient->IsPerspective())
		{
			AddInfo(TEXT("Skipped: arbitrary pose rotation requires a perspective viewport."));
			return;
		}

		const FVector OriginalLocation = GCurrentLevelEditingViewportClient->GetViewLocation();
		const FRotator OriginalRotation = GCurrentLevelEditingViewportClient->GetViewRotation();

		const FVector RequestedLocation(1234.5f, -678.9f, 250.f);
		const FRotator RequestedRotation(-15.f, 45.f, 0.f);

		FScopedWidgetModeRestore WidgetModeRestore;
		TSharedPtr<FLevelEditorViewportClient> LinkedClient = MakeShared<FLevelEditorViewportClient>(nullptr);
		FSceneCaptureTestViewport LinkedViewport;
		LinkedViewport.SetViewportClient(LinkedClient);
		LinkedClient->Viewport = &LinkedViewport;
		LinkedClient->SetViewportType(LVT_Perspective);
		const FVector LinkedLocation(-350.0, 70.0, 220.0);
		const FRotator LinkedRotation(-20.0, 30.0, 0.0);
		LinkedClient->SetViewLocation(LinkedLocation);
		LinkedClient->SetViewRotation(LinkedRotation);
		const float LinkedZoom = LinkedClient->GetOrthoZoom();
		ULevelEditorViewportSettings* Settings = GetMutableDefault<ULevelEditorViewportSettings>();
		const bool bSavedLODViewLocking = Settings->bUseLODViewLocking;
		Settings->bUseLODViewLocking = true;
		LinkedViewport.InvalidationCount = 0;
		ON_SCOPE_EXIT
		{
			Settings->bUseLODViewLocking = bSavedLODViewLocking;
			LinkedClient->Viewport = nullptr;
		};

		FSceneCaptureResult Result = USceneCaptureToolset::CaptureEditorViewport(
			FTransform(RequestedRotation, RequestedLocation), {});
		TestEqual(TEXT("LinkedViewport_LocationRestored"), LinkedClient->GetViewLocation(), LinkedLocation);
		TestTrue(TEXT("LinkedViewport_RotationRestored"), LinkedClient->GetViewRotation().Equals(LinkedRotation));
		TestEqual(TEXT("LinkedViewport_ZoomRestored"), LinkedClient->GetOrthoZoom(), LinkedZoom);
		TestGreaterThan(TEXT("LinkedViewport_RedrawRequestedAfterRestore"), LinkedViewport.InvalidationCount, 0);

		// The captured image reports the requested pose, not the original viewport pose.
		TestFalse("Has image data", Result.Image.Data.IsEmpty());
		TestTrue("CameraLocation reflects requested pose", Result.Metadata.Camera.Get(FSceneCaptureCamera()).Location.Equals(RequestedLocation, 0.001));
		TestTrue("CameraRotation reflects requested pose", Result.Metadata.Camera.Get(FSceneCaptureCamera()).Rotation.Equals(RequestedRotation, 0.001));

		// The live viewport camera is restored on the way out.
		TestEqual("Live ViewLocation restored", GCurrentLevelEditingViewportClient->GetViewLocation(), OriginalLocation);
		const FRotator RestoredRotation = GCurrentLevelEditingViewportClient->GetViewRotation();
		TestEqual("Live ViewRotation pitch restored", RestoredRotation.Pitch, OriginalRotation.Pitch);
		TestEqual("Live ViewRotation yaw restored", RestoredRotation.Yaw, OriginalRotation.Yaw);
	});


	It(TEXT("ErrorsForUnknownViewport"), [this]()
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		FSceneCaptureResult Result;
		Handler.CaptureErrorsIn([&Result]()
		{
			Result = USceneCaptureToolset::CaptureEditorViewport({}, {}, false, FGuid::NewGuid());
		});
		TestFalse(TEXT("NoViewport_Error"), Handler.GetException().IsEmpty());
		TestTrue(TEXT("NoViewport_NoImage"), Result.Image.Data.IsEmpty());
	});

	It(TEXT("ErrorsOutsideEditorSession"), [this]()
	{
		TGuardValue<bool> NotEditor(GIsEditor, false);
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]()
		{
			USceneCaptureToolset::CaptureEditorViewport({}, {});
		});
		TestFalse(TEXT("NonEditor_Error"), Handler.GetException().IsEmpty());
	});

	It(TEXT("EncodesFreshSDRFramebufferAndRestoresShowFlags"), [this]()
	{
		FLevelEditorViewportClient* Client = GCurrentLevelEditingViewportClient;
		if (GIsBuildMachine || !FApp::CanEverRender() || !Client || !Client->Viewport || Client->Viewport->GetSceneHDREnabled())
		{
			AddInfo(TEXT("Skipped: requires an interactive SDR level viewport."));
			return;
		}
		const FEngineShowFlags SavedFlags = Client->EngineShowFlags;
		const FVector SavedLocation = Client->GetViewLocation();
		const FRotator SavedRotation = Client->GetViewRotation();
		// Only renderer submission counts: recalculating metadata cannot satisfy freshness.
		const auto DrawCounter = FSceneViewExtensions::NewExtension<FViewportDrawCounter>(Client->Viewport);
		const FSceneCaptureResult Result = USceneCaptureToolset::CaptureEditorViewport({}, {}, true);
		DrawCounter->bActive = false;
		TestEqual(TEXT("Framebuffer_FreshDrawSubmitted"), DrawCounter->DrawCount, 1);
		TArray<FColor> Expected;
		if (!TestTrue(TEXT("Framebuffer_Readable"), GetViewportScreenShot(Client->Viewport, Expected)))
		{
			return;
		}
		TArray<uint8> PNG;
		if (!TestTrue(TEXT("PNG_Base64Decoded"), FBase64::Decode(Result.Image.Data, PNG)))
		{
			return;
		}
		IImageWrapperModule& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> Wrapper = Images.CreateImageWrapper(EImageFormat::PNG);
		TArray64<uint8> Actual;
		if (!TestTrue(TEXT("PNG_Decoded"), Wrapper->SetCompressed(PNG.GetData(), PNG.Num())
			&& Wrapper->GetRaw(ERGBFormat::BGRA, 8, Actual)))
		{
			return;
		}
		TestEqual(TEXT("Framebuffer_Width"), Wrapper->GetWidth(), static_cast<int64>(Client->Viewport->GetSizeXY().X));
		TestEqual(TEXT("Framebuffer_ReportedWidth"), Result.Width, Client->Viewport->GetSizeXY().X);
		TestEqual(TEXT("Framebuffer_Height"), Wrapper->GetHeight(), static_cast<int64>(Client->Viewport->GetSizeXY().Y));
		TestEqual(TEXT("Framebuffer_ReportedHeight"), Result.Height, Client->Viewport->GetSizeXY().Y);
		if (TestEqual(TEXT("Framebuffer_ByteCount"), Actual.Num(), static_cast<int64>(Expected.Num()) * static_cast<int64>(sizeof(FColor))))
		{
			for (FColor& Pixel : Expected)
			{
				Pixel.A = 255;
			}
			TestTrue(TEXT("Framebuffer_PixelsMatch"), FMemory::Memcmp(Actual.GetData(), Expected.GetData(), Actual.Num()) == 0);
		}
		const FSceneCaptureResult WithoutUI = USceneCaptureToolset::CaptureEditorViewport({}, {}, false);
		TestFalse(TEXT("CaptureWithoutUI_Succeeds"), WithoutUI.Image.Data.IsEmpty());
		TestEqual(TEXT("Flags_ModeWidgetsRestored"), bool(Client->EngineShowFlags.ModeWidgets), bool(SavedFlags.ModeWidgets));
		TestEqual(TEXT("Flags_SelectionRestored"), bool(Client->EngineShowFlags.Selection), bool(SavedFlags.Selection));
		TestEqual(TEXT("Flags_OutlineRestored"), bool(Client->EngineShowFlags.SelectionOutline), bool(SavedFlags.SelectionOutline));
		TestEqual(TEXT("Camera_LocationUnchanged"), Client->GetViewLocation(), SavedLocation);
		TestTrue(TEXT("Camera_RotationUnchanged"), Client->GetViewRotation().Equals(SavedRotation));
	});
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
