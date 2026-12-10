// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Gesture/MarkingMenuGestureRecognizer.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"

namespace UE::MarkingMenus::Private
{

FMarkingMenuGestureRecognizer MakeStartedRecognizer()
{
	FMarkingMenuGestureSettings Settings;
	Settings.PopupDelaySeconds = 0.2;
	Settings.DeadZone = 8.0f;
	Settings.SelectionRadius = 24.0f;

	FMarkingMenuGestureRecognizer Recognizer;
	Recognizer.Begin(FVector2f::ZeroVector, 0.0, Settings);
	return Recognizer;
}

bool IsSlot(const TOptional<EMarkingMenuSlot>& InSlot, EMarkingMenuSlot InExpected)
{
	return InSlot.IsSet() && InSlot.GetValue() == InExpected;
}

} // namespace UE::MarkingMenus::Private

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGestureStartsPendingTest, "Editor.MarkingMenus.Gesture.StartsPending", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGestureStartsPendingTest::RunTest(const FString& Parameters)
{
	const FMarkingMenuGestureRecognizer Recognizer = UE::MarkingMenus::Private::MakeStartedRecognizer();

	TestTrue(TEXT("Mode is Pending"), Recognizer.GetMode() == EMarkingMenuGestureMode::Pending);
	TestFalse(TEXT("Has not left the dead zone"), Recognizer.HasLeftDeadZone());
	TestFalse(TEXT("No slot is highlighted"), Recognizer.GetHighlightedSlot().IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGestureBeginVisualStartsVisualTest, "Editor.MarkingMenus.Gesture.BeginVisualStartsVisual", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGestureBeginVisualStartsVisualTest::RunTest(const FString& Parameters)
{
	FMarkingMenuGestureRecognizer Recognizer;
	Recognizer.Begin(FVector2f::ZeroVector, 0.0, FMarkingMenuGestureSettings(), true);
	TestTrue(TEXT("Visual at once"), Recognizer.GetMode() == EMarkingMenuGestureMode::Visual);

	Recognizer.Begin(FVector2f::ZeroVector, 0.0, FMarkingMenuGestureSettings(), false);
	TestTrue(TEXT("Pending without the flag"), Recognizer.GetMode() == EMarkingMenuGestureMode::Pending);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGestureSmallMoveStaysPendingTest, "Editor.MarkingMenus.Gesture.SmallMoveStaysPending", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGestureSmallMoveStaysPendingTest::RunTest(const FString& Parameters)
{
	FMarkingMenuGestureRecognizer Recognizer = UE::MarkingMenus::Private::MakeStartedRecognizer();
	Recognizer.Update(FVector2f(5.0f, 0.0f), 0.05);

	TestTrue(TEXT("Mode is Pending"), Recognizer.GetMode() == EMarkingMenuGestureMode::Pending);
	TestFalse(TEXT("Has not left the dead zone"), Recognizer.HasLeftDeadZone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGestureFlickEntersMarkingTest, "Editor.MarkingMenus.Gesture.FlickEntersMarking", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGestureFlickEntersMarkingTest::RunTest(const FString& Parameters)
{
	FMarkingMenuGestureRecognizer Recognizer = UE::MarkingMenus::Private::MakeStartedRecognizer();
	Recognizer.Update(FVector2f(0.0f, -30.0f), 0.1);

	TestTrue(TEXT("Mode is Marking"), Recognizer.GetMode() == EMarkingMenuGestureMode::Marking);
	TestTrue(TEXT("N is highlighted"), UE::MarkingMenus::Private::IsSlot(Recognizer.GetHighlightedSlot(), EMarkingMenuSlot::N));
	TestTrue(TEXT("Has left the dead zone"), Recognizer.HasLeftDeadZone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGestureHoldEntersVisualTest, "Editor.MarkingMenus.Gesture.HoldEntersVisual", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGestureHoldEntersVisualTest::RunTest(const FString& Parameters)
{
	FMarkingMenuGestureRecognizer Recognizer = UE::MarkingMenus::Private::MakeStartedRecognizer();
	Recognizer.Tick(0.2);

	TestTrue(TEXT("Mode is Visual"), Recognizer.GetMode() == EMarkingMenuGestureMode::Visual);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGestureSlowMoveAfterDelayIsVisualTest, "Editor.MarkingMenus.Gesture.SlowMoveAfterDelayIsVisual", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGestureSlowMoveAfterDelayIsVisualTest::RunTest(const FString& Parameters)
{
	FMarkingMenuGestureRecognizer Recognizer = UE::MarkingMenus::Private::MakeStartedRecognizer();
	Recognizer.Tick(0.25);
	Recognizer.Update(FVector2f(0.0f, -30.0f), 0.3);

	TestTrue(TEXT("Mode is Visual, not Marking"), Recognizer.GetMode() == EMarkingMenuGestureMode::Visual);
	TestTrue(TEXT("N is highlighted"), UE::MarkingMenus::Private::IsSlot(Recognizer.GetHighlightedSlot(), EMarkingMenuSlot::N));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGesturePauseInMarkingEntersVisualTest, "Editor.MarkingMenus.Gesture.PauseInMarkingEntersVisual", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGesturePauseInMarkingEntersVisualTest::RunTest(const FString& Parameters)
{
	FMarkingMenuGestureRecognizer Recognizer = UE::MarkingMenus::Private::MakeStartedRecognizer();
	Recognizer.Update(FVector2f(0.0f, -30.0f), 0.1);
	TestTrue(TEXT("Mode is Marking after the flick"), Recognizer.GetMode() == EMarkingMenuGestureMode::Marking);

	Recognizer.Update(FVector2f(0.0f, -32.0f), 0.2);
	TestTrue(TEXT("Small jitter keeps Marking"), Recognizer.GetMode() == EMarkingMenuGestureMode::Marking);

	Recognizer.Tick(0.31);
	TestTrue(TEXT("Pause promotes to Visual"), Recognizer.GetMode() == EMarkingMenuGestureMode::Visual);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGestureContinuousMarkingStaysMarkingTest, "Editor.MarkingMenus.Gesture.ContinuousMarkingStaysMarking", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGestureContinuousMarkingStaysMarkingTest::RunTest(const FString& Parameters)
{
	FMarkingMenuGestureRecognizer Recognizer = UE::MarkingMenus::Private::MakeStartedRecognizer();

	for (int32 Step = 1; Step <= 10; ++Step)
	{
		Recognizer.Update(FVector2f(0.0f, -10.0f * Step), 0.05 * Step);
		if (Step >= 3)
		{
			TestTrue(TEXT("Mode stays Marking while moving"), Recognizer.GetMode() == EMarkingMenuGestureMode::Marking);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuGestureReturnToCenterClearsHighlightTest, "Editor.MarkingMenus.Gesture.ReturnToCenterClearsHighlight", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuGestureReturnToCenterClearsHighlightTest::RunTest(const FString& Parameters)
{
	FMarkingMenuGestureRecognizer Recognizer = UE::MarkingMenus::Private::MakeStartedRecognizer();
	Recognizer.Update(FVector2f(0.0f, -30.0f), 0.1);
	Recognizer.Update(FVector2f(0.0f, -5.0f), 0.15);

	TestFalse(TEXT("No slot is highlighted"), Recognizer.GetHighlightedSlot().IsSet());
	TestTrue(TEXT("Dead zone exit is sticky"), Recognizer.HasLeftDeadZone());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

