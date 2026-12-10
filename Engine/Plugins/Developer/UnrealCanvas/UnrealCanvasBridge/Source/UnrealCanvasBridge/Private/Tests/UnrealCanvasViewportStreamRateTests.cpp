// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "UnrealCanvasBridgeTools.h"
#include "UnrealCanvasViewportStreamer.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportStreamRateAverage,
	"UnrealCanvas.ViewportStream.Rate.AverageFrameMs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportStreamRateAverage::RunTest(const FString& Parameters)
{
	using UE::UnrealCanvasBridge::ViewportStream::NextAverageFrameMs;

	TestEqual(TEXT("the first frame starts the average"), NextAverageFrameMs(0.0, 16.0), 16.0);
	TestEqual(TEXT("then a tenth of each frame counts"), NextAverageFrameMs(20.0, 10.0), 19.0);
	double Average = 33.3;
	for (int32 Frame = 0; Frame < 100; ++Frame)
	{
		Average = NextAverageFrameMs(Average, 16.7);
	}
	TestTrue(TEXT("and a steady rate is reached within a second or two"), FMath::IsNearlyEqual(Average, 16.7, 0.01));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportStreamRateTool,
	"UnrealCanvas.ViewportStream.Rate.Tool",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportStreamRateTool::RunTest(const FString& Parameters)
{
	if (FUnrealCanvasViewportStreamer::Get().IsStreaming())
	{
		AddInfo(TEXT("A viewport stream is running in this editor; the refusals are not checked."));
		return true;
	}
	const auto Run = [](const FString& Text)
	{
		TSharedPtr<FJsonObject> Params;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Params);
		FUnrealCanvasSetViewportStreamFpsTool Tool;
		bool bError = false;
		Tool.Run(Params).JsonObject->TryGetBoolField(TEXT("isError"), bError);
		return bError;
	};
	TestTrue(TEXT("a rate is required"), Run(TEXT("{}")));
	TestTrue(TEXT("of at least 1"), Run(TEXT("{\"fps\": 0}")));
	TestTrue(TEXT("and with no stream running there is nothing to change"), Run(TEXT("{\"fps\": 4}")));
	TestFalse(TEXT("SetFrameRate says so too"), FUnrealCanvasViewportStreamer::Get().SetFrameRate(4));
	return true;
}

#endif // WITH_AUTOMATION_TESTS
