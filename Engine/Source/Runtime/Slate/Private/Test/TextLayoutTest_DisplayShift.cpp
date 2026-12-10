// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TextLayoutTestCommon.h"
#include "Framework/Text/SlateTextLayout.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FTextLayoutDisplayShift, "Slate.Core.Text.TextLayout.DisplayShift", EAutomationTestFlags::EngineFilter | EAutomationTestFlags_ApplicationContextMask)
	TSharedPtr<SBox> ParentWidget;
	TSharedPtr<FSlateTextLayout> SlateGreedyTextLayout;
	TSharedPtr<FSlateTextLayout> SlateLazyTextLayout;

	struct FBlockSnapshot { int32 ModelIndex; float Y; };

	TArray<FBlockSnapshot> SnapshotBlocks(const TArray<FTextLayout::FLineView>& Views);
	TArray<float> SnapshotModelOffsets(const TArray<FTextLayout::FLineModel>& Models);
	void TestBlocksUnchanged(const TArray<FBlockSnapshot>& Before, const TArray<FBlockSnapshot>& After);
	void TestModelOffsetsUnchanged(const TArray<FTextLayout::FLineModel>& Models, const TArray<float>& Before);
END_DEFINE_SPEC(FTextLayoutDisplayShift)

// Tests that display-only operations (scroll, margin change) do not move the logical
// positions of text content - only the visible window shifts.
void FTextLayoutDisplayShift::Define()
{
	using namespace UE::SlateCore::Tests::Private;
	using FLineView = FTextLayout::FLineView;

	BeforeEach([this]()
	{
		ParentWidget          = SNew(SBox);
		SlateGreedyTextLayout = FSlateTextLayout::Create(ParentWidget.Get(), FTextBlockStyle(), false /* bLazyViewGeneration */);
		SlateLazyTextLayout   = FSlateTextLayout::Create(ParentWidget.Get(), FTextBlockStyle(), true  /* bLazyViewGeneration */);
	});

	AfterEach([this]()
	{
		SlateGreedyTextLayout.Reset();
		SlateLazyTextLayout.Reset();
		ParentWidget.Reset();
	});

	// Scrolling and margin changes are display-only: content positions must remain fixed,
	// only the visible window shifts. Greedy also verifies block positions; lazy verifies
	// model offsets only since views are not generated until iteration.
	Describe("DisplayOnly", [this]()
	{
		BeforeEach([this]()
		{
			for (FSlateTextLayout* Layout : { SlateGreedyTextLayout.Get(), SlateLazyTextLayout.Get() })
			{
				ResetTextLayout(*this, *Layout);
				Layout->SetWrappingWidth(1.0f);
				Layout->UpdateLayout();
				Layout->AddLines({
					CreateBasicNewLineData(MakeShared<FString>(Text1)),
					CreateBasicNewLineData(MakeShared<FString>(Text2)),
				});
			}
		});

		auto RunCheck = [this](FSlateTextLayout& Layout, TFunction<void(FTextLayout&)> Operation)
		{
			const TArray<float> OffsetsBefore = SnapshotModelOffsets(Layout.GetLineModels());
			Operation(Layout);
			TestFalse(TEXT("Layout must not be dirty after a display-only operation"), Layout.IsLayoutDirty());
			TestModelOffsetsUnchanged(Layout.GetLineModels(), OffsetsBefore);
			EnsureLineViewOffsetsMatch(*this, Layout);
		};

		auto VerifyWrapped = [this]() -> bool
		{
			int32 NumViewsForModel0 = 0, NumViewsForModel1 = 0;
			for (const FLineView& V : SlateGreedyTextLayout->GetLineViews())
			{
				if (V.ModelIndex == 0)
				{
					++NumViewsForModel0;
				}
				else if (V.ModelIndex == 1)
				{
					++NumViewsForModel1;
				}
			}
			return TestGreaterThan(TEXT("Expected >1 views for model 0 with wrapping"), NumViewsForModel0, 1)
				&& TestGreaterThan(TEXT("Expected >1 views for model 1 with wrapping"), NumViewsForModel1, 1);
		};

		// Scrolling shifts the visible region but must not alter content-space positions.
		Describe("Scroll", [this, RunCheck, VerifyWrapped]()
		{
			auto DoScroll = [](FTextLayout& T)
			{
				T.SetVisibleSize(DefaultViewSize);
				T.SetScaledScrollOffset(FVector2f(0.f, 50.f));
			};

			// Verifies that neither block positions nor model offsets change after scrolling.
			It("Greedy", [this, RunCheck, VerifyWrapped, DoScroll]()
			{
				if (!VerifyWrapped())
				{
					return;
				}
				const TArray<FBlockSnapshot> BlocksBefore = SnapshotBlocks(SlateGreedyTextLayout->GetLineViews());
				const int32 NumViewsBefore = SlateGreedyTextLayout->GetLineViews().Num();
				RunCheck(*SlateGreedyTextLayout, DoScroll);
				TestEqual(TEXT("LineView count must not change after a display-only operation"), SlateGreedyTextLayout->GetLineViews().Num(), NumViewsBefore);
				TestBlocksUnchanged(BlocksBefore, SnapshotBlocks(SlateGreedyTextLayout->GetLineViews()));
			});

			// Verifies that model offsets do not change after scrolling (no views generated yet).
			It("Lazy", [this, RunCheck, DoScroll]()
			{
				RunCheck(*SlateLazyTextLayout, DoScroll);
			});
		});

		// Margin changes split into vertical-only (never affects wrapping) and horizontal
		// (affects GetWrappingDrawWidth when wrapping is active). Each variant covers both
		// layout modes and, for horizontal, both wrap states.
		Describe("MarginChange", [this, RunCheck, VerifyWrapped]()
		{
			// Vertical-only margin changes never affect GetWrappingDrawWidth or block positions,
			// regardless of layout mode or whether wrapping is active.
			Describe("VerticalOnly", [this, RunCheck, VerifyWrapped]()
			{
				auto DoOp = [](FTextLayout& T)
				{
					const FMargin M = T.GetMargin();
					T.SetMargin(FMargin(M.Left, M.Top + 15.f, M.Right, M.Bottom + 3.f));
				};

				It("Greedy", [this, RunCheck, VerifyWrapped, DoOp]()
				{
					if (!VerifyWrapped())
					{
						return;
					}
					const TArray<FBlockSnapshot> BlocksBefore = SnapshotBlocks(SlateGreedyTextLayout->GetLineViews());
					const int32 NumViewsBefore = SlateGreedyTextLayout->GetLineViews().Num();
					RunCheck(*SlateGreedyTextLayout, DoOp);
					TestEqual(TEXT("LineView count must not change after a display-only operation"), SlateGreedyTextLayout->GetLineViews().Num(), NumViewsBefore);
					TestBlocksUnchanged(BlocksBefore, SnapshotBlocks(SlateGreedyTextLayout->GetLineViews()));
				});

				It("Lazy", [this, RunCheck, DoOp]()
				{
					RunCheck(*SlateLazyTextLayout, DoOp);
				});
			});

			Describe("Horizontal", [this, RunCheck, VerifyWrapped]()
			{
				// Without wrapping, horizontal margin changes only affect render-time justification
				// offsets and must not dirty the layout in either layout mode.
				Describe("NoWrap", [this, RunCheck]()
				{
					BeforeEach([this]()
					{
						for (FSlateTextLayout* Layout : { SlateGreedyTextLayout.Get(), SlateLazyTextLayout.Get() })
						{
							Layout->SetWrappingWidth(0.f);
							Layout->UpdateLayout();
						}
					});

					Describe("Increase", [this, RunCheck]()
					{
						auto DoOp = [](FTextLayout& T)
						{
							const FMargin M = T.GetMargin();
							T.SetMargin(FMargin(M.Left + 5.f, M.Top, M.Right + 7.f, M.Bottom));
						};

						It("Greedy", [this, RunCheck, DoOp]()
						{
							const TArray<FBlockSnapshot> BlocksBefore = SnapshotBlocks(SlateGreedyTextLayout->GetLineViews());
							const int32 NumViewsBefore = SlateGreedyTextLayout->GetLineViews().Num();
							RunCheck(*SlateGreedyTextLayout, DoOp);
							TestEqual(TEXT("LineView count must not change after a display-only operation"), SlateGreedyTextLayout->GetLineViews().Num(), NumViewsBefore);
							TestBlocksUnchanged(BlocksBefore, SnapshotBlocks(SlateGreedyTextLayout->GetLineViews()));
						});

						It("Lazy", [this, RunCheck, DoOp]()
						{
							RunCheck(*SlateLazyTextLayout, DoOp);
						});
					});

					Describe("Decrease", [this, RunCheck]()
					{
						auto DoOp = [](FTextLayout& T)
						{
							const FMargin M = T.GetMargin();
							T.SetMargin(FMargin(M.Left - 2.f, M.Top, M.Right - 1.f, M.Bottom));
						};

						It("Greedy", [this, RunCheck, DoOp]()
						{
							const TArray<FBlockSnapshot> BlocksBefore = SnapshotBlocks(SlateGreedyTextLayout->GetLineViews());
							const int32 NumViewsBefore = SlateGreedyTextLayout->GetLineViews().Num();
							RunCheck(*SlateGreedyTextLayout, DoOp);
							TestEqual(TEXT("LineView count must not change after a display-only operation"), SlateGreedyTextLayout->GetLineViews().Num(), NumViewsBefore);
							TestBlocksUnchanged(BlocksBefore, SnapshotBlocks(SlateGreedyTextLayout->GetLineViews()));
						});

						It("Lazy", [this, RunCheck, DoOp]()
						{
							RunCheck(*SlateLazyTextLayout, DoOp);
						});
					});
				});

				// With wrapping active, horizontal margin changes affect GetWrappingDrawWidth and require
				// view regeneration. A greedy layout is fully dirtied and must be relaid out; a lazy layout
				// marks only line views dirty without triggering a full layout rebuild.
				Describe("Wrapping", [this, RunCheck, VerifyWrapped]()
				{
					// Lazy variant: generate all views via iteration first, then change the margin
					// and verify the layout invalidates views (LineViews cleared, every model's
					// LineView dirty flag set) without dirtying the layout-level flag.
					auto RunLazyHorizontalMarginCheck = [this](TFunction<void(FTextLayout&)> Op)
					{
						FTextLayout& TextLayout = *SlateLazyTextLayout;

						// Generate views for every model so we can observe their invalidation.
						for (FTextLayout::FLineViewIterator It = FTextLayout::FLineViewIterator::FromFirstViewOfLineModelIndex(TextLayout, 0); It; ++It) {}
						const TArray<FTextLayout::FLineView>& LineViews = TextLayout.GetLineViews();
						const TArray<FTextLayout::FLineModel>& LineModels = TextLayout.GetLineModels();
						if (!TestGreaterThan(TEXT("Setup: expected wrapped views before margin change"), LineViews.Num(), 0)) { return; }

						const TArray<float> OffsetsBefore = SnapshotModelOffsets(LineModels);
						Op(TextLayout);

						TestFalse(TEXT("Layout-level dirty flag must not be set after horizontal margin change in lazy mode"), TextLayout.IsLayoutDirty());
						TestModelOffsetsUnchanged(LineModels, OffsetsBefore);
						TestEqual(TEXT("LineViews must be cleared after horizontal margin change in lazy wrapping mode"), LineViews.Num(), 0);
						for (int32 i = 0; i < LineModels.Num(); ++i)
						{
							TestTrue(FString::Printf(TEXT("Model[%d] must have LineView dirty flag set after margin change"), i),
								!!(LineModels[i].DirtyFlags & FTextLayout::ELineModelDirtyState::LineView));
						}
					};

					Describe("Increase", [this, RunLazyHorizontalMarginCheck, VerifyWrapped]()
					{
						auto DoOp = [](FTextLayout& T)
						{
							const FMargin M = T.GetMargin();
							T.SetMargin(FMargin(M.Left + 5.f, M.Top + 15.f, M.Right + 7.f, M.Bottom + 3.f));
						};

						// Horizontal margin change with active wrapping dirtied the greedy layout for relayout.
						It("Greedy", [this, DoOp, VerifyWrapped]()
						{
							if (!VerifyWrapped()) { return; }
							DoOp(*SlateGreedyTextLayout);
							TestTrue(TEXT("Horizontal margin change with wrapping must dirty a greedy layout"), SlateGreedyTextLayout->IsLayoutDirty());
							SlateGreedyTextLayout->UpdateLayout();
							EnsureAllLineViewsAreGenerated(*this, *SlateGreedyTextLayout);
						});

						It("Lazy", [RunLazyHorizontalMarginCheck, DoOp]()
						{
							RunLazyHorizontalMarginCheck(DoOp);
						});
					});

					Describe("Decrease", [this, RunLazyHorizontalMarginCheck, VerifyWrapped]()
					{
						auto DoOp = [](FTextLayout& T)
						{
							const FMargin M = T.GetMargin();
							T.SetMargin(FMargin(M.Left - 2.f, M.Top - 5.f, M.Right - 1.f, M.Bottom - 3.f));
						};

						// Horizontal margin change with active wrapping dirtied the greedy layout for relayout.
						It("Greedy", [this, DoOp, VerifyWrapped]()
						{
							if (!VerifyWrapped()) { return; }
							DoOp(*SlateGreedyTextLayout);
							TestTrue(TEXT("Horizontal margin change with wrapping must dirty a greedy layout"), SlateGreedyTextLayout->IsLayoutDirty());
							SlateGreedyTextLayout->UpdateLayout();
							EnsureAllLineViewsAreGenerated(*this, *SlateGreedyTextLayout);
						});

						It("Lazy", [RunLazyHorizontalMarginCheck, DoOp]()
						{
							RunLazyHorizontalMarginCheck(DoOp);
						});
					});
				});
			});
		});
	});
}

TArray<FTextLayoutDisplayShift::FBlockSnapshot> FTextLayoutDisplayShift::SnapshotBlocks(const TArray<FTextLayout::FLineView>& Views)
{
	TArray<FBlockSnapshot> Result;
	for (const FTextLayout::FLineView& View : Views)
	{
		for (const TSharedRef<ILayoutBlock>& Block : View.Blocks)
		{
			Result.Add({ View.ModelIndex, Block->GetLocation().Y });
		}
	}
	return Result;
}

TArray<float> FTextLayoutDisplayShift::SnapshotModelOffsets(const TArray<FTextLayout::FLineModel>& Models)
{
	TArray<float> Result;
	for (const FTextLayout::FLineModel& Model : Models)
	{
		Result.Add(Model.EstimatedVerticalOffset);
	}
	return Result;
}

void FTextLayoutDisplayShift::TestBlocksUnchanged(const TArray<FBlockSnapshot>& Before, const TArray<FBlockSnapshot>& After)
{
	if (!TestEqual(TEXT("Block snapshot size must match between Before and After"), After.Num(), Before.Num()))
	{
		return;
	}
	for (int32 i = 0; i < Before.Num(); ++i)
	{
		TestEqual(FString::Printf(TEXT("Block (model %d) BaseLocation.Y"), Before[i].ModelIndex),
			After[i].Y, Before[i].Y);
	}
}

void FTextLayoutDisplayShift::TestModelOffsetsUnchanged(const TArray<FTextLayout::FLineModel>& Models, const TArray<float>& Before)
{
	for (int32 m = 0; m < Models.Num(); ++m)
	{
		TestEqual(FString::Printf(TEXT("Model[%d] EstimatedVerticalOffset"), m),
			Models[m].EstimatedVerticalOffset, Before[m]);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS