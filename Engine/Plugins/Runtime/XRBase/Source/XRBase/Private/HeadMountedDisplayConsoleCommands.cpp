// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
#include "HeadMountedDisplay.h"
#include "Engine/Engine.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "UObject/Package.h"
#include "HeadMountedDisplayTypes.h"
#include "ISpectatorScreenController.h"
#include "IXRTrackingSystem.h"
#include "XRMathUtils.h"

#if !UE_BUILD_SHIPPING
#include "Debug/DebugDrawService.h"
#include "DrawDebugHelpers.h"
#include "Engine/Canvas.h"
#include "SceneView.h"
#include "StereoRendering.h"
#endif

#define LOCTEXT_NAMESPACE "HeadMountedDisplay"
DEFINE_LOG_CATEGORY_STATIC(LogHeadMountedDisplayCommand, Display, All);

/**
* HMD device console vars
*/
static TAutoConsoleVariable<int32> CVarHiddenAreaMask(
	TEXT("vr.HiddenAreaMask"),
	1,
	*LOCTEXT("CVarText_HiddenAreaMask", "Enable or disable hidden area mask\n0: disabled\n1: enabled").ToString(),
	ECVF_Scalability | ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarSecondaryScreenPercentageHMDRenderTarget(
	TEXT("xr.SecondaryScreenPercentage.HMDRenderTarget"),
	100.0f,
	TEXT("Sets the XR render target texture size as a percentage of recommended texture size. Replaces r.SecondaryScreenPercentage.GameViewport when using an HMD.\n")
	TEXT("When using an HMD, secondary spatial scaling is redirected to be performed the HMD runtime by submitting a larger or smaller render target to the runtime.\n")
	TEXT("This saves time by combining secondary scaling with the HMD runtime's compositor's distortion pass, and allows performing secondary scaling even in configurations where it would otherwise be unsupported (e.g. Mobile LDR or Mobile HDR + Tonemap Subpass).\n")
	TEXT("The recommended texture size is the size that will result in no under-sampling in most distorted area of the view when computing the final image to be displayed on the device.\n")
	TEXT("Note that the recommended texture size will likely be larger than the display panel resolution of the device as the texture is used as input data for the final composition/lens distortion pass provided by the device's runtime.\n")
	TEXT("A value of 100 (default) will use the device's recommended texture size.\n"),
	ECVF_Scalability | ECVF_Default);

static TAutoConsoleVariable<int32> CVarMobilePrimaryScalingMode(
	TEXT("xr.MobilePrimaryScalingMode"),
	1,
	TEXT("Controls whether mobile primary scaling is redirected to be performed by the HMD runtime when it would otherwise be unsupported.\n")
	TEXT("In mobile renderer configurations where normal post-processing is disabled (e.g. Mobile LDR or Mobile HDR + Tonemap Subpass), primary and secondary scaling are normally impossible to perform.\n")
	TEXT("However, when using an HMD, it is possible to redirect primary scaling to the HMD's runtime compositor by rendering the upper left of a fixed size render target and submitting the render target to the runtime along with its view rect.\n")
	TEXT("This approach only supports spatial upscaling (percentages <=100) and leaves some unused space in the RT, but it allows changing the resolution without reallocating the RT, making it suitable for dynamic resolution.\n")
	TEXT("0 - Never redirect primary scaling to the HMD runtime\n")
	TEXT("1 - Redirect primary scaling to the HMD runtime when it would otherwise be unsupported, and dynamic resolution is being used\n")
	TEXT("2 - Redirect primary scaling to the HMD runtime when it would otherwise be unsupported (not recommended, use xr.SecondaryScreenPercentage.HMDRenderTarget for fixed percentages)\n"),
	ECVF_Scalability | ECVF_Default);

static FAutoConsoleVariableDeprecated CVarMobileDynamicResolution_Dep(TEXT("xr.MobileLDRDynamicResolution"), TEXT("xr.MobilePrimaryScalingMode"), TEXT("5.7"));

#if !UE_BUILD_SHIPPING
static void DrawDebugTrackingSensorLocations(UCanvas* Canvas, APlayerController* PlayerController)
{
	if (!GEngine || !GEngine->XRSystem.IsValid())
	{
		return;
	}

	UWorld* World = (PlayerController ? PlayerController->GetWorld() : GWorld);
	if (!PlayerController)
	{
		PlayerController = World->GetFirstPlayerController();
		if (!PlayerController)
		{
			return;
		}
	}

	TArray<int32> SensorDeviceIDs;
	GEngine->XRSystem->EnumerateTrackedDevices(SensorDeviceIDs, EXRTrackedDeviceType::TrackingReference);
	if (SensorDeviceIDs.Num() == 0)
	{
		return;
	}

	const FColor FrustrumColor = (GEngine->XRSystem->HasValidTrackingPosition() ? FColor::Green : FColor::Red);
	const FColor CenterLineColor = FColor::Yellow;

	APawn* Pawn = PlayerController->GetPawn();
	AActor* ViewTarget = PlayerController->GetViewTarget();
	if (!Pawn || ! ViewTarget)
	{
		return;
	}
	FQuat DeltaControlOrientation = Pawn->GetViewRotation().Quaternion();
	FVector LocationOffset = ViewTarget->GetTransform().GetLocation();

	if (!ViewTarget->HasActiveCameraComponent())
	{
		FVector HeadPosition; /* unsused */
		FQuat HeadOrient;
		GEngine->XRSystem->GetCurrentPose(IXRTrackingSystem::HMDDeviceId, HeadOrient, HeadPosition);
		DeltaControlOrientation = DeltaControlOrientation * HeadOrient.Inverse();
	}

	for (int32 SensorID : SensorDeviceIDs)
	{
		FVector SensorOrigin;
		FQuat SensorOrient;
		FXRSensorProperties SensorProperties;
		GEngine->XRSystem->GetTrackingSensorProperties(SensorID, SensorOrient, SensorOrigin, SensorProperties);


		SensorOrient = DeltaControlOrientation * SensorOrient;
		SensorOrigin = DeltaControlOrientation.RotateVector(SensorOrigin);

		// Calculate the edge vectors of the pyramid from the FoV angles
		const float LeftTan = -FMath::Tan(FMath::DegreesToRadians(SensorProperties.LeftFOV));
		const float RightTan = FMath::Tan(FMath::DegreesToRadians(SensorProperties.RightFOV));
		const float TopTan = FMath::Tan(FMath::DegreesToRadians(SensorProperties.TopFOV));
		const float BottomTan = -FMath::Tan(FMath::DegreesToRadians(SensorProperties.BottomFOV));
		FVector EdgeTR(1, RightTan, TopTan);
		FVector EdgeTL(1, LeftTan, TopTan);
		FVector EdgeBL(1, LeftTan, BottomTan);
		FVector EdgeBR(1, RightTan, BottomTan);

		// Create a matrix to translate from sensor-relative coordinates to the view location
		FMatrix Matrix = SensorOrient * FMatrix::Identity;
		Matrix *= FTranslationMatrix(SensorOrigin);
		Matrix *= FTranslationMatrix(LocationOffset);

		// Calculate coordinates of the tip (location of the sensor) and the base of the pyramid (far plane)
		FVector Tip = Matrix.TransformPosition(FVector::ZeroVector);
		FVector BaseTR = Matrix.TransformPosition(EdgeTR * SensorProperties.FarPlane);
		FVector BaseTL = Matrix.TransformPosition(EdgeTL * SensorProperties.FarPlane);
		FVector BaseBL = Matrix.TransformPosition(EdgeBL * SensorProperties.FarPlane);
		FVector BaseBR = Matrix.TransformPosition(EdgeBR * SensorProperties.FarPlane);

		// Calculate coordinates of where the near plane intersects the pyramid
		FVector NearTR = Matrix.TransformPosition(EdgeTR * SensorProperties.NearPlane);
		FVector NearTL = Matrix.TransformPosition(EdgeTL * SensorProperties.NearPlane);
		FVector NearBL = Matrix.TransformPosition(EdgeBL * SensorProperties.NearPlane);
		FVector NearBR = Matrix.TransformPosition(EdgeBR * SensorProperties.NearPlane);

		// Draw a point at the sensor position
		DrawDebugPoint(World, Tip, 5, FrustrumColor);

		// Draw the four edges of the pyramid
		DrawDebugLine(World, Tip, BaseTR, FrustrumColor);
		DrawDebugLine(World, Tip, BaseTL, FrustrumColor);
		DrawDebugLine(World, Tip, BaseBL, FrustrumColor);
		DrawDebugLine(World, Tip, BaseBR, FrustrumColor);

		// Draw the base (far plane)
		DrawDebugLine(World, BaseTR, BaseTL, FrustrumColor);
		DrawDebugLine(World, BaseTL, BaseBL, FrustrumColor);
		DrawDebugLine(World, BaseBL, BaseBR, FrustrumColor);
		DrawDebugLine(World, BaseBR, BaseTR, FrustrumColor);

		// Draw the near plane
		DrawDebugLine(World, NearTR, NearTL, FrustrumColor);
		DrawDebugLine(World, NearTL, NearBL, FrustrumColor);
		DrawDebugLine(World, NearBL, NearBR, FrustrumColor);
		DrawDebugLine(World, NearBR, NearTR, FrustrumColor);

		// Draw a center line from the sensor to the focal point
		FVector CenterLine = Matrix.TransformPosition(FVector(SensorProperties.CameraDistance, 0, 0));
		DrawDebugLine(World, Tip, CenterLine, CenterLineColor);
		DrawDebugPoint(World, CenterLine, 5, CenterLineColor);
	}
}

static void ShowTrackingSensors(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
{
	static FDelegateHandle Handle;
	if (Args.Num())
	{
		bool bShouldEnable = FCString::ToBool(*Args[0]);
		if (Handle.IsValid() != bShouldEnable)
		{
			if (bShouldEnable)
			{
				Handle = UDebugDrawService::Register(TEXT("Game"), FDebugDrawDelegate::CreateStatic(DrawDebugTrackingSensorLocations));
			}
			else
			{
				UDebugDrawService::Unregister(Handle);
				Handle.Reset();
			}
		}
	}
	Ar.Logf(TEXT("Tracking sensor drawing is %s"), Handle.IsValid() ? TEXT("enabled") : TEXT("disabled"));
}

static FAutoConsoleCommand CShowTrackingSensorsCmd(
	TEXT("vr.Debug.VisualizeTrackingSensors"),
	*LOCTEXT("CVarText_ShowTrackingSensors", "Show or hide the location and coverage area of the tracking sensors\nUse 1, True, or Yes to enable, 0, False or No to disable.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(ShowTrackingSensors));

static bool bDrawLeftEyeFrustum = true;
static FAutoConsoleVariableRef CVarDrawLeftEyeFrustum(
	TEXT("xr.DrawFrustum.LeftEye"),
	bDrawLeftEyeFrustum,
	TEXT("Whether xr.DrawFrustums draws the left eye frustum (green)."));

static bool bDrawRightEyeFrustum = true;
static FAutoConsoleVariableRef CVarDrawRightEyeFrustum(
	TEXT("xr.DrawFrustum.RightEye"),
	bDrawRightEyeFrustum,
	TEXT("Whether xr.DrawFrustums draws the right eye frustum (blue)."));

static bool bDrawMonoscopicFrustum = true;
static FAutoConsoleVariableRef CVarDrawMonoscopicFrustum(
	TEXT("xr.DrawFrustum.Monoscopic"),
	bDrawMonoscopicFrustum,
	TEXT("Whether xr.DrawFrustums draws the monoscopic frustum (red)."));

static float ExtraEyeRotationDegrees = 0.0f;
static FAutoConsoleVariableRef CVarExtraEyeRotation(
	TEXT("xr.DrawFrustum.ExtraEyeRotation"),
	ExtraEyeRotationDegrees,
	TEXT("Extra outward yaw in degrees applied to each eye pose when drawing frustums, to simulate canted displays (left eye rotates left, right eye rotates right)."));

static float ExtraEyeSeparation = 0.0f;
static FAutoConsoleVariableRef CVarExtraEyeSeparation(
	TEXT("xr.DrawFrustum.ExtraEyeSeparation"),
	ExtraEyeSeparation,
	TEXT("Extra outward sideways translation in cm applied to each eye pose when drawing frustums (left eye moves left, right eye moves right)."));

static float FarPlaneDistance = 100.0f;
static FAutoConsoleVariableRef CVarFarPlaneDistance(
	TEXT("xr.DrawFrustum.FarPlaneDistance"),
	FarPlaneDistance,
	TEXT("Distance in Unreal units from the view origin to the far plane of the frustums drawn by xr.DrawFrustums."));

namespace XRDebugDrawHelpers
{
	struct FDebugViewData
	{
		UE::XRMath::FFrustumTanBounds Bounds;
		FTransform Transform;
	};

	static void DrawDebugGlyphs(const UWorld& World, const FVector& Origin, const FVector& RightDir, const FVector& UpDir, float CharHeight, const FString& Text, const FColor& Color)
	{
		static const FVector2D SegmentEnds[7][2] = {
			{{0.0f, 1.0f}, {0.6f, 1.0f}},
			{{0.6f, 1.0f}, {0.6f, 0.5f}},
			{{0.6f, 0.5f}, {0.6f, 0.0f}},
			{{0.0f, 0.0f}, {0.6f, 0.0f}},
			{{0.0f, 0.5f}, {0.0f, 0.0f}},
			{{0.0f, 1.0f}, {0.0f, 0.5f}},
			{{0.0f, 0.5f}, {0.6f, 0.5f}},
		};

		float TextWidth = 0.0f;
		for (const TCHAR Char : Text)
		{
			TextWidth += (Char == TEXT('.')) ? CharHeight * 0.4f : CharHeight * 0.8f;
		}

		const float Padding = CharHeight * 0.2f;
		const FVector DepthOffset = FVector::CrossProduct(RightDir, UpDir) * (CharHeight * 0.1f);
		const TArray<FVector> BackgroundVertices = {
			Origin + RightDir * -Padding + UpDir * -Padding + DepthOffset,
			Origin + RightDir * (TextWidth + Padding) + UpDir * -Padding + DepthOffset,
			Origin + RightDir * (TextWidth + Padding) + UpDir * (CharHeight + Padding) + DepthOffset,
			Origin + RightDir * -Padding + UpDir * (CharHeight + Padding) + DepthOffset,
		};
		static const TArray<int32> BackgroundIndices = {0, 1, 2, 0, 2, 3};
		DrawDebugMesh(&World, BackgroundVertices, BackgroundIndices, FColor::Black, false, 0.0f);

		FVector CharOrigin = Origin;
		const FVector Advance = RightDir * CharHeight * 0.8f;
		for (const TCHAR Char : Text)
		{
			uint8 SegmentMask = 0;
			switch (Char)
			{
			case TEXT('0'): SegmentMask = 0b0111111; break;
			case TEXT('1'): SegmentMask = 0b0000110; break;
			case TEXT('2'): SegmentMask = 0b1011011; break;
			case TEXT('3'): SegmentMask = 0b1001111; break;
			case TEXT('4'): SegmentMask = 0b1100110; break;
			case TEXT('5'): SegmentMask = 0b1101101; break;
			case TEXT('6'): SegmentMask = 0b1111101; break;
			case TEXT('7'): SegmentMask = 0b0000111; break;
			case TEXT('8'): SegmentMask = 0b1111111; break;
			case TEXT('9'): SegmentMask = 0b1101111; break;
			case TEXT('-'): SegmentMask = 0b1000000; break;
			case TEXT('.'):
				DrawDebugLine(&World, CharOrigin + RightDir * (0.25f * CharHeight), CharOrigin + RightDir * (0.35f * CharHeight) + UpDir * (0.1f * CharHeight), Color, false, 0.0f);
				CharOrigin += Advance * 0.5f;
				continue;
			default:
				CharOrigin += Advance;
				continue;
			}

			for (int32 SegmentIndex = 0; SegmentIndex < 7; ++SegmentIndex)
			{
				if (SegmentMask & (1 << SegmentIndex))
				{
					const FVector Start = CharOrigin + RightDir * (SegmentEnds[SegmentIndex][0].X * CharHeight) + UpDir * (SegmentEnds[SegmentIndex][0].Y * CharHeight);
					const FVector End = CharOrigin + RightDir * (SegmentEnds[SegmentIndex][1].X * CharHeight) + UpDir * (SegmentEnds[SegmentIndex][1].Y * CharHeight);
					DrawDebugLine(&World, Start, End, Color, false, 0.0f);
				}
			}
			CharOrigin += Advance;
		}
	}

	static void DrawDebugFrustum(const UWorld& World, const FTransform& ViewToWorld, const UE::XRMath::FFrustumTanBounds& Bounds, float Near, float Far, const FColor& Color, const FVector& CameraRightDir, const FVector& CameraUpDir, float LabelOffset = 5.0f)
	{
		TArray<FVector> Vertices = {
			{Near, Bounds.Left * Near, Bounds.Up * Near},
			{Near, Bounds.Right * Near, Bounds.Up * Near},
			{Near, Bounds.Left * Near, Bounds.Down * Near},
			{Near, Bounds.Right * Near, Bounds.Down * Near},
			{Far, Bounds.Left * Far, Bounds.Up * Far},
			{Far, Bounds.Right * Far, Bounds.Up * Far},
			{Far, Bounds.Left * Far, Bounds.Down * Far},
			{Far, Bounds.Right * Far, Bounds.Down * Far},
		};

		for (FVector& Vertex : Vertices)
		{
			Vertex = ViewToWorld.TransformPosition(Vertex);
		}

		for (int32 CornerIndex = 4; CornerIndex < Vertices.Num(); ++CornerIndex)
		{
			const FVector& Corner = Vertices[CornerIndex];
			DrawDebugPoint(&World, Corner, 5.0f, Color, false, 0.0f);

			const float RightSign = (CornerIndex == 5 || CornerIndex == 7) ? 1.0f : -1.0f;
			const float UpSign = (CornerIndex == 4 || CornerIndex == 5) ? 1.0f : -1.0f;
			const FVector LabelLocation = Corner + ViewToWorld.TransformVector(FVector(0.0f, RightSign * LabelOffset, UpSign * LabelOffset));

			const FString CornerText = FString::Printf(TEXT("%.1f %.1f %.1f"), Corner.X, Corner.Y, Corner.Z);
			const float CharHeight = Far * 0.025f;

			FVector TextOrigin = LabelLocation;
			if (RightSign < 0.0f)
			{
				TextOrigin -= CameraRightDir * (CornerText.Len() * CharHeight * 0.8f);
			}
			DrawDebugGlyphs(World, TextOrigin, CameraRightDir, CameraUpDir, CharHeight, CornerText, Color);
		}

		static const TArray<int32> Indices = {
			// Near
			0,1,3,
			0,3,2,
			// Left
			4,0,2,
			4,2,6,
			// Up
			4,5,1,
			4,1,0,
			// Right
			5,1,3,
			5,3,7,
			// Down
			6,7,3,
			6,3,2,
			// Far
			4,5,7,
			4,7,6
		};

		DrawDebugMesh(&World, Vertices, Indices, Color.WithAlpha(20), false, 0.0f);
	}
}

static void DrawDebugFrustums(UCanvas* Canvas, APlayerController* PlayerController)
{
	using namespace XRDebugDrawHelpers;

	if (!Canvas || !GEngine || !GEngine->XRSystem.IsValid() || !GEngine->StereoRenderingDevice.IsValid())
	{
		return;
	}

	const UWorld* World = PlayerController ? PlayerController->GetWorld() : GWorld;
	if (!World)
	{
		return;
	}

	IXRTrackingSystem& XRSystem = *GEngine->XRSystem;

	FQuat HmdOrientation;
	FVector HmdPosition;
	if (!XRSystem.GetCurrentPose(IXRTrackingSystem::HMDDeviceId, HmdOrientation, HmdPosition))
	{
		UE_LOG(LogHeadMountedDisplayCommand, Warning, TEXT("Unable to draw XR frustums. The HMD pose is unavailable."));
		return;
	}

	const FTransform HmdToWorld = FTransform(HmdOrientation, HmdPosition) * XRSystem.GetTrackingToWorldTransform();

	FVector CameraRightDir = HmdToWorld.GetUnitAxis(EAxis::Y);
	FVector CameraUpDir = HmdToWorld.GetUnitAxis(EAxis::Z);
	if (const FSceneView* View = Canvas->SceneView)
	{
		CameraRightDir = View->GetViewRight();
		CameraUpDir = View->GetViewUp();
	}

	auto GetViewData = [&XRSystem, &HmdToWorld](const int32 ViewIndex) -> TOptional<FDebugViewData>
	{
		FDebugViewData Data;

		FQuat ViewOrientation;
		FVector ViewPosition;
		if (!XRSystem.GetRelativeEyePose(IXRTrackingSystem::HMDDeviceId, ViewIndex, ViewOrientation, ViewPosition))
		{
			UE_LOG(LogHeadMountedDisplayCommand, Warning, TEXT("Unable to draw XR frustum. The eye pose for view %d is unavailable."), ViewIndex);
			return NullOpt;
		}

		if (ViewIndex == eSSE_LEFT_EYE || ViewIndex == eSSE_RIGHT_EYE)
		{
			const float OutwardSign = (ViewIndex == eSSE_LEFT_EYE) ? -1.0f : 1.0f;
			if (!FMath::IsNearlyZero(ExtraEyeRotationDegrees))
			{
				ViewOrientation = ViewOrientation * FQuat(FVector::UpVector, FMath::DegreesToRadians(OutwardSign * ExtraEyeRotationDegrees));
			}
			if (!FMath::IsNearlyZero(ExtraEyeSeparation))
			{
				ViewPosition += FVector::RightVector * (OutwardSign * ExtraEyeSeparation);
			}
		}

		if (!UE::XRMath::GetTanBoundsFromProjectionMatrix(GEngine->StereoRenderingDevice->GetStereoProjectionMatrix(ViewIndex), Data.Bounds))
		{
			UE_LOG(LogHeadMountedDisplayCommand, Warning, TEXT("Unable to draw XR frustum. The projection matrix for view %d is invalid."), ViewIndex);
			return NullOpt;
		}

		const FQuat ViewWorldOrientation = HmdToWorld.GetRotation() * ViewOrientation;
		const FVector ViewWorldPosition = HmdToWorld.TransformPosition(ViewPosition);
		Data.Transform = FTransform(ViewWorldOrientation, ViewWorldPosition);
		return Data;
	};

	TOptional<FDebugViewData> Left;
	if (bDrawLeftEyeFrustum || bDrawMonoscopicFrustum)
	{
		Left = GetViewData(eSSE_LEFT_EYE);
	}
	TOptional<FDebugViewData> Right;
	if (bDrawRightEyeFrustum || bDrawMonoscopicFrustum)
	{
		Right = GetViewData(eSSE_RIGHT_EYE);
	}

	if (bDrawLeftEyeFrustum && Left)
	{
		DrawDebugFrustum(*World, Left->Transform, Left->Bounds, GNearClippingPlane, FarPlaneDistance, FColor::Green, CameraRightDir, CameraUpDir);
	}
	if (bDrawRightEyeFrustum && Right)
	{
		DrawDebugFrustum(*World, Right->Transform, Right->Bounds, GNearClippingPlane, FarPlaneDistance, FColor::Blue, CameraRightDir, CameraUpDir);
	}
	if (bDrawMonoscopicFrustum && Right && Left)
	{
		TArray<UE::XRMath::FEyeFrustum> Eyes;
		Eyes.Reserve(2);
		Eyes.Add(UE::XRMath::FEyeFrustum(Left->Transform.GetLocation(), Left->Transform.GetRotation(), Left->Bounds.Left, Left->Bounds.Right, Left->Bounds.Up, Left->Bounds.Down));
		Eyes.Add(UE::XRMath::FEyeFrustum(Right->Transform.GetLocation(), Right->Transform.GetRotation(), Right->Bounds.Left, Right->Bounds.Right, Right->Bounds.Up, Right->Bounds.Down));
		
		UE::XRMath::FMonoscopicView MonoView = UE::XRMath::ComputeMonoscopicView(Eyes);

		const FVector MonoForward = MonoView.Pose.GetUnitAxis(EAxis::X);
		float EyeForwardOffset = 0.0f;
		for (const UE::XRMath::FEyeFrustum& Eye : Eyes)
		{
			EyeForwardOffset = FMath::Max(EyeForwardOffset, FVector::DotProduct(Eye.Position - MonoView.Pose.GetLocation(), MonoForward));
		}

		DrawDebugFrustum(*World, MonoView.Pose, MonoView.TanBounds, GNearClippingPlane, FarPlaneDistance + EyeForwardOffset, FColor::Red, CameraRightDir, CameraUpDir, 20.0f);
	}
}

static void DrawFrustums(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
{
	static FDelegateHandle Handle;
	if (!Handle.IsValid())
	{
		Handle = UDebugDrawService::Register(TEXT("Game"), FDebugDrawDelegate::CreateStatic(DrawDebugFrustums));
	}
	else
	{
		UDebugDrawService::Unregister(Handle);
		Handle.Reset();
	}
	Ar.Logf(TEXT("XR frustum drawing is %s"), Handle.IsValid() ? TEXT("enabled") : TEXT("disabled"));
}

static FAutoConsoleCommand CDrawFrustumsCmd(
	TEXT("xr.DrawFrustums"),
	TEXT("Toggles continuously drawing the frustums of the active XR system in world space; xr.DrawFrustum.* selects which."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(DrawFrustums));
#endif

static void TrackingOrigin(const TArray<FString>& Args, UWorld* , FOutputDevice& Ar)
{
	const static UEnum* TrackingOriginEnum = StaticEnum<EHMDTrackingOrigin::Type>();
	int Origin = INDEX_NONE;
	if (Args.Num())
	{
		if (FCString::IsNumeric(*Args[0]))
		{
			Origin = FCString::Atoi(*Args[0]);
		}
		else
		{
			Origin = TrackingOriginEnum->GetIndexByName(*Args[0]);
		}
		if (Origin < 0 || Origin > 1)
		{
			Ar.Logf(ELogVerbosity::Error, TEXT("Invalid tracking orgin, %s"), *Args[0]);
		}

		if (GEngine && GEngine->XRSystem.IsValid())
		{
			GEngine->XRSystem->SetTrackingOrigin(EHMDTrackingOrigin::Type(Origin));
		}
	}
	else
	{
		if (GEngine && GEngine->XRSystem.IsValid())
		{
			Origin = GEngine->XRSystem->GetTrackingOrigin();
		}
		Ar.Logf(TEXT("Tracking orgin is set to %s"), *TrackingOriginEnum->GetNameStringByIndex(Origin));
	}
}

static FAutoConsoleCommand CTrackingOriginCmd(
	TEXT("vr.TrackingOrigin"),
	*LOCTEXT("CCommandText_TrackingOrigin", "Floor or 0 - tracking origin is at the floor, Eye or 1 - tracking origin is at the eye level.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(TrackingOrigin));

namespace HMDConsoleCommandsHelpers
{
	ISpectatorScreenController* GetSpectatorScreenController()
	{
		if (GEngine->XRSystem.IsValid() && GEngine->XRSystem->GetHMDDevice())
		{
			return GEngine->XRSystem->GetHMDDevice()->GetSpectatorScreenController();
		}
		return nullptr;
	}
}

static void SpectatorScreenMode(const TArray<FString>& Args, UWorld* , FOutputDevice& Ar)
{
	ISpectatorScreenController* const Controller = HMDConsoleCommandsHelpers::GetSpectatorScreenController();
	if (Controller == nullptr)
	{
		Ar.Logf(ELogVerbosity::Error, TEXT("SpectatorScreenMode is not controllable now, cannot change or get mode."));
		return;
	}

	const static UEnum* ScreenModeEnum = StaticEnum<ESpectatorScreenMode>();
	int ModeVal = INDEX_NONE;
	if (Args.Num())
	{
		if (FCString::IsNumeric(*Args[0]))
		{
			ModeVal = FCString::Atoi(*Args[0]);
		}
		else
		{
			ModeVal = ScreenModeEnum->GetIndexByName(*Args[0]);
		}
		if (ModeVal < ESpectatorScreenModeFirst || ModeVal > ESpectatorScreenModeLast)
		{
			Ar.Logf(ELogVerbosity::Error, TEXT("Invalid spectator screen mode: %s"), *Args[0]);
		}

		Controller->SetSpectatorScreenMode(ESpectatorScreenMode(ModeVal));
	}
	else
	{
		if (GEngine && GEngine->XRSystem.IsValid())
		{
			ModeVal = (int)Controller->GetSpectatorScreenMode();
		}
		Ar.Logf(TEXT("Spectator screen mode is set to: %s"), *ScreenModeEnum->GetNameStringByIndex(ModeVal));
	}
}

static FAutoConsoleCommand CSpectatorModeCmd(
	TEXT("vr.SpectatorScreenMode"),
	*LOCTEXT("CVarText_SpectatorScreenMode", "Changes the look of the spectator if supported by the HMD plugin.\n 0: disable mirroring\n 1: single eye\n 2: stereo pair\nNumbers larger than 2 may be possible and specify HMD plugin-specific variations.\nNegative values are treated the same as 0.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(SpectatorScreenMode));

static void HMDResetPosition(const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
{
	if (GEngine && GEngine->XRSystem.IsValid())
	{
		GEngine->XRSystem->ResetPosition();
	}
}

static FAutoConsoleCommand CHMDResetPositionCmd(
	TEXT("vr.HeadTracking.ResetPosition"),
	*LOCTEXT("CVarText_HMDResetPosition", "Reset the position of the head mounted display.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(HMDResetPosition));


static void HMDResetOrientation(const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
{
	if (GEngine && GEngine->XRSystem.IsValid())
	{
		float Yaw = 0.f;
		if (Args.Num() > 0)
		{
			Yaw = FCString::Atof(*Args[0]);
		}
		GEngine->XRSystem->ResetOrientation(Yaw);
	}
}

static FAutoConsoleCommand CHMDResetOrientationCmd(
	TEXT("vr.HeadTracking.ResetOrientation"),
	*LOCTEXT("CVarText_HMDResetOrientation", "Reset the rotation of the head mounted display.\nPass in an optional yaw for the new rotation in degrees .").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(HMDResetOrientation));

static void HMDReset(const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
{
	if (GEngine && GEngine->XRSystem.IsValid())
	{
		float Yaw = 0.f;
		if (Args.Num() > 0)
		{
			Yaw = FCString::Atof(*Args[0]);
		}
		GEngine->XRSystem->ResetOrientationAndPosition(Yaw);
	}
}

static FAutoConsoleCommand CHMDResetCmd(
	TEXT("vr.HeadTracking.Reset"),
	*LOCTEXT("CVarText_HMDReset", "Reset the rotation and position of the head mounted display.\nPass in an optional yaw for the new rotation in degrees.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(HMDReset));


static void HMDStatus(const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
{
	if (GEngine && GEngine->XRSystem.IsValid())
	{
		auto HMD = GEngine->XRSystem;
		Ar.Logf(TEXT("Position tracking status: %s\nHead tracking allowed: %s\nNumber of tracking sensors: %d"), 
			HMD->DoesSupportPositionalTracking() ? (HMD->HasValidTrackingPosition() ? TEXT("active") : TEXT("lost")) : TEXT("not supported"),
			HMD->IsHeadTrackingAllowed() ? (HMD->IsHeadTrackingEnforced() ? TEXT("enforced") : TEXT("yes")) : TEXT("no"),
			HMD->CountTrackedDevices(EXRTrackedDeviceType::TrackingReference));
	}
}

static FAutoConsoleCommand CHMDStatusCmd(
	TEXT("vr.HeadTracking.Status"),
	*LOCTEXT("CVarText_HMDStatus", "Reports the current status of the head tracking.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(HMDStatus));

static void ForceTracking(const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
{
	bool bEnable = false;
	if (!GEngine || !GEngine->XRSystem.IsValid())
	{
		return;
	}

	if (Args.Num())
	{
		bEnable = FCString::ToBool(*Args[0]);
		GEngine->XRSystem->SetHeadTrackingEnforced(bEnable);
	}
	else
	{
		bEnable = GEngine->XRSystem->IsHeadTrackingEnforced();
		Ar.Logf(TEXT("Forced head tracking is %s"), bEnable ? TEXT("on") : TEXT("off"));
	}
}

static FAutoConsoleCommand CForceTrackingCmd(
	TEXT("vr.HeadTracking.bEnforced"),
	*LOCTEXT("CCommandText_ForceTracking", "If set, head tracking is enabled even when stereo rendering is disabled.\nMay not be supported by all XR implementations.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(ForceTracking));


static void EnableHMD(const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
{
	bool bEnable = 0;
	IHeadMountedDisplay* HMD = GEngine && GEngine->XRSystem.IsValid() ? GEngine->XRSystem->GetHMDDevice() : nullptr;
	if (!HMD)
	{
		return;
	}
	
	if (Args.Num())
	{
		bEnable = FCString::ToBool(*Args[0]);
		HMD->EnableHMD(bEnable);

		/* TODO: calling EnableStereo after calling EnableHMD replicates the function library behavior:
		if (GEngine->StereoRenderingDevice.IsValid())
		{
			GEngine->StereoRenderingDevice->EnableStereo(bEnable);
		}
		*/
	}
	else
	{
		bEnable = HMD->IsHMDEnabled();
		Ar.Logf(TEXT("HMD device is %s"), bEnable?TEXT("enabled"):TEXT("disabled"));
	}
}

static FAutoConsoleCommand CEnableHMDCmd(
	TEXT("vr.bEnableHMD"),
	*LOCTEXT("CCommandText_EnableHMD", "Enables or disables the HMD device. Use 1, True, or Yes to enable, 0, False or No to disable.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(EnableHMD));

static void EnableStereo(const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
{
	bool bEnable = 0;
	IHeadMountedDisplay* HMD = GEngine && GEngine->XRSystem.IsValid() ? GEngine->XRSystem->GetHMDDevice() : nullptr;

	if (Args.Num())
	{
		bEnable = FCString::ToBool(*Args[0]);

		if (GEngine && GEngine->StereoRenderingDevice.IsValid())
		{
			if (HMD && !HMD->IsHMDEnabled())
			{
				Ar.Logf(TEXT("HMD is disabled. Use 'vr.bEnableHMD True' to re-enable it."));
			}
			GEngine->StereoRenderingDevice->EnableStereo(bEnable);
		}
	}
	else
	{
		if (GEngine && GEngine->StereoRenderingDevice.IsValid())
		{
			bEnable = GEngine->StereoRenderingDevice->IsStereoEnabled();
		}
		Ar.Logf(TEXT("Stereo is %s"), bEnable ? TEXT("enabled") : TEXT("disabled"));
	}
}

static FAutoConsoleCommand CEnableStereoCmd(
	TEXT("vr.bEnableStereo"),
	*LOCTEXT("CCommandText_EnableStereo", "Enables or disables the stereo rendering. Use 1, True, or Yes to enable, 0, False or No to disable.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(EnableStereo));


static void HMDVersion(const TArray<FString>& Args, UWorld*, FOutputDevice& Ar)
{
	if (GEngine && GEngine->XRSystem.IsValid())
	{
		Ar.Log(*GEngine->XRSystem->GetVersionString());
	}
}

static FAutoConsoleCommand CHMDVersionCmd(
	TEXT("vr.HMDVersion"),
	*LOCTEXT("CCommandText_HMDVersion", "Prints version information for the current HMD device.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(HMDVersion));

static void WorldToMeters(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
{
	if (Args.Num())
	{
		float WorldToMeters = -1;
		if (FCString::IsNumeric(*Args[0]))
		{
			WorldToMeters = FCString::Atof(*Args[0]);
		}

		if (WorldToMeters <= 0)
		{
			Ar.Logf(ELogVerbosity::Error, TEXT("Invalid argument, %s. World to meters scale must be larger than 0."), *Args[0]);
		}
		else
		{
			World->GetWorldSettings()->WorldToMeters = WorldToMeters;
		}
	}
	else
	{
		Ar.Logf(TEXT("World to meters scale is %0.2f"), World->GetWorldSettings()->WorldToMeters);
	}
}

static FAutoConsoleCommand CWorldToMetersCmd(
	TEXT("vr.WorldToMetersScale"),
	*LOCTEXT("CCommandText_WorldToMeters", "Get or set the current world to meters scale.").ToString(),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(WorldToMeters));

/**
* Exec handler that aliases old deprecated VR console commands to the new ones.
*
* @param InWorld World context
* @param Cmd 	the exec command being executed
* @param Ar 	the archive to log results to
*
* @return true if the handler consumed the input, false to continue searching handlers
*/
static bool CompatExec(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar)
{
	const TCHAR* OrigCmd = Cmd;
	FString AliasedCommand;
	if (FParse::Command(&Cmd, TEXT("vr.SetTrackingOrigin")))
	{
		AliasedCommand = FString::Printf(TEXT("vr.TrackingOrigin %s"), Cmd);
	}
	if (FParse::Command(&Cmd, TEXT("vr.MirrorMode")))
	{
		AliasedCommand = FString::Printf(TEXT("vr.SpectatorScreenMode %s"), Cmd);
	}
	else if (FParse::Command(&Cmd, TEXT("HMDPOS")))
	{
		FString CmdName = FParse::Token(Cmd, 0);
		if (CmdName.Equals(TEXT("EYE"), ESearchCase::IgnoreCase) || CmdName.Equals(TEXT("FLOOR"), ESearchCase::IgnoreCase))
		{
			AliasedCommand = FString::Printf(TEXT("vr.TrackingOrigin %s"), *CmdName);
		}
	}
	else if (FParse::Command(&Cmd, TEXT("HMD")))
	{
		if (FParse::Command(&Cmd, TEXT("ON")) || FParse::Command(&Cmd, TEXT("ENABLE")))
		{
			AliasedCommand = TEXT("vr.bEnableHMD True");
		}
		if (FParse::Command(&Cmd, TEXT("OFF")) || FParse::Command(&Cmd, TEXT("DISABLE")))
		{
			AliasedCommand = TEXT("vr.bEnableHMD False");
		}
	}
	else if (FParse::Command(&Cmd, TEXT("STEREO")))
	{
		FString Value;
		if (FParse::Command(&Cmd, TEXT("ON")) || FParse::Command(&Cmd, TEXT("ENABLE")))
		{
			AliasedCommand = TEXT("vr.bEnableStereo True");
		}
		else if (FParse::Command(&Cmd, TEXT("OFF")) || FParse::Command(&Cmd, TEXT("DISABLE")))
		{
			AliasedCommand = TEXT("vr.bEnableStereo False");
		}
		else if (FParse::Value(Cmd, TEXT("W2M="), Value))
		{
			AliasedCommand = FString::Printf(TEXT("vr.WorldToMetersScale %s"), *Value);
		}
	}
	else if (FParse::Command(&Cmd, TEXT("HMDVERSION")))
	{
		AliasedCommand = TEXT("vr.HMDVersion");
	}

	if (!AliasedCommand.IsEmpty())
	{
		Ar.Logf(ELogVerbosity::Warning, TEXT("%s is deprecated. Use %s instead"), OrigCmd, *AliasedCommand);

		return IConsoleManager::Get().ProcessUserConsoleInput(*AliasedCommand, Ar, InWorld);
	}
	else
	{
		return false;
	}
}

static FStaticSelfRegisteringExec CompatExecRegistration(CompatExec);

#undef LOCTEXT_NAMESPACE

