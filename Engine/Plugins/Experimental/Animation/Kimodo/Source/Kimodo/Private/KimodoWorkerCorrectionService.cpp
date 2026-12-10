// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KimodoWorkerCorrectionService.h"
#include "KimodoMotionCorrection.h"
#include "AnimGenOfflineLog.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::Kimodo
{
	namespace
	{
		// File names of the correction exchange protocol. Must match motion_postprocess.py, which
		// publishes the request manifest last (atomic rename) and polls for the result manifest.
		const TCHAR* RequestManifestFileName = TEXT("kimodo_correction_request.json");
		const TCHAR* RequestBlobFileName = TEXT("kimodo_correction_request.bin");
		const TCHAR* ResultManifestFileName = TEXT("kimodo_correction_result.json");
		const TCHAR* ResultBlobFileName = TEXT("kimodo_correction_result.bin");
		const TCHAR* ErrorManifestFileName = TEXT("kimodo_correction_error.json");

		// The float arrays travel in one blob, concatenated in this fixed order. Must match
		// _REQUEST_ARRAY_ORDER in motion_postprocess.py.
		const TCHAR* RequestArrayOrder[] =
		{
			TEXT("root_translations"),
			TEXT("joint_rotations"),
			TEXT("root_translations_target"),
			TEXT("joint_rotations_target"),
			TEXT("full_body_mask"),
			TEXT("left_hand_mask"),
			TEXT("right_hand_mask"),
			TEXT("left_foot_mask"),
			TEXT("right_foot_mask"),
			TEXT("root_mask"),
			TEXT("contacts"),
			TEXT("joint_ref_translations"),
			TEXT("joint_ref_rotations"),
		};
		constexpr int32 NumRequestArrays = UE_ARRAY_COUNT(RequestArrayOrder);

		// Indices into RequestArrayOrder. The full body mask sets the length every per-effector mask
		// must match, and the per-effector masks are the entries from left_hand_mask to root_mask.
		constexpr int32 FullBodyMaskArrayIndex = 4;
		constexpr int32 FirstEffectorMaskArrayIndex = 5;
		constexpr int32 LastEffectorMaskArrayIndex = 9;
		static_assert(LastEffectorMaskArrayIndex < NumRequestArrays,
			"The mask indices must stay inside RequestArrayOrder.");

		void DeleteRequestFiles(IFileManager& FileManager, const FString& ManifestPath, const FString& BlobPath)
		{
			FileManager.Delete(*ManifestPath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
			FileManager.Delete(*BlobPath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
		}

		// Consecutive failures to read the request manifest. A read can fail transiently because the
		// worker publishes the manifest with a rename, so retry a few ticks before giving up on it.
		// One counter is enough: the pool runs a single Kimodo worker, so requests never interleave.
		int32 GConsecutiveManifestReadFailures = 0;
		constexpr int32 MaxManifestReadFailures = 10;

		// Tell the worker its request is unusable so it fails now instead of burning its whole timeout.
		// Token may be empty when the manifest never parsed, which the worker accepts as "abort".
		void PublishRejection(const FString& ExchangeDir, const FString& Token, const FString& Reason)
		{
			const TSharedRef<FJsonObject> ErrorManifest = MakeShared<FJsonObject>();
			ErrorManifest->SetStringField(TEXT("token"), Token);
			ErrorManifest->SetStringField(TEXT("reason"), Reason);

			// Force UTF-8, the worker reads the manifest with encoding="utf-8" and the auto-detected
			// encoding would switch to UTF-16 as soon as a reason contains a non-ASCII character.
			FString ErrorString;
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ErrorString);
			FJsonSerializer::Serialize(ErrorManifest, Writer);
			FFileHelper::SaveStringToFile(ErrorString, *(ExchangeDir / ErrorManifestFileName),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		// Reject the request and clear it, so a retry of the same generation starts from clean state.
		bool RejectRequest(IFileManager& FileManager, const FString& ExchangeDir, const FString& ManifestPath,
		                   const FString& BlobPath, const FString& Token, const FString& Reason)
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "Kimodo correction service - {Reason}", Reason);
			PublishRejection(ExchangeDir, Token, Reason);
			DeleteRequestFiles(FileManager, ManifestPath, BlobPath);
			GConsecutiveManifestReadFailures = 0;
			return false;
		}
	}

	void MakeCorrectionRequestPaths(const FString& ExchangeDir, FString& OutRequestManifestPath, FString& OutRequestBlobPath)
	{
		OutRequestManifestPath = ExchangeDir / RequestManifestFileName;
		OutRequestBlobPath = ExchangeDir / RequestBlobFileName;
	}

	bool ServiceWorkerCorrectionRequests(const FString& ExchangeDir)
	{
		FString ManifestPath;
		FString BlobPath;
		MakeCorrectionRequestPaths(ExchangeDir, ManifestPath, BlobPath);
		return ServiceWorkerCorrectionRequests(ExchangeDir, ManifestPath, BlobPath);
	}

	bool ServiceWorkerCorrectionRequests(const FString& ExchangeDir, const FString& ManifestPath,
	                                     const FString& BlobPath)
	{
		return ServiceWorkerCorrectionRequests(ExchangeDir, ManifestPath, BlobPath,
			[](FString& OutManifest, const FString& Path)
			{
				return FFileHelper::LoadFileToString(OutManifest, *Path);
			});
	}

	bool ServiceWorkerCorrectionRequests(const FString& ExchangeDir, const FString& ManifestPath,
	                                     const FString& BlobPath, FCorrectionManifestReader ManifestReader)
	{
		IFileManager& FileManager = IFileManager::Get();
		if (!FileManager.FileExists(*ManifestPath))
		{
			return false;
		}

		// A failed read and unparseable contents are different problems: the first is usually the
		// publishing rename still in flight and clears itself, the second never will.
		FString ManifestString;
		if (!ManifestReader(ManifestString, ManifestPath))
		{
			if (++GConsecutiveManifestReadFailures < MaxManifestReadFailures)
			{
				return false;
			}
			return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, FString(),
				FString::Printf(TEXT("Could not read the request manifest after %d attempts."),
					MaxManifestReadFailures));
		}
		GConsecutiveManifestReadFailures = 0;

		TSharedPtr<FJsonObject> Manifest;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ManifestString);
		FJsonSerializer::Deserialize(Reader, Manifest);
		if (!Manifest.IsValid())
		{
			// Log the head of the file so the offending content identifies itself. Python writes bare
			// NaN and Infinity for non-finite floats, which are not valid JSON.
			UE_LOGFMT(LogAnimGenOffline, Error,
				"Kimodo correction service - Request manifest is not valid JSON. First {Count} bytes: {Head}",
				FMath::Min(ManifestString.Len(), 512), ManifestString.Left(512));
			return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, FString(),
				TEXT("The request manifest is not valid JSON."));
		}

		const FString RequestToken = Manifest->GetStringField(TEXT("token"));
		TArray<uint8> BlobBytes;
		if (!FileManager.FileExists(*BlobPath) || !FFileHelper::LoadFileToArray(BlobBytes, *BlobPath))
		{
			return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, RequestToken,
				TEXT("Could not read the request blob."));
		}

		const TSharedPtr<FJsonObject>* ArrayCounts = nullptr;
		if (!Manifest->TryGetObjectField(TEXT("array_counts"), ArrayCounts))
		{
			return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, RequestToken,
				TEXT("The request manifest has no array counts."));
		}

		int32 Counts[NumRequestArrays];
		int64 TotalFloats = 0;
		for (int32 ArrayIndex = 0; ArrayIndex < NumRequestArrays; ++ArrayIndex)
		{
			Counts[ArrayIndex] = static_cast<int32>((*ArrayCounts)->GetNumberField(RequestArrayOrder[ArrayIndex]));
			if (Counts[ArrayIndex] < 0)
			{
				return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, RequestToken,
					TEXT("Motion correction array counts must be nonnegative."));
			}
			TotalFloats += Counts[ArrayIndex];
		}

		if (BlobBytes.Num() != TotalFloats * static_cast<int64>(sizeof(float)))
		{
			return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, RequestToken,
				FString::Printf(TEXT("Blob size %d does not match the manifest counts (%lld floats)."),
					BlobBytes.Num(), TotalFloats));
		}

		for (int32 MaskIndex = FirstEffectorMaskArrayIndex; MaskIndex <= LastEffectorMaskArrayIndex; ++MaskIndex)
		{
			if (Counts[MaskIndex] != Counts[FullBodyMaskArrayIndex])
			{
				return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, RequestToken,
					TEXT("Motion correction masks have inconsistent lengths."));
			}
		}

		// Slice the blob into per-array pointers following the fixed concatenation order.
		float* BlobFloats = reinterpret_cast<float*>(BlobBytes.GetData());
		float* ArrayStarts[NumRequestArrays];
		{
			int64 Offset = 0;
			for (int32 ArrayIndex = 0; ArrayIndex < NumRequestArrays; ++ArrayIndex)
			{
				ArrayStarts[ArrayIndex] = BlobFloats + Offset;
				Offset += Counts[ArrayIndex];
			}
		}

		TArray<int32> JointParents;
		const TArray<TSharedPtr<FJsonValue>>* JointParentsJson = nullptr;
		if (Manifest->TryGetArrayField(TEXT("joint_parents"), JointParentsJson))
		{
			JointParents.Reserve(JointParentsJson->Num());
			for (const TSharedPtr<FJsonValue>& Value : *JointParentsJson)
			{
				JointParents.Add(static_cast<int32>(Value->AsNumber()));
			}
		}

		// Masks share one length. RootTranslations and JointRotations are corrected in place.
		if (!KimodoMotionCorrection::CorrectMotion(
			ArrayStarts[0], Counts[0],
			ArrayStarts[1], Counts[1],
			ArrayStarts[2], Counts[2],
			ArrayStarts[3], Counts[3],
			ArrayStarts[4],
			ArrayStarts[5],
			ArrayStarts[6],
			ArrayStarts[7],
			ArrayStarts[8],
			ArrayStarts[9],
			Counts[4],
			ArrayStarts[10], Counts[10],
			JointParents.GetData(), JointParents.Num(),
			ArrayStarts[11], Counts[11],
			ArrayStarts[12], Counts[12],
			static_cast<int32>(Manifest->GetNumberField(TEXT("left_hand_idx"))),
			static_cast<int32>(Manifest->GetNumberField(TEXT("right_hand_idx"))),
			static_cast<int32>(Manifest->GetNumberField(TEXT("left_foot_idx"))),
			static_cast<int32>(Manifest->GetNumberField(TEXT("right_foot_idx"))),
			static_cast<float>(Manifest->GetNumberField(TEXT("contact_threshold"))),
			static_cast<float>(Manifest->GetNumberField(TEXT("root_margin"))),
			Manifest->GetBoolField(TEXT("has_double_ankle_joints"))))
		{
			return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, RequestToken,
				TEXT("Motion correction rejected invalid array sizes or joint data."));
		}

		// Publish the blob before the manifest so the worker has the data when it sees the result.
		// The worker retries if it reads the manifest while it is still being written.
		const FString ResultBlobPath = ExchangeDir / ResultBlobFileName;
		const TArrayView<const uint8> ResultBytes(
			reinterpret_cast<const uint8*>(ArrayStarts[0]),
			(Counts[0] + Counts[1]) * sizeof(float));
		if (!FFileHelper::SaveArrayToFile(ResultBytes, *ResultBlobPath))
		{
			return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, RequestToken,
				TEXT("Could not write the result blob."));
		}

		const TSharedRef<FJsonObject> ResultManifest = MakeShared<FJsonObject>();
		ResultManifest->SetStringField(TEXT("token"), RequestToken);
		ResultManifest->SetNumberField(TEXT("root_translations_num"), Counts[0]);
		ResultManifest->SetNumberField(TEXT("joint_rotations_num"), Counts[1]);

		// Force UTF-8 to match the worker's encoding="utf-8" read, see PublishRejection.
		FString ResultString;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResultString);
		FJsonSerializer::Serialize(ResultManifest, Writer);
		const FString ResultManifestPath = ExchangeDir / ResultManifestFileName;
		if (!FFileHelper::SaveStringToFile(ResultString, *ResultManifestPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			// The correction itself succeeded, but without the manifest the worker never sees the
			// result, so reject rather than leave it polling until its timeout.
			return RejectRequest(FileManager, ExchangeDir, ManifestPath, BlobPath, RequestToken,
				TEXT("Could not write the result manifest."));
		}

		DeleteRequestFiles(FileManager, ManifestPath, BlobPath);
		return true;
	}
}
