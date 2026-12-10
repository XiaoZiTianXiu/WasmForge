// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SMediaViewerLibrary.h"

#include "DetailLayoutBuilder.h"
#include "IMediaViewerModule.h"
#include "Library/MediaViewerLibrary.h"
#include "Library/MediaViewerLibraryDynamicGroup.h"
#include "Library/MediaViewerLibraryGroup.h"
#include "Library/MediaViewerLibraryItem.h"
#include "Misc/Guid.h"
#include "Widgets/SMediaViewerLibraryGroup.h"
#include "Widgets/SMediaViewerLibraryItem.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MediaViewerLibrary"

namespace UE::MediaViewer::Private
{

/**
 * How often the dynamic groups are regenerated to pick up changes made outside the Library, such as
 * a level editor viewport being opened or closed.
 *
 * Fast enough to feel live, and not free: a generator rebuilds its items from scratch, which for the
 * media groups means walking every object of their class. A waiting timer also keeps Slate from going
 * idle, so an open Library panel wakes it twice a second whether or not anything has changed.
 */
constexpr float DynamicGroupPollInterval = 0.5f;

namespace
{
	/**
	 * Whether the tree can show a row for anything this group holds.
	 *
	 * The test OnGetChildren applies rather than a count of what the group holds, because that is what
	 * decides whether the row gets an expander for the user to work.
	 */
	bool HasVisibleItems(const IMediaViewerLibrary& InLibrary, const FMediaViewerLibraryGroup& InGroup)
	{
		for (const FGuid& ItemId : InGroup.GetItems())
		{
			if (InLibrary.GetItem(ItemId).IsValid())
			{
				return true;
			}
		}

		return false;
	}
}

SMediaViewerLibrary::SMediaViewerLibrary()
{
}

SMediaViewerLibrary::~SMediaViewerLibrary()
{
	if (Library.IsValid())
	{
		Library->GetOnChanged().RemoveAll(this);
	}
}

void SMediaViewerLibrary::PrivateRegisterAttributes(FSlateAttributeDescriptor::FInitializer&)
{
}

void SMediaViewerLibrary::Construct(const FArguments& InArgs, const IMediaViewerLibraryWidget::FArgs& InMediaViewerLibraryArgs,
	const TSharedRef<FMediaViewerDelegates>& InDelegates)
{
	GroupFilter = InMediaViewerLibraryArgs.GroupFilter;
	Delegates = InDelegates;
	Library = IMediaViewerModule::Get().GetLibrary();
	Library->GetOnChanged().AddSP(this, &SMediaViewerLibrary::OnLibraryChanged);

	SetVisibility(EVisibility::Visible);

	UpdateGroups();

	TreeView = SNew(STreeView<IMediaViewerLibrary::FGroupItem>)
		.TreeItemsSource(&Groups)
		.SelectionMode(ESelectionMode::Single)
		.OnGenerateRow(this, &SMediaViewerLibrary::OnGenerateItemRow)
		.OnGetChildren(this, &SMediaViewerLibrary::OnGetChildren)
		.OnExpansionChanged(this, &SMediaViewerLibrary::OnGroupExpansionChanged);

	ChildSlot
	[
		TreeView.ToSharedRef()
	];

	// The timer only runs after the first interval has passed, so fill the groups in for the first frame.
	// Every group, none being expanded yet, so that a collapsed row names a count rather than zero.
	UpdateDynamicGroups(/* Expanded only */ false);

	RegisterActiveTimer(
		DynamicGroupPollInterval,
		FWidgetActiveTimerDelegate::CreateSP(this, &SMediaViewerLibrary::PollDynamicGroups)
	);
}

TSharedRef<SWidget> SMediaViewerLibrary::ToWidget()
{
	return SharedThis(this);
}

TSharedRef<IMediaViewerLibrary> SMediaViewerLibrary::GetLibrary() const
{
	return Library.ToSharedRef();
}

FReply SMediaViewerLibrary::OnMouseButtonDown(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	// Make sure sidebar blocks widget below it.
	return FReply::Handled();
}

void SMediaViewerLibrary::OnLibraryChanged(TSharedRef<IMediaViewerLibrary> InLibrary, IMediaViewerLibrary::EChangeType InChangeType)
{
	switch (InChangeType)
	{
		case IMediaViewerLibrary::EChangeType::GroupAdded:
		case IMediaViewerLibrary::EChangeType::GroupRemoved:
			UpdateGroups();
			break;

		default:
			// Nothing
			break;
	}

	if (TreeView.IsValid())
	{
		TreeView->RequestListRefresh();
	}
}

void SMediaViewerLibrary::UpdateDynamicGroups(bool bInExpandedOnly)
{
	// GetGroups aliases the library's own array and UpdateItems broadcasts to arbitrary listeners, so the
	// ids are collected before any of them are updated rather than iterating it directly.
	TArray<FGuid> DynamicGroupIds;

	TSharedRef<const IMediaViewerLibrary> ConstLibrary = Library.ToSharedRef();

	for (const TSharedRef<const FMediaViewerLibraryGroup>& Group : Library->GetGroups())
	{
		// Regenerating adds and releases the library's items for a group, so a group this widget was told
		// not to show would have library state churned on its behalf.
		if (GroupFilter.IsBound() && !GroupFilter.Execute(ConstLibrary, Group))
		{
			continue;
		}

		if (!Group->IsDynamic())
		{
			continue;
		}

		// A group with no children has no expander, so skipping it as collapsed would leave one whose first
		// item has yet to appear with nothing to ever notice that it had.
		if (bInExpandedOnly
			&& HasVisibleItems(*ConstLibrary, *Group)
			&& TreeView.IsValid()
			&& !TreeView->IsItemExpanded({Group->GetId(), FGuid()}))
		{
			continue;
		}

		DynamicGroupIds.Add(Group->GetId());
	}

	for (const FGuid& GroupId : DynamicGroupIds)
	{
		TSharedPtr<FMediaViewerLibraryGroup> Group = Library->GetGroup(GroupId);

		if (Group.IsValid() && Group->IsDynamic())
		{
			StaticCastSharedPtr<FMediaViewerLibraryDynamicGroup>(Group)->UpdateItems();
		}
	}
}

EActiveTimerReturnType SMediaViewerLibrary::PollDynamicGroups(double, float)
{
	// Nothing else notices a level editor viewport being opened or closed.
	UpdateDynamicGroups(/* Expanded only */ true);

	return EActiveTimerReturnType::Continue;
}

void SMediaViewerLibrary::OnGroupExpansionChanged(IMediaViewerLibrary::FGroupItem InItem, bool bInExpanded)
{
	// Safe to regenerate from here, unlike from OnGetChildren: the tree calls this when the user works the
	// expander rather than from its own repopulation.
	if (bInExpanded && !InItem.ItemId.IsValid())
	{
		UpdateDynamicGroups(/* Expanded only */ true);
	}
}

void SMediaViewerLibrary::UpdateGroups()
{
	Groups.Empty(Library->GetGroups().Num());

	TSharedRef<const IMediaViewerLibrary> ConstLibrary = Library.ToSharedRef();

	for (const TSharedRef<const FMediaViewerLibraryGroup>& Group : Library->GetGroups())
	{
		if (!GroupFilter.IsBound() || GroupFilter.Execute(ConstLibrary, Group))
		{
			Groups.Add({Group->GetId(), FGuid()});
		}
	}
}

TSharedRef<class ITableRow> SMediaViewerLibrary::OnGenerateItemRow(IMediaViewerLibrary::FGroupItem InEntry,
	const TSharedRef<STableViewBase>& InOwningTable)
{
	if (InEntry.ItemId.IsValid())
	{
		return SNew(SMediaViewerLibraryItem, InOwningTable, Library.ToSharedRef(), InEntry, Delegates.ToSharedRef());
	}

	return SNew(SMediaViewerLibraryGroup, InOwningTable, Library.ToSharedRef(), InEntry.GroupId);
}

void SMediaViewerLibrary::OnGetChildren(IMediaViewerLibrary::FGroupItem InParent, TArray<IMediaViewerLibrary::FGroupItem>& OutChildren)
{
	if (InParent.ItemId.IsValid())
	{
		return;
	}

	TSharedPtr<FMediaViewerLibraryGroup> Group = Library->GetGroup(InParent.GroupId);

	if (!Group.IsValid())
	{
		return;
	}

	// Deliberately does not regenerate a dynamic group. The tree calls this for every visible row,
	// expanded or not, and regenerating here would re-enter the repopulation this was called from.
	// @see SMediaViewerLibrary::UpdateDynamicGroups
	OutChildren.Reserve(OutChildren.Num() + Group->GetItems().Num());

	for (const FGuid& ItemId : Group->GetItems())
	{
		if (Library->GetItem(ItemId).IsValid())
		{
			OutChildren.Add({ InParent.GroupId, ItemId });
		}
	}
}

} // UE::MediaViewer::Private

#undef LOCTEXT_NAMESPACE
