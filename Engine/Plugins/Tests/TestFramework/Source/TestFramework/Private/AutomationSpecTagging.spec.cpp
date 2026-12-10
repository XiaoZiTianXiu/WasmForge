// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

// Tagged spec — validates class-level, describe-level, and It-level tag inheritance
BEGIN_DEFINE_SPEC(FAutomationSpecTaggingTest,
	"TestFramework.Spec.Tagging",
	EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask,
	"[ClassTag]")
END_DEFINE_SPEC(FAutomationSpecTaggingTest)

void FAutomationSpecTaggingTest::Define()
{
	// Untagged It() still inherits class-level tags
	It("untagged It inherits class tags", [this]()
	{
		const TArray<FString> Tags = FAutomationTestFramework::Get()
			.GetTagsForAutomationTestAsArray(TEXT("untagged It inherits class tags"));
		TestTrue("Has [ClassTag]", Tags.Contains(TEXT("ClassTag")));
	});

	// Tagged It() merges its own tags with class-level tags
	It("tagged It has own and class tags", TEXT("[ItTag]"), [this]()
	{
		const TArray<FString> Tags = FAutomationTestFramework::Get()
			.GetTagsForAutomationTestAsArray(TEXT("tagged It has own and class tags"));
		TestTrue("Has [ClassTag]", Tags.Contains(TEXT("ClassTag")));
		TestTrue("Has [ItTag]", Tags.Contains(TEXT("ItTag")));
	});

	// Tagged Describe() propagates tags to nested It() calls
	Describe("in a tagged Describe", TEXT("[DescribeTag]"), [this]()
	{
		It("inherits Describe tags", [this]()
		{
			const TArray<FString> Tags = FAutomationTestFramework::Get()
				.GetTagsForAutomationTestAsArray(TEXT("in a tagged Describe inherits Describe tags"));
			TestTrue("Has [ClassTag]", Tags.Contains(TEXT("ClassTag")));
			TestTrue("Has [DescribeTag]", Tags.Contains(TEXT("DescribeTag")));
		});

		// All levels combined
		It("combines all tag levels", TEXT("[ItTag]"), [this]()
		{
			const TArray<FString> Tags = FAutomationTestFramework::Get()
				.GetTagsForAutomationTestAsArray(TEXT("in a tagged Describe combines all tag levels"));
			TestTrue("Has [ClassTag]", Tags.Contains(TEXT("ClassTag")));
			TestTrue("Has [DescribeTag]", Tags.Contains(TEXT("DescribeTag")));
			TestTrue("Has [ItTag]", Tags.Contains(TEXT("ItTag")));
		});
	});

	// Tags from a tagged It() and tagged Describe() do not bleed into sibling Its
	It("tags are scoped and do not bleed to siblings", [this]()
	{
		const TArray<FString> Tags = FAutomationTestFramework::Get()
			.GetTagsForAutomationTestAsArray(TEXT("untagged It inherits class tags"));
		TestFalse("Does not have [ItTag]", Tags.Contains(TEXT("ItTag")));
		TestFalse("Does not have [DescribeTag]", Tags.Contains(TEXT("DescribeTag")));
	});

	// All registered tags appear in the global tag set
	It("all tags appear in global tag set", [this]()
	{
		const TSet<FString> AllTags = FAutomationTestFramework::Get().GetAllExistingTags();
		TestTrue("ClassTag in global set", AllTags.Contains(TEXT("ClassTag")));
		TestTrue("DescribeTag in global set", AllTags.Contains(TEXT("DescribeTag")));
		TestTrue("ItTag in global set", AllTags.Contains(TEXT("ItTag")));
	});
}

// Untagged spec — validates that the absence of tags results in no tags being registered
BEGIN_DEFINE_SPEC(FAutomationSpecNoTagsTest,
	"TestFramework.Spec.Tagging.NoTags",
	EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FAutomationSpecNoTagsTest)

void FAutomationSpecNoTagsTest::Define()
{
	// Untagged spec with untagged It() has no tags registered
	It("untagged spec has no tags", [this]()
	{
		const TArray<FString> Tags = FAutomationTestFramework::Get()
			.GetTagsForAutomationTestAsArray(TEXT("untagged spec has no tags"));
		TestTrue("No tags registered", Tags.IsEmpty());
	});
}
