// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureVisualsShared.h"
#include "CaptureOrbitScoring.h"

#include "Editor.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/MeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"

namespace
{

constexpr int32  MASK_RT_SIZE       = 128;
constexpr int32  MASK_THRESHOLD     = 30;
constexpr int32  STENCIL_ID         = 42;
constexpr float  RENDER_FOV         = 60.f;
constexpr float  WHITE_RATIO_MAX    = 0.95f;
constexpr float  COVERAGE_THRESHOLD = UE_SMALL_NUMBER;
constexpr double JOB_TIMEOUT_SECS   = 60.0;
constexpr int32  MAX_RESOLUTION     = 1024;

struct FCandidateAngle { float Pitch = 0.f; float Yaw = 0.f; };
struct FCoverageEntry  { float Score = 0.f; FCamSettings Cam; };

struct FCustomDepthState
{
	TWeakObjectPtr<UPrimitiveComponent> Comp;
	bool  bEnabled     = false;
	int32 StencilValue = 0;
};

class FScopedCustomDepthCVar
{
public:
	FScopedCustomDepthCVar()
	{
		if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(TEXT("r.CustomDepth")))
		{ PreviousValue = CV->GetInt(); CV->Set(3, ECVF_SetByConsole); }
	}
	~FScopedCustomDepthCVar()
	{
		if (PreviousValue.IsSet())
			if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(TEXT("r.CustomDepth")))
				CV->Set(PreviousValue.GetValue(), ECVF_SetByConsole);
	}
	FScopedCustomDepthCVar(const FScopedCustomDepthCVar&) = delete;
	FScopedCustomDepthCVar& operator=(const FScopedCustomDepthCVar&) = delete;
private:
	TOptional<int32> PreviousValue;
};

class FScopedPrimitiveCustomDepth
{
public:
	explicit FScopedPrimitiveCustomDepth(UWorld* World)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
			for (UActorComponent* Comp : It->GetComponents())
				if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp))
				{
					Snapshot.Add({ Prim, !!Prim->bRenderCustomDepth, Prim->CustomDepthStencilValue });
					Prim->SetRenderCustomDepth(true);
					Prim->SetCustomDepthStencilValue(0);
				}
	}
	~FScopedPrimitiveCustomDepth()
	{
		for (const FCustomDepthState& S : Snapshot)
			if (UPrimitiveComponent* Prim = S.Comp.Get())
			{ Prim->SetRenderCustomDepth(S.bEnabled); Prim->SetCustomDepthStencilValue(S.StencilValue); }
	}
	FScopedPrimitiveCustomDepth(const FScopedPrimitiveCustomDepth&) = delete;
	FScopedPrimitiveCustomDepth& operator=(const FScopedPrimitiveCustomDepth&) = delete;
	int32 Num() const { return Snapshot.Num(); }
private:
	TArray<FCustomDepthState> Snapshot;
};

const FString PPM_MATERIAL_PATH =
	TEXT("/SemanticSearch/CaptureVisuals/PPMs/PPM_FocusMask.PPM_FocusMask");
const FString PPM_STENCIL_MAP_PATH =
	TEXT("/SemanticSearch/CaptureVisuals/PPMs/PPM_StencilMap.PPM_StencilMap");

void DebugClearFolder(const FString& AbsDir)
{
	IFileManager::Get().DeleteDirectory(*AbsDir, false, true);
	IFileManager::Get().MakeDirectory(*AbsDir, true);
}

void DebugSaveImage(const FString& AbsDir, const FString& Filename, const TArray<uint8>& PNGBytes)
{
	FFileHelper::SaveArrayToFile(PNGBytes, *FPaths::Combine(AbsDir, Filename));
}

static TAutoConsoleVariable<int32> GCaptureVisualsDebug(
	TEXT("SemanticSearch.CaptureVisuals.Debug"),
	0,
	TEXT("Set to 1 to save all scoring and render images to Saved/CaptureVisuals/<timestamp>/. "
		 "All candidate angles are rendered in debug mode regardless of NumShots."));

static const FString GetDebugRoot()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CaptureVisuals"));
}

FString MakeDebugDir(const FString& RootOverride = FString())
{
	if (GCaptureVisualsDebug.GetValueOnGameThread() == 0) return FString();
	// When a root is provided (e.g. CaptureVisualsTest's SaveDir) it is already timestamped —
	// use it directly. Otherwise create a fresh timestamp subfolder under DEBUG_ROOT.
	const FString Dir = RootOverride.IsEmpty()
		? FPaths::Combine(GetDebugRoot(), FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H-%M-%S")))
		: RootOverride;
	IFileManager::Get().MakeDirectory(*Dir, true);
	return Dir;
}

// ---------------------------------------------------------------------------
// Full pipeline state for a single actor-orbit job.
// ---------------------------------------------------------------------------

struct FOrbitCaptureState : TSharedFromThis<FOrbitCaptureState>
{
	FOrbitCaptureState() = delete;

	FOrbitCaptureState(
		const TArray<AActor*>& InActors,
		const FOrbitAngleGrid& InAngleGrid,
		int32  InNumShots,
		int32  InResolution,
		float  InPadding,
		bool   bInDisableShadows,
		const FString& InDebugDir,
		FCaptureVisualsCallback InOnComplete)
		: NumShots(FMath::Max(InNumShots, 1))
		, Resolution(FMath::Clamp(InResolution, 1, MAX_RESOLUTION))
		, Padding(FMath::Clamp(InPadding, 0.f, 0.45f))
		, bDisableShadows(bInDisableShadows)
		, DebugDir(InDebugDir)
		, OnComplete(MoveTemp(InOnComplete))
	{
		// Generate candidate angles from the grid.
		// Step is a BlueprintReadWrite UPROPERTY, so callers (Blueprint or code)
		// can set it to zero or a negative value. Either would make these loops
		// never terminate (P never advances, or it decrements forever with
		// Min < Max). Clamp to a small positive minimum so the loops always
		// progress and finish.
		constexpr float MinAngleStep = 0.1f;
		const float PitchStep = FMath::Max(InAngleGrid.Pitch.Step, MinAngleStep);
		const float YawStep   = FMath::Max(InAngleGrid.Yaw.Step,   MinAngleStep);
		if (InAngleGrid.Pitch.Step < MinAngleStep || InAngleGrid.Yaw.Step < MinAngleStep)
		{
			UE_LOG(LogSemanticSearchCapture, Warning,
				TEXT("OrbitCapture: AngleGrid.Step below minimum %.3f (Pitch=%.3f Yaw=%.3f); clamping. "
				     "Steps must be positive and at least %.3f or candidate-angle generation cannot make progress."),
				MinAngleStep, InAngleGrid.Pitch.Step, InAngleGrid.Yaw.Step, MinAngleStep);
		}

		const float RawYawEnd = (InAngleGrid.Yaw.Min > InAngleGrid.Yaw.Max)
			? InAngleGrid.Yaw.Max + 360.f
			: InAngleGrid.Yaw.Max;
		const float YawEnd = FMath::Min(RawYawEnd, InAngleGrid.Yaw.Min + 360.f - 0.001f);
		for (float P = InAngleGrid.Pitch.Min; P <= InAngleGrid.Pitch.Max + 0.001f; P += PitchStep)
			for (float Y = InAngleGrid.Yaw.Min; Y <= YawEnd; Y += YawStep)
				CandidateAngles.Add({ FMath::Clamp(P, -89.f, 89.f), FMath::Fmod(Y, 360.f) });

		if (!InDebugDir.IsEmpty())
		{
			DebugClearFolder(FPaths::Combine(InDebugDir, TEXT("masks")));
			DebugClearFolder(FPaths::Combine(InDebugDir, TEXT("depths")));
			DebugClearFolder(FPaths::Combine(InDebugDir, TEXT("normals")));
			DebugClearFolder(FPaths::Combine(InDebugDir, TEXT("renders")));
		}

		UWorld* ResolvedWorld = (InActors.Num() > 0 && InActors[0])
			? InActors[0]->GetWorld()
			: (GEditor ? GEditor->GetEditorWorldContext().World() : nullptr);
		if (!ResolvedWorld)
		{
			bFailed = true;
			FailReason = TEXT("No editor world available.");
			return;
		}
		World = ResolvedWorld;

		ScopedCVar.Emplace();
		ScopedPrimCD.Emplace(ResolvedWorld);

		GatherPrimComponents(InActors);
		bPerActorStencil = !PrimComps.IsEmpty() && PrimComps.Num() <= 254;
		if (PrimComps.IsEmpty() && !InActors.IsEmpty())
		{
			bFailed = true;
			FailReason = TEXT("No primitive components found on the given actors.");
		}

		if (InResolution > MAX_RESOLUTION && !bFailed)
		{
			UE_LOGF(LogSemanticSearchCapture, Warning,
				"[CaptureVisuals] Resolution %d clamped to %d (provider image-size limit).",
				InResolution, MAX_RESOLUTION);
		}
	}

	// -- Config --
	TArray<FCandidateAngle> CandidateAngles;
	int32  NumShots         = 1;
	int32  Resolution       = 512;
	float  Padding          = 0.05f;
	bool   bDisableShadows  = false;
	bool   bPerActorStencil = false;

	FString DebugDir;

	// -- Scene state (RAII — restored on destruction) --
	TOptional<FScopedCustomDepthCVar>       ScopedCVar;
	TOptional<FScopedPrimitiveCustomDepth>  ScopedPrimCD;

	TWeakObjectPtr<UWorld> World;

	// -- Geometry --
	TArray<TWeakObjectPtr<UPrimitiveComponent>> PrimComps;
	TArray<FBox>    PrimBoxes;
	FBox     TargetBounds = FBox(ForceInit);
	FVector  TargetPos    = FVector::ZeroVector;
	float    Radius       = 0.f;
	float    OrbitDist    = 0.f;
	float    FovDeg       = RENDER_FOV;

	// -- Mask SceneCapture2D --
	TWeakObjectPtr<ASceneCapture2D>        MaskActor;
	TWeakObjectPtr<UTextureRenderTarget2D> MaskRT;

	// -- Depth SceneCapture2D --
	TWeakObjectPtr<ASceneCapture2D>        DepthActor;
	TWeakObjectPtr<UTextureRenderTarget2D> DepthRT;

	// -- Normal SceneCapture2D --
	TWeakObjectPtr<ASceneCapture2D>        NormalActor;
	TWeakObjectPtr<UTextureRenderTarget2D> NormalRT;

	// -- Render SceneCapture2D --
	TWeakObjectPtr<ASceneCapture2D>        RenderActor;
	TWeakObjectPtr<UTextureRenderTarget2D> RenderRT;

	static constexpr int32 MAX_WARMUP_ATTEMPTS = 300;
	static constexpr int32 MIN_WARMUP_PROBES   = 3;

	// -- Phase state machine --
	enum class EPhase { ScoringBatch, RenderBatch, Done };
	EPhase Phase = EPhase::ScoringBatch;

	int32 WarmupAttempts    = 0;
	int32 NonBlackStreak    = 0;

	TArray<FCoverageEntry> Coverages;
	TArray<FCoverageEntry> ValidCoverages;

	TArray<FCaptureResult> ResultImages;
	FCaptureVisualsCallback        OnComplete;
	bool    bFailed    = false;
	FString FailReason;

	TUniquePtr<FAssetPreviewScene> PreviewScene;

	bool Validate();
	~FOrbitCaptureState();

	bool DoWarmupProbe();
	bool DoScoringBatch();
	bool DoRenderBatch();

	EPhase OnScoringBatch(UWorld* InWorld);
	EPhase OnRenderBatch();
	void   Fail(const FString& Reason);

	FBox GatherPrimComponents(const TArray<AActor*>& InActors);
	void SetTargetCustomDepth();
	bool SetupMaskCapture(UWorld* InWorld);
	bool SetupDepthCapture(UWorld* InWorld);
	bool SetupNormalCapture(UWorld* InWorld);
	bool SetupRenderCapture(UWorld* InWorld);
	void ConfigureMaskShowFlags(USceneCaptureComponent2D* Comp);
	FCamSettings CalculateCameraTransform(float PitchDeg, float YawDeg) const;
	void RepositionActor(ASceneCapture2D* Actor, const FCamSettings& Cam);
	bool IsCameraInsideMesh(const FVector& CamPos, UWorld* InWorld) const;

	static TSharedRef<FOrbitCaptureState> CreateForActors(
		const TArray<AActor*>& InActors,
		const FOrbitSettings& InOrbitSettings,
		bool bInDisableShadows,
		const FString& InDebugDir,
		FCaptureVisualsCallback InOnComplete)
	{
		return MakeShared<FOrbitCaptureState>(
			InActors,
			InOrbitSettings.AngleGrid,
			InOrbitSettings.NumShots,
			InOrbitSettings.Resolution,
			InOrbitSettings.Padding,
			bInDisableShadows,
			InDebugDir,
			MoveTemp(InOnComplete));
	}

	static TSharedRef<FOrbitCaptureState> CreateForAsset(
		TUniquePtr<FAssetPreviewScene> InScene,
		const FOrbitSettings& InOrbitSettings,
		bool bInDisableShadows,
		const FString& InDebugDir,
		FCaptureVisualsCallback InOnComplete)
	{
		TArray<AActor*> EmptyActors;

		auto State = MakeShared<FOrbitCaptureState>(
			EmptyActors,
			InOrbitSettings.AngleGrid,
			InOrbitSettings.NumShots,
			InOrbitSettings.Resolution,
			InOrbitSettings.Padding,
			bInDisableShadows,
			InDebugDir,
			MoveTemp(InOnComplete));

		State->PreviewScene = MoveTemp(InScene);

		State->World = State->PreviewScene->GetWorld();

		// In asset mode, ScopedPrimCD was built from the editor world and serves no purpose here.
		State->ScopedPrimCD.Reset();

		// Asset mode always needs r.CustomDepth=3 for the stencil mask pass.
		if (!State->ScopedCVar.IsSet())
			State->ScopedCVar.Emplace();

		// Populate PrimComps + TargetBounds from the preview component.
		if (UPrimitiveComponent* Comp = State->PreviewScene->GetComponent())
		{
			State->PrimComps.Add(Comp);
			State->TargetBounds = Comp->Bounds.GetBox();
			if (State->TargetBounds.GetExtent().Size() <= UE_SMALL_NUMBER)
			{
				UE_LOGF(LogSemanticSearchCapture, Warning,
					"[CaptureVisuals] Asset has degenerate bounds — "
					"render data may not be compiled yet. Orbit framing will use a fallback radius.");
			}
		}
		State->bPerActorStencil = !State->PrimComps.IsEmpty();

		// Reset any constructor failure — asset mode uses its own preview world.
		if (State->bFailed)
		{
			State->bFailed = false;
			State->FailReason.Reset();
		}

		return State;
	}
};

// ---------------------------------------------------------------------------
// RegisterOrbitTicker
// ---------------------------------------------------------------------------

void RegisterOrbitTicker(TSharedRef<FOrbitCaptureState> State)
{
	if (UWorld* W = State->World.Get())
		W->SendAllEndOfFrameUpdates();
	FlushRenderingCommands();

	const double StartTime = FPlatformTime::Seconds();
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[StatePtr = TSharedPtr<FOrbitCaptureState>(State),
		 StartTime,
		 bWarmupDone = false,
		 bMaskDone   = false](float) mutable -> bool
		{
			if (FPlatformTime::Seconds() - StartTime > JOB_TIMEOUT_SECS)
			{
				StatePtr->Fail(TEXT("OrbitCapture job timed out."));
				StatePtr.Reset();
				return false;
			}

			if (!bWarmupDone)
			{
				bWarmupDone = StatePtr->DoWarmupProbe();
				return true;
			}

			if (!bMaskDone)
			{
				if (!StatePtr->DoScoringBatch()) { StatePtr.Reset(); return false; }
				bMaskDone = true;
				return true;
			}

			StatePtr->DoRenderBatch();
			StatePtr.Reset();
			return false;
		}));
}

// ---------------------------------------------------------------------------
// SettlePreviewSceneForCapture (asset mode only)
// ---------------------------------------------------------------------------

static void SettlePreviewSceneForCapture(FOrbitCaptureState& State)
{
	UWorld* W = State.World.Get();
	if (W)
	{
		UMaterialInterface::SubmitRemainingJobsForWorld(W);
		W->Tick(LEVELTICK_All, 1.f / 30.f);
		W->SendAllEndOfFrameUpdates();
	}
	FlushRenderingCommands();
}

} // namespace

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Validate
// ---------------------------------------------------------------------------

bool FOrbitCaptureState::Validate()
{
	if (bFailed)
		return false;

	// World is a TWeakObjectPtr stored at construction; if a GC cycle ran
	// between then and now (or the editor swapped worlds), .Get() can return
	// null. Subsequent SetupMaskCapture / Depth / Normal calls dereference
	// this and call SpawnActor on it — guard up front instead of crashing.
	UWorld* ResolvedWorld = World.Get();
	if (!ResolvedWorld)
	{
		bFailed = true;
		FailReason = TEXT("World became invalid before OrbitCaptureState::Validate "
		                 "(garbage collected or swapped between construction and use).");
		return false;
	}

	PrimBoxes.Reset();
	PrimBoxes.Reserve(PrimComps.Num());
	for (const auto& WeakComp : PrimComps)
		if (const UPrimitiveComponent* Prim = WeakComp.Get())
			PrimBoxes.Add(Prim->Bounds.GetBox());

	TargetPos = TargetBounds.GetCenter();

	float MaxDist2 = 0.f;
	for (const auto& WeakComp : PrimComps)
	{
		if (const UPrimitiveComponent* Prim = WeakComp.Get())
		{
			const FBox B = Prim->Bounds.GetBox();
			const FVector Corners[8] = {
				{B.Min.X,B.Min.Y,B.Min.Z},{B.Max.X,B.Min.Y,B.Min.Z},
				{B.Min.X,B.Max.Y,B.Min.Z},{B.Max.X,B.Max.Y,B.Min.Z},
				{B.Min.X,B.Min.Y,B.Max.Z},{B.Max.X,B.Min.Y,B.Max.Z},
				{B.Min.X,B.Max.Y,B.Max.Z},{B.Max.X,B.Max.Y,B.Max.Z},
			};
			for (const FVector& C : Corners)
				MaxDist2 = FMath::Max(MaxDist2, FVector::DistSquared(TargetPos, C));
		}
	}
	Radius = MaxDist2 > 0.f ? FMath::Sqrt(MaxDist2) : 50.f;

	const float FovHalfRad = FMath::DegreesToRadians(FovDeg * 0.5f);
	const float BaseDist   = Radius / FMath::Tan(FovHalfRad);
	OrbitDist = BaseDist / (1.f - 2.f * Padding);

	SetTargetCustomDepth();
	if (!SetupMaskCapture(ResolvedWorld))   return false;
	if (!SetupDepthCapture(ResolvedWorld))  return false;
	if (!SetupNormalCapture(ResolvedWorld)) return false;
	return true;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Destructor
// ---------------------------------------------------------------------------

FOrbitCaptureState::~FOrbitCaptureState()
{
	ScopedPrimCD.Reset();
	ScopedCVar.Reset();
	FlushRenderingCommands();

	if (ASceneCapture2D* MA = MaskActor.Get())   MA->Destroy();
	if (ASceneCapture2D* DA = DepthActor.Get())  DA->Destroy();
	if (ASceneCapture2D* NA = NormalActor.Get()) NA->Destroy();
	if (ASceneCapture2D* RA = RenderActor.Get()) RA->Destroy();

	FlushRenderingCommands();

	if (!bFailed)
	{
		if (ResultImages.IsEmpty())
			OnComplete({}, TEXT("No images captured."));
		else
			OnComplete(MoveTemp(ResultImages), {});
	}
	else
	{
		OnComplete({}, FailReason);
	}
}

void FOrbitCaptureState::Fail(const FString& Reason)
{
	bFailed = true;
	FailReason = Reason;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Custom depth helpers
// ---------------------------------------------------------------------------

FBox FOrbitCaptureState::GatherPrimComponents(const TArray<AActor*>& InActors)
{
	FBox Bounds(ForceInit);
	for (AActor* Actor : InActors)
	{
		if (!Actor) continue;
		for (UActorComponent* Comp : Actor->GetComponents())
		{
			UMeshComponent* Mesh = Cast<UMeshComponent>(Comp);
			if (!Mesh) continue;
			if (const UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(Mesh))
			{
				if (!SMC->GetStaticMesh()) continue;
			}
			PrimComps.Add(Mesh);
			Bounds += Mesh->Bounds.GetBox();
		}
	}
	TargetBounds = Bounds;
	return Bounds;
}

void FOrbitCaptureState::SetTargetCustomDepth()
{
	if (bPerActorStencil)
	{
		int32 ID = 1;
		for (auto& WeakComp : PrimComps)
			if (UPrimitiveComponent* Prim = WeakComp.Get())
			{
				Prim->SetRenderCustomDepth(true);
				Prim->SetCustomDepthStencilValue(ID++);
			}
	}
	else
	{
		for (auto& WeakComp : PrimComps)
			if (UPrimitiveComponent* Prim = WeakComp.Get())
			{
				Prim->SetRenderCustomDepth(true);
				Prim->SetCustomDepthStencilValue(STENCIL_ID);
			}
	}
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Mask capture setup
// ---------------------------------------------------------------------------

bool FOrbitCaptureState::SetupMaskCapture(UWorld* InWorld)
{
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASceneCapture2D* MaskActorPtr =
		InWorld->SpawnActor<ASceneCapture2D>(ASceneCapture2D::StaticClass(),
		FTransform::Identity, SpawnParams);
	if (!MaskActorPtr)
	{
		Fail(TEXT("Failed to spawn mask SceneCapture2D."));
		return false;
	}
	MaskActor = MaskActorPtr;
	MaskActorPtr->SetIsTemporarilyHiddenInEditor(true);

	UTextureRenderTarget2D* MaskRTPtr = NewObject<UTextureRenderTarget2D>(MaskActorPtr);
	if (bPerActorStencil)
	{
		MaskRTPtr->TargetGamma = 1.0f;
		MaskRTPtr->InitCustomFormat(MASK_RT_SIZE, MASK_RT_SIZE, PF_FloatRGBA, true);
	}
	else
	{
		MaskRTPtr->InitCustomFormat(MASK_RT_SIZE, MASK_RT_SIZE, PF_B8G8R8A8, false);
	}
	MaskRTPtr->UpdateResourceImmediate();
	MaskRT = MaskRTPtr;

	USceneCaptureComponent2D* MaskComp = MaskActorPtr->GetCaptureComponent2D();
	MaskComp->TextureTarget       = MaskRTPtr;
	MaskComp->FOVAngle            = FovDeg;
	MaskComp->CaptureSource       = ESceneCaptureSource::SCS_FinalColorHDR;
	MaskComp->bCaptureEveryFrame  = false;
	MaskComp->bCaptureOnMovement  = false;
	MaskComp->bAlwaysPersistRenderingState = true;
	ConfigureMaskShowFlags(MaskComp);

	const FString& PPMPath = bPerActorStencil ? PPM_STENCIL_MAP_PATH : PPM_MATERIAL_PATH;
	UMaterialInterface* PPM = LoadObject<UMaterialInterface>(nullptr, *PPMPath);
	if (PPM)
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(PPM, MaskActorPtr);
		if (!bPerActorStencil)
			MID->SetScalarParameterValue(TEXT("TargetStencil"), (float)STENCIL_ID);
		TScriptInterface<IBlendableInterface> Blendable;
		Blendable.SetObject(MID);
		Blendable.SetInterface(Cast<IBlendableInterface>(MID));
		MaskComp->AddOrUpdateBlendable(Blendable, 1.0f);
	}
	else
	{
		UE_LOGF(LogSemanticSearchCapture, Warning,
			"[CaptureVisuals] PPM material not found at %ls. Masks will be unreliable.", *PPMPath);
	}

	MaskComp->PostProcessSettings.bOverride_AutoExposureBias = true;
	MaskComp->PostProcessSettings.AutoExposureBias = 0.0f;
	MaskComp->PostProcessBlendWeight = 1.0f;

	return true;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Depth capture setup
// ---------------------------------------------------------------------------

bool FOrbitCaptureState::SetupDepthCapture(UWorld* InWorld)
{
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASceneCapture2D* DepthActorPtr =
		InWorld->SpawnActor<ASceneCapture2D>(ASceneCapture2D::StaticClass(),
		FTransform::Identity, SpawnParams);
	if (!DepthActorPtr)
	{
		Fail(TEXT("Failed to spawn depth SceneCapture2D."));
		return false;
	}
	DepthActor = DepthActorPtr;
	DepthActorPtr->SetIsTemporarilyHiddenInEditor(true);

	UTextureRenderTarget2D* DepthRTPtr = NewObject<UTextureRenderTarget2D>(DepthActorPtr);
	DepthRTPtr->TargetGamma = 1.0f;
	DepthRTPtr->InitCustomFormat(MASK_RT_SIZE, MASK_RT_SIZE, PF_R32_FLOAT, true);
	DepthRTPtr->UpdateResourceImmediate();
	DepthRT = DepthRTPtr;

	USceneCaptureComponent2D* DepthComp = DepthActorPtr->GetCaptureComponent2D();
	DepthComp->TextureTarget                = DepthRTPtr;
	DepthComp->FOVAngle                     = FovDeg;
	DepthComp->CaptureSource                = ESceneCaptureSource::SCS_SceneDepth;
	DepthComp->bCaptureEveryFrame           = false;
	DepthComp->bCaptureOnMovement           = false;
	DepthComp->bAlwaysPersistRenderingState = true;

	FEngineShowFlags& SF = DepthComp->ShowFlags;
	SF.SetAtmosphere(false);
	SF.SetSkyLighting(false);
	SF.SetFog(false);
	SF.SetVolumetricFog(false);
	SF.SetBloom(false);
	SF.SetMotionBlur(false);
	SF.SetAmbientOcclusion(false);
	SF.SetAntiAliasing(false);
	SF.SetPathTracing(false);

	return true;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Normal capture setup
// ---------------------------------------------------------------------------

bool FOrbitCaptureState::SetupNormalCapture(UWorld* InWorld)
{
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASceneCapture2D* NormalActorPtr =
		InWorld->SpawnActor<ASceneCapture2D>(ASceneCapture2D::StaticClass(),
		FTransform::Identity, SpawnParams);
	if (!NormalActorPtr)
	{
		Fail(TEXT("Failed to spawn normal SceneCapture2D."));
		return false;
	}
	NormalActor = NormalActorPtr;
	NormalActorPtr->SetIsTemporarilyHiddenInEditor(true);

	UTextureRenderTarget2D* NormalRTPtr = NewObject<UTextureRenderTarget2D>(NormalActorPtr);
	NormalRTPtr->TargetGamma = 1.0f;
	NormalRTPtr->InitCustomFormat(MASK_RT_SIZE, MASK_RT_SIZE, PF_FloatRGBA, true);
	NormalRTPtr->UpdateResourceImmediate();
	NormalRT = NormalRTPtr;

	USceneCaptureComponent2D* NormalComp = NormalActorPtr->GetCaptureComponent2D();
	NormalComp->TextureTarget                = NormalRTPtr;
	NormalComp->FOVAngle                     = FovDeg;
	NormalComp->CaptureSource                = ESceneCaptureSource::SCS_Normal;
	NormalComp->bCaptureEveryFrame           = false;
	NormalComp->bCaptureOnMovement           = false;
	NormalComp->bAlwaysPersistRenderingState = true;

	FEngineShowFlags& SF = NormalComp->ShowFlags;
	SF.SetAtmosphere(false);
	SF.SetSkyLighting(false);
	SF.SetFog(false);
	SF.SetVolumetricFog(false);
	SF.SetBloom(false);
	SF.SetMotionBlur(false);
	SF.SetAmbientOcclusion(false);
	SF.SetAntiAliasing(false);
	SF.SetPathTracing(false);

	return true;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Render capture setup
// ---------------------------------------------------------------------------

bool FOrbitCaptureState::SetupRenderCapture(UWorld* InWorld)
{
	FCaptureActorSetup Setup = SpawnCaptureActor(InWorld, Resolution, Resolution, FovDeg, bDisableShadows, -1.0f);
	if (!Setup) return false;
	RenderActor = Setup.Actor;
	RenderRT    = Setup.RT;

	if (PreviewScene)
	{
		// In an isolated preview world the only surfaces Lumen sees are the asset itself.
		// It bounces the asset's own color back into shadow areas, tinting renders with
		// the dominant hue. Disable GI and reflections for clean, neutral shading.
		USceneCaptureComponent2D* Comp = RenderActor->GetCaptureComponent2D();
		Comp->PostProcessSettings.bOverride_DynamicGlobalIlluminationMethod = true;
		Comp->PostProcessSettings.DynamicGlobalIlluminationMethod =
			EDynamicGlobalIlluminationMethod::None;
		Comp->PostProcessSettings.bOverride_ReflectionMethod = true;
		Comp->PostProcessSettings.ReflectionMethod = EReflectionMethod::None;


	}

	return true;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Show flag helpers
// ---------------------------------------------------------------------------

void FOrbitCaptureState::ConfigureMaskShowFlags(USceneCaptureComponent2D* Comp)
{
	FEngineShowFlags& SF = Comp->ShowFlags;
	SF.SetAtmosphere(false);
	SF.SetSkyLighting(false);
	SF.SetFog(false);
	SF.SetVolumetricFog(false);
	SF.SetBloom(false);
	SF.SetMotionBlur(false);
	SF.SetAmbientOcclusion(false);
	SF.SetScreenSpaceReflections(false);
	SF.SetAntiAliasing(false);
	SF.SetLighting(false);
	SF.SetDirectLighting(false);
	SF.SetPostProcessing(true);
	SF.SetPostProcessMaterial(true);
	SF.SetPathTracing(false);
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Camera helpers
// ---------------------------------------------------------------------------

FCamSettings FOrbitCaptureState::CalculateCameraTransform(float PitchDeg, float YawDeg) const
{
	return ComputeCameraForBox(PrimBoxes, TargetPos, FovDeg, Padding, PitchDeg, YawDeg);
}

void FOrbitCaptureState::RepositionActor(ASceneCapture2D* Actor, const FCamSettings& Cam)
{
	Actor->SetActorLocation(Cam.CamPos);
	Actor->SetActorRotation(Cam.CamRot);
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — Camera-inside-mesh detection
// ---------------------------------------------------------------------------

bool FOrbitCaptureState::IsCameraInsideMesh(const FVector& CamPos, UWorld* InWorld) const
{
	FCollisionQueryParams QueryParams;
	QueryParams.bTraceComplex = false;
	for (const TWeakObjectPtr<UPrimitiveComponent>& WeakComp : PrimComps)
		if (UPrimitiveComponent* Comp = WeakComp.Get())
			QueryParams.AddIgnoredComponent(Comp);

	if (InWorld->OverlapAnyTestByChannel(CamPos, FQuat::Identity,
		ECC_WorldStatic, FCollisionShape::MakeSphere(1.0f), QueryParams))
	{
		return true;
	}

	FHitResult Hit;
	if (InWorld->LineTraceSingleByChannel(Hit, CamPos, TargetPos, ECC_Visibility, QueryParams))
	{
		const FVector ToTarget = (TargetPos - CamPos).GetSafeNormal();
		if (Hit.bStartPenetrating || FVector::DotProduct(Hit.ImpactNormal, ToTarget) > 0.f)
			return true;
	}

	return false;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — OnScoringBatch (Tick 1)
// ---------------------------------------------------------------------------

FOrbitCaptureState::EPhase FOrbitCaptureState::OnScoringBatch(UWorld* InWorld)
{
	ASceneCapture2D* MA                   = MaskActor.Get();
	USceneCaptureComponent2D* MaskComp    = MA ? MA->GetCaptureComponent2D() : nullptr;
	UTextureRenderTarget2D* MaskRTPtr     = MaskRT.Get();
	FTextureRenderTargetResource* MaskRes =
		MaskRTPtr ? MaskRTPtr->GameThread_GetRenderTargetResource() : nullptr;

	ASceneCapture2D* DA                    = DepthActor.Get();
	USceneCaptureComponent2D* DepthComp    = DA ? DA->GetCaptureComponent2D() : nullptr;
	UTextureRenderTarget2D* DepthRTPtr     = DepthRT.Get();
	FTextureRenderTargetResource* DepthRes =
		DepthRTPtr ? DepthRTPtr->GameThread_GetRenderTargetResource() : nullptr;

	ASceneCapture2D* NA                     = NormalActor.Get();
	USceneCaptureComponent2D* NormalComp    = NA ? NA->GetCaptureComponent2D() : nullptr;
	UTextureRenderTarget2D* NormalRTPtr     = NormalRT.Get();
	FTextureRenderTargetResource* NormalRes =
		NormalRTPtr ? NormalRTPtr->GameThread_GetRenderTargetResource() : nullptr;

	if (!MA || !MaskComp || !MaskRes)
	{
		Fail(TEXT("Mask SceneCapture2D or its render target was unexpectedly destroyed before "
			"the mask pass could run. This usually means a map change or PIE session started. "
			"Call CaptureVisuals() again once the editor is in a stable state."));
		return EPhase::Done;
	}

	TArray<FCaptureVisualsCandidateScore> RawScores;
	TArray<FCamSettings>                  RawCams;
	TArray<int32>                         RawAngles;
	RawScores.Reserve(CandidateAngles.Num());
	RawCams.Reserve(CandidateAngles.Num());
	RawAngles.Reserve(CandidateAngles.Num());

	for (int32 i = 0; i < CandidateAngles.Num(); ++i)
	{
		const FCamSettings Cam = CalculateCameraTransform(CandidateAngles[i].Pitch, CandidateAngles[i].Yaw);

		if (IsCameraInsideMesh(Cam.CamPos, InWorld))
		{
			UE_LOGF(LogSemanticSearchCapture, Verbose,
				"[CaptureVisuals] Angle %d (pitch=%.1f yaw=%.1f) skipped — camera inside mesh.",
				i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw);
			continue;
		}

		RepositionActor(MA, Cam);
		if (DA) RepositionActor(DA, Cam);
		if (NA) RepositionActor(NA, Cam);

		MaskComp->CaptureScene();
		if (DepthComp) DepthComp->CaptureScene();
		if (NormalComp) NormalComp->CaptureScene();
		FlushRenderingCommands();

		TArray<FLinearColor> DepthPixels;
		if (DepthRes)
			DepthRes->ReadLinearColorPixels(DepthPixels);

		TArray<FLinearColor> NormalPixels;
		if (NormalRes)
			NormalRes->ReadLinearColorPixels(NormalPixels);

		TArray<FColor>       Pixels;
		TArray<FLinearColor> FloatMask;

		FCaptureVisualsCandidateScore CandidateScore;
		if (bPerActorStencil)
		{
			if (!MaskRes->ReadLinearColorPixels(FloatMask) || FloatMask.IsEmpty())
			{
				UE_LOGF(LogSemanticSearchCapture, Warning,
					"[CaptureVisuals] Mask ReadLinearColorPixels failed for angle %d — skipping.", i);
				continue;
			}
			CandidateScore = ScoreView(
				FloatMask, MASK_RT_SIZE, MASK_RT_SIZE, PrimComps.Num(),
				DepthPixels, NormalPixels, Cam.CamDist);
		}
		else
		{
			if (!MaskRes->ReadPixels(Pixels) || Pixels.IsEmpty())
			{
				UE_LOGF(LogSemanticSearchCapture, Warning,
					"[CaptureVisuals] Mask ReadPixels failed for angle %d — skipping.", i);
				continue;
			}
			CandidateScore = ScoreView(
				Pixels, MASK_RT_SIZE, MASK_RT_SIZE, PrimComps.Num(),
				DepthPixels, NormalPixels, Cam.CamDist, MASK_THRESHOLD);
		}

		if (!DebugDir.IsEmpty())
		{
			TArray<uint8> PNGBytes;
			if (bPerActorStencil)
			{
				const FString AngleFolder = FString::Printf(TEXT("mask_%02d_p%.1f_y%.1f"),
					i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw);
				const FString AngleDir = FPaths::Combine(DebugDir, TEXT("masks"), AngleFolder);
				IFileManager::Get().MakeDirectory(*AngleDir, true);

				const int32 NumPrims = PrimComps.Num();
				for (int32 PrimIdx = 1; PrimIdx <= NumPrims; ++PrimIdx)
				{
					TArray<FColor> PrimMask;
					PrimMask.SetNum(FloatMask.Num());
					for (int32 d = 0; d < FloatMask.Num(); ++d)
					{
						const int32 ID = FMath::RoundToInt(FloatMask[d].R * 255.0f);
						PrimMask[d] = (ID == PrimIdx) ? FColor::White : FColor(0, 0, 0, 255);
					}
					TArray<uint8> PrimPNG;
					BitmapToPNG(PrimMask, FIntPoint(MASK_RT_SIZE, MASK_RT_SIZE), PrimPNG);
					FFileHelper::SaveArrayToFile(PrimPNG,
						*FPaths::Combine(AngleDir, FString::Printf(TEXT("prim_%02d.png"), PrimIdx)));
				}

				if (!DepthPixels.IsEmpty())
				{
					float MinD = FLT_MAX, MaxD = -FLT_MAX;
					for (int32 k = 0; k < DepthPixels.Num(); ++k)
					{
						const int32 ID = (k < FloatMask.Num())
							? FMath::RoundToInt(FloatMask[k].R * 255.0f) : 0;
						if (ID > 0 && ID <= NumPrims && DepthPixels[k].R > 0.f)
						{
							MinD = FMath::Min(MinD, DepthPixels[k].R);
							MaxD = FMath::Max(MaxD, DepthPixels[k].R);
						}
					}
					if (MinD < FLT_MAX)
					{
						TArray<FColor> DepthVis;
						DepthVis.Reserve(DepthPixels.Num());
						const float Range = FMath::Max(MaxD - MinD, UE_SMALL_NUMBER);
						for (int32 k = 0; k < DepthPixels.Num(); ++k)
						{
							const int32 ID = (k < FloatMask.Num())
								? FMath::RoundToInt(FloatMask[k].R * 255.0f) : 0;
							if (ID > 0 && ID <= NumPrims)
							{
								const float NormD = FMath::Clamp((DepthPixels[k].R - MinD) / Range, 0.f, 1.f);
								const uint8 V = (uint8)(32.f + 223.f * (1.f - NormD));
								DepthVis.Add(FColor(V, V, V, 255));
							}
							else
							{
								DepthVis.Add(FColor(0, 0, 0, 255));
							}
						}
						TArray<uint8> DepthPNGBytes;
						BitmapToPNG(DepthVis, FIntPoint(MASK_RT_SIZE, MASK_RT_SIZE), DepthPNGBytes);
						DebugSaveImage(FPaths::Combine(DebugDir, TEXT("depths")),
							FString::Printf(TEXT("depth_%02d_p%.1f_y%.1f.png"),
								i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw),
							DepthPNGBytes);
					}
				}
				if (!NormalPixels.IsEmpty())
				{
					TArray<FColor> NormalVis;
					NormalVis.Reserve(NormalPixels.Num());
					for (int32 k = 0; k < NormalPixels.Num(); ++k)
					{
						const int32 ID = (k < FloatMask.Num())
							? FMath::RoundToInt(FloatMask[k].R * 255.0f) : 0;
						if (ID > 0 && ID <= NumPrims)
						{
							NormalVis.Add(FColor(
								(uint8)(FMath::Clamp((NormalPixels[k].R + 1.f) * 0.5f, 0.f, 1.f) * 255.f),
								(uint8)(FMath::Clamp((NormalPixels[k].G + 1.f) * 0.5f, 0.f, 1.f) * 255.f),
								(uint8)(FMath::Clamp((NormalPixels[k].B + 1.f) * 0.5f, 0.f, 1.f) * 255.f), 255));
						}
						else
						{
							NormalVis.Add(FColor(0, 0, 0, 255));
						}
					}
					TArray<uint8> NormalPNGBytes;
					BitmapToPNG(NormalVis, FIntPoint(MASK_RT_SIZE, MASK_RT_SIZE), NormalPNGBytes);
					DebugSaveImage(FPaths::Combine(DebugDir, TEXT("normals")),
						FString::Printf(TEXT("normal_%02d_p%.1f_y%.1f.png"),
							i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw),
						NormalPNGBytes);
				}
			}
			else
			{
				for (FColor& C : Pixels) C.A = 255;
				BitmapToPNG(Pixels, FIntPoint(MASK_RT_SIZE, MASK_RT_SIZE), PNGBytes);
				DebugSaveImage(FPaths::Combine(DebugDir, TEXT("masks")),
					FString::Printf(TEXT("mask_%02d_p%.1f_y%.1f.png"),
						i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw),
					PNGBytes);

				if (!DepthPixels.IsEmpty())
				{
					float MinD = FLT_MAX, MaxD = -FLT_MAX;
					for (int32 k = 0; k < DepthPixels.Num(); ++k)
						if (k < Pixels.Num() && Pixels[k].R >= MASK_THRESHOLD && DepthPixels[k].R > 0.f)
						{
							MinD = FMath::Min(MinD, DepthPixels[k].R);
							MaxD = FMath::Max(MaxD, DepthPixels[k].R);
						}
					if (MinD < FLT_MAX)
					{
						TArray<FColor> DepthVis;
						DepthVis.Reserve(DepthPixels.Num());
						const float Range = FMath::Max(MaxD - MinD, UE_SMALL_NUMBER);
						for (int32 k = 0; k < DepthPixels.Num(); ++k)
						{
							if (k < Pixels.Num() && Pixels[k].R >= MASK_THRESHOLD)
							{
								const float NormD = FMath::Clamp((DepthPixels[k].R - MinD) / Range, 0.f, 1.f);
								const uint8 V = (uint8)(32.f + 223.f * (1.f - NormD));
								DepthVis.Add(FColor(V, V, V, 255));
							}
							else
							{
								DepthVis.Add(FColor::Black);
							}
						}
						TArray<uint8> DepthPNGBytes;
						BitmapToPNG(DepthVis, FIntPoint(MASK_RT_SIZE, MASK_RT_SIZE), DepthPNGBytes);
						DebugSaveImage(FPaths::Combine(DebugDir, TEXT("depths")),
							FString::Printf(TEXT("depth_%02d_p%.1f_y%.1f.png"),
								i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw),
							DepthPNGBytes);
					}
				}
				if (!NormalPixels.IsEmpty())
				{
					TArray<FColor> NormalVis;
					NormalVis.Reserve(NormalPixels.Num());
					for (int32 k = 0; k < NormalPixels.Num(); ++k)
					{
						if (k < Pixels.Num() && Pixels[k].R >= MASK_THRESHOLD)
						{
							NormalVis.Add(FColor(
								(uint8)(FMath::Clamp((NormalPixels[k].R + 1.f) * 0.5f, 0.f, 1.f) * 255.f),
								(uint8)(FMath::Clamp((NormalPixels[k].G + 1.f) * 0.5f, 0.f, 1.f) * 255.f),
								(uint8)(FMath::Clamp((NormalPixels[k].B + 1.f) * 0.5f, 0.f, 1.f) * 255.f), 255));
						}
						else
						{
							NormalVis.Add(FColor::Black);
						}
					}
					TArray<uint8> NormalPNGBytes;
					BitmapToPNG(NormalVis, FIntPoint(MASK_RT_SIZE, MASK_RT_SIZE), NormalPNGBytes);
					DebugSaveImage(FPaths::Combine(DebugDir, TEXT("normals")),
						FString::Printf(TEXT("normal_%02d_p%.1f_y%.1f.png"),
							i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw),
						NormalPNGBytes);
				}
			}
		}

		if (CandidateScore.bAllBlack)
		{
			UE_LOGF(LogSemanticSearchCapture, Verbose,
				"[CaptureVisuals] Angle %d (pitch=%.1f yaw=%.1f) all-black mask — skipping.",
				i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw);
			continue;
		}

		if (CandidateScore.WhiteRatio > WHITE_RATIO_MAX)
		{
			UE_LOGF(LogSemanticSearchCapture, Verbose,
				"[CaptureVisuals] Angle %d (pitch=%.1f yaw=%.1f) over-saturated (%.1f%%) — skipping.",
				i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw, CandidateScore.WhiteRatio * 100.f);
			continue;
		}

		RawScores.Add(CandidateScore);
		RawCams.Add(Cam);
		RawAngles.Add(i);
	}

	NormalizeAndScore(RawScores);

	for (int32 k = 0; k < RawScores.Num(); ++k)
		Coverages.Add({ RawScores[k].Score, RawCams[k] });

	MA->Destroy(); MaskActor = nullptr;
	if (DA) { DA->Destroy(); DepthActor = nullptr; }
	if (NA) { NA->Destroy(); NormalActor = nullptr; }

	Coverages.Sort([](const FCoverageEntry& A, const FCoverageEntry& B) { return A.Score > B.Score; });
	ValidCoverages = Coverages.FilterByPredicate(
		[](const FCoverageEntry& E) { return E.Score > COVERAGE_THRESHOLD; });
	if (DebugDir.IsEmpty() && NumShots > 0 && ValidCoverages.Num() > NumShots)
	{
		ValidCoverages.SetNum(NumShots);
	}

	if (ValidCoverages.IsEmpty())
	{
		UE_LOGF(LogSemanticSearchCapture, Warning,
			"[CaptureVisuals] All masks blank — falling back to first %d unscored candidate(s) to test render path.",
			NumShots);
		// Mirror the main scoring loop's IsCameraInsideMesh filter — otherwise
		// candidates rejected as "inside mesh" during scoring could be selected
		// here and produce renders from inside the geometry.
		for (int32 i = 0; i < CandidateAngles.Num() && ValidCoverages.Num() < NumShots; ++i)
		{
			const FCamSettings Cam = CalculateCameraTransform(
				CandidateAngles[i].Pitch, CandidateAngles[i].Yaw);
			if (IsCameraInsideMesh(Cam.CamPos, InWorld))
			{
				UE_LOGF(LogSemanticSearchCapture, Verbose,
					"[CaptureVisuals] Fallback skipping angle %d (pitch=%.1f yaw=%.1f) — camera inside mesh.",
					i, CandidateAngles[i].Pitch, CandidateAngles[i].Yaw);
				continue;
			}
			FCoverageEntry E;
			E.Cam   = Cam;
			E.Score = 0.f;
			ValidCoverages.Add(E);
		}
		// If every candidate was inside the mesh, leave ValidCoverages empty —
		// rendering from inside the geometry is worse than producing no render.
		if (ValidCoverages.IsEmpty())
		{
			UE_LOGF(LogSemanticSearchCapture, Warning,
				"[CaptureVisuals] Fallback found no outside-mesh angles — skipping render for this asset.");
		}
	}

	if (!SetupRenderCapture(InWorld))
	{
		Fail(TEXT("Failed to spawn render SceneCapture2D."));
		return EPhase::Done;
	}

	return EPhase::RenderBatch;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — OnRenderBatch (Tick 2)
// ---------------------------------------------------------------------------

FOrbitCaptureState::EPhase FOrbitCaptureState::OnRenderBatch()
{
	ASceneCapture2D* RA                    = RenderActor.Get();
	USceneCaptureComponent2D* RenderComp   = RA ? RA->GetCaptureComponent2D() : nullptr;
	UTextureRenderTarget2D* RenderRTPtr    = RenderRT.Get();
	FTextureRenderTargetResource* Resource =
		RenderRTPtr ? RenderRTPtr->GameThread_GetRenderTargetResource() : nullptr;

	if (!RA || !RenderComp || !Resource)
	{
		Fail(TEXT("Render SC or RT not ready."));
		return EPhase::Done;
	}

	int32 ShotsAdded = 0;

	for (int32 i = 0; i < ValidCoverages.Num(); ++i)
	{
		const FCamSettings& Cam = ValidCoverages[i].Cam;

		if (PreviewScene)
			PreviewScene->UpdateForCamera(Cam.CamRot);

		RepositionActor(RA, Cam);
		RenderComp->CaptureScene();
		FlushRenderingCommands();

		TArray<FColor> Pixels;
		if (!Resource->ReadPixels(Pixels) || Pixels.IsEmpty())
		{
			UE_LOGF(LogSemanticSearchCapture, Warning,
				"[CaptureVisuals] Render ReadPixels failed for capture %d — skipping.", i);
			continue;
		}

		for (FColor& C : Pixels) { C.A = 255; }

		TArray<uint8> PNGBytes;
		if (BitmapToPNG(Pixels, FIntPoint(Resolution, Resolution), PNGBytes))
		{
			if (ShotsAdded < NumShots)
			{
				FCaptureResult R;
				R.Media.Data      = MoveTemp(PNGBytes);
				R.Media.MimeType  = TEXT("image/png");
				R.CameraPosition  = Cam.CamPos;
				R.CameraRotation  = Cam.CamRot;
				R.FOVDegrees      = FovDeg;
				ResultImages.Add(MoveTemp(R));
				++ShotsAdded;
			}

			if (!DebugDir.IsEmpty())
			{
				// PNGBytes was moved into the result; re-encode for debug output.
				TArray<uint8> DebugPNGBytes;
				BitmapToPNG(Pixels, FIntPoint(Resolution, Resolution), DebugPNGBytes);
				DebugSaveImage(FPaths::Combine(DebugDir, TEXT("renders")),
					FString::Printf(TEXT("render_%02d_p%.0f_y%.0f.png"), i, Cam.CamRot.Pitch, Cam.CamRot.Yaw),
					DebugPNGBytes);
			}
		}
		else
		{
			UE_LOGF(LogSemanticSearchCapture, Warning,
				"[CaptureVisuals] Failed to encode image for capture %d — skipping.", i);
		}
	}

	return EPhase::Done;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — DoWarmupProbe
// ---------------------------------------------------------------------------

bool FOrbitCaptureState::DoWarmupProbe()
{
	ASceneCapture2D* MA = MaskActor.Get();
	USceneCaptureComponent2D* MaskComp = MA ? MA->GetCaptureComponent2D() : nullptr;
	UTextureRenderTarget2D* MaskRTPtr  = MaskRT.Get();
	FTextureRenderTargetResource* MaskRes =
		MaskRTPtr ? MaskRTPtr->GameThread_GetRenderTargetResource() : nullptr;

	if (!MA || !MaskComp || !MaskRes)
		return true;

	if (WarmupAttempts == 0 && !CandidateAngles.IsEmpty())
	{
		const FCamSettings WarmupCam = CalculateCameraTransform(
			CandidateAngles[0].Pitch, CandidateAngles[0].Yaw);
		MA->SetActorTransform(FTransform(WarmupCam.CamRot, WarmupCam.CamPos));
	}

	if (UWorld* W = World.Get())
	{
		W->Tick(LEVELTICK_All, 1.f / 30.f);
		W->SendAllEndOfFrameUpdates();
	}

	MaskComp->CaptureScene();
	FlushRenderingCommands();

	bool bNonBlack = false;
	if (bPerActorStencil)
	{
		TArray<FLinearColor> Pixels;
		if (!MaskRes->ReadLinearColorPixels(Pixels) || Pixels.IsEmpty())
		{
			++WarmupAttempts;
			return WarmupAttempts >= MAX_WARMUP_ATTEMPTS;
		}
		// Use the same decode as ScoreView: R encodes stencil_id/255. A valid pixel
		// must round to an ID in [1, NumPrims]. Noise from the RTPSO fallback period
		// (tiny non-zero values that decode to ID=0) must not satisfy this check.
		const int32 NumPrims = PrimComps.Num();
		for (const FLinearColor& P : Pixels)
		{
			const int32 ID = FMath::RoundToInt(P.R * 255.0f);
			if (ID >= 1 && ID <= NumPrims) { bNonBlack = true; break; }
		}
	}
	else
	{
		TArray<FColor> Pixels;
		MaskRes->ReadPixels(Pixels);
		for (const FColor& P : Pixels)
			if (P.R >= MASK_THRESHOLD) { bNonBlack = true; break; }
	}

	if (bNonBlack)
	{
		if (++NonBlackStreak >= MIN_WARMUP_PROBES)
			return true;
	}
	else
	{
		NonBlackStreak = 0;
	}

	++WarmupAttempts;
	if (WarmupAttempts >= MAX_WARMUP_ATTEMPTS)
	{
		UE_LOGF(LogSemanticSearchCapture, Warning,
			"[CaptureVisuals] Warmup probe timed out after %d attempts — proceeding anyway.",
			WarmupAttempts);
		return true;
	}

	return false;
}

// ---------------------------------------------------------------------------
// FOrbitCaptureState — DoScoringBatch / DoRenderBatch
// ---------------------------------------------------------------------------

bool FOrbitCaptureState::DoScoringBatch()
{
	UWorld* W = World.Get();
	if (!W) { Fail(TEXT("World no longer available.")); return false; }
	Phase = OnScoringBatch(W);
	return !bFailed;
}

bool FOrbitCaptureState::DoRenderBatch()
{
	if (!World.IsValid()) { Fail(TEXT("World no longer available.")); return false; }
	Phase = OnRenderBatch();
	return !bFailed;
}

// ---------------------------------------------------------------------------
// FCaptureVisuals::Orbit — actors or single mesh asset
// ---------------------------------------------------------------------------

void FCaptureVisuals::Orbit(
	const TArray<UObject*>& Objects,
	const FOrbitSettings&   OrbitSettings,
	bool                    bDisableShadows,
	FCaptureVisualsCallback OnComplete,
	FString                 DebugRootOverride)
{
	if (Objects.IsEmpty())
	{
		OnComplete({}, TEXT("No objects provided."));
		return;
	}

	const FString DebugSub = MakeDebugDir(DebugRootOverride);

	// Dispatch on the type of the first non-null object.
	// Mesh assets (SM/SKM) use an isolated preview scene; actors use the editor world.
	UObject* First = nullptr;
	for (UObject* Obj : Objects) { if (Obj) { First = Obj; break; } }
	if (!First)
	{
		OnComplete({}, TEXT("All objects are null."));
		return;
	}

	TUniquePtr<FAssetPreviewScene> PreviewScene;
	if (UStaticMesh* SM = Cast<UStaticMesh>(First))
	{
		FinishAssetReadyForPreview(SM);
		PreviewScene = MakeUnique<FAssetPreviewScene>(SM);
	}
	else if (USkeletalMesh* SKM = Cast<USkeletalMesh>(First))
	{
		FinishAssetReadyForPreview(SKM);
		PreviewScene = MakeUnique<FAssetPreviewScene>(SKM);
	}

	if (PreviewScene)
	{
		TSharedRef<FOrbitCaptureState> State = FOrbitCaptureState::CreateForAsset(
			MoveTemp(PreviewScene), OrbitSettings, bDisableShadows,
			DebugSub, MoveTemp(OnComplete));
		SettlePreviewSceneForCapture(*State);
		if (!State->Validate())
			return;
		RegisterOrbitTicker(State);
		return;
	}

	// Actor path — cast to AActor*; nulls and non-actors are filtered inside CreateForActors.
	TArray<AActor*> Actors;
	Actors.Reserve(Objects.Num());
	for (UObject* Obj : Objects)
		Actors.Add(Cast<AActor>(Obj));

	TSharedRef<FOrbitCaptureState> State = FOrbitCaptureState::CreateForActors(
		Actors, OrbitSettings, bDisableShadows,
		DebugSub, MoveTemp(OnComplete));
	if (!State->Validate())
		return;
	RegisterOrbitTicker(State);
}
