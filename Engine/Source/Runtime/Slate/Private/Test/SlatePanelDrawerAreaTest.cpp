// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Docking/SPanelDrawerArea.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/Geometry.h"
#include "Misc/Optional.h"
#include "Widgets/Layout/SBox.h"

namespace UE::Slate::Test::PanelDrawerArea
{
	/** Arranges the widgets under Parent and returns the geometry Target receives, or an unset value when no widget under Parent is Target. */
	TOptional<FGeometry> FindArrangedGeometry(const TSharedRef<SWidget>& Parent, const FGeometry& ParentGeometry, const TSharedRef<SWidget>& Target)
	{
		FArrangedChildren ArrangedChildren(EVisibility::Visible);
		Parent->ArrangeChildren(ParentGeometry, ArrangedChildren);
		for (int32 ChildIndex = 0; ChildIndex < ArrangedChildren.Num(); ++ChildIndex)
		{
			const FArrangedWidget& Child = ArrangedChildren[ChildIndex];
			if (Child.Widget == Target)
			{
				return Child.Geometry;
			}
			if (TOptional<FGeometry> Found = FindArrangedGeometry(Child.Widget, Child.Geometry, Target))
			{
				return Found;
			}
		}
		return {};
	}
}

// The main content keeps the width of the area when the drawer starts to open with a saved main content coefficient of 0.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlatePanelDrawerAreaOpenWithZeroMainContentCoefficientTest, "Slate.Docking.PanelDrawerArea.OpenWithZeroMainContentCoefficient", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSlatePanelDrawerAreaOpenWithZeroMainContentCoefficientTest::RunTest(const FString& Parameters)
{
	using namespace UE::Slate::Private;
	using namespace UE::Slate::Test::PanelDrawerArea;

	const TSharedRef<SWidget> MainContent = SNew(SBox);
	const TSharedRef<SPanelDrawerArea> Area = SNew(SPanelDrawerArea, MainContent);

	// A user who drags the drawer over all of the main content saves a main content coefficient of 0.
	const TSharedRef<FPanelDrawerData> Data = MakeShared<FPanelDrawerData>();
	Data->Size.MainContentCoefficient = 0.f;
	Data->Size.PanelDrawerCoefficient = 1.f;
	Area->OpenPanel(/*bWithAnimation*/ true, Data);

	const FVector2f AreaSize(800.f, 600.f);
	Area->SlatePrepass(1.f);
	const TOptional<FGeometry> MainContentGeometry = FindArrangedGeometry(Area, FGeometry::MakeRoot(AreaSize, FSlateLayoutTransform()), MainContent);
	if (!TestTrue(TEXT("The main content is arranged"), MainContentGeometry.IsSet()))
	{
		return false;
	}
	TestEqual(TEXT("Width of the main content"), MainContentGeometry->GetLocalSize().X, AreaSize.X);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
