// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "UnrealCanvasViewportStreamer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportSizingNextWindowExtent,
	"UnrealCanvas.ViewportStream.Sizing.NextWindowExtent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportSizingNextWindowExtent::RunTest(const FString& Parameters)
{
	using UE::UnrealCanvasBridge::ViewportStream::NextWindowExtent;

	TestEqual(TEXT("with nothing measured yet, the window grows one for one"), NextWindowExtent(1280, 1322, 900, 0, 0), 1702);
	TestEqual(TEXT("and shrinks one for one"), NextWindowExtent(512, 1322, 900, 0, 0), 934);
	TestEqual(TEXT("a viewport that got half of the last growth needs twice the missing size"),
		NextWindowExtent(700, 1200, 600, 1000, 500), 1400);
	TestEqual(TEXT("a resize that has not reached the viewport yet counts as one for one"),
		NextWindowExtent(700, 1200, 600, 1000, 600), 1300);
	TestEqual(TEXT("a viewport that grew more than the window counts as one for one"),
		NextWindowExtent(700, 1200, 650, 1100, 500), 1250);
	TestEqual(TEXT("a viewport already at the size leaves the window as it is"), NextWindowExtent(720, 900, 720, 800, 650), 900);
	TestEqual(TEXT("the window never grows past the largest extent"), NextWindowExtent(100000, 1000, 800, 0, 0), 16384);
	TestEqual(TEXT("nor shrinks below the smallest"), NextWindowExtent(10, 500, 900, 0, 0), 64);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
