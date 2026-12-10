// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneCaptureToolset.h"

#if WITH_EDITOR

#include "BitmapAnnotation.h"
#include "Components/PrimitiveComponent.h"
#include "Editor/GroupActor.h"
#include "Engine/LevelBounds.h"
#include "Engine/LevelScriptActor.h"
#include "Engine/ReflectionCapture.h"
#include "EngineUtils.h"
#include "GameFramework/DefaultPhysicsVolume.h"
#include "GameFramework/Info.h"
#include "ImageCore.h"
#include "Misc/ScopeExit.h"
#include "SceneCaptureFramebuffer.h"

#include "CoreGlobals.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LevelEditorViewport.h"
#include "Math/RotationMatrix.h"
#include "Recording/EditorViewportRegistry.h"
#include "SceneCaptureRecordingTypes.h"
#include "SEditorViewport.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "UnrealClient.h"

TArray<FSceneCaptureEditorViewport> USceneCaptureToolset::ListEditorViewports()
{
	if (!GIsEditor || IsRunningCommandlet())
	{
		return {};
	}
	return UE::SceneCaptureToolset::Recording::ListEditorViewports();
}

FSceneCaptureCameraInfo USceneCaptureToolset::GetActiveEditorView(const FGuid& ViewportId)
{
	FSceneCaptureCameraInfo Result;
	if (!GIsEditor || IsRunningCommandlet())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetActiveEditorView: no active editor level viewport is available."));
		return Result;
	}
	FLevelEditorViewportClient* Client = GCurrentLevelEditingViewportClient;
	FString ViewName = TEXT("Active editor level viewport");
	if (ViewportId.IsValid())
	{
		UE::SceneCaptureToolset::Recording::FResolvedEditorViewport Resolved;
		FString ResolveError;
		if (!UE::SceneCaptureToolset::Recording::ResolveEditorViewport(ViewportId, Resolved, ResolveError))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GetActiveEditorView: %s"), *ResolveError));
			return Result;
		}
		const TSharedPtr<FEditorViewportClient> ResolvedClient = Resolved.Widget->GetViewportClient();
		if (!ResolvedClient || !ResolvedClient->IsLevelEditorClient())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GetActiveEditorView: %s is not a level viewport, and Capture renders only Editor, PIE and Game worlds. Use CaptureEditorViewport to capture it."),
				*Resolved.DisplayName));
			return Result;
		}
		Client = static_cast<FLevelEditorViewportClient*>(ResolvedClient.Get());
		ViewName = MoveTemp(Resolved.DisplayName);
	}
	if (!Client || !Client->Viewport
		|| !Client->GetWorld() || !Client->GetWorld()->Scene)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetActiveEditorView: no active editor level viewport is available."));
		return Result;
	}
	const FIntPoint Size = Client->Viewport->GetSizeXY();
	if (Size.X <= 0 || Size.Y <= 0)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetActiveEditorView: the active viewport has zero size."));
		return Result;
	}

	// CalcSceneView accounts for actor locks, aspect constraints, view modifiers and axis-aligned ortho views.
	FSceneViewFamilyContext ViewFamily(FSceneViewFamily::ConstructionValues(
		Client->Viewport, Client->GetWorld()->Scene, Client->EngineShowFlags));
	ViewFamily.ViewMode = Client->GetViewMode();
	const FSceneView* View = Client->CalcSceneView(&ViewFamily);
	if (!View)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetActiveEditorView: failed to resolve the viewport projection."));
		return Result;
	}
	const FMatrix& Projection = View->ProjectionMatrixUnadjustedForRHI;
	const int32 OffsetRow = View->IsPerspectiveProjection() ? 2 : 3;
	if (!FMath::IsFinite(Projection.M[0][0]) || !FMath::IsFinite(Projection.M[1][1])
		|| Projection.M[0][0] <= 0.0 || Projection.M[1][1] <= 0.0
		|| !FMath::IsNearlyZero(Projection.M[OffsetRow][0]) || !FMath::IsNearlyZero(Projection.M[OffsetRow][1]))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetActiveEditorView: asymmetric or degenerate viewport projections cannot be represented by FSceneCaptureCamera."));
		return Result;
	}

	Result.World = Client->GetWorld();
	Result.Name = ViewName;
	Result.Source = ESceneCaptureViewSource::EditorViewport;
	Result.SourceDimensions = View->UnscaledViewRect.Size();
	Result.Camera.Location = View->ViewMatrices.GetViewOrigin();
	const FMatrix& ViewToWorld = View->ViewMatrices.GetViewToWorld();
	Result.Camera.Rotation = FRotationMatrix::MakeFromXZ(
		ViewToWorld.TransformVector(FVector::ZAxisVector),
		ViewToWorld.TransformVector(FVector::YAxisVector)).Rotator();
	if (View->IsPerspectiveProjection())
	{
		Result.Camera.ProjectionMode = ECameraProjectionMode::Perspective;
		Result.Camera.FOV = static_cast<float>(FMath::RadiansToDegrees(2.0 * FMath::Atan(1.0 / Projection.M[0][0])));
		Result.Camera.PerspectiveNearClipPlane = FSceneViewProjectionData::GetNearPlaneFromProjectionMatrix(Projection);
	}
	else
	{
		if (!FMath::IsFinite(Projection.M[2][2]) || Projection.M[2][2] >= 0.0)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("GetActiveEditorView: the orthographic viewport has invalid clipping planes."));
			return {};
		}
		Result.Camera.ProjectionMode = ECameraProjectionMode::Orthographic;
		Result.Camera.OrthoWidth = static_cast<float>(2.0 / Projection.M[0][0]);
		const double NearPlane = FSceneViewProjectionData::GetNearPlaneFromProjectionMatrix(Projection);
		Result.Camera.OrthographicClipPlanes = FVector2D(NearPlane, NearPlane - 1.0 / Projection.M[2][2]);
	}
	return Result;
}

FSceneCaptureResult USceneCaptureToolset::CaptureActiveEditorView(const FString& Mode, const FSceneCaptureOptions& Options)
{
	const FSceneCaptureCameraInfo View = GetActiveEditorView();
	if (!View.World)
	{
		return {};
	}
	FSceneCaptureResult Result = Capture(View.World, View.Camera, Mode, Options);
	if (!Result.Image.Data.IsEmpty())
	{
		Result.Metadata.ViewSource = View.Name;
	}
	return Result;
}

namespace
{
	using namespace UE::ToolsetRegistry::BitmapAnnotation;

	struct FRenderedViewportView
	{
		FMatrix WorldToClip;
		FMatrix ViewToWorld;
		FMatrix Projection;
		FVector Origin;
		FIntRect ViewRect;
		bool bPerspective;
	};

	class FViewportViewObserver final : public FSceneViewExtensionBase
	{
	public:
		FViewportViewObserver(const FAutoRegister& AutoRegister, FViewport* InViewport)
			: FSceneViewExtensionBase(AutoRegister), TargetViewport(InViewport)
		{
		}

		virtual void PostCreateSceneRenderer(const FSceneViewFamily& Family, ISceneRenderer* Renderer) override
		{
			if (bArmed && Family.RenderTarget == TargetViewport && !Family.EngineShowFlags.HitProxies && Family.Views.Num() == 1)
			{
				// All game-thread view modifiers have run. Own the values because the renderer
				// can keep this extension alive after the caller and original view family return.
				const FSceneView& View = *Family.Views[0];
				CapturedView = FRenderedViewportView{
					View.ViewMatrices.GetWorldToClip(), View.ViewMatrices.GetViewToWorld(),
					View.ProjectionMatrixUnadjustedForRHI, View.ViewMatrices.GetViewOrigin(),
					View.UnscaledViewRect, View.IsPerspectiveProjection() };
			}
		}

		bool bArmed = true;
		TOptional<FRenderedViewportView> CapturedView;

	protected:
		virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override
		{
			return bArmed && Context.Viewport == TargetViewport;
		}

	private:
		FViewport* TargetViewport;
	};
	/**
	 * Returns true for actors that exist in most levels but aren't meaningful to label
	 * for a vision agent: world settings, nav data, game mode, game session, light /
	 * physics / volume markers, etc.
	 *
	 * The strategy is layered so renames of individual engine classes don't silently
	 * fall through:
	 *   1. AInfo subclasses are conceptually "info" / management actors (WorldSettings,
	 *      GameMode, GameState, PlayerState, GameSession, GameNetworkManager,
	 *      NavigationSystemBase, etc.) — Epic groups these explicitly.
	 *   2. Actors with no UPrimitiveComponent have nothing to look at — pure logic /
	 *      data actors (LevelScriptActor, AtmosphericFog, etc.).
	 *   3. A small explicit allow-list catches stragglers that have primitives but
	 *      are still uninteresting to the agent (level bounds, default physics volume,
	 *      reflection captures, group actors).
	 */
	bool IsManagementActor(AActor* Actor)
	{
		if (!Actor)
		{
			return true;
		}

		if (Actor->IsA<AInfo>())
		{
			return true;
		}

		TArray<UPrimitiveComponent*> Primitives;
		Actor->GetComponents<UPrimitiveComponent>(Primitives);
		if (Primitives.IsEmpty())
		{
			return true;
		}

		static const UClass* const ManagementClasses[] = {
			ALevelBounds::StaticClass(),
			ADefaultPhysicsVolume::StaticClass(),
			AReflectionCapture::StaticClass(),
			AGroupActor::StaticClass(),
			ALevelScriptActor::StaticClass(), // Designer could attach a primitive; never user-meaningful regardless.
		};
		for (const UClass* ManagementClass : ManagementClasses)
		{
			if (Actor->IsA(ManagementClass))
			{
				return true;
			}
		}
		return false;
	}

}

FSceneCaptureResult USceneCaptureToolset::CaptureEditorViewport(
	TOptional<FTransform> CaptureTransform,
	TOptional<FViewportAnnotationConfig> Annotations,
	bool bShowUI,
	const FGuid& ViewportId)
{
	using namespace UE::ToolsetRegistry::BitmapAnnotation;

	FSceneCaptureResult Out;

	if (CaptureTransform.IsSet() && !CaptureTransform->IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CaptureEditorViewport: CaptureTransform must be finite with a normalized rotation."));
		return {};
	}

	// --- 1. Find the viewport and capture its framebuffer -----------------------------------
	// Capture it as presented, including its camera locks and post-processing.
	if (!GIsEditor || IsRunningCommandlet())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CaptureEditorViewport: no editor viewport is available."));
		return Out;
	}
	UE::SceneCaptureToolset::Recording::FResolvedEditorViewport Resolved;
	FString ResolveError;
	if (!UE::SceneCaptureToolset::Recording::ResolveEditorViewport(ViewportId, Resolved, ResolveError))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CaptureEditorViewport: %s"), *ResolveError));
		return Out;
	}
	if (!Resolved.bIsShown)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CaptureEditorViewport: the viewport %s is in a background tab or a hidden or minimized window. Ask the user to bring it to the front; ListEditorViewports reports bIsVisible."),
			*Resolved.DisplayName));
		return Out;
	}
	const TSharedPtr<FEditorViewportClient> ViewportClientPtr = Resolved.Widget->GetViewportClient();
	FEditorViewportClient* ViewportClient = ViewportClientPtr.Get();
	if (!ViewportClient || !ViewportClient->Viewport || !ViewportClient->GetScene())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CaptureEditorViewport: the viewport %s has no scene to capture."), *Resolved.DisplayName));
		return Out;
	}

	FViewport* Viewport = ViewportClient->Viewport;
	const FIntPoint Size = Viewport->GetSizeXY();
	if (Size.X <= 0 || Size.Y <= 0)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Viewport has zero size."));
		return Out;
	}

	// Save the viewport state we may modify (camera pose + UI show flags). We use the
	// low-level SetViewLocation / SetViewRotation rather than SetViewLocationForOrbiting so
	// the orbit pivot isn't disturbed — restore is then a clean round-trip. ON_SCOPE_EXIT
	// guarantees restoration on every return path, including failures.
	const FVector SavedLocation = ViewportClient->GetViewLocation();
	const FRotator SavedRotation = ViewportClient->GetViewRotation();
	const bool bSavedModeWidgets = ViewportClient->EngineShowFlags.ModeWidgets != 0;
	const bool bSavedSelectionOutline = ViewportClient->EngineShowFlags.SelectionOutline != 0;
	const bool bSavedSelection = ViewportClient->EngineShowFlags.Selection != 0;

	// Drawing with LOD view locking propagates this camera to other level viewports.
	// Preserve those cameras as well, without changing the LOD settings used to render.
	struct FLinkedCameraState
	{
		FLevelEditorViewportClient* Client;
		FVector Location;
		FRotator Rotation;
		float OrthoZoom;
	};
	TArray<FLinkedCameraState> LinkedCameras;
	if (ViewportClient->IsLevelEditorClient() && GetDefault<ULevelEditorViewportSettings>()->bUseLODViewLocking)
	{
		for (FLevelEditorViewportClient* LinkedClient : GEditor->GetLevelViewportClients())
		{
			if (LinkedClient && LinkedClient != ViewportClient && LinkedClient->Viewport
				&& LinkedClient->GetScene() == ViewportClient->GetScene()
				&& LinkedClient->GetViewportType() == ViewportClient->GetViewportType())
			{
				LinkedCameras.Add({ LinkedClient, LinkedClient->GetViewLocation(), LinkedClient->GetViewRotation(), LinkedClient->GetOrthoZoom() });
			}
		}
	}

	const bool bModifyTransform = CaptureTransform.IsSet();
	const bool bModifyShowFlags = !bShowUI;

	if (bModifyTransform)
	{
		ViewportClient->SetViewLocation(CaptureTransform->GetLocation());
		ViewportClient->SetViewRotation(CaptureTransform->Rotator());
	}
	if (bModifyShowFlags)
	{
		ViewportClient->EngineShowFlags.SetModeWidgets(false);
		ViewportClient->EngineShowFlags.SetSelectionOutline(false);
		ViewportClient->EngineShowFlags.SetSelection(false);
	}

	ON_SCOPE_EXIT
	{
		TArray<FLevelEditorViewportClient*> LinkedToInvalidate;
		for (const FLinkedCameraState& State : LinkedCameras)
		{
			const bool bCameraChanged = State.Client->GetViewLocation() != State.Location
				|| State.Client->GetViewRotation() != State.Rotation
				|| State.Client->GetOrthoZoom() != State.OrthoZoom;
			State.Client->SetViewLocation(State.Location);
			State.Client->SetViewRotation(State.Rotation);
			State.Client->SetOrthoZoom(State.OrthoZoom);
			if (bCameraChanged)
			{
				LinkedToInvalidate.Add(State.Client);
			}
		}
		if (bModifyTransform)
		{
			ViewportClient->SetViewLocation(SavedLocation);
			ViewportClient->SetViewRotation(SavedRotation);
		}
		if (bModifyShowFlags)
		{
			ViewportClient->EngineShowFlags.SetModeWidgets(bSavedModeWidgets);
			ViewportClient->EngineShowFlags.SetSelectionOutline(bSavedSelectionOutline);
			ViewportClient->EngineShowFlags.SetSelection(bSavedSelection);
		}
		if (bModifyTransform || bModifyShowFlags)
		{
			ViewportClient->Invalidate();
		}
		for (FLevelEditorViewportClient* LinkedClient : LinkedToInvalidate)
		{
			LinkedClient->Invalidate();
		}
	};

	// GetViewportScreenShot reads the *current* framebuffer. Redraw unconditionally
	// to pick up all recent edits.
	const auto ViewObserver = FSceneViewExtensions::NewExtension<FViewportViewObserver>(Viewport);
	Viewport->Draw();
	ViewObserver->bArmed = false;
	if (!ViewObserver->CapturedView.IsSet())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CaptureEditorViewport: the redraw did not produce a single camera view."));
		return {};
	}
	const FRenderedViewportView& CaptureView = ViewObserver->CapturedView.GetValue();

	TArray<FColor> Bitmap;
	const bool bHDR = Viewport->GetSceneHDREnabled();
	bool bRead = false;
	if (bHDR)
	{
		const EDisplayOutputFormat OutputFormat = Viewport->GetDisplayOutputFormat();
		if (!UE::SceneCaptureToolset::IsSupportedHDRFramebufferFormat(OutputFormat))
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("CaptureEditorViewport: unsupported HDR output encoding."));
			return {};
		}
		TArray<FLinearColor> HDRPixels;
		bRead = GetViewportScreenShotHDR(Viewport, HDRPixels)
			&& UE::SceneCaptureToolset::ConvertHDRFramebufferToSDR(HDRPixels, Size, OutputFormat, Bitmap);
		if (bRead)
		{
			Out.Warnings.Add(TEXT("HDR framebuffer converted to 8-bit sRGB; out-of-range channels are clipped."));
		}
	}
	else
	{
		bRead = GetViewportScreenShot(Viewport, Bitmap);
	}
	if (!bRead || static_cast<int64>(Size.X) * Size.Y != Bitmap.Num())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to capture viewport framebuffer."));
		return {};
	}

	// GetViewportScreenShot returns pixels with varying alpha; force opaque so the PNG output
	// is a normal RGB image rather than something with transparent holes.
	constexpr bool bForceOpaque = true;

	FSceneCaptureCamera RenderedCamera;
	RenderedCamera.Location = CaptureView.Origin;
	RenderedCamera.Rotation = FRotationMatrix::MakeFromXZ(
		CaptureView.ViewToWorld.TransformVector(FVector::ZAxisVector),
		CaptureView.ViewToWorld.TransformVector(FVector::YAxisVector)).Rotator();
	const FMatrix& Projection = CaptureView.Projection;
	const double HorizontalScale = Projection.M[0][0];
	if (!FMath::IsFinite(HorizontalScale) || HorizontalScale <= 0.0
		|| (!CaptureView.bPerspective && (!FMath::IsFinite(Projection.M[2][2]) || Projection.M[2][2] >= 0.0)))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CaptureEditorViewport: invalid rendered camera projection."));
		return {};
	}
	if (CaptureView.bPerspective)
	{
		RenderedCamera.ProjectionMode = ECameraProjectionMode::Perspective;
		RenderedCamera.FOV = static_cast<float>(FMath::RadiansToDegrees(2.0 * FMath::Atan(1.0 / HorizontalScale)));
		RenderedCamera.PerspectiveNearClipPlane = FSceneViewProjectionData::GetNearPlaneFromProjectionMatrix(Projection);
	}
	else
	{
		RenderedCamera.ProjectionMode = ECameraProjectionMode::Orthographic;
		RenderedCamera.FOV = 0.0f;
		RenderedCamera.OrthoWidth = static_cast<float>(2.0 / HorizontalScale);
		const double NearPlane = FSceneViewProjectionData::GetNearPlaneFromProjectionMatrix(Projection);
		RenderedCamera.OrthographicClipPlanes = FVector2D(NearPlane, NearPlane - 1.0 / Projection.M[2][2]);
	}
	Out.Width = Size.X;
	Out.Height = Size.Y;
	Out.Metadata.Path = ESceneCapturePath::EditorViewport;
	const int32 OffsetRow = CaptureView.bPerspective ? 2 : 3;
	const bool bCameraRepresentable = FMath::IsNearlyZero(Projection.M[OffsetRow][0])
		&& FMath::IsNearlyZero(Projection.M[OffsetRow][1]);
	if (bCameraRepresentable)
	{
		Out.Metadata.Camera = RenderedCamera;
	}
	else
	{
		Out.Warnings.Add(TEXT("Camera metadata and image FOV omitted: asymmetric viewport projection cannot be represented by FSceneCaptureCamera."));
	}
	Out.Metadata.ViewSource = Resolved.DisplayName;
	Out.Metadata.SourceDimensions = Size;
	Out.Metadata.ViewRectMin = CaptureView.ViewRect.Min;
	Out.Metadata.ViewRectMax = CaptureView.ViewRect.Max;
	Out.Metadata.RequestFrameNumber = GFrameCounter;
	if (UWorld* World = ViewportClient->GetWorld())
	{
		// An asset editor's preview world is not one Capture accepts, so bCanCapture follows ListWorlds.
		Out.Metadata.World.World = World;
		Out.Metadata.World.WorldType = World->WorldType;
		Out.Metadata.World.MapPath = World->GetPackage()->GetName();
		for (const FSceneCaptureWorldInfo& Info : ListWorlds())
		{
			if (Info.World == World)
			{
				Out.Metadata.World = Info;
				break;
			}
		}
		Out.Metadata.WorldTimeSeconds = World->GetTimeSeconds();
	}
	Out.Image.CameraPosition = RenderedCamera.Location;
	Out.Image.CameraRotation = RenderedCamera.Rotation;
	if (CaptureView.bPerspective && bCameraRepresentable)
	{
		Out.Image.FOVDegrees = RenderedCamera.FOV;
	}
	Out.Image.Label = Resolved.DisplayName;

	// Plain capture: skip annotation overlay, encode the framebuffer as-is, and return.
	if (!Annotations.IsSet())
	{
		if (!Out.Image.SetFromImageView(FImageView(Bitmap.GetData(), Size.X, Size.Y), bForceOpaque))
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to encode viewport screenshot."));
			return {};
		}
		return Out;
	}

	const FViewportAnnotationConfig& Config = Annotations.GetValue();
	Out.Annotations.Emplace();
	Out.Annotations->Grid.SpacingCm = Config.GridSpacing;
	Out.Annotations->Grid.ExtentCm = Config.GridExtent;
	Out.Annotations->Grid.Height = Config.GridHeight;

	// Wrap the framebuffer in a canvas so drawing primitives don't need to re-thread
	// Bitmap + Size through every call.
	FBitmapCanvas Canvas(Bitmap, Size);

	const FMatrix ViewProj = CaptureView.WorldToClip;
	const FVector CamLoc = RenderedCamera.Location;

	// --- 3. Draw the multi-LOD 3D grid ------------------------------------------------------
	// GridSpacing <= 0 disables the grid entirely.
	if (Config.GridSpacing > 0.f)
	{
		DrawWorldGrid(Canvas, ViewProj, CamLoc, RenderedCamera.Rotation.Vector(),
			Config.GridSpacing, Config.GridExtent, Config.GridHeight, Config.MaxLabelDistance);
	}

	// --- 4. Collect labeled actors and lay out their text ----------------------------------
	// MaxLabelDistance <= 0 disables actor labels entirely.
	if (Config.MaxLabelDistance > 0.f)
	{
		UWorld* World = ViewportClient->GetWorld();
		if (World)
		{
			// Collect candidates from the actor iterator. FActorEntry is intentionally a
			// superset of BitmapAnnotation::FActorLabelCandidate: the renderer only needs
			// what's drawn (text + screen pos + scale), while we also need Name/Class/
			// WorldPos/Distance to populate the public FViewportLabel output. Keeping
			// the rendering struct minimal lets it stay decoupled from FViewportLabel.
			struct FActorEntry
			{
				FString Name;
				FString DisplayLabel;
				UClass* Class = nullptr;
				FVector WorldPos = FVector::ZeroVector;
				int32 ScreenX = 0;
				int32 ScreenY = 0;
				float Distance = 0.f;
				int32 TextScale = 1;
			};
			TArray<FActorEntry> Entries;

			for (TActorIterator<AActor> It(World); It; ++It)
			{
				AActor* Actor = *It;
				if (!Actor || Actor->IsPendingKillPending() || Actor->IsHiddenEd())
				{
					continue;
				}
				if (Actor->HasAnyFlags(RF_Transient))
				{
					continue;
				}

				UClass* ActorClass = Actor->GetClass();

				if (Config.ClassFilter && !ActorClass->IsChildOf(Config.ClassFilter))
				{
					continue;
				}

				if (IsManagementActor(Actor))
				{
					continue;
				}

				const FVector ActorLocation = Actor->GetActorLocation();
				const float Distance = FVector::Dist(CamLoc, ActorLocation);
				if (Distance > Config.MaxLabelDistance)
				{
					continue;
				}

				int32 ScreenX, ScreenY;
				if (!ProjectWorldToScreen(ActorLocation, ViewProj, Size, ScreenX, ScreenY))
				{
					continue;
				}
				// Allow a small off-screen margin so partially-off labels can still anchor.
				if (ScreenX < -100 || ScreenX >= Size.X + 100 || ScreenY < -50 || ScreenY >= Size.Y + 50)
				{
					continue;
				}

				// Preserve the canonical (level-unique) name as identity; the drawn label
				// uses the friendlier GetActorLabel if available, but that isn't unique so
				// we don't rely on it for reference.
				const FString ActorName = Actor->GetName();
				FString DisplayLabel = Actor->GetActorLabel();
				if (DisplayLabel.IsEmpty())
				{
					DisplayLabel = ActorName;
				}
				if (DisplayLabel.Len() > 30)
				{
					DisplayLabel = DisplayLabel.Left(27) + TEXT("...");
				}

				const FString PosStr = FString::Printf(TEXT(" @(%d,%d,%d)"),
					FMath::RoundToInt32(ActorLocation.X / 100.0),
					FMath::RoundToInt32(ActorLocation.Y / 100.0),
					FMath::RoundToInt32(ActorLocation.Z / 100.0));

				FActorEntry Entry;
				Entry.Name         = ActorName;
				Entry.DisplayLabel = DisplayLabel + PosStr;
				Entry.Class        = ActorClass;
				Entry.WorldPos     = ActorLocation;
				Entry.ScreenX      = ScreenX;
				Entry.ScreenY      = ScreenY;
				Entry.Distance     = Distance;
				Entry.TextScale    = (Distance < 2000.f) ? 2 : 1;
				Entries.Add(MoveTemp(Entry));
			}

			// Nearest actors get first dibs on label placement.
			Entries.Sort([](const FActorEntry& A, const FActorEntry& B)
			{
				return A.Distance < B.Distance;
			});

			// Cap labels to keep the image readable.
			if (Config.MaxLabels > 0 && Entries.Num() > Config.MaxLabels)
			{
				Entries.SetNum(Config.MaxLabels);
			}

			// Build candidate list for the rendering pass and emit public output entries.
			TArray<FActorLabelCandidate> Candidates;
			Candidates.Reserve(Entries.Num());
			Out.Annotations->LabeledActors.Reserve(Entries.Num());

			for (const FActorEntry& Entry : Entries)
			{
				FActorLabelCandidate Cand;
				Cand.DisplayLabel = Entry.DisplayLabel;
				Cand.ScreenX      = Entry.ScreenX;
				Cand.ScreenY      = Entry.ScreenY;
				Cand.TextScale    = Entry.TextScale;
				Candidates.Add(MoveTemp(Cand));

				FViewportLabel OutLabel;
				OutLabel.Name           = Entry.Name;
				OutLabel.Label          = Entry.DisplayLabel;
				OutLabel.Class          = Entry.Class;
				OutLabel.ScreenPosition = FIntPoint(Entry.ScreenX, Entry.ScreenY);
				OutLabel.WorldLocation  = Entry.WorldPos;
				OutLabel.DistanceCm     = Entry.Distance;
				Out.Annotations->LabeledActors.Add(MoveTemp(OutLabel));
			}

			DrawActorLabels(Canvas, Candidates);
		}
	}

	// --- 5. Encode result -------------------------------------------------------------------
	if (!Out.Image.SetFromImageView(FImageView(Bitmap.GetData(), Size.X, Size.Y), bForceOpaque))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to encode annotated viewport screenshot."));
		return {};
	}

	return Out;
}


#endif // WITH_EDITOR
