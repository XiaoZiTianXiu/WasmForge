// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureVisualsShared.h"

#include "AnimPreviewInstance.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "TextureResource.h"

namespace
{

// Applies the cumulative root motion of an animation at time T to a skeletal mesh
// component's relative transform. Mirrors what UDebugSkelMeshComponent::ConsumeRootMotion
// does in Persona: animations with bEnableRootMotion=true lock the root bone to the
// reference pose during evaluation and expose travel as an extracted delta. Without
// applying that delta to the component, the captured frames stay at the origin.
// Animations with bEnableRootMotion=false keep travel in the bones and don't need this.
void ApplyRootMotionToComponent(USkeletalMeshComponent* SKC, UAnimationAsset* Anim, float T)
{
	if (!SKC) return;
	UAnimSequenceBase* AnimSeq = Cast<UAnimSequenceBase>(Anim);
	if (AnimSeq && AnimSeq->HasRootMotion())
	{
		FAnimExtractContext Context;
		const FTransform RootMotion = AnimSeq->ExtractRootMotionFromRange(0.0, T, Context);
		SKC->SetRelativeTransform(RootMotion);
	}
	else
	{
		SKC->SetRelativeTransform(FTransform::Identity);
	}
}

// Project a world-space point into pixel coordinates for a square (Width=Height) viewport
// with horizontal FOV FOVDeg, given a fixed camera (position + rotation). Returns the pixel
// (origin top-left); behind-camera points are clamped to a far-off corner so they don't
// accidentally tighten the bbox they're part of.
FVector2D ProjectWorldToPixel(const FVector& WorldPos, const FCamSettings& Cam,
	float FOVDeg, int32 Width, int32 Height)
{
	const FRotationMatrix RotMat(Cam.CamRot);
	const FVector Forward = RotMat.GetScaledAxis(EAxis::X);
	const FVector Right   = RotMat.GetScaledAxis(EAxis::Y);
	const FVector Up      = RotMat.GetScaledAxis(EAxis::Z);

	const FVector Local = WorldPos - Cam.CamPos;
	const float Fwd = FVector::DotProduct(Local, Forward);
	const float R   = FVector::DotProduct(Local, Right);
	const float U   = FVector::DotProduct(Local, Up);

	const float TanHalf = FMath::Tan(FMath::DegreesToRadians(FOVDeg * 0.5f));
	if (Fwd <= KINDA_SMALL_NUMBER || TanHalf <= 0.f)
	{
		// Behind / on the camera plane — push to the corner that won't shrink a min/max accumulation.
		return FVector2D(R >= 0.f ? (float)Width : 0.f, U >= 0.f ? 0.f : (float)Height);
	}
	const float NdcX = R / (Fwd * TanHalf);
	const float NdcY = U / (Fwd * TanHalf);
	return FVector2D(
		(NdcX + 1.f) * 0.5f * (float)Width,
		(1.f - NdcY) * 0.5f * (float)Height);
}

// FAssetPreviewScene + per-tick animation capture.
// Uses an EditorPreview world for commandlet-compatible capture. Explicitly
// ticks the world between frames to force animation evaluation and push bone
// transforms to the render proxy.
struct FAnimCapturePreviewState : public TSharedFromThis<FAnimCapturePreviewState>
{
	enum class EPhase { Warmup, SeekFrame, CaptureFrame };

	TObjectPtr<UAnimationAsset>                 Anim;
	int32                                       NumFrames    = 1;
	int32                                       Resolution   = 512;
	float                                       PlayLength   = 0.f;
	FCamSettings                                Camera;
	FCaptureVisualsCallback OnComplete;

	// Tight screen-space crop derived from projecting per-frame AABBs into the camera.
	// Set in the pre-pass; (W,H) == (0,0) means "no crop, use full Resolution".
	int32 CropX = 0, CropY = 0, CropW = 0, CropH = 0;

	EPhase                                      Phase          = EPhase::Warmup;
	int32                                       WarmupAttempts = 0;
	int32                                       RenderProbesDone = 0;
	double                                      StartTime      = 0.0;
	int32                                       FrameIndex     = 0;

	TUniquePtr<FAssetPreviewScene>              PreviewScene;
	TObjectPtr<ASceneCapture2D>                 CaptureActor;
	TObjectPtr<UTextureRenderTarget2D>          RT;
	TArray<FCaptureResult> Results;

	static constexpr int32  MAX_WARMUP_ATTEMPTS = 300;
	static constexpr int32  MIN_RENDER_PROBES  = 3;
	static constexpr double JOB_TIMEOUT_SECS   = 120.0;
	static constexpr float  PREVIEW_FOV        = 53.43f;
	static constexpr float  DEFAULT_PITCH      = 10.f;
	static constexpr float  DEFAULT_YAW        = 270.f;
	static constexpr float  DEFAULT_PADDING    = 0.f;

	static void Start(
		USkeletalMesh*          Mesh,
		UAnimationAsset*        InAnim,
		int32                   InResolution,
		FCaptureVisualsCallback InOnComplete)
	{
		if (!Mesh || !InAnim)
		{
			InOnComplete({}, TEXT("[CaptureVisuals] Mesh or Animation is null."));
			return;
		}

		auto State = MakeShared<FAnimCapturePreviewState>();
		State->Anim       = InAnim;
		State->NumFrames  = FMath::Clamp(FMath::RoundToInt32(InAnim->GetPlayLength() * 30.f), 1, 120);
		State->Resolution = FMath::Clamp(InResolution, 32, 1024);
		State->PlayLength = InAnim->GetPlayLength();
		State->OnComplete = MoveTemp(InOnComplete);
		State->StartTime  = FPlatformTime::Seconds();

		State->PreviewScene = MakeUnique<FAssetPreviewScene>(Mesh);
		USkeletalMeshComponent* SKC = Cast<USkeletalMeshComponent>(State->PreviewScene->GetComponent());
		if (!SKC)
		{
			State->OnComplete({}, TEXT("[CaptureVisuals] No SkeletalMeshComponent."));
			return;
		}

		// UAnimPreviewInstance uses FAnimPreviewInstanceProxy which sets
		// bCanProcessAdditiveAnimations=true. This lets additive animations
		// evaluate against their stored RefPoseSeq base pose instead of
		// always falling back to the skeleton's T-pose.
		SKC->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		{
			UAnimPreviewInstance* PreviewInst = NewObject<UAnimPreviewInstance>(SKC);
			SKC->AnimScriptInstance = PreviewInst;
			PreviewInst->InitializeAnimation();
		}
		SKC->SetAnimation(InAnim);
		SKC->bEnableUpdateRateOptimizations = false;
		SKC->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

		// Tick to initialise the anim instance and get valid T=0 bounds.
		if (UWorld* W = State->PreviewScene->GetWorld())
		{
			W->Tick(LEVELTICK_All, 1.f / 30.f);
			W->SendAllEndOfFrameUpdates();
			FlushRenderingCommands();
		}

		if (UAnimSingleNodeInstance* Inst = Cast<UAnimSingleNodeInstance>(SKC->GetAnimInstance()))
		{
			// Disable the instance's own root-motion extraction; cumulative root motion
			// is applied to the component's transform manually via ApplyRootMotionToComponent.
			Inst->RootMotionMode = ERootMotionMode::NoRootMotionExtraction;
			Inst->SetPlaying(false);
			Inst->SetPosition(0.f, false);
		}
		ApplyRootMotionToComponent(SKC, InAnim, 0.f);
		SKC->RefreshBoneTransforms();

		FBox CamBox = SKC->Bounds.GetBox();
		if (!CamBox.IsValid) { CamBox = FBox(FVector::ZeroVector, FVector(50.f)); }

		State->Camera = ComputeCameraForBox(
			{ CamBox }, CamBox.GetCenter(), PREVIEW_FOV, DEFAULT_PADDING, DEFAULT_PITCH, DEFAULT_YAW);

		if (UAnimSingleNodeInstance* Inst = Cast<UAnimSingleNodeInstance>(SKC->GetAnimInstance()))
		{
			// Collect per-frame boxes and pass them all to ComputeCameraForBox.
			// Using the union AABB alone produces phantom corners (e.g. near+high when
			// the character is only ever near+low or far+high), pushing the camera back
			// further than needed. Per-frame boxes give tight framing on actual poses.
			TArray<FBox> FrameBoxes;
			FrameBoxes.Reserve(State->NumFrames);
			FBox UnionBox(ForceInit);
			for (int32 i = 0; i < State->NumFrames; ++i)
			{
				const float T = (State->NumFrames > 1)
					? float(i) * State->PlayLength / (State->NumFrames - 1) : 0.f;
				Inst->SetPosition(T, false);
				ApplyRootMotionToComponent(SKC, InAnim, T);
				SKC->RefreshBoneTransforms(nullptr);
				SKC->UpdateBounds();
				const FBox FrameBox = SKC->Bounds.GetBox();
				if (FrameBox.IsValid)
				{
					FrameBoxes.Add(FrameBox);
					UnionBox += FrameBox;
				}
			}
			if (!FrameBoxes.IsEmpty())
			{
				State->Camera = ComputeCameraForBox(
					FrameBoxes, UnionBox.GetCenter(),
					PREVIEW_FOV, DEFAULT_PADDING, DEFAULT_PITCH, DEFAULT_YAW);

				// Project the 8 AABB corners of every frame into the now-fixed camera and
				// take the union 2D bbox. This gives us a tight crop window so output frames
				// don't waste pixels on sky/floor that ComputeCameraForBox conservatively
				// included for behind-camera geometry.
				FBox2D ScreenBox(ForceInit);
				for (const FBox& Box : FrameBoxes)
				{
					const FVector Corners[8] = {
						{Box.Min.X,Box.Min.Y,Box.Min.Z},{Box.Max.X,Box.Min.Y,Box.Min.Z},
						{Box.Min.X,Box.Max.Y,Box.Min.Z},{Box.Max.X,Box.Max.Y,Box.Min.Z},
						{Box.Min.X,Box.Min.Y,Box.Max.Z},{Box.Max.X,Box.Min.Y,Box.Max.Z},
						{Box.Min.X,Box.Max.Y,Box.Max.Z},{Box.Max.X,Box.Max.Y,Box.Max.Z},
					};
					for (const FVector& C : Corners)
					{
						ScreenBox += ProjectWorldToPixel(C, State->Camera,
							PREVIEW_FOV, State->Resolution, State->Resolution);
					}
				}
				if (ScreenBox.bIsValid)
				{
					constexpr int32 PAD_PX = 8;
					const int32 Res = State->Resolution;
					int32 X = FMath::Clamp(FMath::FloorToInt(ScreenBox.Min.X) - PAD_PX, 0, Res);
					int32 Y = FMath::Clamp(FMath::FloorToInt(ScreenBox.Min.Y) - PAD_PX, 0, Res);
					int32 MaxX = FMath::Clamp(FMath::CeilToInt(ScreenBox.Max.X) + PAD_PX, 0, Res);
					int32 MaxY = FMath::Clamp(FMath::CeilToInt(ScreenBox.Max.Y) + PAD_PX, 0, Res);
					int32 W = MaxX - X;
					int32 H = MaxY - Y;
					// Round dimensions up to even (yuv420p requires it); shrink rather than
					// grow when the extra pixel would overflow the source resolution.
					if (W & 1) { if (X + W + 1 <= Res) ++W; else --W; }
					if (H & 1) { if (Y + H + 1 <= Res) ++H; else --H; }
					if (W >= 16 && H >= 16 && W <= Res && H <= Res)
					{
						State->CropX = X;
						State->CropY = Y;
						State->CropW = W;
						State->CropH = H;
						UE_LOGF(LogSemanticSearchCapture, Log,
							"[CaptureVisuals] capture crop: (%d,%d) %dx%d (from %dx%d)",
							X, Y, W, H, Res, Res);
					}
				}
			}
			// Reset to frame 0 after pre-pass.
			Inst->SetPosition(0.f, false);
			ApplyRootMotionToComponent(SKC, InAnim, 0.f);
			SKC->RefreshBoneTransforms(nullptr);
		}

		FCaptureActorSetup Setup = SpawnCaptureActor(
			State->PreviewScene->GetWorld(), State->Resolution, State->Resolution,
			PREVIEW_FOV, /*bDisableShadows=*/true);
		if (!Setup)
		{
			State->OnComplete({}, TEXT("[CaptureVisuals] Failed to spawn SceneCapture2D."));
			return;
		}
		State->CaptureActor = Setup.Actor;

		State->RT = NewObject<UTextureRenderTarget2D>(Setup.Actor);
		State->RT->TargetGamma = 2.2f;
		State->RT->InitCustomFormat(State->Resolution, State->Resolution, PF_B8G8R8A8, false);
		State->RT->UpdateResourceImmediate();
		FlushRenderingCommands();

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Ptr = TSharedPtr<FAnimCapturePreviewState>(State)](float) mutable -> bool
			{
				if (!Ptr) return false;
				if (FPlatformTime::Seconds() - Ptr->StartTime > JOB_TIMEOUT_SECS)
				{
					Ptr->Fail(TEXT("[CaptureVisuals] Job timed out."));
					Ptr.Reset();
					return false;
				}
				const bool bContinue = Ptr->Tick();
				if (!bContinue) Ptr.Reset();
				return bContinue;
			}));
	}

	bool Tick()
	{
		switch (Phase)
		{
		case EPhase::Warmup:        return TickWarmup();
		case EPhase::SeekFrame:     return TickSeekFrame();
		case EPhase::CaptureFrame:  return TickCaptureFrame();
		}
		return false;
	}

	bool TickWarmup()
	{
		USceneCaptureComponent2D* Comp = CaptureActor
			? CaptureActor->GetCaptureComponent2D() : nullptr;
		if (!Comp || !RT) { Fail(TEXT("[CaptureVisuals] Capture actor lost during warmup.")); return false; }

		CaptureActor->SetActorTransform(FTransform(Camera.CamRot, Camera.CamPos));
		Comp->TextureTarget = RT;

		// Phase 1: wait for shader compilation.
		if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
		{
			GShaderCompilingManager->ProcessAsyncResults(
				/*bLimitExecutionTime=*/false, /*bBlockOnGlobalShaderCompletion=*/false);
			if (++WarmupAttempts >= MAX_WARMUP_ATTEMPTS)
			{
				UE_LOGF(LogSemanticSearchCapture, Warning,
					"[CaptureVisuals] Warmup timed out waiting for shader compilation — proceeding.");
				FrameIndex = 0;
				Phase = EPhase::SeekFrame;
			}
			return true;
		}

		// Phase 2: render probes.
		Comp->CaptureScene();
		FlushRenderingCommands();

		bool bNonBlack = false;
		if (FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource())
		{
			TArray<FColor> Pixels;
			Res->ReadPixels(Pixels);
			for (const FColor& C : Pixels)
				if (C.R > 0 || C.G > 0 || C.B > 0) { bNonBlack = true; break; }
		}

		if (bNonBlack)
			++RenderProbesDone;

		if (bNonBlack && RenderProbesDone >= MIN_RENDER_PROBES)
		{
			FrameIndex = 0;
			Phase = EPhase::SeekFrame;
			return true;
		}

		if (++WarmupAttempts >= MAX_WARMUP_ATTEMPTS)
		{
			UE_LOGF(LogSemanticSearchCapture, Warning,
				"[CaptureVisuals] Warmup timed out — proceeding.");
			FrameIndex = 0;
			Phase = EPhase::SeekFrame;
		}
		return true;
	}

	bool TickSeekFrame()
	{
		if (FrameIndex >= NumFrames)
		{
			Finish();
			return false;
		}

		USkeletalMeshComponent* SKC = PreviewScene
			? Cast<USkeletalMeshComponent>(PreviewScene->GetComponent()) : nullptr;
		UAnimSingleNodeInstance* Inst = SKC
			? Cast<UAnimSingleNodeInstance>(SKC->GetAnimInstance()) : nullptr;
		if (!Inst) { Fail(TEXT("[CaptureVisuals] Lost AnimSingleNodeInstance.")); return false; }

		const float T = (NumFrames > 1)	
			? float(FrameIndex) * PlayLength / (NumFrames - 1) : 0.f;

		Inst->SetPlaying(false);
		Inst->SetPosition(T, false);
		ApplyRootMotionToComponent(SKC, Anim, T);

		// W->Tick keeps the world's render state alive (lighting, SKC proxy lifecycle).
		// Without it, stopping the two-phase async tick pipeline can trigger a
		// MarkRenderStateDirty that destroys and recreates the proxy asynchronously —
		// leaving it unready when CaptureScene runs → black output.
		// RefreshBoneTransforms(nullptr) then overrides with the correct synchronous
		// pose at exactly T, bypassing the unreliable async two-phase tick.
		if (UWorld* W = PreviewScene->GetWorld())
		{
			W->Tick(LEVELTICK_All, 1.f / 30.f);
			W->SendAllEndOfFrameUpdates();
		}
		SKC->RefreshBoneTransforms(nullptr);
		FlushRenderingCommands();

		Phase = EPhase::CaptureFrame;
		return true;
	}

	bool TickCaptureFrame()
	{
		USceneCaptureComponent2D* Comp = CaptureActor
			? CaptureActor->GetCaptureComponent2D() : nullptr;
		if (!Comp || !RT)
		{
			Fail(TEXT("[CaptureVisuals] Capture actor lost before capture."));
			return false;
		}

		Comp->CaptureScene();
		FlushRenderingCommands();

		if (FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource())
		{
			TArray<FColor> Pixels;
			if (Res->ReadPixels(Pixels) && !Pixels.IsEmpty())
			{
				for (FColor& C : Pixels) C.A = 255;

				int32 OutW = Resolution, OutH = Resolution;
				TArray<FColor> CroppedPixels;
				TArray<FColor>* SrcPixels = &Pixels;
				if (CropW > 0 && CropH > 0)
				{
					CroppedPixels.SetNumUninitialized(CropW * CropH);
					for (int32 Row = 0; Row < CropH; ++Row)
					{
						FMemory::Memcpy(
							CroppedPixels.GetData() + Row * CropW,
							Pixels.GetData() + (Row + CropY) * Resolution + CropX,
							CropW * sizeof(FColor));
					}
					SrcPixels = &CroppedPixels;
					OutW = CropW;
					OutH = CropH;
				}

				TArray<uint8> PNGBytes;
				if (BitmapToPNG(*SrcPixels, FIntPoint(OutW, OutH), PNGBytes))
				{
					FCaptureResult R;
					R.Media.Data     = MoveTemp(PNGBytes);
					R.Media.MimeType = TEXT("image/png");
					R.CameraPosition = Camera.CamPos;
					R.CameraRotation = Camera.CamRot;
					R.FOVDegrees     = PREVIEW_FOV;
					Results.Add(MoveTemp(R));
				}
			}
		}

		++FrameIndex;
		if (FrameIndex < NumFrames)
		{
			Phase = EPhase::SeekFrame;
			return true;
		}

		Finish();
		return false;
	}

	void Finish()
	{
		if (CaptureActor) { CaptureActor->Destroy(); CaptureActor = nullptr; }
		if (Results.IsEmpty())
			Fail(TEXT("[CaptureVisuals] No frames captured."));
		else
			OnComplete(MoveTemp(Results), {});
	}

	void Fail(const FString& Reason)
	{
		UE_LOGF(LogSemanticSearchCapture, Warning, "%ls", *Reason);
		if (CaptureActor) { CaptureActor->Destroy(); CaptureActor = nullptr; }
		OnComplete({}, Reason);
	}

	~FAnimCapturePreviewState()
	{
		FlushRenderingCommands();
		if (CaptureActor) CaptureActor->Destroy();
	}
};

} // namespace

// ---------------------------------------------------------------------------
// FCaptureVisuals::Animation — FAssetPreviewScene + explicit world tick, headless-compatible.
// ---------------------------------------------------------------------------

void FCaptureVisuals::Animation(
	USkeletalMesh*          Mesh,
	UAnimationAsset*        Anim,
	int32                   Resolution,
	FCaptureVisualsCallback OnComplete)
{
	if (Mesh)
		FinishAssetReadyForPreview(Mesh);
	FAnimCapturePreviewState::Start(Mesh, Anim, Resolution, MoveTemp(OnComplete));
}
