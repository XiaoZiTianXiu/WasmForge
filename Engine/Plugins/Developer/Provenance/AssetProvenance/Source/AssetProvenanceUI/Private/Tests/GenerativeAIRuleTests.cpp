// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Provenance/Utils/GenerativeAIAssetUtils.h"
#include "Tests/FakeProvenanceReaders.h"

namespace UE::AssetProvenanceUI::Tests::GenerativeAIDetail
{
static const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

static TSharedRef<FFakeGenericManifestReader> MakeManifest(const TArray<bool>& InActionIsByAI)
{
	TSharedRef<FFakeGenericManifestReader> Manifest = MakeShared<FFakeGenericManifestReader>();
	Manifest->ActionIsByAI = InActionIsByAI;
	return Manifest;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceGenerativeAINoneByAITest, "AssetProvenance.UI.GenerativeAI.NoneByAI", UE::AssetProvenanceUI::Tests::GenerativeAIDetail::TestFlags)
bool FProvenanceGenerativeAINoneByAITest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI::Tests;

	FFakeProvenanceReader Reader;
	Reader.Parents = { INDEX_NONE, INDEX_NONE };
	Reader.ActiveIndex = 0;
	Reader.Manifests.Add(0, GenerativeAIDetail::MakeManifest({ false }));
	Reader.Manifests.Add(1, GenerativeAIDetail::MakeManifest({}));

	TestFalse(TEXT("RecordsGenerativeAI"), UE::AssetProvenance::GenerativeAIAssetUtils::RecordsGenerativeAI(Reader));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceGenerativeAIIngredientManifestTest, "AssetProvenance.UI.GenerativeAI.IngredientManifestByAI", UE::AssetProvenanceUI::Tests::GenerativeAIDetail::TestFlags)
bool FProvenanceGenerativeAIIngredientManifestTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI::Tests;

	FFakeProvenanceReader Reader;
	Reader.Parents = { INDEX_NONE, INDEX_NONE };
	Reader.ActiveIndex = 0;
	Reader.Manifests.Add(0, GenerativeAIDetail::MakeManifest({ false }));
	Reader.Manifests.Add(1, GenerativeAIDetail::MakeManifest({ true }));

	TestTrue(TEXT("RecordsGenerativeAI"), UE::AssetProvenance::GenerativeAIAssetUtils::RecordsGenerativeAI(Reader));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProvenanceGenerativeAIUnreadableSkippedTest, "AssetProvenance.UI.GenerativeAI.UnreadableManifestSkipped", UE::AssetProvenanceUI::Tests::GenerativeAIDetail::TestFlags)
bool FProvenanceGenerativeAIUnreadableSkippedTest::RunTest(const FString& Parameters)
{
	using namespace UE::AssetProvenanceUI::Tests;

	FFakeProvenanceReader Reader;
	Reader.Parents = { INDEX_NONE, INDEX_NONE };
	Reader.ActiveIndex = 0;
	Reader.Manifests.Add(1, GenerativeAIDetail::MakeManifest({ true }));

	TestTrue(TEXT("RecordsGenerativeAI"), UE::AssetProvenance::GenerativeAIAssetUtils::RecordsGenerativeAI(Reader));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
