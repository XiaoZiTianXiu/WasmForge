// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_C2PA

#include "Dom/JsonObject.h"
#include "Provenance/Actions/ActionMetaDataC2PA.h"
#include "Provenance/Data/Generic/BaseActionData.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace UE::ProvenanceC2PA::Tests::ActionMetaDataDetail
{
static const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

static TSharedPtr<FJsonObject> ParseAction(const TCHAR* InJson)
{
	TSharedPtr<FJsonObject> Action;
	FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(InJson), Action);
	return Action;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FC2PAReadBaseSoftwareAgentObjectTest, "AssetProvenance.C2PA.ActionMetaData.SoftwareAgentObject", UE::ProvenanceC2PA::Tests::ActionMetaDataDetail::TestFlags)
bool FC2PAReadBaseSoftwareAgentObjectTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProvenanceC2PA;

	const TSharedPtr<FJsonObject> Action = Tests::ActionMetaDataDetail::ParseAction(
		TEXT("{\"action\":\"c2pa.created\",\"softwareAgent\":{\"name\":\"epic-genmedia: Gemini 3 Pro Image (GenMedia)\",\"version\":\"1\"}}"));
	if (!TestNotNull(TEXT("Action"), Action.Get()))
	{
		return false;
	}

	const UE::AssetProvenance::FBaseActionData Data = ActionMetaData::ReadBaseFromAction(*Action);
	TestEqual(TEXT("SoftwareAgent"), Data.SoftwareAgent, FString(TEXT("epic-genmedia: Gemini 3 Pro Image (GenMedia) 1")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FC2PAReadBaseSoftwareAgentStringTest, "AssetProvenance.C2PA.ActionMetaData.SoftwareAgentString", UE::ProvenanceC2PA::Tests::ActionMetaDataDetail::TestFlags)
bool FC2PAReadBaseSoftwareAgentStringTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProvenanceC2PA;

	const TSharedPtr<FJsonObject> Action = Tests::ActionMetaDataDetail::ParseAction(
		TEXT("{\"action\":\"c2pa.edited\",\"softwareAgent\":\"Photoshop 25.0\"}"));
	if (!TestNotNull(TEXT("Action"), Action.Get()))
	{
		return false;
	}

	TestEqual(TEXT("SoftwareAgent"), ActionMetaData::ReadBaseFromAction(*Action).SoftwareAgent, FString(TEXT("Photoshop 25.0")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FC2PAReadBaseParametersTest, "AssetProvenance.C2PA.ActionMetaData.Parameters", UE::ProvenanceC2PA::Tests::ActionMetaDataDetail::TestFlags)
bool FC2PAReadBaseParametersTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProvenanceC2PA;

	const TSharedPtr<FJsonObject> Action = Tests::ActionMetaDataDetail::ParseAction(TEXT("{\"action\":\"c2pa.created\",\"parameters\":{\"com.epicgames.unrealcanvas.prompt\":\"A chair on a white background.\",\"com.epicgames.unrealcanvas.seed\":42,\"com.epicgames.unrealcanvas.params\":{\"fast\":true},\"ingredients\":[{\"url\":\"self#jumbf=c2pa.assertions/c2pa.ingredient.v3\"}],\"ingredient\":{\"url\":\"self#jumbf=c2pa.assertions/c2pa.ingredient\"}}}"));
	if (!TestNotNull(TEXT("Action"), Action.Get()))
	{
		return false;
	}

	const UE::AssetProvenance::FBaseActionData Data = ActionMetaData::ReadBaseFromAction(*Action);
	if (TestEqual(TEXT("Parameter count (ingredient references left out)"), Data.Parameters.Num(), 3))
	{
		TestEqual(TEXT("Prompt key"), Data.Parameters[0].Key, FString(TEXT("com.epicgames.unrealcanvas.prompt")));
		TestEqual(TEXT("Prompt value"), Data.Parameters[0].Value, FString(TEXT("A chair on a white background.")));
		TestEqual(TEXT("Number value"), Data.Parameters[1].Value, FString(TEXT("42")));
		TestEqual(TEXT("Object value"), Data.Parameters[2].Value, FString(TEXT("{\"fast\":true}")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FC2PAReadBaseNoExtrasTest, "AssetProvenance.C2PA.ActionMetaData.NoExtras", UE::ProvenanceC2PA::Tests::ActionMetaDataDetail::TestFlags)
bool FC2PAReadBaseNoExtrasTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProvenanceC2PA;

	const TSharedPtr<FJsonObject> Action = Tests::ActionMetaDataDetail::ParseAction(TEXT("{\"action\":\"c2pa.opened\"}"));
	if (!TestNotNull(TEXT("Action"), Action.Get()))
	{
		return false;
	}

	const UE::AssetProvenance::FBaseActionData Data = ActionMetaData::ReadBaseFromAction(*Action);
	TestTrue(TEXT("SoftwareAgent empty"), Data.SoftwareAgent.IsEmpty());
	TestEqual(TEXT("Parameters"), Data.Parameters.Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_C2PA
