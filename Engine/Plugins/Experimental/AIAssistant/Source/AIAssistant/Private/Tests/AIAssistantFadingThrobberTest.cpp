// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantFadingThrobber.h"
#include "Misc/AutomationTest.h"

#include "AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

// SAIAssistantFadingThrobber reports Radius * 2 as its desired size, and OnPaint derives the
// ring from (LocalSize - PieceImage->ImageSize) / 2. The two are coupled, so the desired size
// is what actually controls how open the middle of the ring looks.
BEGIN_DEFINE_SPEC(FAIAssistantFadingThrobberSpec, "AIAssistant.Assistant.FadingThrobber", AIAssistantTest::Flags)
	TSharedPtr<SAIAssistantFadingThrobber> Throbber;
END_DEFINE_SPEC(FAIAssistantFadingThrobberSpec)

void FAIAssistantFadingThrobberSpec::Define()
{
	AfterEach([this]()
	{
		Throbber.Reset();
	});

	It(TEXT("sizes itself to twice the radius"), [this]()
	{
		SAssignNew(Throbber, SAIAssistantFadingThrobber).Radius(10.0f);
		TestEqual(TEXT("desired size"), Throbber->ComputeDesiredSize(1.0f), FVector2D(20.0, 20.0));
	});

	It(TEXT("tracks a changed radius"), [this]()
	{
		SAssignNew(Throbber, SAIAssistantFadingThrobber).Radius(6.0f);
		TestEqual(TEXT("desired size"), Throbber->ComputeDesiredSize(1.0f), FVector2D(12.0, 12.0));
	});

	It(TEXT("uses the default radius when none is given"), [this]()
	{
		SAssignNew(Throbber, SAIAssistantFadingThrobber);
		TestEqual(TEXT("desired size"), Throbber->ComputeDesiredSize(1.0f), FVector2D(16.0, 16.0));
	});

	It(TEXT("stays volatile while the fade plays"), [this]()
	{
		// A ring that isn't volatile gets drawn once and reused, so the dots stop moving.
		// The curve's active timer keeps frames coming but doesn't make us redraw.
		SAssignNew(Throbber, SAIAssistantFadingThrobber);
		TestTrue(TEXT("volatile"), Throbber->ComputeVolatility());
	});

	It(TEXT("clamps a zero piece count to one"), [this]()
	{
		// Unclamped, OnPaint divides by zero working out the angle between pieces and
		// then skips the loop entirely, drawing nothing.
		SAssignNew(Throbber, SAIAssistantFadingThrobber).NumPieces(0);
		TestEqual(TEXT("piece count"), Throbber->GetNumPieces(), 1);
	});

	It(TEXT("keeps a piece count above the minimum"), [this]()
	{
		SAssignNew(Throbber, SAIAssistantFadingThrobber).NumPieces(8);
		TestEqual(TEXT("piece count"), Throbber->GetNumPieces(), 8);
	});
}

#endif
