// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasFrameTime.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"

/** The web player's frame rules (frameTime.ts), so a frame number reads the same in both. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFrameTimeTest, "UnrealCanvas.FrameTime", UnrealCanvasTest::Flags)

bool FUnrealCanvasFrameTimeTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasFrameTime;

	TestEqual(TEXT("the frame a time shows is the one it is inside"), TimeToFrame(10.6 / 24.0, 24.0), 10);
	TestEqual(TEXT("a timestamp a hair before a boundary counts as the next frame"),
		TimeToFrame(11.0 / 24.0 - 0.0004, 24.0), 11);
	TestEqual(TEXT("no frame rate, frame 0"), TimeToFrame(5.0, 0.0), 0);

	TestEqual(TEXT("a step seeks to the middle of its frame"), FrameToTime(10, 24.0), 10.5 / 24.0);
	TestEqual(TEXT("and lands back on it"), TimeToFrame(FrameToTime(240, 24.0), 24.0), 240);

	TestEqual(TEXT("a 20 s clip at 24 fps has 480 frames"), FrameCountFor(20.0, 24.0), 480);
	TestEqual(TEXT("steps stop at the last frame"), ClampFrame(480, 480), 479);
	TestEqual(TEXT("and at the first"), ClampFrame(-1, 480), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
