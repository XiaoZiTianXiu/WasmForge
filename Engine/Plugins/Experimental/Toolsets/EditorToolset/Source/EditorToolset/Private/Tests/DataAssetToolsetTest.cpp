// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataAssetToolsetTestFixtures.h"

#include "DataAssetToolset.h"

#include "DiffTestHelpers.h"
#include "Misc/AutomationTest.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DataAssetToolsetTest
{
	class FDataAssetSandbox : public FTestAssetSandbox
	{
	public:
		FDataAssetSandbox() : FTestAssetSandbox(TEXT("DataAssetToolsetSpecTemp")) {}
	};
}

BEGIN_DEFINE_SPEC(FDataAssetToolsetSpec, "AIAssistant.Toolsets.EditorToolset.DataAssetToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	TUniquePtr<DataAssetToolsetTest::FDataAssetSandbox> Sandbox;

END_DEFINE_SPEC(FDataAssetToolsetSpec)

void FDataAssetToolsetSpec::Define()
{
	using namespace UE::EditorToolset::Testing;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<DataAssetToolsetTest::FDataAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("Create"), [this]()
	{
		It(TEXT("creates a DataAsset of the requested subclass"), [this]()
		{
			UDataAsset* Asset = UDataAssetToolset::Create(
				Sandbox->Folder(), Sandbox->UniqueName(TEXT("Asset")),
				UDataAssetToolsetTestAsset::StaticClass());
			TestTrue(TEXT("Correct subclass"), Asset && Asset->IsA(UDataAssetToolsetTestAsset::StaticClass()));
		});

		It(TEXT("raises when the requested type is not a DataAsset subclass"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UDataAssetToolset::Create(
					Sandbox->Folder(), Sandbox->UniqueName(TEXT("Asset")), UObject::StaticClass());
			});
			TestTrue(TEXT("Invalid type raises"), Error.Contains(TEXT("cannot be stored")));
		});
	});

	Describe(TEXT("Diff"), [this]()
	{
		It(TEXT("returns an empty diff for identical assets"), [this]()
		{
			UDataAsset* A = UDataAssetToolset::Create(
				Sandbox->Folder(), Sandbox->UniqueName(TEXT("A")), UDataAssetToolsetTestAsset::StaticClass());
			UDataAsset* B = UDataAssetToolset::Create(
				Sandbox->Folder(), Sandbox->UniqueName(TEXT("B")), UDataAssetToolsetTestAsset::StaticClass());
			TestEqual(TEXT("Empty diff"), UDataAssetToolset::Diff(A->GetPathName(), B->GetPathName()), FString());
		});

		It(TEXT("diff is exact text naming the changed property when a bool differs"), [this]()
		{
			UDataAsset* Old = UDataAssetToolset::Create(
				Sandbox->Folder(), Sandbox->UniqueName(TEXT("Old")), UDataAssetToolsetTestAsset::StaticClass());
			UDataAssetToolsetTestAsset* New = Cast<UDataAssetToolsetTestAsset>(UDataAssetToolset::Create(
				Sandbox->Folder(), Sandbox->UniqueName(TEXT("New")), UDataAssetToolsetTestAsset::StaticClass()));
			New->bFlag = true;

			const FString Diff = UDataAssetToolset::Diff(Old->GetPathName(), New->GetPathName());

			// Exact-text regression test for DiffString's real output shape (a "~ [ old | new ]"
			// header followed by a left/annotation/right triplet). NormalizeDiffForComparison
			// strips the platform line-terminator's '\r' from both sides before comparing.
			// ExpectedLeft, ExpectedAnnotations, and ExpectedRight must all be the same length,
			// since DiffString pads all three rows of a triplet equally.
			const FString ExpectedLeft = FString::ChrN(22, TEXT(' '))
				+ TEXT("\"bFlag\": \"{\\\"bFlag\\\":false}\",");
			const FString ExpectedAnnotations = FString::ChrN(43, TEXT(' '))
				+ FString::ChrN(5, TEXT('~')) + FString::ChrN(3, TEXT(' '));
			const FString ExpectedRight = FString::ChrN(22, TEXT(' '))
				+ TEXT("\"bFlag\": \"{\\\"bFlag\\\":true }\",");
			const FString Expected = TEXT("~ [ LINE | LINE ]\n")
				+ ExpectedLeft + TEXT("\n") + ExpectedAnnotations + TEXT("\n") + ExpectedRight + TEXT("\n");

			TestEqual(TEXT("Exact diff text (line numbers normalized, '\\r' stripped for cross-platform stability)"),
				NormalizeDiffForComparison(Diff), Expected);
		});

		It(TEXT("mentions both classes and a property unique to each when classes differ"), [this]()
		{
			UDataAsset* Old = UDataAssetToolset::Create(
				Sandbox->Folder(), Sandbox->UniqueName(TEXT("Old")),
				UDataAssetToolsetTestOtherAsset::StaticClass());
			UDataAsset* New = UDataAssetToolset::Create(
				Sandbox->Folder(), Sandbox->UniqueName(TEXT("New")), UDataAssetToolsetTestAsset::StaticClass());

			const FString Diff = UDataAssetToolset::Diff(Old->GetPathName(), New->GetPathName());
			TestTrue(TEXT("Mentions old class"), Diff.Contains(TEXT("DataAssetToolsetTestOtherAsset")));
			TestTrue(TEXT("Mentions new class"), Diff.Contains(TEXT("DataAssetToolsetTestAsset")));
			TestTrue(TEXT("Mentions property unique to old"), Diff.Contains(TEXT("count")));
			TestTrue(TEXT("Mentions property unique to new"), Diff.Contains(TEXT("description")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
