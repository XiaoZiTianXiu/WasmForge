// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/DslFormatter.h"

namespace GraphDslTest
{
	// Default flags applied to every spec in this plugin.
	const auto Flags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;

	// Parses Source and reports a test failure on error.
	inline TArray<UE::GraphDsl::FDslForm> ParseOk(FStringView Source)
	{
		TValueOrError<TArray<UE::GraphDsl::FDslForm>, UE::GraphDsl::FDslParseError> Result =
			UE::GraphDsl::FDslParser::Parse(Source);
		if (Result.HasError())
		{
			return TArray<UE::GraphDsl::FDslForm>();
		}
		return Result.StealValue();
	}

	// Parses and formats Source.
	inline FString Reformat(FStringView Source)
	{
		return UE::GraphDsl::FDslFormatter::Format(ParseOk(Source));
	}
}  // namespace GraphDslTest

#endif  // WITH_DEV_AUTOMATION_TESTS
