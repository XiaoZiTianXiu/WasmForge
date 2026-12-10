// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NearestNeighborScriptingSubsystem.h"

#include "Animation/AnimSequence.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "GeometryCache.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/SecureHash.h"
#include "HAL/PlatformTime.h"
#include "MLDeformerAsset.h"
#include "MLDeformerEditorModel.h"
#include "MLDeformerEditorToolkit.h"
#include "MLDeformerTestHelpers.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "NearestNeighborEditorModel.h"
#include "NearestNeighborModel.h"
#include "NearestNeighborModelHelpers.h"
#include "NearestNeighborTrainingModel.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Tools/NearestNeighborKMeansTool.h"
#include "Tools/NearestNeighborStatsTool.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NearestNeighborScriptingSubsystem)

namespace UE::NearestNeighborModel::Scripting
{
	static FString Encode(const TSharedRef<FJsonObject>& Value)
	{
		FString Text;
		FJsonSerializer::Serialize(Value, TJsonWriterFactory<>::Create(&Text));
		return Text;
	}

	static TArray<TSharedPtr<FJsonValue>> DescribeSections(const UNearestNeighborModel& Model)
	{
		TArray<TSharedPtr<FJsonValue>> Sections;
		Sections.Reserve(Model.GetNumSections());
		for (int32 SectionIndex = 0; SectionIndex < Model.GetNumSections(); ++SectionIndex)
		{
			const UNearestNeighborModelSection& Section = Model.GetSection(SectionIndex);
			const TArray<float>& Basis = Section.GetBasis();
			FMD5 Hasher;
			Hasher.Update(reinterpret_cast<const uint8*>(Basis.GetData()), Basis.Num() * sizeof(float));
			uint8 Digest[16];
			Hasher.Final(Digest);
			TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetNumberField(TEXT("section_index"), SectionIndex);
			Item->SetStringField(TEXT("basis_md5"), BytesToHex(Digest, UE_ARRAY_COUNT(Digest)));
			Item->SetStringField(TEXT("neighbor_animation"), GetPathNameSafe(Section.GetNeighborPoses()));
			Item->SetStringField(TEXT("neighbor_cache"), GetPathNameSafe(Section.GetNeighborMeshes()));
			Item->SetNumberField(TEXT("num_basis"), Section.GetNumBasis());
			Item->SetNumberField(TEXT("num_neighbors"), Section.GetAssetNumNeighbors());
			TArray<TSharedPtr<FJsonValue>> Frames;
			Frames.Reserve(Section.GetAssetNeighborIndexMap().Num());
			for (int32 Frame : Section.GetAssetNeighborIndexMap())
			{
				Frames.Add(MakeShared<FJsonValueNumber>(Frame));
			}
			Item->SetArrayField(TEXT("neighbor_source_frames"), Frames);
			Sections.Add(MakeShared<FJsonValueObject>(Item));
		}
		return Sections;
	}

	static FString Reject(const FString& Code, const FString& Message)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetStringField(TEXT("status"), TEXT("Rejected"));
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("code"), Code);
		Result->SetStringField(TEXT("message"), Message);
		return Encode(Result);
	}
}

FString UNearestNeighborScriptingSubsystem::StartProcessing(
	UMLDeformerAsset* Asset,
	FName Operation,
	UObject* Settings,
	bool bSaveOutput)
{
	using namespace UE::NearestNeighborModel::Scripting;
	if (!ActiveJob.IsEmpty())
	{
		return Reject(TEXT("Busy"), TEXT("A legacy processing job is already queued or running."));
	}
	UNearestNeighborModel* Model = Asset ? Cast<UNearestNeighborModel>(Asset->GetModel()) : nullptr;
	if (!Asset || !Model || !GEditor)
	{
		return Reject(TEXT("InvalidAsset"), TEXT("An editor and a Nearest Neighbor asset are required."));
	}
	const bool bUpdate = Operation == FName("update_neighbors");
	const bool bExtract = Operation == FName("extract_poses");
	const bool bUsage = Operation == FName("neighbor_usage");
	if (!bUpdate && !bExtract && !bUsage)
	{
		return Reject(TEXT("UnknownOperation"), TEXT("Use update_neighbors, extract_poses or neighbor_usage."));
	}
	if ((bExtract && !Cast<UNearestNeighborKMeansData>(Settings)) ||
		(bUsage && !Cast<UNearestNeighborStatsData>(Settings)))
	{
		return Reject(TEXT("InvalidSettings"), TEXT("Use NearestNeighborKMeansData or NearestNeighborStatsData for the requested operation."));
	}
	USkeletalMesh* Mesh = Model->GetSkeletalMesh();
	if (!Mesh || Model->GetNumSections() == 0)
	{
		return Reject(TEXT("ModelInputsMissing"), TEXT("A skeletal mesh and at least one section are required."));
	}
	if (bExtract)
	{
		const UNearestNeighborKMeansData* Data = Cast<UNearestNeighborKMeansData>(Settings);
		if (!Data)
		{
			return Reject(TEXT("InvalidSettings"), TEXT("Extraction settings are required."));
		}
		if (Data->SectionIndex < 0 || Data->SectionIndex >= Model->GetNumSections())
		{
			return Reject(TEXT("InvalidSection"), TEXT("section_index must identify an existing section."));
		}
		if (Data->NumClusters < 1 || Data->Inputs.IsEmpty())
		{
			return Reject(TEXT("InvalidClusterInputs"), TEXT("A positive cluster count and nonempty inputs are required."));
		}
		if (!Data->ExtractedPoses || (Data->bExtractGeometryCache && !Data->ExtractedCache))
		{
			return Reject(TEXT("OutputMissing"), TEXT("Provide output animation and, when requested, output geometry cache."));
		}
		int32 TotalFrames = 0;
		int32 MandatoryFrames = 0;
		for (const FNearestNeighborKMeansInputData& Input : Data->Inputs)
		{
			const UAnimSequence* Animation = Input.Poses.Get();
			if (!Animation || Animation->GetSkeleton() != Mesh->GetSkeleton())
			{
				return Reject(TEXT("IncompatibleAnimation"), TEXT("Each input animation must use the model skeleton."));
			}
			const int32 NumFrames = UE::NearestNeighborModel::FHelpers::GetNumFrames(Animation);
			if (NumFrames <= 0 || (Data->bExtractGeometryCache &&
				(!Input.Cache || NumFrames != UE::NearestNeighborModel::FHelpers::GetNumFrames(Input.Cache.Get()))))
			{
				return Reject(TEXT("FrameCountMismatch"), TEXT("Each nonempty animation must match its paired cache frame count."));
			}
			if (Animation == Data->ExtractedPoses || (Data->bExtractGeometryCache && Input.Cache == Data->ExtractedCache))
			{
				return Reject(TEXT("OutputAliasesInput"), TEXT("Extraction destinations must differ from all source assets."));
			}
			TSet<int32> UniqueFrames;
			for (int32 Frame : Input.MustIncludeFrames)
			{
				if (Frame < 0 || Frame >= NumFrames || UniqueFrames.Contains(Frame))
				{
					return Reject(TEXT("InvalidMandatoryFrame"), TEXT("Mandatory frames must be unique sampled frame indices."));
				}
				UniqueFrames.Add(Frame);
			}
			TotalFrames += NumFrames;
			MandatoryFrames += UniqueFrames.Num();
		}
		if (Data->NumClusters > TotalFrames || MandatoryFrames > Data->NumClusters)
		{
			return Reject(TEXT("InvalidClusterBudget"), TEXT("Cluster count must fit the source frame count and include every mandatory frame."));
		}
	}
	if (bUsage)
	{
		const UNearestNeighborStatsData* Data = Cast<UNearestNeighborStatsData>(Settings);
		if (!Data || Data->SectionIndex < 0 || Data->SectionIndex >= Model->GetNumSections())
		{
			return Reject(TEXT("InvalidSection"), TEXT("section_index must identify an existing section."));
		}
		const UAnimSequence* Animation = Data->TestAnim.Get();
		if (!Animation || Animation->GetSkeleton() != Mesh->GetSkeleton() ||
			UE::NearestNeighborModel::FHelpers::GetNumFrames(Animation) <= 0)
		{
			return Reject(TEXT("IncompatibleAnimation"), TEXT("A nonempty test animation using the model skeleton is required."));
		}
		if (Model->GetSection(Data->SectionIndex).GetAssetNumNeighbors() <= 0)
		{
			return Reject(TEXT("NeighborsMissing"), TEXT("Update the section neighbor data before requesting usage."));
		}
	}
	if (bUpdate)
	{
		for (int32 SectionIndex = 0; SectionIndex < Model->GetNumSections(); ++SectionIndex)
		{
			const UNearestNeighborModelSection& Section = Model->GetSection(SectionIndex);
			const UAnimSequence* Animation = Section.GetNeighborPoses();
			const UGeometryCache* Cache = Section.GetNeighborMeshes();
			if (!Animation || !Cache || Animation->GetSkeleton() != Mesh->GetSkeleton() ||
				UE::NearestNeighborModel::FHelpers::GetNumFrames(Animation) != UE::NearestNeighborModel::FHelpers::GetNumFrames(Cache))
			{
				return Reject(TEXT("NeighborInputsInvalid"), FString::Printf(TEXT("Section %d requires compatible paired neighbor animation and cache."), SectionIndex));
			}
		}
	}
	UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!Editors)
	{
		return Reject(TEXT("EditorUnavailable"), TEXT("The asset editor subsystem is unavailable."));
	}
	UE::MLDeformer::FMLDeformerEditorToolkit* Toolkit =
		static_cast<UE::MLDeformer::FMLDeformerEditorToolkit*>(Editors->FindEditorForAsset(Asset, false));
	if (!Toolkit)
	{
		Toolkit = UE::MLDeformer::FMLDeformerTestHelpers::OpenAssetEditor(Asset);
	}
	if (!Toolkit)
	{
		return Reject(TEXT("EditorUnavailable"), TEXT("The asset editor could not be opened."));
	}
	TSharedPtr<UE::MLDeformer::FMLDeformerEditorModel> Context = Toolkit->GetActiveModelPointer().Pin();
	if (!Context)
	{
		return Reject(TEXT("EditorUnavailable"), TEXT("The editor model is unavailable."));
	}
	Context->UpdateEditorInputInfo();
	Context->UpdateIsReadyForTrainingState();
	if (!Context->IsReadyForTraining() || (bUpdate && !Model->IsReadyForTraining()))
	{
		return Reject(TEXT("InputsNotReady"), TEXT("Valid skeletal mesh and sampler inputs are required."));
	}
	if (!Model->IsTrained())
	{
		return Reject(TEXT("NetworkMissing"), TEXT("The operation requires an existing trained network."));
	}
	if (Results.Num() >= 64)
	{
		Results.Empty();
	}
	const FString JobId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	ActiveJob = JobId;
	TSharedRef<FJsonObject> Initial = MakeShared<FJsonObject>();
	Initial->SetStringField(TEXT("job_id"), JobId);
	Initial->SetStringField(TEXT("operation"), Operation.ToString());
	Initial->SetStringField(TEXT("status"), TEXT("Queued"));
	Results.Add(JobId, Encode(Initial));
	TStrongObjectPtr<UMLDeformerAsset> KeptAsset(Asset);
	TStrongObjectPtr<UObject> KeptSettings(Settings ? DuplicateObject<UObject>(Settings, GetTransientPackage()) : nullptr);
	const double StartTime = FPlatformTime::Seconds();
	ActiveTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,
		[this, JobId, Operation, bUpdate, bExtract, bSaveOutput, StartTime,
		 WeakContext = TWeakPtr<UE::MLDeformer::FMLDeformerEditorModel>(Context),
		 KeptAsset = MoveTemp(KeptAsset), KeptSettings = MoveTemp(KeptSettings)](float)
	{
		using namespace UE::NearestNeighborModel;
		using namespace UE::NearestNeighborModel::Scripting;
		ON_SCOPE_EXIT
		{
			ActiveJob.Reset();
			ActiveTicker.Reset();
		};
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetStringField(TEXT("job_id"), JobId);
		Result->SetStringField(TEXT("operation"), Operation.ToString());
		Result->SetStringField(TEXT("status"), TEXT("Running"));
		Results[JobId] = Encode(Result);
		TSharedPtr<UE::MLDeformer::FMLDeformerEditorModel> Context = WeakContext.Pin();
		UMLDeformerAsset* ProcessingAsset = KeptAsset.Get();
		UNearestNeighborModel* ProcessingModel = ProcessingAsset ? Cast<UNearestNeighborModel>(ProcessingAsset->GetModel()) : nullptr;
		if (!ProcessingAsset || !ProcessingModel || !Context || Context->GetModel() != ProcessingModel)
		{
			Result->SetStringField(TEXT("status"), TEXT("Failed"));
			Result->SetStringField(TEXT("code"), TEXT("ContextChanged"));
			Results[JobId] = Encode(Result);
			return false;
		}
		bool bSuccess = false;
		TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
		const FString NetworkIdentityBefore = ProcessingModel->GetNetworkPayloadHash();
		const TArray<TSharedPtr<FJsonValue>> SectionsBefore = DescribeSections(*ProcessingModel);
		if (bUpdate)
		{
			FNearestNeighborEditorModel* LegacyContext = static_cast<FNearestNeighborEditorModel*>(Context.Get());
			if (!LegacyContext)
			{
				Result->SetStringField(TEXT("status"), TEXT("Failed"));
				Result->SetStringField(TEXT("code"), TEXT("ContextMissing"));
				Results[JobId] = Encode(Result);
				return false;
			}
			const EOpFlag Flags = LegacyContext->Update();
			bSuccess = !OpFlag::HasError(Flags);
			Payload->SetNumberField(TEXT("return_code"), static_cast<int32>(Flags));
			Payload->SetNumberField(TEXT("total_neighbors"), ProcessingModel->GetTotalNumNeighbors());
			Payload->SetNumberField(TEXT("total_basis"), ProcessingModel->GetTotalNumBasis());
		}
		else
		{
			TStrongObjectPtr<UNearestNeighborTrainingModel> Training(
				UE::MLDeformer::NewDerivedObject<UNearestNeighborTrainingModel>());
			UNearestNeighborTrainingModel* TrainingModel = Training.Get();
			if (!TrainingModel)
			{
				Payload->SetStringField(TEXT("code"), TEXT("PythonClassUnavailable"));
			}
			else
			{
				TrainingModel->Init(Context.Get());
				ON_SCOPE_EXIT
				{
					TrainingModel->Release();
				};
				if (bExtract)
				{
					UNearestNeighborKMeansData* Data = Cast<UNearestNeighborKMeansData>(KeptSettings.Get());
					if (Data)
					{
						Data->NearestNeighborModelAsset = ProcessingAsset;
						bSuccess = !OpFlag::HasError(ToOpFlag(TrainingModel->KmeansClusterPoses(Data)));
					}
				}
				else
				{
					UNearestNeighborStatsData* Data = Cast<UNearestNeighborStatsData>(KeptSettings.Get());
					if (Data)
					{
						Data->NearestNeighborModelAsset = ProcessingAsset;
						bSuccess = TrainingModel->GetNeighborStats(Data);
					}
				}
				TSharedPtr<FJsonObject> Evidence;
				if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TrainingModel->ProcessingResultJson), Evidence) && Evidence)
				{
					Payload = Evidence.ToSharedRef();
				}
				else
				{
					bSuccess = false;
					Payload->SetStringField(TEXT("code"), TEXT("ProcessingEvidenceMissing"));
				}
			}
		}
		Payload->SetArrayField(TEXT("sections_before"), SectionsBefore);
		Payload->SetArrayField(TEXT("sections_after"), DescribeSections(*ProcessingModel));
		Payload->SetStringField(TEXT("network_identity_algorithm"), TEXT("MD5 serialized optimized network"));
		Payload->SetStringField(TEXT("network_identity_before"), NetworkIdentityBefore);
		Payload->SetStringField(TEXT("network_identity_after"), ProcessingModel->GetNetworkPayloadHash());
		Payload->SetBoolField(TEXT("ready_for_inference"), ProcessingModel->IsReadyForInference());
		Payload->SetBoolField(TEXT("neural_training_started"), false);
		Payload->SetNumberField(TEXT("duration_seconds"), FPlatformTime::Seconds() - StartTime);
		bool bSaved = false;
		if (bSuccess && bSaveOutput && (bUpdate || bExtract))
		{
			TArray<UPackage*> Packages;
			if (bUpdate)
			{
				ProcessingAsset->MarkPackageDirty();
				Packages.Add(ProcessingAsset->GetOutermost());
			}
			else
			{
				UNearestNeighborKMeansData* Data = Cast<UNearestNeighborKMeansData>(KeptSettings.Get());
				if (Data && Data->ExtractedPoses)
				{
					Packages.Add(Data->ExtractedPoses->GetOutermost());
					if (Data->bExtractGeometryCache && Data->ExtractedCache)
					{
						Packages.AddUnique(Data->ExtractedCache->GetOutermost());
					}
				}
			}
			bSaved = !Packages.IsEmpty() && UEditorLoadingAndSavingUtils::SavePackages(Packages, false);
			bSuccess = bSuccess && bSaved;
		}
		Payload->SetBoolField(TEXT("saved"), bSaved);
		Result->SetObjectField(TEXT("result"), Payload);
		Result->SetBoolField(TEXT("success"), bSuccess);
		Result->SetStringField(TEXT("status"), bSuccess ? TEXT("Succeeded") : TEXT("Failed"));
		Results[JobId] = Encode(Result);
		return false;
	}));
	return Results[JobId];
}

FString UNearestNeighborScriptingSubsystem::GetJobStatus(const FString& JobId) const
{
	const FString* Result = Results.Find(JobId);
	if (!Result)
	{
		return UE::NearestNeighborModel::Scripting::Reject(TEXT("UnknownJob"), TEXT("The job is unknown or its retained result expired."));
	}
	return *Result;
}

void UNearestNeighborScriptingSubsystem::Deinitialize()
{
	FTSTicker::RemoveTicker(ActiveTicker);
	ActiveTicker.Reset();
	ActiveJob.Reset();
	Results.Empty();
	Super::Deinitialize();
}
