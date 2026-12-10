// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "ImageViewers/LevelEditorViewportImageViewer.h"
#include "Misc/Guid.h"

TEST_CLASS(FLevelEditorViewportImageViewerTests, "System.Plugins.MediaViewer.LevelEditorViewportImageViewer")
{
	using FViewportItem = UE::MediaViewer::Private::FLevelEditorViewportImageViewer::FItem;

	/**
	 * A viewport is resolved by an exact config key match, so every distinct value needs its own id.
	 *
	 * The dynamic group drops a repeated id as a duplicate, so two viewports sharing one means that one
	 * of them never appears.
	 */
	TEST_METHOD(ViewportId_IsDistinctPerValue_EvenWhenTrailingDigitsAgree)
	{
		// Same index, both keys ending in the same digit, so anything deriving the id from the index and
		// the value's trailing digits hands these two the same one.
		const FGuid FirstId = FViewportItem::GetIdForViewport(TEXT("4_FourPanes.Viewport1"));
		const FGuid SecondId = FViewportItem::GetIdForViewport(TEXT("4_TwoPanesVert.Viewport1"));

		ASSERT_THAT(IsTrue(FirstId.IsValid()));
		ASSERT_THAT(IsTrue(SecondId.IsValid()));
		ASSERT_THAT(IsTrue(FirstId != SecondId));

		// And where neither ends in a digit, which such a scheme reads as one more value they share.
		const FGuid NoDigitFirstId = FViewportItem::GetIdForViewport(TEXT("4_StandaloneViewportA"));
		const FGuid NoDigitSecondId = FViewportItem::GetIdForViewport(TEXT("4_StandaloneViewportB"));

		ASSERT_THAT(IsTrue(NoDigitFirstId.IsValid()));
		ASSERT_THAT(IsTrue(NoDigitSecondId.IsValid()));
		ASSERT_THAT(IsTrue(NoDigitFirstId != NoDigitSecondId));
	}

	/** The group regenerates its items on every poll, so the same viewport has to keep its id. */
	TEST_METHOD(ViewportId_IsStableForTheSameValue)
	{
		const FString StringValue = TEXT("0_TwoPanesVert.Viewport1");

		ASSERT_THAT(AreEqual(
			FViewportItem::GetIdForViewport(StringValue),
			FViewportItem::GetIdForViewport(StringValue)
		));
	}

	/** A config key only identifies a viewport within its own tab, so the tab index counts too. */
	TEST_METHOD(ViewportId_DistinguishesTheSameKeyInDifferentTabs)
	{
		const FGuid FirstTabId = FViewportItem::GetIdForViewport(TEXT("0_FourPanes.Viewport0"));
		const FGuid SecondTabId = FViewportItem::GetIdForViewport(TEXT("1_FourPanes.Viewport0"));

		ASSERT_THAT(IsTrue(FirstTabId != SecondTabId));
	}

	/** ILevelEditor maps four viewport tabs to 0-3 and standalone viewports to 4. Four apiece is a sample. */
	TEST_METHOD(ViewportId_IsDistinctAcrossEveryTabAndViewport)
	{
		constexpr int32 TabCount = 5;
		constexpr int32 ViewportsPerTab = 4;

		TSet<FGuid> Ids;

		for (int32 TabIndex = 0; TabIndex < TabCount; ++TabIndex)
		{
			for (int32 ViewportIndex = 0; ViewportIndex < ViewportsPerTab; ++ViewportIndex)
			{
				const FString StringValue = FString::FromInt(TabIndex)
					+ TEXT("_FourPanes.Viewport") + FString::FromInt(ViewportIndex);

				bool bAlreadyInSet = false;
				Ids.Add(FViewportItem::GetIdForViewport(StringValue), &bAlreadyInSet);

				ASSERT_THAT(IsFalse(bAlreadyInSet));
			}
		}

		ASSERT_THAT(AreEqual(TabCount * ViewportsPerTab, Ids.Num()));
	}

	/** An empty value names no viewport, so there is nothing for an id to identify. */
	TEST_METHOD(EmptyValue_HasNoId)
	{
		ASSERT_THAT(IsFalse(FViewportItem::GetIdForViewport(FString()).IsValid()));
	}

	/**
	 * A value the resolver would turn away gets no id either, or the item looks valid and stays blank.
	 *
	 * Both ask IsResolvableStringValue, so asserting it on the id side is enough - and as far as a test
	 * can go, the resolver needing a live level editor to answer at all.
	 */
	TEST_METHOD(UnresolvableValue_HasNoId)
	{
		// The bare config key an earlier overload accepted.
		ASSERT_THAT(IsFalse(FViewportItem::GetIdForViewport(TEXT("FourPanes.Viewport0")).IsValid()));

		// Two digits, so the separator is not where a tab index leaves it.
		ASSERT_THAT(IsFalse(FViewportItem::GetIdForViewport(TEXT("10_FourPanes.Viewport0")).IsValid()));

		// Past the standalone index, so no tab it could belong to.
		ASSERT_THAT(IsFalse(FViewportItem::GetIdForViewport(TEXT("5_FourPanes.Viewport0")).IsValid()));

		// The separator is what the resolver splits on.
		ASSERT_THAT(IsFalse(FViewportItem::GetIdForViewport(TEXT("0-FourPanes.Viewport0")).IsValid()));

		// A tab index and a separator and nothing else: there is no config key to look for.
		ASSERT_THAT(IsFalse(FViewportItem::GetIdForViewport(TEXT("4_")).IsValid()));
		ASSERT_THAT(IsFalse(FViewportItem::GetIdForViewport(TEXT("0_")).IsValid()));

		// Every tab index that is valid still gets one.
		for (int32 TabIndex = 0; TabIndex <= UE::MediaViewer::Private::FLevelEditorViewportImageViewer::MaxTabIndex; ++TabIndex)
		{
			const FString StringValue = FString::FromInt(TabIndex) + TEXT("_FourPanes.Viewport0");

			ASSERT_THAT(IsTrue(FViewportItem::GetIdForViewport(StringValue).IsValid()));
		}
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
