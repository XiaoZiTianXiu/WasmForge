// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Describe/ProvenanceDescribeUtils.h"
#include "Tests/FakeProvenanceReaders.h"

namespace UE::AssetProvenanceUI::Tests::DescribeDetail
{
static const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

static FFakeGenericManifestReader MakeGeneratedManifest()
{
	FFakeGenericManifestReader Manifest;
	Manifest.ActionIsByAI = { true };
	Manifest.ActionData.SoftwareAgent = TEXT("epic-genmedia: Gemini 3 Pro Image (GenMedia) 1");
	Manifest.ActionData.Parameters.Emplace(TEXT("com.epicgames.unrealcanvas.prompt"), TEXT("A chair on a white background."));
	return Manifest;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceDescribeToolAndParametersTest, "AssetProvenance.UI.Describe.ToolAndParameters", UE::AssetProvenanceUI::Tests::DescribeDetail::TestFlags)
bool FProvenanceDescribeToolAndParametersTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI;

	const Tests::FFakeGenericManifestReader Manifest = Tests::DescribeDetail::MakeGeneratedManifest();
	const ProvenanceDescribeUtils::FActionText Text =
		ProvenanceDescribeUtils::DescribeGenericAction(Manifest, 0, ProvenanceDescribeUtils::EActionDetail::ActionsAndIngredients);

	if (TestEqual(TEXT("Detail lines"), Text.Detail.Num(), 2))
	{
		TestEqual(TEXT("Tool"), Text.Detail[0], FString(TEXT("Tool: epic-genmedia: Gemini 3 Pro Image (GenMedia) 1")));
		TestEqual(TEXT("Parameter"), Text.Detail[1], FString(TEXT("com.epicgames.unrealcanvas.prompt: A chair on a white background.")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceDescribeSummaryOnlyTest, "AssetProvenance.UI.Describe.SummaryOnlyHidesDetail", UE::AssetProvenanceUI::Tests::DescribeDetail::TestFlags)
bool FProvenanceDescribeSummaryOnlyTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI;

	const Tests::FFakeGenericManifestReader Manifest = Tests::DescribeDetail::MakeGeneratedManifest();
	const ProvenanceDescribeUtils::FActionText Text =
		ProvenanceDescribeUtils::DescribeGenericAction(Manifest, 0, ProvenanceDescribeUtils::EActionDetail::Actions);

	TestEqual(TEXT("Detail lines"), Text.Detail.Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
