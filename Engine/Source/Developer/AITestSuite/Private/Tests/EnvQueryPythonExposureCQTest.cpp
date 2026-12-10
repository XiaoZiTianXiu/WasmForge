// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Guards the Python export of EQS authoring types. PythonType meta exports a class and all of its subclasses (or an enum) to
// Python without adding Blueprint exposure, so every generator, test and data provider gets an unreal.* type, and the enums
// used by test settings convert through get_editor_property / set_editor_property.

// AITestSuite is PrecompileForTargets.Any, so this file also builds into targets that have no CQTest.
#if WITH_AITESTSUITE_CQTEST

#include "CQTest.h"

#include "DataProviders/AIDataProvider.h"
#include "EnvironmentQuery/EnvQueryNode.h"
#include "EnvironmentQuery/EnvQueryTest.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "EnvironmentQuery/Generators/EnvQueryGenerator_ProjectedPoints.h"

// WITH_AUTOMATION_TESTS is defined by Misc/AutomationTest.h, which CQTest.h pulls in, so this test cannot
// be hoisted above the includes.
#if WITH_AUTOMATION_TESTS && WITH_METADATA

TEST_CLASS(FEnvQueryPythonExposureCQTest, "System.AI.EQS.PythonExposure")
{
	TEST_METHOD(BaseClasses_AreMarkedPythonType_NotBlueprintType)
	{
		for (const UClass* Class : { UEnvQueryNode::StaticClass(), UAIDataProvider::StaticClass() })
		{
			ASSERT_THAT(IsTrue(Class->HasMetaData(TEXT("PythonType")), FString::Printf(TEXT("%s is not PythonType"), *Class->GetName())));
			ASSERT_THAT(IsFalse(Class->GetBoolMetaData(TEXT("BlueprintType")), FString::Printf(TEXT("%s is BlueprintType"), *Class->GetName())));
		}
	}

	TEST_METHOD(TestSettingEnums_AreMarkedPythonType)
	{
		const UEnum* Enums[] = {
			StaticEnum<EEnvTestPurpose::Type>(), StaticEnum<EEnvTestFilterType::Type>(), StaticEnum<EEnvTestScoreEquation::Type>(),
			StaticEnum<EEnvQueryTestClamping::Type>(), StaticEnum<EEnvTestFilterOperator::Type>(), StaticEnum<EEnvTestScoreOperator::Type>(),
			StaticEnum<EEQSNormalizationType>(), StaticEnum<EEnvQueryPointSpacingMethod>() };
		for (const UEnum* Enum : Enums)
		{
			ASSERT_THAT(IsNotNull(Enum));
			ASSERT_THAT(IsTrue(Enum->HasMetaData(TEXT("PythonType")), FString::Printf(TEXT("%s is not PythonType"), *Enum->GetName())));
			ASSERT_THAT(IsFalse(Enum->HasMetaData(TEXT("BlueprintType")), FString::Printf(TEXT("%s is BlueprintType"), *Enum->GetName())));
		}
	}
};

#endif // WITH_AUTOMATION_TESTS && WITH_METADATA
#endif // WITH_AITESTSUITE_CQTEST
