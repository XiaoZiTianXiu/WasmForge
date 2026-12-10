// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "StatsToolset.h"

BEGIN_DEFINE_SPEC(FStatsFrameTreeResultSchemaSpec,
	"AIAssistant.Toolsets.PerfToolset.StatsFrameTreeResultSchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TSharedPtr<FJsonObject> SubObject(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		const TSharedPtr<FJsonObject>* Out = nullptr;
		return (Obj.IsValid() && Obj->TryGetObjectField(Field, Out)) ? *Out : nullptr;
	}

	TArray<FString> RequiredFields(const TSharedPtr<FJsonObject>& Obj)
	{
		TArray<FString> Out;
		if (Obj.IsValid()) Obj->TryGetStringArrayField(TEXT("required"), Out);
		return Out;
	}

	TSharedPtr<FJsonObject> NodeSchema()
	{
		TSharedRef<FJsonObject> Schema = GetDefault<UStatsFrameTreeResult>()->MakeJsonSchema();
		return SubObject(Schema, TEXT("items"));
	}

END_DEFINE_SPEC(FStatsFrameTreeResultSchemaSpec)

void FStatsFrameTreeResultSchemaSpec::Define()
{
	It("requires Name, InclusiveMs and ExclusiveMs", [this]()
	{
		TArray<FString> Required = RequiredFields(NodeSchema());
		TestTrue(TEXT("requires Name"), Required.Contains(TEXT("Name")));
		TestTrue(TEXT("requires InclusiveMs"), Required.Contains(TEXT("InclusiveMs")));
		TestTrue(TEXT("requires ExclusiveMs"), Required.Contains(TEXT("ExclusiveMs")));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
