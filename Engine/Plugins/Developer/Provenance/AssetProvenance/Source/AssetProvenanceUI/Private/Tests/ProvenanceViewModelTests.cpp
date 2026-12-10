// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/EngineVersion.h"
#include "Tests/FakeProvenanceReaders.h"
#include "Viewer/ProvenanceViewModel.h"

namespace UE::AssetProvenanceUI::Tests::ViewModelDetail
{
static const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

static FProvenanceView BuildView(const FFakeProvenanceReader& InReader)
{
	return ProvenanceViewModelUtils::BuildProvenanceView(TEXT("T_Test"), TEXT("/Game/T_Test.T_Test"), TEXT("C2PA"), InReader);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceViewModelVersionHeadingTest, "AssetProvenance.UI.ViewModel.VersionHeading", UE::AssetProvenanceUI::Tests::ViewModelDetail::TestFlags)
bool FProvenanceViewModelVersionHeadingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI::ProvenanceViewModelUtils;

	const FEngineVersion Version(5, 9, 0, 0, FString());
	TestEqual(TEXT("Unreal work in progress"),
		MakeVersionHeading(3, true, true, Version, 2).ToString(),
		FString(TEXT("3 - Work in progress (unsigned) - Unreal ")) + Version.ToString() + TEXT(" - continues 2"));
	TestEqual(TEXT("Unreal without a version"),
		MakeVersionHeading(2, false, true, {}, 1).ToString(),
		FString(TEXT("2 - Signed - Unreal (version unrecorded) - continues 1")));
	TestEqual(TEXT("Written elsewhere, no parent"),
		MakeVersionHeading(1, false, false, {}, INDEX_NONE).ToString(),
		FString(TEXT("1 - Signed - Written elsewhere")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceViewModelIngredientHeadingTest, "AssetProvenance.UI.ViewModel.IngredientHeading", UE::AssetProvenanceUI::Tests::ViewModelDetail::TestFlags)
bool FProvenanceViewModelIngredientHeadingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI::ProvenanceViewModelUtils;

	TestEqual(TEXT("Elsewhere"), MakeIngredientManifestHeading(TEXT("Bird.png"), false).ToString(), FString(TEXT("'Bird.png' - Written elsewhere")));
	TestEqual(TEXT("Unreal"), MakeIngredientManifestHeading(TEXT("SM_Bird"), true).ToString(), FString(TEXT("'SM_Bird' - Written by Unreal")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceViewModelSummaryTest, "AssetProvenance.UI.ViewModel.Summary", UE::AssetProvenanceUI::Tests::ViewModelDetail::TestFlags)
bool FProvenanceViewModelSummaryTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI::ProvenanceViewModelUtils;

	TestEqual(TEXT("One version"), MakeSummary(TEXT("C2PA"), 1, 0).ToString(), FString(TEXT("C2PA - 1 version")));
	TestEqual(TEXT("Versions and ingredients"), MakeSummary(TEXT("C2PA"), 3, 2).ToString(), FString(TEXT("C2PA - 3 versions - 2 from ingredients")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceViewModelGroupsTest, "AssetProvenance.UI.ViewModel.Groups", UE::AssetProvenanceUI::Tests::ViewModelDetail::TestFlags)
bool FProvenanceViewModelGroupsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI;

	Tests::FFakeProvenanceReader Reader;
	Reader.Parents = { 1, INDEX_NONE, INDEX_NONE };
	Reader.ActiveIndex = 0;
	Reader.MakeAllReadable({ false });

	const FProvenanceView View = Tests::ViewModelDetail::BuildView(Reader);
	TestTrue(TEXT("bHasManifests"), View.bHasManifests);
	TestTrue(TEXT("bHasHistory"), View.bHasHistory);
	TestEqual(TEXT("Versions"), View.Versions.Num(), 2);
	TestEqual(TEXT("FromIngredients"), View.FromIngredients.Num(), 1);
	if (View.Versions.Num() == 2)
	{
		TestTrue(TEXT("Newest heading"), View.Versions[0].Heading.ToString().StartsWith(TEXT("2 - Work in progress")));
		TestEqual(TEXT("Oldest heading"), View.Versions[1].Heading.ToString(), FString(TEXT("1 - Signed - Written elsewhere")));
		TestEqual(TEXT("Actions"), View.Versions[0].Actions.Num(), 1);
	}
	TestEqual(TEXT("Summary"), View.Summary.ToString(), FString(TEXT("C2PA - 2 versions - 1 from ingredients")));
	TestEqual(TEXT("AssetName"), View.AssetName.ToString(), FString(TEXT("T_Test")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceViewModelUnreadableTest, "AssetProvenance.UI.ViewModel.Unreadable", UE::AssetProvenanceUI::Tests::ViewModelDetail::TestFlags)
bool FProvenanceViewModelUnreadableTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI;

	Tests::FFakeProvenanceReader Reader;
	Reader.Parents = { INDEX_NONE };
	Reader.ActiveIndex = 0;

	const FProvenanceView View = Tests::ViewModelDetail::BuildView(Reader);
	if (TestEqual(TEXT("Versions"), View.Versions.Num(), 1))
	{
		TestFalse(TEXT("bIsReadable"), View.Versions[0].bIsReadable);
		TestEqual(TEXT("Heading"), View.Versions[0].Heading.ToString(), FString(TEXT("Manifest 1 could not be read.")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceViewModelGenerativeAIFlagTest, "AssetProvenance.UI.ViewModel.GenerativeAIFlag", UE::AssetProvenanceUI::Tests::ViewModelDetail::TestFlags)
bool FProvenanceViewModelGenerativeAIFlagTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI;

	Tests::FFakeProvenanceReader Reader;
	Reader.Parents = { INDEX_NONE, INDEX_NONE };
	Reader.ActiveIndex = 0;
	Reader.MakeAllReadable({ false });
	Reader.Manifests[1]->ActionIsByAI = { true };

	TestTrue(TEXT("bRecordsGenerativeAI"), Tests::ViewModelDetail::BuildView(Reader).bRecordsGenerativeAI);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceViewModelEmptyTest, "AssetProvenance.UI.ViewModel.Empty", UE::AssetProvenanceUI::Tests::ViewModelDetail::TestFlags)
bool FProvenanceViewModelEmptyTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI;

	Tests::FFakeProvenanceReader Reader;

	const FProvenanceView View = Tests::ViewModelDetail::BuildView(Reader);
	TestFalse(TEXT("bHasManifests"), View.bHasManifests);
	TestEqual(TEXT("Versions"), View.Versions.Num(), 0);
	TestEqual(TEXT("FromIngredients"), View.FromIngredients.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceViewModelActionKindTest, "AssetProvenance.UI.ViewModel.ActionKind", UE::AssetProvenanceUI::Tests::ViewModelDetail::TestFlags)
bool FProvenanceViewModelActionKindTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI::ProvenanceViewModelUtils;
	using UE::AssetProvenance::EProvenanceActionType;

	TestEqual(TEXT("Created"), GetActionKindText(EProvenanceActionType::Created).ToString(), FString(TEXT("Created")));
	TestEqual(TEXT("AssetPathChanged"), GetActionKindText(EProvenanceActionType::AssetPathChanged).ToString(), FString(TEXT("Asset path changed")));
	TestEqual(TEXT("EngineVersionChanged"), GetActionKindText(EProvenanceActionType::EngineVersionChanged).ToString(), FString(TEXT("Engine version changed")));
	TestEqual(TEXT("Unknown"), GetActionKindText(EProvenanceActionType::Unknown).ToString(), FString(TEXT("Other action")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceViewModelActionTypeCarriedTest, "AssetProvenance.UI.ViewModel.ActionTypeCarried", UE::AssetProvenanceUI::Tests::ViewModelDetail::TestFlags)
bool FProvenanceViewModelActionTypeCarriedTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI;

	Tests::FFakeProvenanceReader Reader;
	Reader.Parents = { INDEX_NONE };
	Reader.ActiveIndex = 0;
	Reader.MakeAllReadable({ false });

	const FProvenanceView View = Tests::ViewModelDetail::BuildView(Reader);
	if (TestEqual(TEXT("Versions"), View.Versions.Num(), 1) && TestEqual(TEXT("Actions"), View.Versions[0].Actions.Num(), 1))
	{
		TestEqual(TEXT("ActionType"), View.Versions[0].Actions[0].ActionType, UE::AssetProvenance::EProvenanceActionType::Unknown);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
