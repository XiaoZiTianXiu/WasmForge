// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasViewportCameraTools.h"

#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"
#include "Containers/ArrayView.h"
#include "CoreGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "JsonDomBuilder.h"
#include "LevelEditorViewport.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Math/Matrix.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "UnrealCanvasRenderCommon.h"
#include "ModelContextProtocolToolResults.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "ScopedTransaction.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Subsystems/EditorSubsystemBlueprintLibrary.h"
#include "UObject/Package.h"
#include "UObject/WeakObjectPtr.h"
#include "ViewportCameraTransform.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasViewportCameraTools"

namespace UE::UnrealCanvasBridge::ViewportCamera
{
	namespace Private
	{
		/** ULevelEditorSubsystem::SetLevelViewportFOV clamps the viewport's own lens to this range. */
		constexpr double ViewportMinFieldOfView = 5.0;
		constexpr double ViewportMaxFieldOfView = 170.0;

		const TCHAR* const NoViewport = TEXT("No active level editor viewport found. Open a level viewport and try again.");
		const TCHAR* const SequencerLock = TEXT("Sequencer locks the viewport to its camera cuts, so its camera can't be moved from here. "
			"Turn off the camera cut lock in Sequencer, or move the camera in Sequencer.");
		const TCHAR* const NothingChanged = TEXT("Nothing changed: the request named no location, rotation or field of view.");

		/** The number in Object's Axis field, left unset when there is none. False, with the reason, when it is no finite number. */
		bool ReadAxis(const FJsonObject& Object, const TCHAR* Path, const TCHAR* Axis, TOptional<double>& OutValue, FString& OutError)
		{
			const TSharedPtr<FJsonValue> Value = Object.TryGetField(Axis);
			if (!Value.IsValid() || Value->IsNull())
			{
				return true;
			}
			double Number = 0.0;
			if (Value->Type != EJson::Number || !Value->TryGetNumber(Number) || !FMath::IsFinite(Number))
			{
				OutError = FString::Printf(TEXT("%s.%s must be a finite number."), Path, Axis);
				return false;
			}
			OutValue = Number;
			return true;
		}

		/** The object in Parent's Field, null when there is none. False, with the reason, when it is no object. */
		bool ReadObject(
			const FJsonObject& Parent,
			const TCHAR* Field,
			const TCHAR* Path,
			const TCHAR* Shape,
			TSharedPtr<FJsonObject>& OutObject,
			FString& OutError)
		{
			const TSharedPtr<FJsonValue> Value = Parent.TryGetField(Field);
			if (!Value.IsValid() || Value->IsNull())
			{
				return true;
			}
			if (Value->Type != EJson::Object)
			{
				OutError = FString::Printf(TEXT("%s must be an object %s."), Path, Shape);
				return false;
			}
			OutObject = Value->AsObject();
			return true;
		}

		/** Where the viewport looks from, and the camera view it looks through when it takes one from the actor it pilots. */
		struct FCameraView
		{
			FVector Location = FVector::ZeroVector;
			FRotator Rotation = FRotator::ZeroRotator;

			/** The view of the piloted actor's view component, under Exact Camera View. */
			TOptional<FMinimalViewInfo> Lens;

			/** That component, its actor and both names, to find it again after a move: moving a Blueprint's actor reruns its
			 *  construction script, which makes the components it adds anew under the same names, and respawns the actor of
			 *  a child actor component under the same name. */
			TWeakObjectPtr<UActorComponent> ViewComponent;
			TWeakObjectPtr<AActor> ViewComponentOwner;
			FName ViewComponentName;
			FName ViewComponentOwnerName;
			TWeakObjectPtr<AActor> Pilot;
		};

		/** What a move did, as the result reports it. */
		struct FMoved
		{
			/** "viewport" or "pilot". */
			const TCHAR* What = TEXT("viewport");
			bool bUndoable = false;
			FString Note;

			/** The pilot's view component after the move, for reading the camera back. */
			UActorComponent* ViewComponent = nullptr;

			/** The view came through a component that could not be found after the move. */
			bool bViewComponentLost = false;
		};

		/**
		 * The view component a move made anew, and the actor it was made for. FindViewComponentForActor caches the old one,
		 * dead, until the viewport's next tick; until it finds the new one, reads take this one.
		 */
		struct FRemadeViewComponent
		{
			TWeakObjectPtr<const AActor> Pilot;
			TWeakObjectPtr<UActorComponent> Component;
		};
		FRemadeViewComponent RemadeViewComponent;

		/** The actor Client shows the view of: Sequencer's camera under its camera cut lock, else the one the user pilots. */
		AActor* GetPilot(const FLevelEditorViewportClient& Client)
		{
			if (AActor* CinematicActor = Client.GetCinematicActorLock().GetLockedActor())
			{
				return CinematicActor;
			}
			return Client.GetActiveActorLock().Get();
		}

		/**
		 * The viewport the tools act on: the render's (FindActivePerspectiveViewportClient), except that the current
		 * viewport also counts while it pilots an actor through an orthographic camera, which makes it report itself
		 * orthographic (FEditorViewportClient::GetViewportType) though its own view is a perspective one.
		 */
		FLevelEditorViewportClient* FindViewportClient()
		{
			FLevelEditorViewportClient* Current = GCurrentLevelEditingViewportClient;
			if (Current && (Current->ViewportType == LVT_Perspective || Current->ViewportType == LVT_None) && GetPilot(*Current))
			{
				return Current;
			}
			return UE::UnrealCanvasBridge::Render::FindActivePerspectiveViewportClient();
		}

		/**
		 * Where Client looks from, as it takes it from a piloted actor each tick (FLevelEditorViewportClient::
		 * UpdateViewForLockedActor): under Exact Camera View the view of the component the editor views the actor
		 * through, else the actor's own transform. A free viewport's own view. KnownViewComponent stands in for the
		 * editor's choice of component after a move that made it anew, as the editor caches that choice for the frame.
		 */
		FCameraView GetView(const FLevelEditorViewportClient& Client, AActor* Pilot, UActorComponent* KnownViewComponent = nullptr)
		{
			FCameraView View;
			if (!Pilot)
			{
				if (Client.bUsingOrbitCamera)
				{
					// Orbit mode keeps the view location and rotation relative to the look-at, as ToggleOrbitCamera converts them.
					const FMatrix CameraToWorld = Client.GetViewTransform().ComputeOrbitMatrix().InverseFast();
					View.Location = CameraToWorld.GetOrigin();
					View.Rotation = CameraToWorld.Rotator();
					return View;
				}
				View.Location = Client.GetViewLocation();
				View.Rotation = Client.GetViewRotation();
				return View;
			}
			if (Client.bLockedCameraView)
			{
				UActorComponent* Component = KnownViewComponent;
				if (!Component)
				{
					Component = FLevelEditorViewportClient::FindViewComponentForActor(Pilot);
					if (Component)
					{
						RemadeViewComponent = {};
					}
					else if (RemadeViewComponent.Pilot.Get() == Pilot)
					{
						Component = RemadeViewComponent.Component.Get();
					}
				}
				FMinimalViewInfo ViewInfo;
				if (Component && Component->GetEditorPreviewInfo(0.0f, ViewInfo))
				{
					View.Location = ViewInfo.Location;
					View.Rotation = ViewInfo.Rotation;
					View.Lens = ViewInfo;
					View.ViewComponent = Component;
					View.ViewComponentOwner = Component->GetOwner();
					View.ViewComponentName = Component->GetFName();
					View.ViewComponentOwnerName = Component->GetOwner() ? Component->GetOwner()->GetFName() : NAME_None;
					View.Pilot = Pilot;
					return View;
				}
			}
			View.Location = Pilot->GetActorLocation();
			View.Rotation = Pilot->GetActorRotation();
			return View;
		}

		/** The actor named Name among Pilot and the actors attached to it, at any depth. */
		const AActor* FindPilotActor(const AActor& Pilot, FName Name)
		{
			if (Pilot.GetFName() == Name)
			{
				return &Pilot;
			}
			TArray<AActor*> Attached;
			Pilot.GetAttachedActors(Attached, /*bResetArray*/ true, /*bRecursivelyIncludeAttachedActors*/ true);
			for (const AActor* Actor : Attached)
			{
				if (IsValid(Actor) && Actor->GetFName() == Name)
				{
					return Actor;
				}
			}
			return nullptr;
		}

		/**
		 * View's component as it is now: itself, or the namesake a move that reran a construction script made, on its
		 * actor or, when that actor was respawned (a child actor component's), on the actor of the same name attached to
		 * the pilot.
		 */
		UActorComponent* GetViewComponentNow(const FCameraView& View)
		{
			if (UActorComponent* Component = View.ViewComponent.Get(); IsValid(Component))
			{
				return Component;
			}
			const AActor* Owner = View.ViewComponentOwner.Get();
			if (!IsValid(Owner))
			{
				const AActor* Pilot = View.Pilot.Get();
				Owner = Pilot ? FindPilotActor(*Pilot, View.ViewComponentOwnerName) : nullptr;
			}
			if (!Owner)
			{
				return nullptr;
			}
			for (UActorComponent* Candidate : Owner->GetComponents())
			{
				if (IsValid(Candidate) && Candidate->GetFName() == View.ViewComponentName)
				{
					return Candidate;
				}
			}
			return nullptr;
		}

		double Round(double Value)
		{
			return FMath::RoundToDouble(Value * 10000.0) / 10000.0;
		}

		/** The horizontal field of view Client shows through View, unset for an orthographic camera or none to read. */
		TOptional<double> GetFieldOfView(const FLevelEditorViewportClient& Client, const FCameraView& View)
		{
			if (View.Lens.IsSet())
			{
				if (View.Lens->ProjectionMode == ECameraProjectionMode::Orthographic)
				{
					return {};
				}
				return Round(View.Lens->FOV);
			}
			if (Client.ViewFOV != 0.0f)
			{
				return Round(Client.ViewFOV);
			}
			return {};
		}

		/** The editor world's package path, such as /Game/Maps/Main; empty while the editor plays. */
		FString GetLevelPath()
		{
			if (!GEditor || GEditor->PlayWorld || GIsPlayInEditorWorld)
			{
				return FString();
			}
			const UWorld* World = GEditor->GetEditorWorldContext().World();
			return World ? World->GetPackage()->GetName() : FString();
		}

		/** The Preview Platform as its menu names it (what Viewport Render's Platform takes), empty for none. */
		FString GetPreviewPlatform()
		{
			const FName Name = UEditorSubsystemBlueprintLibrary::GetPreviewPlatformName();
			return Name.IsNone() ? FString() : Name.ToString();
		}

		/** The camera in the shape of the UE Viewport node's Camera pin, with the level, the platform and the pilot. */
		FJsonDomBuilder::FObject DescribeCamera(const FLevelEditorViewportClient& Client, const AActor* Pilot, const FCameraView& View)
		{
			FJsonDomBuilder::FObject Location;
			Location.Set(TEXT("x"), Round(View.Location.X));
			Location.Set(TEXT("y"), Round(View.Location.Y));
			Location.Set(TEXT("z"), Round(View.Location.Z));
			FJsonDomBuilder::FObject Rotation;
			Rotation.Set(TEXT("pitch"), Round(View.Rotation.Pitch));
			Rotation.Set(TEXT("yaw"), Round(View.Rotation.Yaw));
			Rotation.Set(TEXT("roll"), Round(View.Rotation.Roll));
			FJsonDomBuilder::FObject Transform;
			Transform.Set(TEXT("location"), Location);
			Transform.Set(TEXT("rotation"), Rotation);

			FJsonDomBuilder::FObject Camera;
			Camera.Set(TEXT("transform"), Transform);
			FJsonDomBuilder::FObject Intrinsics;
			if (View.Lens.IsSet() && View.Lens->ProjectionMode == ECameraProjectionMode::Orthographic)
			{
				Intrinsics.Set(TEXT("projection"), TEXT("orthographic"));
				Intrinsics.Set(TEXT("ortho_width"), Round(View.Lens->OrthoWidth));
			}
			else if (const TOptional<double> FieldOfView = GetFieldOfView(Client, View))
			{
				Intrinsics.Set(TEXT("fov_h"), FieldOfView.GetValue());
			}
			if (Intrinsics.Num() > 0)
			{
				Camera.Set(TEXT("intrinsics"), Intrinsics);
			}
			Camera.Set(TEXT("level"), GetLevelPath());
			Camera.Set(TEXT("platform"), GetPreviewPlatform());
			if (Pilot)
			{
				FJsonDomBuilder::FObject PilotObject;
				PilotObject.Set(TEXT("label"), Pilot->GetActorLabel());
				PilotObject.Set(TEXT("path"), Pilot->GetPathName());
				PilotObject.Set(TEXT("class"), Pilot->GetClass()->GetName());
				Camera.Set(TEXT("pilot"), PilotObject);
			}
			else
			{
				Camera.Set(TEXT("pilot"), nullptr);
			}
			return Camera;
		}

		/** Gives Root back the winding its rotation had before a move (a yaw of 270 stays 270, not -90), as
		 *  FLevelEditorViewportClient::MoveLockedItemToCamera does, so a keyed rotation does not spin. */
		void KeepRotationWinding(USceneComponent& Root, const FRotator& Before)
		{
			FRotator Winding;
			FRotator Remainder;
			Before.GetWindingAndRemainder(Winding, Remainder);
			FRotator After(Root.GetRelativeRotation().Quaternion());
			Remainder.SetClosestToMe(After);
			FRotator Delta = After - Remainder;
			Delta.Normalize();
			Root.Modify();
			Root.SetRelativeRotationExact(Before + Delta);
		}

		/** Moves Client's own camera to Location and Rotation when bPose, keeping its orbit pivot as far in front of it as it
		 *  was, as the editor keeps it for a piloted actor, and sets its field of view. The editor's undo history does not hold
		 *  the viewport camera. */
		void MoveView(FLevelEditorViewportClient& Client, bool bPose, const FVector& Location, const FRotator& Rotation, const TOptional<double>& FieldOfView)
		{
			if (bPose)
			{
				// Orbit mode makes the view location and rotation relative to the look-at; the editor turns it off to move the camera.
				Client.ToggleOrbitCamera(false);
				const double PivotDistance = FVector::Dist(Client.GetViewLocation(), Client.GetLookAtLocation());
				Client.SetViewLocation(Location);
				Client.SetViewRotation(Rotation);
				Client.SetLookAtLocation(Location + Rotation.Vector() * PivotDistance);
			}
			if (FieldOfView.IsSet())
			{
				Client.ViewFOV = static_cast<float>(FieldOfView.GetValue());
			}
			Client.Invalidate();
		}

		/**
		 * Moves Pilot so Client, which pilots it, looks from Pose, in one undo step, as the editor moves a piloted actor
		 * when the user flies the viewport (FLevelEditorViewportClient::MoveLockedItemToCamera): the actor keeps where the
		 * view sits on it. Without a Pose the actor stays where it is and only the field of view changes. Under Exact
		 * Camera View the field of view goes to the camera the editor views the actor through, in the same step, else to
		 * the viewport's own lens, outside undo. False, with the reason, when it refuses before anything moves.
		 */
		bool MovePilot(
			FLevelEditorViewportClient& Client,
			AActor& Pilot,
			const FCameraView& View,
			const TOptional<FTransform>& Pose,
			const TOptional<double>& FieldOfView,
			FMoved& OutMoved,
			FString& OutError)
		{
			// Sequencer's camera cut lock drives only the viewports that allow cinematic control.
			if (Client.IsLockedToCinematic() || (Client.AllowsCinematicControl() && ULevelSequenceEditorBlueprintLibrary::IsCameraCutLockedToViewport()))
			{
				OutError = SequencerLock;
				return false;
			}
			const FString Label = Pilot.GetActorLabel();
			TOptional<FTransform> Target;
			if (Pose.IsSet())
			{
				const FTransform Moved = FTransform(Pilot.GetActorRotation(), Pilot.GetActorLocation())
					* FTransform(View.Rotation, View.Location).Inverse()
					* Pose.GetValue();
				Target = FTransform(Moved.GetRotation(), Moved.GetTranslation(), Pilot.GetActorScale3D());
			}
			if (!Target.IsSet() && !FieldOfView.IsSet())
			{
				OutMoved = {TEXT("pilot"), false, NothingChanged};
				return true;
			}
			const bool bOnCamera = FieldOfView.IsSet() && View.Lens.IsSet();
			if (bOnCamera && !Cast<UCameraComponent>(View.ViewComponent.Get()))
			{
				OutError = FString::Printf(TEXT("The viewport looks through %s's %s, which has no field of view to set."),
					*Label, *View.ViewComponentName.ToString());
				return false;
			}

			FString Note;
			if (Target.IsSet() || bOnCamera)
			{
				const FText Description = Target.IsSet()
					? LOCTEXT("MoveViewportCamera", "Move Viewport Camera")
					: LOCTEXT("SetCameraFieldOfView", "Set Camera Field of View");
				FScopedTransaction Transaction(Description);
				if (Target.IsSet())
				{
					const USceneComponent* RootBefore = Pilot.GetRootComponent();
					const TOptional<FRotator> RotationBefore = RootBefore ? TOptional<FRotator>(RootBefore->GetRelativeRotation()) : TOptional<FRotator>();
					UEditorActorSubsystem* ActorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UEditorActorSubsystem>() : nullptr;
					if (!ActorSubsystem || !ActorSubsystem->SetActorTransform(&Pilot, Target.GetValue()))
					{
						Transaction.Cancel();
						OutError = FString::Printf(TEXT("Could not move %s, which the viewport pilots: the editor does not let it move."), *Label);
						return false;
					}
					// The root after the move, which a rerun construction script may have made anew.
					if (USceneComponent* Root = Pilot.GetRootComponent(); Root && RotationBefore.IsSet())
					{
						KeepRotationWinding(*Root, RotationBefore.GetValue());
					}
				}
				const FString Done = Target.IsSet()
					? FString::Printf(TEXT("Moved %s, which the viewport pilots,"), *Label)
					: FString::Printf(TEXT("Set the field of view of %s's camera, which the viewport pilots,"), *Label);
				Note = FString::Printf(TEXT("%s as one undo step (Undo \"%s\" in the editor puts it back)."), *Done, *Description.ToString());
				if (bOnCamera)
				{
					// Found after the move, which makes a Blueprint's added components anew.
					if (UCameraComponent* Camera = Cast<UCameraComponent>(GetViewComponentNow(View)))
					{
						Camera->Modify();
						Camera->SetFieldOfView(static_cast<float>(FieldOfView.GetValue()));
					}
					else
					{
						Note += TEXT(" Its camera was gone after the move, so its field of view is unchanged.");
					}
				}
			}
			if (FieldOfView.IsSet() && !View.Lens.IsSet())
			{
				Client.ViewFOV = static_cast<float>(FieldOfView.GetValue());
				if (!Target.IsSet())
				{
					Client.Invalidate();
					const TCHAR* Why = Client.bLockedCameraView ? TEXT("as the viewport finds no camera on it to look through")
						: TEXT("as Exact Camera View is off");
					OutMoved = {TEXT("viewport"), false, FString::Printf(TEXT("Set the viewport's field of view: it looks from %s through its own "
						"lens, %s, and Undo does not put it back."), *Label, Why)};
					return true;
				}
				Note += TEXT(" The field of view is the viewport's own, which Undo does not put back.");
			}
			Client.Invalidate();
			OutMoved = {TEXT("pilot"), true, Note};
			return true;
		}

		/**
		 * Moves Client's camera, or the actor it pilots, to Request. False, with the reason, when it refuses before
		 * anything moves. A viewport that pilots something other than an actor looks from it each tick, so it is refused
		 * rather than moved and snapped back.
		 */
		bool MoveCamera(FLevelEditorViewportClient& Client, AActor* Pilot, const FCameraRequest& Request, FMoved& OutMoved, FString& OutError)
		{
			if (!Pilot)
			{
				if (Client.IsLockedToCinematic())
				{
					OutError = SequencerLock;
					return false;
				}
			}
			const FCameraView View = GetView(Client, Pilot);
			FVector Location = View.Location;
			FRotator Rotation = View.Rotation;
			ApplyCameraRequest(Request, Location, Rotation);
			if (Request.FieldOfView.IsSet())
			{
				if (Pilot && View.Lens.IsSet() && View.Lens->ProjectionMode == ECameraProjectionMode::Orthographic)
				{
					OutError = FString::Printf(TEXT("The viewport looks through %s's orthographic camera, which has a view width, not a field "
						"of view."), *Pilot->GetActorLabel());
					return false;
				}
				OutError = FieldOfViewRefusal(Request.FieldOfView.GetValue(), View.Lens.IsSet() ? ELens::Camera : ELens::Viewport);
				if (!OutError.IsEmpty())
				{
					return false;
				}
			}
			if (!Pilot)
			{
				if (!Request.HasPose() && !Request.FieldOfView.IsSet())
				{
					OutMoved = {TEXT("viewport"), false, NothingChanged};
					return true;
				}
				MoveView(Client, Request.HasPose(), Location, Rotation, Request.FieldOfView);
				OutMoved = {TEXT("viewport"), false, TEXT("Moved the viewport camera. The editor's undo history does not hold the viewport "
					"camera, so Undo does not move it back.")};
				return true;
			}
			const TOptional<FTransform> Pose = Request.HasPose() ? TOptional<FTransform>(FTransform(Rotation, Location)) : TOptional<FTransform>();
			if (!MovePilot(Client, *Pilot, View, Pose, Request.FieldOfView, OutMoved, OutError))
			{
				return false;
			}
			OutMoved.ViewComponent = GetViewComponentNow(View);
			OutMoved.bViewComponentLost = View.Lens.IsSet() && !OutMoved.ViewComponent;
			if (OutMoved.ViewComponent && !View.ViewComponent.IsValid())
			{
				RemadeViewComponent = {Pilot, OutMoved.ViewComponent};
			}
			return true;
		}

		/** A JSON schema object property whose properties are the numbers Names. */
		FJsonDomBuilder::FObject ObjectOfNumbers(const TCHAR* Description, TConstArrayView<const TCHAR*> Names)
		{
			FJsonDomBuilder::FObject Properties;
			for (const TCHAR* Name : Names)
			{
				FJsonDomBuilder::FObject Number;
				Number.Set(TEXT("type"), TEXT("number"));
				Properties.Set(Name, Number);
			}
			FJsonDomBuilder::FObject Object;
			Object.Set(TEXT("type"), TEXT("object"));
			Object.Set(TEXT("description"), Description);
			Object.Set(TEXT("properties"), Properties);
			return Object;
		}
	}

	bool FCameraRequest::HasPose() const
	{
		return X.IsSet() || Y.IsSet() || Z.IsSet() || Pitch.IsSet() || Yaw.IsSet() || Roll.IsSet();
	}

	bool ParseCameraRequest(const FJsonObject& Params, FCameraRequest& OutRequest, FString& OutError)
	{
		using namespace Private;
		OutRequest = FCameraRequest();

		TSharedPtr<FJsonObject> Transform;
		if (!ReadObject(Params, TEXT("transform"), TEXT("transform"), TEXT("with location and/or rotation"), Transform, OutError))
		{
			return false;
		}
		if (Transform.IsValid())
		{
			TSharedPtr<FJsonObject> Location;
			TSharedPtr<FJsonObject> Rotation;
			if (!ReadObject(*Transform, TEXT("location"), TEXT("transform.location"), TEXT("with x, y, z"), Location, OutError)
				|| !ReadObject(*Transform, TEXT("rotation"), TEXT("transform.rotation"), TEXT("with pitch, yaw, roll"), Rotation, OutError))
			{
				return false;
			}
			if (Location.IsValid()
				&& !(ReadAxis(*Location, TEXT("transform.location"), TEXT("x"), OutRequest.X, OutError)
					&& ReadAxis(*Location, TEXT("transform.location"), TEXT("y"), OutRequest.Y, OutError)
					&& ReadAxis(*Location, TEXT("transform.location"), TEXT("z"), OutRequest.Z, OutError)))
			{
				return false;
			}
			if (Rotation.IsValid()
				&& !(ReadAxis(*Rotation, TEXT("transform.rotation"), TEXT("pitch"), OutRequest.Pitch, OutError)
					&& ReadAxis(*Rotation, TEXT("transform.rotation"), TEXT("yaw"), OutRequest.Yaw, OutError)
					&& ReadAxis(*Rotation, TEXT("transform.rotation"), TEXT("roll"), OutRequest.Roll, OutError)))
			{
				return false;
			}
		}

		TSharedPtr<FJsonObject> Intrinsics;
		if (!ReadObject(Params, TEXT("intrinsics"), TEXT("intrinsics"), TEXT("such as {\"fov_h\": 60}"), Intrinsics, OutError))
		{
			return false;
		}
		TOptional<double> FieldOfView;
		if (Intrinsics.IsValid() && !ReadAxis(*Intrinsics, TEXT("intrinsics"), TEXT("fov_h"), FieldOfView, OutError))
		{
			return false;
		}
		if (FieldOfView.IsSet() && FieldOfView.GetValue() > 0.0)
		{
			OutRequest.FieldOfView = FieldOfView;
		}
		return true;
	}

	void ApplyCameraRequest(const FCameraRequest& Request, FVector& InOutLocation, FRotator& InOutRotation)
	{
		InOutLocation = FVector(Request.X.Get(InOutLocation.X), Request.Y.Get(InOutLocation.Y), Request.Z.Get(InOutLocation.Z));
		InOutRotation = FRotator(Request.Pitch.Get(InOutRotation.Pitch), Request.Yaw.Get(InOutRotation.Yaw), Request.Roll.Get(InOutRotation.Roll));
	}

	FString FieldOfViewRefusal(double FieldOfView, ELens Lens)
	{
		using namespace Private;
		if (Lens == ELens::Camera)
		{
			return FieldOfView > 0.0 && FieldOfView < 180.0
				? FString()
				: FString(TEXT("A camera's field of view must be above 0 and below 180 degrees."));
		}
		return FieldOfView >= ViewportMinFieldOfView && FieldOfView <= ViewportMaxFieldOfView
			? FString()
			: FString::Printf(TEXT("The viewport's own field of view must be %g to %g degrees."), ViewportMinFieldOfView, ViewportMaxFieldOfView);
	}
}

FString FUnrealCanvasGetViewportCameraTool::GetDescription() const
{
	return TEXT(
		"Read the camera of the editor's perspective level viewport (the active one when it is a perspective view, or "
		"pilots a camera, orthographic or not, else the first perspective one). Returns {transform: {location: {x, y, z} in cm, rotation: {pitch, yaw, roll} in degrees}, intrinsics, "
		"level, platform, pilot}. intrinsics is {fov_h} (horizontal degrees), or {projection: \"orthographic\", "
		"ortho_width} (cm) for an orthographic piloted camera, and is left out when there is no field of view to read. "
		"level is the editor world's package path (\"\" while the editor plays), platform the Preview Platform as its menu "
		"names it (\"\" for none), and pilot the actor the viewport pilots, {label, path, class}, or null; a piloted "
		"component (Pilot Selected on a component) reads {label, path, class, element: true}. A piloted actor's view under "
		"Exact Camera View is that of the component the editor views it through. SetViewportCamera takes this shape back.");
}

TSharedPtr<FJsonObject> FUnrealCanvasGetViewportCameraTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), FJsonDomBuilder::FObject());
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasGetViewportCameraTool::Run(const TSharedPtr<FJsonObject>& /*Params*/)
{
	namespace CameraPrivate = UE::UnrealCanvasBridge::ViewportCamera::Private;
	const FLevelEditorViewportClient* Client = CameraPrivate::FindViewportClient();
	if (!Client)
	{
		return UE::ModelContextProtocol::MakeErrorResult(CameraPrivate::NoViewport);
	}
	AActor* Pilot = CameraPrivate::GetPilot(*Client);
	const FJsonDomBuilder::FObject Camera = CameraPrivate::DescribeCamera(*Client, Pilot, CameraPrivate::GetView(*Client, Pilot));
	return UE::ModelContextProtocol::MakeTextResult(Camera.ToString<TCondensedJsonPrintPolicy>());
}

FString FUnrealCanvasSetViewportCameraTool::GetDescription() const
{
	return TEXT(
		"Move the camera of the editor's perspective level viewport. Takes GetViewportCamera's shape: "
		"transform.location {x, y, z} in cm, transform.rotation {pitch, yaw, roll} in degrees and intrinsics.fov_h in "
		"horizontal degrees; an axis left out keeps its value. A free viewport moves outside the undo history, and its "
		"own lens takes a field of view of 5 to 170 degrees. When the viewport pilots an actor, the actor moves instead, "
		"as one undo step (\"Move Viewport Camera\"); under Exact Camera View the field of view goes to the camera the "
		"editor views the actor through, in the same step, and may be above 0 and below 180 degrees, otherwise to the "
		"viewport's own lens, which Undo does not put back. A field of view alone leaves a piloted actor where it is "
		"(\"Set Camera Field of View\"); an orthographic camera takes none. Refused while Sequencer locks the viewport to its "
		"camera cuts, and while the viewport pilots something that is not an actor. Returns the camera read back, as "
		"GetViewportCamera returns it, with moved (\"viewport\" or \"pilot\"), undoable and a note saying what happened; "
		"when the camera can't be read back after a move, readBackError says why in place of the camera.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetViewportCameraTool::GetInputJsonSchema() const
{
	namespace CameraPrivate = UE::UnrealCanvasBridge::ViewportCamera::Private;
	FJsonDomBuilder::FObject TransformProperties;
	TransformProperties.Set(TEXT("location"), CameraPrivate::ObjectOfNumbers(TEXT("World location in cm."), {TEXT("x"), TEXT("y"), TEXT("z")}));
	TransformProperties.Set(TEXT("rotation"), CameraPrivate::ObjectOfNumbers(TEXT("Rotation in degrees."), {TEXT("pitch"), TEXT("yaw"), TEXT("roll")}));
	FJsonDomBuilder::FObject Transform;
	Transform.Set(TEXT("type"), TEXT("object"));
	Transform.Set(TEXT("description"), TEXT("Where the camera looks from. An axis left out keeps its value."));
	Transform.Set(TEXT("properties"), TransformProperties);

	FJsonDomBuilder::FObject FieldOfView;
	FieldOfView.Set(TEXT("type"), TEXT("number"));
	FieldOfView.Set(TEXT("description"), TEXT("Horizontal field of view in degrees: 5 to 170 for the viewport's own lens, above 0 and "
		"below 180 for a piloted camera under Exact Camera View."));
	FJsonDomBuilder::FObject IntrinsicsProperties;
	IntrinsicsProperties.Set(TEXT("fov_h"), FieldOfView);
	FJsonDomBuilder::FObject Intrinsics;
	Intrinsics.Set(TEXT("type"), TEXT("object"));
	Intrinsics.Set(TEXT("properties"), IntrinsicsProperties);

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("transform"), Transform);
	Properties.Set(TEXT("intrinsics"), Intrinsics);
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetViewportCameraTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	namespace CameraTools = UE::UnrealCanvasBridge::ViewportCamera;
	namespace CameraPrivate = UE::UnrealCanvasBridge::ViewportCamera::Private;
	CameraTools::FCameraRequest Request;
	FString Error;
	if (Params.IsValid() && !CameraTools::ParseCameraRequest(*Params, Request, Error))
	{
		return UE::ModelContextProtocol::MakeErrorResult(Error);
	}
	FLevelEditorViewportClient* Client = CameraPrivate::FindViewportClient();
	if (!Client)
	{
		return UE::ModelContextProtocol::MakeErrorResult(CameraPrivate::NoViewport);
	}

	AActor* Pilot = CameraPrivate::GetPilot(*Client);
	CameraPrivate::FMoved Moved;
	if (!CameraPrivate::MoveCamera(*Client, Pilot, Request, Moved, Error))
	{
		return UE::ModelContextProtocol::MakeErrorResult(Error);
	}
	if (Moved.bViewComponentLost)
	{
		// The editor's cached view component is dead until its next tick, so a read now would give the actor's root as the camera.
		const FString Reason(TEXT("the camera the viewport looked through was not found after the move"));
		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("moved"), Moved.What);
		Result.Set(TEXT("undoable"), Moved.bUndoable);
		Result.Set(TEXT("note"), FString::Printf(TEXT("%s Reading the camera back failed: %s."), *Moved.Note, *Reason));
		Result.Set(TEXT("readBackError"), Reason);
		return UE::ModelContextProtocol::MakeTextResult(Result.ToString<TCondensedJsonPrintPolicy>());
	}

	const CameraPrivate::FCameraView View = CameraPrivate::GetView(*Client, Pilot, Moved.ViewComponent);
	const TOptional<double> ReadBack = CameraPrivate::GetFieldOfView(*Client, View);
	if (Request.FieldOfView.IsSet() && ReadBack.IsSet() && FMath::Abs(ReadBack.GetValue() - Request.FieldOfView.GetValue()) > 0.01)
	{
		Moved.Note += FString::Printf(TEXT(" The camera reads back a %g degree field of view, not the %g asked for: its lens settings "
			"limit it, or an animation preview adds to it."), ReadBack.GetValue(), Request.FieldOfView.GetValue());
	}
	FJsonDomBuilder::FObject Camera = CameraPrivate::DescribeCamera(*Client, Pilot, View);
	Camera.Set(TEXT("moved"), Moved.What);
	Camera.Set(TEXT("undoable"), Moved.bUndoable);
	Camera.Set(TEXT("note"), Moved.Note);
	return UE::ModelContextProtocol::MakeTextResult(Camera.ToString<TCondensedJsonPrintPolicy>());
}

namespace UE::UnrealCanvasBridge
{
	void AddViewportCameraTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.LevelTools.Append({
			MakeShared<FUnrealCanvasGetViewportCameraTool>(),
			MakeShared<FUnrealCanvasSetViewportCameraTool>(),
		});
	}
}

#undef LOCTEXT_NAMESPACE
