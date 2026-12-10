// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "Library/MediaViewerLibrary.h"
#include "Library/MediaViewerLibraryDynamicGroup.h"
#include "Library/MediaViewerLibraryGroup.h"
#include "Library/MediaViewerLibraryItem.h"
#include "Misc/Guid.h"

namespace UE::MediaViewer::Private::Tests
{

/** The base type is concrete and reports NAME_None, which is all FindItemByValue needs to match. */
static TSharedRef<FMediaViewerLibraryItem> MakeItem(const FString& InStringValue)
{
	return MakeShared<FMediaViewerLibraryItem>(
		FGuid::NewGuid(),
		FText::FromString(InStringValue),
		FText::GetEmpty(),
		/* Transient */ true,
		InStringValue
	);
}

/**
 * A real library with one dynamic group whose generator returns whatever the test puts in Generated.
 *
 * The production library type, which needs no module, UObject or editor, with the group registered
 * through AddGroup so that the removal path sees it as it does in the editor.
 */
struct FDynamicGroupFixture
{
	TSharedRef<FMediaViewerLibrary> Library;
	TSharedPtr<FMediaViewerLibraryDynamicGroup> Group;

	/** What the generator will return on the next UpdateItems. */
	TArray<TSharedRef<FMediaViewerLibraryItem>> Generated;

	/** How many times the first group has reported a change. */
	int32 BroadcastCount = 0;

	FDynamicGroupFixture()
		: Library(MakeShared<FMediaViewerLibrary>())
	{
		Group = MakeShared<FMediaViewerLibraryDynamicGroup>(
			Library,
			FText::FromString(TEXT("Test Group")),
			FText::GetEmpty(),
			FMediaViewerLibraryDynamicGroup::FGenerateItems::CreateLambda(
				[this]()
				{
					return Generated;
				}
			)
		);

		Library->AddGroup(Group.ToSharedRef());
		Group->GetOnItemsUpdated().AddLambda([this]() { ++BroadcastCount; });
	}

	FDynamicGroupFixture(const FDynamicGroupFixture&) = delete;
	FDynamicGroupFixture& operator=(const FDynamicGroupFixture&) = delete;

	const TArray<FGuid>& GetItems() const
	{
		return Group->GetItems();
	}

	bool LibraryHasItem(const FGuid& InItemId) const
	{
		return Library->GetItem(InItemId).IsValid();
	}

	bool HistoryContains(const FGuid& InItemId) const
	{
		const TSharedPtr<FMediaViewerLibraryGroup> History = Library->GetGroup(Library->GetHistoryGroupId());
		return History.IsValid() && History->ContainsItem(InItemId);
	}

	/** Mirrors what the Library widget does when the user opens an item. */
	bool AddToHistory(const TSharedRef<FMediaViewerLibraryItem>& InItem)
	{
		return Library->AddItemToGroup(InItem, Library->GetHistoryGroupId(), /* Index */ 0);
	}

	TSharedPtr<FMediaViewerLibraryDynamicGroup> SecondGroup;

	/** What the second group's generator will return on the next UpdateItems. */
	TArray<TSharedRef<FMediaViewerLibraryItem>> SecondGenerated;

	/** How many times the second group has reported a change. */
	int32 SecondBroadcastCount = 0;

	/** Gives the library a second dynamic group, for the values two generators can both reach. */
	void AddSecondGroup()
	{
		SecondGroup = MakeShared<FMediaViewerLibraryDynamicGroup>(
			Library,
			FText::FromString(TEXT("Second Test Group")),
			FText::GetEmpty(),
			FMediaViewerLibraryDynamicGroup::FGenerateItems::CreateLambda(
				[this]()
				{
					return SecondGenerated;
				}
			)
		);

		Library->AddGroup(SecondGroup.ToSharedRef());
		SecondGroup->GetOnItemsUpdated().AddLambda([this]() { ++SecondBroadcastCount; });
	}
};

} // UE::MediaViewer::Private::Tests

TEST_CLASS(FMediaViewerLibraryDynamicGroupTests, "System.Plugins.MediaViewer.MediaViewerLibraryDynamicGroup")
{
	using FFixture = UE::MediaViewer::Private::Tests::FDynamicGroupFixture;

	/**
	 * The generator mints a new item, with a new id, on every call, as the viewport one does. Only the
	 * string values are stable, so a group keyed off the generated ids never settles.
	 */
	TEST_METHOD(RegeneratedItems_SameValues_ReportChangeOnceAndKeepTheirIds)
	{
		using namespace UE::MediaViewer::Private::Tests;

		FFixture Fixture;
		Fixture.Generated = {MakeItem(TEXT("0_ViewportA")), MakeItem(TEXT("0_ViewportB"))};

		Fixture.Group->UpdateItems();

		ASSERT_THAT(AreEqual(1, Fixture.BroadcastCount));
		ASSERT_THAT(AreEqual(2, Fixture.GetItems().Num()));

		const TArray<FGuid> FirstIds = Fixture.GetItems();

		// Twice, exactly as a poll would.
		for (int32 Poll = 0; Poll < 2; ++Poll)
		{
			Fixture.Generated = {MakeItem(TEXT("0_ViewportA")), MakeItem(TEXT("0_ViewportB"))};
			Fixture.Group->UpdateItems();
		}

		ASSERT_THAT(AreEqual(1, Fixture.BroadcastCount));
		ASSERT_THAT(AreEqual(2, Fixture.GetItems().Num()));
		ASSERT_THAT(AreEqual(FirstIds[0], Fixture.GetItems()[0]));
		ASSERT_THAT(AreEqual(FirstIds[1], Fixture.GetItems()[1]));
	}

	/** The order the generator produced is the order the list keeps, so the tree does not reshuffle. */
	TEST_METHOD(GeneratorOrder_IsPreserved)
	{
		using namespace UE::MediaViewer::Private::Tests;

		FFixture Fixture;
		Fixture.Generated = {MakeItem(TEXT("A")), MakeItem(TEXT("B")), MakeItem(TEXT("C"))};
		Fixture.Group->UpdateItems();

		const TArray<FGuid> Ids = Fixture.GetItems();
		ASSERT_THAT(AreEqual(3, Ids.Num()));

		// Same three values, produced in a different order.
		Fixture.Generated = {MakeItem(TEXT("C")), MakeItem(TEXT("A")), MakeItem(TEXT("B"))};
		Fixture.Group->UpdateItems();

		ASSERT_THAT(AreEqual(3, Fixture.GetItems().Num()));
		ASSERT_THAT(AreEqual(Ids[2], Fixture.GetItems()[0]));
		ASSERT_THAT(AreEqual(Ids[0], Fixture.GetItems()[1]));
		ASSERT_THAT(AreEqual(Ids[1], Fixture.GetItems()[2]));
	}

	/** Two viewports reporting the same value must not produce two entries fighting over one id. */
	TEST_METHOD(DuplicateStringValues_AreCollapsedToOneEntry)
	{
		using namespace UE::MediaViewer::Private::Tests;

		FFixture Fixture;
		Fixture.Generated = {MakeItem(TEXT("Same")), MakeItem(TEXT("Same")), MakeItem(TEXT("Other"))};
		Fixture.Group->UpdateItems();

		ASSERT_THAT(AreEqual(2, Fixture.GetItems().Num()));
	}

	/** Nothing generated means nothing shown, and nothing left behind in the library. */
	TEST_METHOD(EmptyGenerator_DrainsTheGroupAndTheLibrary)
	{
		using namespace UE::MediaViewer::Private::Tests;

		FFixture Fixture;
		Fixture.Generated = {MakeItem(TEXT("A")), MakeItem(TEXT("B"))};
		Fixture.Group->UpdateItems();

		ASSERT_THAT(AreEqual(2, Fixture.GetItems().Num()));

		const TArray<FGuid> Ids = Fixture.GetItems();

		Fixture.Generated.Empty();
		Fixture.Group->UpdateItems();

		ASSERT_THAT(AreEqual(0, Fixture.GetItems().Num()));
		ASSERT_THAT(IsFalse(Fixture.LibraryHasItem(Ids[0])));
		ASSERT_THAT(IsFalse(Fixture.LibraryHasItem(Ids[1])));
		ASSERT_THAT(AreEqual(2, Fixture.BroadcastCount));
	}

	/** Control for the test below: an item nobody else shows is released when it stops being generated. */
	TEST_METHOD(RemovedItem_ShownNowhereElse_IsReleased)
	{
		using namespace UE::MediaViewer::Private::Tests;

		FFixture Fixture;
		Fixture.Generated = {MakeItem(TEXT("0_Viewport"))};
		Fixture.Group->UpdateItems();

		ASSERT_THAT(AreEqual(1, Fixture.GetItems().Num()));

		const FGuid ItemId = Fixture.GetItems()[0];
		ASSERT_THAT(IsTrue(Fixture.LibraryHasItem(ItemId)));

		Fixture.Generated.Empty();
		Fixture.Group->UpdateItems();

		ASSERT_THAT(IsFalse(Fixture.LibraryHasItem(ItemId)));
	}

	/** RemoveItem takes an item out of every group, so a History entry must survive the group dropping it. */
	TEST_METHOD(RemovedItem_StillInHistory_IsLeftAlone)
	{
		using namespace UE::MediaViewer::Private::Tests;

		FFixture Fixture;
		const TSharedRef<FMediaViewerLibraryItem> Item = MakeItem(TEXT("0_Viewport"));
		Fixture.Generated = {Item};
		Fixture.Group->UpdateItems();

		ASSERT_THAT(AreEqual(1, Fixture.GetItems().Num()));

		const FGuid ItemId = Fixture.GetItems()[0];

		// The user opens it, which puts the same item under History.
		ASSERT_THAT(IsTrue(Fixture.AddToHistory(Item)));
		ASSERT_THAT(IsTrue(Fixture.HistoryContains(ItemId)));

		// The viewport closes.
		Fixture.Generated.Empty();
		Fixture.Group->UpdateItems();

		ASSERT_THAT(AreEqual(0, Fixture.GetItems().Num()));
		ASSERT_THAT(IsTrue(Fixture.HistoryContains(ItemId)));
		ASSERT_THAT(IsTrue(Fixture.LibraryHasItem(ItemId)));
	}

	/** The other half: an id History still holds must not lock its value out of the group. */
	TEST_METHOD(RegeneratedValue_RetainedByHistory_ReusesTheRetainedItem)
	{
		using namespace UE::MediaViewer::Private::Tests;

		FFixture Fixture;
		const TSharedRef<FMediaViewerLibraryItem> Item = MakeItem(TEXT("0_Viewport"));
		Fixture.Generated = {Item};
		Fixture.Group->UpdateItems();

		ASSERT_THAT(AreEqual(1, Fixture.GetItems().Num()));

		const FGuid RetainedId = Fixture.GetItems()[0];
		ASSERT_THAT(IsTrue(Fixture.AddToHistory(Item)));

		Fixture.Generated.Empty();
		Fixture.Group->UpdateItems();
		ASSERT_THAT(AreEqual(0, Fixture.GetItems().Num()));

		// The generator has no memory of the previous item, so this carries a new id and the same value.
		const TSharedRef<FMediaViewerLibraryItem> Reopened = MakeItem(TEXT("0_Viewport"));
		ASSERT_THAT(IsTrue(RetainedId != Reopened->GetId()));

		Fixture.Generated = {Reopened};
		Fixture.Group->UpdateItems();

		// Back under the id History already shows, with the new item dropped rather than added alongside.
		ASSERT_THAT(AreEqual(1, Fixture.GetItems().Num()));
		ASSERT_THAT(AreEqual(RetainedId, Fixture.GetItems()[0]));
		ASSERT_THAT(IsFalse(Fixture.LibraryHasItem(Reopened->GetId())));
		ASSERT_THAT(IsTrue(Fixture.HistoryContains(RetainedId)));
	}

	/**
	 * The limit of that reuse: another dynamic group holding the value generates its own item for it.
	 *
	 * The media track and media texture groups both produce one for a UMediaTexture either can reach, and
	 * adopting the other's id would leave the two sharing a single item.
	 */
	TEST_METHOD(SameValueInTwoDynamicGroups_KeepsAnItemEach)
	{
		using namespace UE::MediaViewer::Private::Tests;

		FFixture Fixture;
		Fixture.AddSecondGroup();

		const TSharedRef<FMediaViewerLibraryItem> First = MakeItem(TEXT("Shared"));
		const TSharedRef<FMediaViewerLibraryItem> Second = MakeItem(TEXT("Shared"));
		ASSERT_THAT(IsTrue(First->GetId() != Second->GetId()));

		Fixture.Generated = {First};
		Fixture.SecondGenerated = {Second};

		Fixture.Group->UpdateItems();
		Fixture.SecondGroup->UpdateItems();

		ASSERT_THAT(AreEqual(1, Fixture.GetItems().Num()));
		ASSERT_THAT(AreEqual(1, Fixture.SecondGroup->GetItems().Num()));
		ASSERT_THAT(AreEqual(First->GetId(), Fixture.GetItems()[0]));
		ASSERT_THAT(AreEqual(Second->GetId(), Fixture.SecondGroup->GetItems()[0]));
		ASSERT_THAT(IsTrue(Fixture.LibraryHasItem(First->GetId())));
		ASSERT_THAT(IsTrue(Fixture.LibraryHasItem(Second->GetId())));
		ASSERT_THAT(AreEqual(1, Fixture.BroadcastCount));
		ASSERT_THAT(AreEqual(1, Fixture.SecondBroadcastCount));

		// And they still settle: neither group reports a change for a regeneration of the same value.
		Fixture.Generated = {MakeItem(TEXT("Shared"))};
		Fixture.SecondGenerated = {MakeItem(TEXT("Shared"))};

		Fixture.Group->UpdateItems();
		Fixture.SecondGroup->UpdateItems();

		ASSERT_THAT(AreEqual(1, Fixture.BroadcastCount));
		ASSERT_THAT(AreEqual(1, Fixture.SecondBroadcastCount));
		ASSERT_THAT(AreEqual(1, Fixture.GetItems().Num()));
		ASSERT_THAT(AreEqual(1, Fixture.SecondGroup->GetItems().Num()));
		ASSERT_THAT(AreEqual(First->GetId(), Fixture.GetItems()[0]));
		ASSERT_THAT(AreEqual(Second->GetId(), Fixture.SecondGroup->GetItems()[0]));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
