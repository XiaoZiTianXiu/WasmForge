// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "KimodoCorrectionTestData.h"
#include "KimodoWorkerCorrectionService.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::Kimodo::Tests
{
	class FCorrectionExchange
	{
	public:
		FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Kimodo") / FGuid::NewGuid().ToString());

		FCorrectionExchange()
		{
			IFileManager::Get().MakeDirectory(*Directory, true);
		}

		~FCorrectionExchange()
		{
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}

		bool WriteBlob(const FCorrectionTestData& Data) const
		{
			int32 NumFloats = 0;
			for (const TArray<float>& Values : Data.Arrays)
			{
				NumFloats += Values.Num();
			}
			TArray<float> Blob;
			Blob.Reserve(NumFloats);
			for (const TArray<float>& Values : Data.Arrays)
			{
				Blob.Append(Values);
			}
			const TArrayView<const uint8> Bytes(reinterpret_cast<const uint8*>(Blob.GetData()), Blob.Num() * sizeof(float));
			return FFileHelper::SaveArrayToFile(Bytes, *(Directory / TEXT("kimodo_correction_request.bin")));
		}

		// Builds the manifest that describes Data, which callers may edit before publishing it to exercise the
		// input validation of the correction service.
		TSharedRef<FJsonObject> MakeManifest(const FCorrectionTestData& Data, const FString& Token) const
		{
			static const TCHAR* ArrayNames[] =
			{
				TEXT("root_translations"), TEXT("joint_rotations"), TEXT("root_translations_target"), TEXT("joint_rotations_target"),
				TEXT("full_body_mask"), TEXT("left_hand_mask"), TEXT("right_hand_mask"), TEXT("left_foot_mask"),
				TEXT("right_foot_mask"), TEXT("root_mask"), TEXT("contacts"), TEXT("joint_ref_translations"), TEXT("joint_ref_rotations")
			};
			const TSharedRef<FJsonObject> Counts = MakeShared<FJsonObject>();
			for (int32 ArrayIndex = 0; ArrayIndex < UE_ARRAY_COUNT(ArrayNames); ++ArrayIndex)
			{
				Counts->SetNumberField(ArrayNames[ArrayIndex], Data.Arrays[ArrayIndex].Num());
			}
			const TSharedRef<FJsonObject> Manifest = MakeShared<FJsonObject>();
			Manifest->SetStringField(TEXT("token"), Token);
			Manifest->SetObjectField(TEXT("array_counts"), Counts);
			TArray<TSharedPtr<FJsonValue>> Parents;
			Parents.Reserve(Data.Parents.Num());
			for (const int32 ParentIndex : Data.Parents)
			{
				Parents.Add(MakeShared<FJsonValueNumber>(ParentIndex));
			}
			Manifest->SetArrayField(TEXT("joint_parents"), Parents);
			Manifest->SetNumberField(TEXT("left_hand_idx"), 3);
			Manifest->SetNumberField(TEXT("right_hand_idx"), 6);
			Manifest->SetNumberField(TEXT("left_foot_idx"), 9);
			Manifest->SetNumberField(TEXT("right_foot_idx"), 12);
			Manifest->SetNumberField(TEXT("contact_threshold"), 0.5);
			Manifest->SetNumberField(TEXT("root_margin"), 0.02);
			Manifest->SetBoolField(TEXT("has_double_ankle_joints"), false);
			return Manifest;
		}

		// Overwrites one entry of the array_counts block, which is how a manifest is made to disagree with its blob.
		static void SetArrayCount(const TSharedRef<FJsonObject>& Manifest, const TCHAR* ArrayName, int32 Count)
		{
			const TSharedPtr<FJsonObject>* Counts = nullptr;
			if (Manifest->TryGetObjectField(TEXT("array_counts"), Counts) && Counts != nullptr && Counts->IsValid())
			{
				(*Counts)->SetNumberField(ArrayName, Count);
			}
		}

		bool WriteManifest(const TSharedRef<FJsonObject>& Manifest) const
		{
			FString Json;
			FJsonSerializer::Serialize(Manifest, TJsonWriterFactory<>::Create(&Json));
			return FFileHelper::SaveStringToFile(Json, *(Directory / TEXT("kimodo_correction_request.json")),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		bool WriteRequest(const FCorrectionTestData& Data, const FString& Token) const
		{
			return WriteBlob(Data) && WriteManifest(MakeManifest(Data, Token));
		}

		TSharedPtr<FJsonObject> ReadManifest(const TCHAR* Name) const
		{
			FString Json;
			TSharedPtr<FJsonObject> Manifest;
			if (FFileHelper::LoadFileToString(Json, *(Directory / Name)))
			{
				FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Manifest);
			}
			return Manifest;
		}
	};
}

// 1. Write a two frame native correction request into a temporary exchange directory and service it through the worker bridge.
// 2. Verify the echoed token, response binary size, and corrected root position.
// 3. Service again and verify the consumed request does not run twice and its request blob has been removed.
// 4. Submit one frame and verify the new response token and three root translation values replace the prior response.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoCorrectionProtocolTest, "Animation.AnimGenOffline.Kimodo.Integration.CorrectionProtocol",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoCorrectionProtocolTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo;
	using namespace UE::Kimodo::Tests;
	FCorrectionExchange Exchange;
	FCorrectionTestData Data(2);
	Data.Arrays[4][0] = 1.0f;
	Data.Arrays[2][0] = 0.25f;
	if (!TestTrue(TEXT("Request is written"), Exchange.WriteRequest(Data, TEXT("first"))) ||
		!TestTrue(TEXT("Request is serviced"), ServiceWorkerCorrectionRequests(Exchange.Directory)))
	{
		return false;
	}
	const TSharedPtr<FJsonObject> Result = Exchange.ReadManifest(TEXT("kimodo_correction_result.json"));
	if (!TestTrue(TEXT("Result manifest parses"), Result.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("Response echoes its request token"), Result->GetStringField(TEXT("token")), FString(TEXT("first")));
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Result blob loads"), FFileHelper::LoadFileToArray(Bytes, *(Exchange.Directory / TEXT("kimodo_correction_result.bin")))) ||
		!TestEqual(TEXT("Result size matches both arrays"), Bytes.Num(), (Data.Arrays[0].Num() + Data.Arrays[1].Num()) * static_cast<int32>(sizeof(float))))
	{
		return false;
	}
	float CorrectedRoot = 0.0f;
	FMemory::Memcpy(&CorrectedRoot, Bytes.GetData(), sizeof(float));
	TestTrue(TEXT("Protocol returns corrected root values"), FMath::IsNearlyEqual(CorrectedRoot, 0.25f, 1.e-5f));
	TestFalse(TEXT("Consumed request does not run twice"), ServiceWorkerCorrectionRequests(Exchange.Directory));
	TestFalse(TEXT("Consumed request blob is removed"), IFileManager::Get().FileExists(*(Exchange.Directory / TEXT("kimodo_correction_request.bin"))));

	FCorrectionTestData ShortData(1);
	TestTrue(TEXT("Smaller second request writes"), Exchange.WriteRequest(ShortData, TEXT("second")));
	TestTrue(TEXT("Smaller second request completes"), ServiceWorkerCorrectionRequests(Exchange.Directory));
	const TSharedPtr<FJsonObject> SecondResult = Exchange.ReadManifest(TEXT("kimodo_correction_result.json"));
	if (TestTrue(TEXT("Second result parses"), SecondResult.IsValid()))
	{
		TestEqual(TEXT("Second token replaces the first"), SecondResult->GetStringField(TEXT("token")), FString(TEXT("second")));
		TestEqual(TEXT("Second frame count has no stale data"), SecondResult->GetIntegerField(TEXT("root_translations_num")), 3);
	}
	return true;
}

// 1. Submit malformed JSON, a missing blob, four incorrect array count manifests, and short joint reference arrays.
// 2. Verify each request is rejected with the corresponding diagnostic in its error manifest.
// 3. Service a valid request to verify result publication, clear its result, then reject invalid joint data with no success manifest.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoCorrectionRejectionTest, "Animation.AnimGenOffline.Kimodo.Integration.CorrectionRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoCorrectionRejectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo;
	using namespace UE::Kimodo::Tests;
	FCorrectionExchange Exchange;
	TestTrue(TEXT("Malformed manifest writes"), FFileHelper::SaveStringToFile(TEXT("{not json}"),
		*(Exchange.Directory / TEXT("kimodo_correction_request.json"))));
	AddExpectedError(TEXT("not valid JSON"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("Malformed manifest is rejected"), ServiceWorkerCorrectionRequests(Exchange.Directory));
	const TSharedPtr<FJsonObject> Rejection = Exchange.ReadManifest(TEXT("kimodo_correction_error.json"));
	if (TestTrue(TEXT("Rejection is published"), Rejection.IsValid()))
	{
		TestTrue(TEXT("Rejection explains invalid JSON"), Rejection->GetStringField(TEXT("reason")).Contains(TEXT("not valid JSON")));
	}
	FCorrectionTestData Data(2);
	TestTrue(TEXT("Following request writes"), Exchange.WriteRequest(Data, TEXT("missing-blob")));
	IFileManager::Get().Delete(*(Exchange.Directory / TEXT("kimodo_correction_request.bin")));
	AddExpectedError(TEXT("Could not read the request blob"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Missing blob is rejected"), ServiceWorkerCorrectionRequests(Exchange.Directory));
	const TSharedPtr<FJsonObject> MissingBlobRejection = Exchange.ReadManifest(TEXT("kimodo_correction_error.json"));
	if (TestTrue(TEXT("Missing blob rejection parses"), MissingBlobRejection.IsValid()))
	{
		TestEqual(TEXT("Rejection identifies its request"), MissingBlobRejection->GetStringField(TEXT("token")), FString(TEXT("missing-blob")));
	}
	TestFalse(TEXT("Rejected manifest is removed"), IFileManager::Get().FileExists(*(Exchange.Directory / TEXT("kimodo_correction_request.json"))));

	// Publishes a hand-edited manifest next to its blob and checks the service rejected the request, named it in
	// the error manifest, explained why, and cleared the request out of the exchange directory.
	auto ExpectRejection = [this, &Exchange](const FCorrectionTestData& CaseData, const TSharedRef<FJsonObject>& CaseManifest,
		const TCHAR* CaseToken, const TCHAR* ExpectedReason)
	{
		if (!TestTrue(FString::Printf(TEXT("The '%s' request writes"), CaseToken),
			Exchange.WriteBlob(CaseData) && Exchange.WriteManifest(CaseManifest)))
		{
			return;
		}
		AddExpectedError(ExpectedReason, EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(FString::Printf(TEXT("The '%s' request is rejected"), CaseToken),
			ServiceWorkerCorrectionRequests(Exchange.Directory));
		const TSharedPtr<FJsonObject> CaseRejection = Exchange.ReadManifest(TEXT("kimodo_correction_error.json"));
		if (TestTrue(FString::Printf(TEXT("The '%s' rejection parses"), CaseToken), CaseRejection.IsValid()))
		{
			TestEqual(FString::Printf(TEXT("The '%s' rejection identifies its request"), CaseToken),
				CaseRejection->GetStringField(TEXT("token")), FString(CaseToken));
			TestTrue(FString::Printf(TEXT("The '%s' rejection explains itself"), CaseToken),
				CaseRejection->GetStringField(TEXT("reason")).Contains(ExpectedReason));
		}
		TestFalse(FString::Printf(TEXT("The '%s' request is cleared"), CaseToken),
			IFileManager::Get().FileExists(*(Exchange.Directory / TEXT("kimodo_correction_request.json"))));
	};

	const FCorrectionTestData CountData(2);
	const TSharedRef<FJsonObject> NoCountsManifest = Exchange.MakeManifest(CountData, TEXT("no-array-counts"));
	NoCountsManifest->RemoveField(TEXT("array_counts"));
	ExpectRejection(CountData, NoCountsManifest, TEXT("no-array-counts"), TEXT("has no array counts"));

	const TSharedRef<FJsonObject> NegativeCountManifest = Exchange.MakeManifest(CountData, TEXT("negative-count"));
	FCorrectionExchange::SetArrayCount(NegativeCountManifest, TEXT("contacts"), -1);
	ExpectRejection(CountData, NegativeCountManifest, TEXT("negative-count"), TEXT("array counts must be nonnegative"));

	const TSharedRef<FJsonObject> BlobSizeManifest = Exchange.MakeManifest(CountData, TEXT("blob-size"));
	FCorrectionExchange::SetArrayCount(BlobSizeManifest, TEXT("root_translations"), CountData.Arrays[0].Num() + 1);
	ExpectRejection(CountData, BlobSizeManifest, TEXT("blob-size"), TEXT("does not match the manifest counts"));

	// Moving one float from one mask to another leaves the blob size right, so this reaches the mask check
	// instead of stopping at the size check before it.
	const TSharedRef<FJsonObject> MaskLengthManifest = Exchange.MakeManifest(CountData, TEXT("mask-lengths"));
	FCorrectionExchange::SetArrayCount(MaskLengthManifest, TEXT("left_hand_mask"), CountData.Arrays[5].Num() - 1);
	FCorrectionExchange::SetArrayCount(MaskLengthManifest, TEXT("right_hand_mask"), CountData.Arrays[6].Num() + 1);
	ExpectRejection(CountData, MaskLengthManifest, TEXT("mask-lengths"), TEXT("masks have inconsistent lengths"));

	// Servicing one good request here proves this directory is where result manifests land, so the check that a
	// rejected request writes none is about the rejection rather than about an empty directory.
	const FString ResultManifestPath = Exchange.Directory / TEXT("kimodo_correction_result.json");
	FCorrectionTestData ValidData(2);
	ValidData.Arrays[4][0] = 1.0f;
	ValidData.Arrays[2][0] = 0.25f;
	TestTrue(TEXT("Valid correction request writes"), Exchange.WriteRequest(ValidData, TEXT("valid")));
	TestTrue(TEXT("Valid correction is serviced"), ServiceWorkerCorrectionRequests(Exchange.Directory));
	TestTrue(TEXT("A serviced request publishes its result manifest"), IFileManager::Get().FileExists(*ResultManifestPath));
	IFileManager::Get().Delete(*ResultManifestPath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
	if (!TestFalse(TEXT("The result manifest is cleared before the rejected request"),
		IFileManager::Get().FileExists(*ResultManifestPath)))
	{
		return false;
	}

	FCorrectionTestData InvalidData(2);
	InvalidData.Arrays[11].Pop();
	TestTrue(TEXT("Invalid correction request writes"), Exchange.WriteRequest(InvalidData, TEXT("invalid-joints")));
	AddExpectedError(TEXT("Joint ref arrays must match joint count"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("Motion correction rejected invalid array sizes or joint data"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Invalid correction is rejected"), ServiceWorkerCorrectionRequests(Exchange.Directory));
	const TSharedPtr<FJsonObject> CorrectionRejection = Exchange.ReadManifest(TEXT("kimodo_correction_error.json"));
	if (TestTrue(TEXT("Correction rejection parses"), CorrectionRejection.IsValid()))
	{
		TestEqual(TEXT("Correction rejection identifies its request"),
			CorrectionRejection->GetStringField(TEXT("token")), FString(TEXT("invalid-joints")));
	}
	TestFalse(TEXT("Invalid correction has no success manifest"), IFileManager::Get().FileExists(*ResultManifestPath));
	return true;
}

// 1. Fail every read of the request manifest to simulate a transient read failure and repeatedly service the exchange.
// 2. Verify reads retry silently until the ten attempt budget is exhausted, then reject with a diagnostic.
// 3. Reset the exchange and verify a new request receives a fresh retry budget and recovers when the manifest becomes readable.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoCorrectionManifestRetryTest, "Animation.AnimGenOffline.Kimodo.Integration.CorrectionManifestRetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoCorrectionManifestRetryTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo;
	using namespace UE::Kimodo::Tests;
	FCorrectionExchange Exchange;
	FString ManifestPath;
	FString BlobPath;
	MakeCorrectionRequestPaths(Exchange.Directory, ManifestPath, BlobPath);
	const FString ErrorManifestPath = Exchange.Directory / TEXT("kimodo_correction_error.json");
	FCorrectionTestData Data(2);
	Data.Arrays[4][0] = 1.0f;
	Data.Arrays[2][0] = 0.25f;
	if (!TestTrue(TEXT("Request is written"), Exchange.WriteRequest(Data, TEXT("unreadable"))))
	{
		return false;
	}

	// The manifest exists but its read fails, which is what a publishing rename still in flight looks like.
	// The reader fails it because only some platforms let a writer lock readers out of a file.
	bool bManifestReadable = false;
	const auto ServiceRequests = [&Exchange, &ManifestPath, &BlobPath, &bManifestReadable]()
		{
			return ServiceWorkerCorrectionRequests(Exchange.Directory, ManifestPath, BlobPath,
				[&bManifestReadable](FString& OutManifest, const FString& Path)
				{
					return bManifestReadable && FFileHelper::LoadFileToString(OutManifest, *Path);
				});
		};

	// The service gives up after ten failed reads, so the attempts before that must retry without rejecting.
	constexpr int32 NumRetriesBeforeRejection = 9;
	for (int32 AttemptIndex = 0; AttemptIndex < NumRetriesBeforeRejection; ++AttemptIndex)
	{
		TestFalse(FString::Printf(TEXT("Attempt %d reports no completed work"), AttemptIndex + 1), ServiceRequests());
		TestFalse(FString::Printf(TEXT("Attempt %d publishes no rejection"), AttemptIndex + 1),
			IFileManager::Get().FileExists(*ErrorManifestPath));
	}

	AddExpectedError(TEXT("Could not read the request manifest after"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("The exhausted attempt budget rejects"), ServiceRequests());
	const TSharedPtr<FJsonObject> Rejection = Exchange.ReadManifest(TEXT("kimodo_correction_error.json"));
	if (TestTrue(TEXT("The retry rejection parses"), Rejection.IsValid()))
	{
		TestTrue(TEXT("The retry rejection explains the failed read"),
			Rejection->GetStringField(TEXT("reason")).Contains(TEXT("Could not read the request manifest")));
	}
	TestFalse(TEXT("The rejected request manifest is removed"), IFileManager::Get().FileExists(*ManifestPath));

	// Rejecting clears the failure counter, so the next unreadable manifest has to retry from the start instead
	// of rejecting on its first attempt.
	IFileManager::Get().Delete(*ErrorManifestPath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
	if (!TestTrue(TEXT("Second unreadable request writes"), Exchange.WriteRequest(Data, TEXT("unreadable-again"))))
	{
		return false;
	}
	TestFalse(TEXT("The second request reports no completed work"), ServiceRequests());
	TestFalse(TEXT("The reset counter retries instead of rejecting"), IFileManager::Get().FileExists(*ErrorManifestPath));

	// Once the read succeeds the same request must run to completion. Servicing it also resets the failure
	// counter before the next exchange.
	bManifestReadable = true;
	TestTrue(TEXT("A readable manifest completes the retried request"), ServiceRequests());
	TestTrue(TEXT("The retried request publishes its result manifest"),
		IFileManager::Get().FileExists(*(Exchange.Directory / TEXT("kimodo_correction_result.json"))));
	return true;
}

#endif
