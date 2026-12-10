// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TextLayoutTestCommon.h"
#include "Framework/Text/SlateTextLayout.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FTextLayoutLayoutProperties, "Slate.Core.Text.TextLayout.LayoutProperties", EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)
	TSharedPtr<SBox> ParentWidget;
	TSharedPtr<FSlateTextLayout> SlateTextLayout;
END_DEFINE_SPEC(FTextLayoutLayoutProperties)

// Tests that FTextLayout correctly updates layout state when layout properties change.
void FTextLayoutLayoutProperties::Define()
{
	using namespace UE::SlateCore::Tests::Private;
	using FLineModel = FTextLayout::FLineModel;
	using FLineView  = FTextLayout::FLineView;

	BeforeEach([this]()
	{
		ParentWidget    = SNew(SBox);
		SlateTextLayout = FSlateTextLayout::Create(ParentWidget.Get(), FTextBlockStyle(), false /* bLazyViewGeneration */);
	});

	AfterEach([this]()
	{
		SlateTextLayout.Reset();
		ParentWidget.Reset();
	});

	// SetScale is a content-affecting operation unlike display-only operations (scroll,
	// margin): it changes text measurement and invalidates word-wrap, so the layout must
	// be fully discarded and regenerated via UpdateLayout.
	Describe("SetScale", [this]()
	{
		// SetScale must mark the layout dirty; after UpdateLayout the layout is clean
		// and all views are correctly positioned.
		It("Dirties", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			ResetTextLayout(*this, TextLayout);
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
				CreateBasicNewLineData(MakeShared<FString>(Text3)),
			});

			const float OldScale = TextLayout.GetScale();
			TextLayout.SetScale(OldScale * 2.f);
			TestTrue(TEXT("SetScale: layout must be dirty after a scale change"), TextLayout.IsLayoutDirty());

			TextLayout.UpdateLayout();
			TestFalse(TEXT("SetScale: layout must not be dirty after UpdateLayout"), TextLayout.IsLayoutDirty());
			EnsureAllLineViewsAreGenerated(*this, TextLayout);
		});

		// With word-wrap active, SetScale discards the wrapping cache and recomputes it
		// from scratch. The resulting layout must still be wrapped and fully valid.
		It("Rewraps", [this]()
		{
			FTextLayout& TextLayout = *SlateTextLayout;
			ResetTextLayout(*this, TextLayout);
			TextLayout.SetWrappingWidth(1.0f);
			TextLayout.UpdateLayout();
			TextLayout.AddLines({
				CreateBasicNewLineData(MakeShared<FString>(Text1)),
				CreateBasicNewLineData(MakeShared<FString>(Text2)),
			});

			int32 NumViewsForModel0Before = 0;
			for (const FLineView& V : TextLayout.GetLineViews())
			{
				if (V.ModelIndex == 0)
				{
					++NumViewsForModel0Before;
				}
			}
			if (!TestGreaterThan(TEXT("SetScale.Rewraps: expected wrapped views before scale change"), NumViewsForModel0Before, 1))
			{
				return;
			}

			const float OldScale = TextLayout.GetScale();
			TextLayout.SetScale(OldScale * 2.f);
			TestTrue(TEXT("SetScale.Rewraps: layout must be dirty after a scale change"), TextLayout.IsLayoutDirty());

			TextLayout.UpdateLayout();
			TestFalse(TEXT("SetScale.Rewraps: layout must not be dirty after UpdateLayout"), TextLayout.IsLayoutDirty());
			EnsureAllLineViewsAreGenerated(*this, TextLayout);

			int32 NumViewsForModel0After = 0;
			for (const FLineView& V : TextLayout.GetLineViews())
			{
				if (V.ModelIndex == 0)
				{
					++NumViewsForModel0After;
				}
			}
			TestGreaterThan(TEXT("SetScale.Rewraps: layout must still be wrapped after scale change"), NumViewsForModel0After, 1);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS