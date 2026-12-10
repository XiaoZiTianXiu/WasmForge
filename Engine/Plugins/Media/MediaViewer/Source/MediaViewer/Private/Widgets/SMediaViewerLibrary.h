// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/IMediaViewerLibraryWidget.h"
#include "Widgets/SCompoundWidget.h"

#include "Library/IMediaViewerLibrary.h"
#include "Widgets/MediaViewerLibraryGroupItem.h"
#include "Widgets/Views/STreeView.h"

class STableViewBase;
struct FMediaViewerLibraryEntry;

namespace UE::MediaViewer
{
	class IMediaViewerLibrary;
	struct FMediaViewerDelegates;
}

namespace UE::MediaViewer::Private
{

/**
 * Implementation of @see IMediaViewerLibraryWidget.
 */
class SMediaViewerLibrary : public SCompoundWidget, public IMediaViewerLibraryWidget
{
	SLATE_DECLARE_WIDGET(SMediaViewerLibrary, SCompoundWidget)

public:
	SLATE_BEGIN_ARGS(SMediaViewerLibrary)
		{}
	SLATE_END_ARGS()

	SMediaViewerLibrary();

	virtual ~SMediaViewerLibrary() override;

	void Construct(const FArguments& InArgs, const FArgs& InMediaViewerLibraryArgs, const TSharedRef<FMediaViewerDelegates>& InDelegates);

	void OnLibraryChanged(TSharedRef<IMediaViewerLibrary> InLibrary, IMediaViewerLibrary::EChangeType InChangeType);

	//~ Begin IMediaViewerLibraryWidget
	virtual TSharedRef<SWidget> ToWidget() override;
	virtual TSharedRef<IMediaViewerLibrary> GetLibrary() const override;
	//~ End IMediaViewerLibraryWidget

	//~ Begin SWidget
	virtual FReply OnMouseButtonDown(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override;
	//~ End SWidget

protected:
	TSharedPtr<FMediaViewerDelegates> Delegates;
	TSharedPtr<IMediaViewerLibrary> Library;
	FGroupFilter GroupFilter;
	TArray<IMediaViewerLibrary::FGroupItem> Groups;
	TSharedPtr<STreeView<IMediaViewerLibrary::FGroupItem>> TreeView;

	/**
	 * Regenerates the dynamic groups this widget shows.
	 *
	 * Filtered the same way the tree is, since regenerating a group adds and releases the library's items
	 * on its behalf. The tree must not be what drives this: regenerating from its own repopulation is what
	 * made each refresh ask for another one.
	 *
	 * @param bInExpandedOnly Skip the collapsed groups the tree can draw children under, which is what
	 *        keeps a generator nobody is watching off the timer. A group with no children is polled
	 *        whatever its row says, having no expander for the user to open.
	 */
	void UpdateDynamicGroups(bool bInExpandedOnly);

	EActiveTimerReturnType PollDynamicGroups(double InCurrentTime, float InDeltaTime);

	/** Picks up whatever changed while a group was collapsed and nothing was regenerating it. */
	void OnGroupExpansionChanged(IMediaViewerLibrary::FGroupItem InItem, bool bInExpanded);

	void UpdateGroups();

	TSharedRef<class ITableRow> OnGenerateItemRow(IMediaViewerLibrary::FGroupItem InEntry, 
		const TSharedRef<STableViewBase>& InOwningTable);

	void OnGetChildren(IMediaViewerLibrary::FGroupItem InParent, TArray<IMediaViewerLibrary::FGroupItem>& OutChildren);
};

} // UE::MediaViewer::Private
