// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationTestTypes.h"
#include "NavigationData.h"

#define LOCTEXT_NAMESPACE "NavigationTest"

namespace FNavigationPathObserverTest
{

//----------------------------------------------------------------------//
// FNavigationPath: observer delegate fires on Invalidate()
//----------------------------------------------------------------------//
struct FPath_ObserverNotification : FNavigationTestBase
{
	virtual bool InstantTest() override
	{
		FNavigationPath Path;
		Path.GetPathPoints().Add(FNavPathPoint(FVector(0.f, 0.f, 0.f)));
		Path.GetPathPoints().Add(FNavPathPoint(FVector(100.f, 0.f, 0.f)));
		Path.MarkReady();

		bool bObserverCalled = false;
		ENavPathEvent::Type ReceivedEvent = ENavPathEvent::Cleared;

		FDelegateHandle Handle = Path.AddObserver(
			FNavigationPath::FPathObserverDelegate::FDelegate::CreateLambda(
				[&bObserverCalled, &ReceivedEvent](FNavigationPath* InPath, ENavPathEvent::Type Event)
				{
					bObserverCalled = true;
					ReceivedEvent = Event;
				}));

		AITEST_TRUE("Observer handle should be valid", Handle.IsValid());

		AITEST_FALSE("Observer should not be called before invalidation",
			bObserverCalled);

		Path.Invalidate();

		AITEST_TRUE("Observer should be called after Invalidate()",
			bObserverCalled);

		AITEST_EQUAL("Observer should receive Invalidated event",
			static_cast<int32>(ReceivedEvent),
			static_cast<int32>(ENavPathEvent::Invalidated));

		return true;
	}
};
IMPLEMENT_AI_INSTANT_TEST(FPath_ObserverNotification, "System.Navigation.Path.ObserverNotification");

} // namespace FNavigationPathObserverTest

#undef LOCTEXT_NAMESPACE
