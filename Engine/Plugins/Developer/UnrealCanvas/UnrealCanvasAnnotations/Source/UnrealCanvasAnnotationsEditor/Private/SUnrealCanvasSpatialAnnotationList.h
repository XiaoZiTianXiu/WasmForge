// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Styling/SlateColor.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/SListView.h"

class AActor;
class ITableRow;
class STableViewBase;
class UObject;
class UUnrealCanvasSpatialAnnotationComponent;
class UWorld;

/**
 * Lists every spatial annotation in the editor level.
 * Annotation actors are not listed in the Scene Outliner, so this is where they are found.
 */
class SUnrealCanvasSpatialAnnotationList : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasSpatialAnnotationList) {}
	SLATE_END_ARGS()

	/** Registers the nomad tab that hosts the list. Needs Slate. */
	static void RegisterTabSpawner();

	/** Unregisters the nomad tab that hosts the list. */
	static void UnregisterTabSpawner();

	/** Returns true if the annotation list tab is open. */
	static bool IsTabOpen();

	/** Opens the tab, brings it to the front if another tab covers it, or closes it. */
	static void ToggleTab();

	void Construct(const FArguments& InArgs);
	virtual ~SUnrealCanvasSpatialAnnotationList() override;

	//~ Begin SWidget Interface
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual bool SupportsKeyboardFocus() const override;
	//~ End SWidget Interface

private:
	/** Rebuilds the rows on the next tick. */
	void RequestRefresh();

	/** Rebuilds the rows now, sorts them, and selects the rows of the selected actors. Keeps the row of each annotation that is still listed. */
	void Refresh();

	/** Sorts the rows by the sort column. Ties keep ObjectId order. */
	void SortItems();

	/** Returns true if the prompt or the target contains the filter text. */
	bool PassesFilter(UUnrealCanvasSpatialAnnotationComponent* Annotation) const;

	/** Makes the row widget of an item. */
	TSharedRef<ITableRow> GenerateRow(TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Item, const TSharedRef<STableViewBase>& OwnerTable);

	/** Returns the sort mode of the column, or None if the list is sorted by another column. */
	EColumnSortMode::Type GetColumnSortMode(FName ColumnName) const;

	/** Sorts by the clicked column header. */
	void HandleSortModeChanged(EColumnSortPriority::Type Priority, const FName& ColumnName, EColumnSortMode::Type NewSortMode);

	/** Saves the columns the user hid from the header's right-click menu, so the list opens with the same columns next time. */
	void SaveHiddenColumns();

	/** Selects the annotations of the selected rows in the editor, then makes the rows match what the editor selected. */
	void HandleListSelectionChanged(TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Item, ESelectInfo::Type SelectInfo);

	/** Moves the viewport cameras to the annotation's target, or to its own actor for a region. */
	void HandleRowDoubleClicked(TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Item);

	/** Follows the editor selection, unless the list made the change. */
	void HandleEditorSelectionChanged(UObject* Object);

	/** Refreshes on the next tick when an annotation, its actor or its target actor in the editor level is modified. */
	void HandleObjectModified(UObject* Object);

	/** Refreshes on the next tick when the annotations of a world outside play change. */
	void HandleAnnotationsChanged(UWorld* World);

	/**
	 * Selects the rows of the selected annotation actors and scrolls to the last selected one. Shift+click then extends from it.
	 * Does nothing when the selected rows already match.
	 */
	void SelectRowsFromEditor();

	/** Returns the count shown under the list, worded like the Scene Outliner's actor count. */
	FText GetCountText() const;

	/** Returns green while the filter matches rows, and red while it matches none. */
	FSlateColor GetCountColor() const;

	/** Returns the annotations of the selected rows. */
	TArray<UUnrealCanvasSpatialAnnotationComponent*> GetSelectedAnnotations() const;

	/** Rows that pass the filter, in sort order. */
	TArray<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>> Items;

	/** Resolved target actors of the annotations in the level, as of the last refresh. */
	TSet<TWeakObjectPtr<const AActor>> TargetActors;

	/** Header row of the list. Its right-click menu shows and hides columns. */
	TSharedPtr<SHeaderRow> HeaderRowWidget;

	/** List view that shows the rows. */
	TSharedPtr<SListView<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>>> ListView;

	/** Text of the search box. */
	FString FilterText;

	/** Column the rows are sorted by. */
	FName SortColumn;

	/** Sort direction of SortColumn. */
	EColumnSortMode::Type SortMode = EColumnSortMode::Ascending;

	/** Number of annotations in the level before the filter. */
	int32 NumAnnotations = 0;

	/** Binding to the registry's OnAnnotationsChanged. */
	FDelegateHandle AnnotationsChangedHandle;

	/** Binding to the editor's selection changes. */
	FDelegateHandle EditorSelectionChangedHandle;

	/** Binding to FCoreUObjectDelegates::OnObjectModified. */
	FDelegateHandle ObjectModifiedHandle;

	/** Binding to FEditorDelegates::PostUndoRedo. */
	FDelegateHandle PostUndoRedoHandle;

	/** True when the next tick must rebuild the rows. Set by RequestRefresh. */
	bool bRefreshPending = true;

	/** True when the list is selecting its annotations in the editor. */
	bool bSyncingSelection = false;
};
