// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLDeformerScriptingSubsystem.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "BoneContainer.h"
#include "Animation/MeshDeformer.h"
#include "Animation/SkeletalMeshActor.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/ActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/StringView.h"
#include "Dom/JsonObject.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "MLDeformerAsset.h"
#include "MLDeformerComponent.h"
#include "MLDeformerModel.h"
#include "MLDeformerVizSettings.h"
#include "PreviewScene.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "RenderingThread.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::MLDeformer
{
	struct FMLDeformerEvaluation
	{
		TUniquePtr<FPreviewScene> Scene;
		TStrongObjectPtr<UMLDeformerAsset> Asset;
		TStrongObjectPtr<UAnimSequence> Animation;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		TWeakObjectPtr<USkeletalMeshComponent> Mesh;
		TWeakObjectPtr<UMLDeformerComponent> Deformer;
		TWeakObjectPtr<USceneCaptureComponent2D> Capture;
		FString OutputPath;
		int32 Frame = 0;
		int32 LOD = 0;
		float Weight = 1.0f;
		bool bUseRawAnimationData = false;
		float BaselineRenderTime = -1.0f;
	};

	static FString EncodeEvaluation(const TSharedRef<FJsonObject>& Value)
	{
		FString Json;
		FJsonSerializer::Serialize(Value, TJsonWriterFactory<>::Create(&Json));
		return Json;
	}

	static FString RejectEvaluation(const FString& Code, const FString& Message)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetStringField(TEXT("status"), TEXT("Rejected"));
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("code"), Code);
		Result->SetStringField(TEXT("message"), Message);
		return EncodeEvaluation(Result);
	}
}

FString UMLDeformerScriptingSubsystem::StartEvaluation(UMLDeformerAsset* Asset, const FString& JsonOptions)
{
	using namespace UE::MLDeformer;
	UMLDeformerModel* Model = Asset ? Asset->GetModel() : nullptr;
	USkeletalMesh* SkeletalMesh = Model ? Model->GetSkeletalMesh() : nullptr;
	if (!Asset || !Model || !SkeletalMesh || !Model->IsTrained())
	{
		return RejectEvaluation(TEXT("ModelNotReady"), TEXT("A trained model and skeletal mesh are required."));
	}
	TSharedPtr<FJsonObject> Options;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonOptions), Options) || !Options)
	{
		return RejectEvaluation(TEXT("InvalidOptions"), TEXT("Expected a JSON object."));
	}
	for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Options->Values)
	{
		const bool bString = MakeStringView(Pair.Key) == TEXT("animation") || MakeStringView(Pair.Key) == TEXT("output_file") || MakeStringView(Pair.Key) == TEXT("deformer_graph") ||
			MakeStringView(Pair.Key) == TEXT("animation_data");
		const bool bNumber = MakeStringView(Pair.Key) == TEXT("frame") || MakeStringView(Pair.Key) == TEXT("lod") || MakeStringView(Pair.Key) == TEXT("weight");
		if (!Pair.Value || (!bString && !bNumber) ||
			(bString && Pair.Value->Type != EJson::String) || (bNumber && Pair.Value->Type != EJson::Number))
		{
			return RejectEvaluation(TEXT("InvalidOption"), FString::Printf(TEXT("Unknown option or incorrect type: %s"), *Pair.Key));
		}
	}
	FString AnimationPath;
	FString OutputPath;
	if (!Options->TryGetStringField(TEXT("animation"), AnimationPath) ||
		!Options->TryGetStringField(TEXT("output_file"), OutputPath) || OutputPath.IsEmpty())
	{
		return RejectEvaluation(TEXT("InputsMissing"), TEXT("animation and output_file are required."));
	}
	UAnimSequence* Animation = LoadObject<UAnimSequence>(nullptr, *AnimationPath);
	if (!Animation || Animation->GetSkeleton() != SkeletalMesh->GetSkeleton())
	{
		return RejectEvaluation(TEXT("IncompatibleAnimation"), TEXT("The animation must use the model skeleton."));
	}
	double Frame = 0.0;
	double LOD = 0.0;
	double Weight = 1.0;
	Options->TryGetNumberField(TEXT("frame"), Frame);
	Options->TryGetNumberField(TEXT("lod"), LOD);
	Options->TryGetNumberField(TEXT("weight"), Weight);
	const FSkeletalMeshRenderData* RenderData = SkeletalMesh->GetResourceForRendering();
	if (!RenderData || !FMath::IsFinite(Frame) || !FMath::IsFinite(LOD) || LOD < 0 || LOD != FMath::FloorToDouble(LOD) ||
		LOD >= RenderData->LODRenderData.Num() || Frame < 0 ||
		Frame >= Animation->GetNumberOfSampledKeys() || Frame != FMath::FloorToDouble(Frame) ||
		!FMath::IsFinite(Weight) || Weight < 0.0 || Weight > 1.0)
	{
		return RejectEvaluation(TEXT("InvalidRange"), TEXT("Use a sampled animation frame, existing skeletal LOD and weight in [0, 1]."));
	}
	if (Weight > 0.0001 && LOD >= Model->GetMaxNumLODs())
	{
		return RejectEvaluation(TEXT("UnsupportedModelLOD"), TEXT("The requested LOD is outside the model's supported deformation range."));
	}
	FString AnimationData = TEXT("compressed");
	Options->TryGetStringField(TEXT("animation_data"), AnimationData);
	if (AnimationData != TEXT("raw") && AnimationData != TEXT("compressed"))
	{
		return RejectEvaluation(TEXT("InvalidAnimationData"), TEXT("animation_data must be raw or compressed."));
	}
	FString GraphPath;
	Options->TryGetStringField(TEXT("deformer_graph"), GraphPath);
	if (GraphPath.IsEmpty())
	{
		const UMLDeformerVizSettings* Viz = Model->GetVizSettings();
		GraphPath = Viz && Viz->GetDeformerGraph() ? Viz->GetDeformerGraph()->GetPathName() : Model->GetDefaultDeformerGraphAssetPath();
	}
	UMeshDeformer* Graph = LoadObject<UMeshDeformer>(nullptr, *GraphPath);
	if (!Graph)
	{
		return RejectEvaluation(TEXT("GraphMissing"), TEXT("A compatible deformer graph is required."));
	}
	TSharedPtr<FMLDeformerEvaluation> Evaluation = MakeShared<FMLDeformerEvaluation>();
	Evaluation->Asset.Reset(Asset);
	Evaluation->Animation.Reset(Animation);
	Evaluation->Frame = static_cast<int32>(Frame);
	Evaluation->LOD = static_cast<int32>(LOD);
	Evaluation->Weight = static_cast<float>(Weight);
	Evaluation->bUseRawAnimationData = AnimationData == TEXT("raw");
	Evaluation->OutputPath = OutputPath;
	Evaluation->Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false).SetTransactional(false));
	UWorld* World = Evaluation->Scene->GetWorld();
	if (!World)
	{
		return RejectEvaluation(TEXT("SceneUnavailable"), TEXT("Could not create an offscreen preview world."));
	}
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags = RF_Transient;
	ASkeletalMeshActor* Actor = World->SpawnActor<ASkeletalMeshActor>(SpawnParameters);
	ASceneCapture2D* CaptureActor = World->SpawnActor<ASceneCapture2D>(SpawnParameters);
	USkeletalMeshComponent* Mesh = Actor ? Actor->GetSkeletalMeshComponent() : nullptr;
	USceneCaptureComponent2D* Capture = CaptureActor ? CaptureActor->GetCaptureComponent2D() : nullptr;
	if (!Actor || !Mesh || !CaptureActor || !Capture)
	{
		return RejectEvaluation(TEXT("SceneUnavailable"), TEXT("Could not create offscreen components."));
	}
	Mesh->SetSkeletalMesh(SkeletalMesh);
	Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Mesh->SetAnimation(Animation);
	Mesh->SetPosition(static_cast<float>(Animation->GetTimeAtFrame(Evaluation->Frame)), false);
	Mesh->SetForcedLOD(Evaluation->LOD + 1);
	Mesh->SetUpdateAnimationInEditor(true);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Mesh->SetMeshDeformer(Graph);
	UMLDeformerComponent* Deformer = NewObject<UMLDeformerComponent>(Actor);
	Actor->AddInstanceComponent(Deformer);
	Deformer->RegisterComponent();
	Deformer->SetDeformerAsset(Asset);
	if (Deformer->GetSkeletalMeshComponent() != Mesh)
	{
		return RejectEvaluation(TEXT("IncompatibleMesh"), TEXT("The configured skeletal mesh does not match the stored training input mesh."));
	}
	Deformer->SetWeight(Evaluation->Weight);
	Mesh->TickAnimation(0.0f, false);
	Mesh->RefreshBoneTransforms();
	Mesh->UpdateBounds();
	const FBoxSphereBounds Bounds = Mesh->Bounds;
	const FVector CameraLocation = Bounds.Origin + FVector(FMath::Max(100.0, Bounds.SphereRadius * 3.0), 0.0, 0.0);
	CaptureActor->SetActorLocation(CameraLocation);
	CaptureActor->SetActorRotation((Bounds.Origin - CameraLocation).Rotation());
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>();
	Target->RenderTargetFormat = RTF_RGBA16f;
	Target->InitAutoFormat(256, 256);
	Evaluation->Target.Reset(Target);
	Capture->TextureTarget = Target;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Capture->ShowOnlyComponent(Mesh);
	Evaluation->Mesh = Mesh;
	Evaluation->Capture = Capture;
	Evaluation->Deformer = Deformer;
	const FString JobId = NewJobId();
	FJob& Job = Jobs.Add(JobId);
	Job.Type = TEXT("headless_evaluation");
	Job.Status = TEXT("Running");
	Job.StartTime = FPlatformTime::Seconds();
	Job.Evaluation = Evaluation;
	Job.TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,
		[this, JobId](float DeltaTime)
	{
		return TickEvaluation(DeltaTime, JobId);
	}));
	PushUnthrottledEditor();
	return GetJobStatus(JobId);
}

bool UMLDeformerScriptingSubsystem::TickEvaluation(float DeltaTime, FString JobId)
{
	using namespace UE::MLDeformer;
	FJob* Job = Jobs.Find(JobId);
	if (!Job || !Job->Evaluation)
	{
		return false;
	}
	const TSharedPtr<FMLDeformerEvaluation> Evaluation = Job->Evaluation;
	USkeletalMeshComponent* Mesh = Evaluation->Mesh.Get();
	UMLDeformerComponent* Deformer = Evaluation->Deformer.Get();
	USceneCaptureComponent2D* Capture = Evaluation->Capture.Get();
	UWorld* World = Evaluation->Scene ? Evaluation->Scene->GetWorld() : nullptr;
	UAnimSequence* Animation = Evaluation->Animation.Get();
	if (!Mesh || !Deformer || !Capture || !World || !Animation)
	{
		Job->Status = TEXT("Failed");
		Job->ResultJson = RejectEvaluation(TEXT("SceneUnavailable"), TEXT("Offscreen scene resources were lost."));
	}
	else
	{
		World->Tick(LEVELTICK_All, FMath::Max(DeltaTime, 1.0f / 60.0f));
		Mesh->SetPosition(static_cast<float>(Animation->GetTimeAtFrame(Evaluation->Frame)), false);
		UAnimInstance* AnimationInstance = Mesh->GetAnimInstance();
		if (AnimationInstance)
		{
			AnimationInstance->GetRequiredBones().SetUseRAWData(Evaluation->bUseRawAnimationData);
		}
		Mesh->TickAnimation(0.0f, false);
		Mesh->RefreshBoneTransforms();
		UActorComponent* TickTarget = Deformer;
		TickTarget->TickComponent(0.0f, LEVELTICK_All, nullptr);
		Mesh->MarkRenderDynamicDataDirty();
		Capture->CaptureScene();
		FlushRenderingCommands();
		++Job->FramesSeen;
		if (Job->FramesSeen < 4)
		{
			Evaluation->BaselineRenderTime = Mesh->GetLastRenderTime();
			return true;
		}
		if (Mesh->GetLastRenderTime() <= Evaluation->BaselineRenderTime)
		{
			if (Job->FramesSeen < 32)
			{
				return true;
			}
			Job->Status = TEXT("Failed");
			Job->ResultJson = RejectEvaluation(TEXT("NoFreshRender"), TEXT("Offscreen captures did not advance the component render stamp. Check rendering and shader availability."));
			Job->EndTime = FPlatformTime::Seconds();
			Job->TickerHandle.Reset();
			Job->Evaluation.Reset();
			PopUnthrottledEditor();
			return false;
		}
		TSharedPtr<FJsonObject> Data;
		const FString Readback = ReadDeformedMesh(Mesh, Evaluation->OutputPath);
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Readback), Data) || !Data)
		{
			Data = MakeShared<FJsonObject>();
			Data->SetBoolField(TEXT("success"), false);
			Data->SetStringField(TEXT("code"), TEXT("InvalidReadback"));
		}
		const double ExpectedTime = Animation->GetTimeAtFrame(Evaluation->Frame);
		const bool bPoseMatches = FMath::IsNearlyEqual(static_cast<double>(Mesh->GetPosition()), ExpectedTime, 0.0001);
		const bool bLODMatches = Mesh->GetPredictedLODLevel() == Evaluation->LOD;
		const float EffectiveWeight = Deformer->GetFinalMLDeformerWeight();
		const bool bWeightMatches = FMath::IsFinite(EffectiveWeight) &&
			FMath::IsNearlyEqual(EffectiveWeight, Evaluation->Weight);
		const bool bSuccess = Data->GetBoolField(TEXT("success")) &&
			Data->GetBoolField(TEXT("file_written")) && bPoseMatches && bLODMatches && bWeightMatches;
		Data->SetBoolField(TEXT("success"), bSuccess);
		Data->SetStringField(TEXT("animation"), Animation->GetPathName());
		Data->SetStringField(TEXT("animation_data"), Evaluation->bUseRawAnimationData ? TEXT("raw") : TEXT("compressed"));
		Data->SetNumberField(TEXT("requested_frame"), Evaluation->Frame);
		Data->SetNumberField(TEXT("effective_frame"), Animation->GetFrameAtTime(Mesh->GetPosition()));
		Data->SetNumberField(TEXT("requested_lod"), Evaluation->LOD);
		Data->SetNumberField(TEXT("effective_lod"), Mesh->GetPredictedLODLevel());
		Data->SetNumberField(TEXT("requested_weight"), Evaluation->Weight);
		if (FMath::IsFinite(EffectiveWeight))
		{
			Data->SetNumberField(TEXT("weight"), EffectiveWeight);
		}
		Data->SetStringField(TEXT("vertex_domain"), TEXT("skeletal_render_lod"));
		Data->SetStringField(TEXT("output_stage"), TEXT("final_gpu_deformer"));
		Data->SetStringField(TEXT("position_units"), TEXT("centimeters"));
		Data->SetBoolField(TEXT("rendered_after_pose"), true);
		Data->SetBoolField(TEXT("headless_scene"), true);
		Data->SetNumberField(TEXT("rendered_frames"), Job->FramesSeen);
		Job->ResultJson = EncodeEvaluation(Data.ToSharedRef());
		Job->Status = bSuccess ? TEXT("Succeeded") : TEXT("Failed");
	}
	Job->EndTime = FPlatformTime::Seconds();
	Job->TickerHandle.Reset();
	Job->Evaluation.Reset();
	PopUnthrottledEditor();
	return false;
}

FString UMLDeformerScriptingSubsystem::CancelEvaluation(const FString& JobId)
{
	FJob* Job = Jobs.Find(JobId);
	if (!Job || Job->Type != TEXT("headless_evaluation"))
	{
		return UE::MLDeformer::RejectEvaluation(TEXT("UnknownJob"), TEXT("An evaluation job is required."));
	}
	if (Job->EndTime == 0.0)
	{
		FTSTicker::RemoveTicker(Job->TickerHandle);
		Job->TickerHandle.Reset();
		Job->Evaluation.Reset();
		Job->Status = TEXT("Cancelled");
		Job->EndTime = FPlatformTime::Seconds();
		PopUnthrottledEditor();
	}
	return GetJobStatus(JobId);
}
