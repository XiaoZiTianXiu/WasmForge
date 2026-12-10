// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Elements/Interfaces/TypedElementDataStorageUiInterface.h"
#include "Internationalization/Text.h"
#include "UObject/ObjectMacros.h"
#include "Widgets/Images/SImage.h"
#include "ScopedTransaction.h"
#include "SceneOutlinerFwd.h"

#include "OutlinerPinnedWidget.generated.h"

#define UE_API TEDSOUTLINER_API

class UTypedElementSelectionSet;

namespace UE::Editor::DataStorage
{
	class ICompatibilityProvider;
	class ICoreProvider;
	class IHierarchyViewerDataInterface;
}

UCLASS()
class UOutlinerPinnedFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()

public:
	~UOutlinerPinnedFactory() override = default;

	TEDSOUTLINER_API void RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage, UE::Editor::DataStorage::IUiProvider& DataStorageUi) const override;
};

USTRUCT()
struct FOutlinerPinnedWidgetConstructor : public FSimpleWidgetConstructor
{
	GENERATED_BODY()

public:
	TEDSOUTLINER_API FOutlinerPinnedWidgetConstructor();
	~FOutlinerPinnedWidgetConstructor() override = default;

	TEDSOUTLINER_API virtual FText CreateWidgetDisplayNameText(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::RowHandle Row = UE::Editor::DataStorage::InvalidRowHandle) const override;

	TEDSOUTLINER_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

USTRUCT()
struct FOutlinerPinnedHeaderConstructor : public FSimpleWidgetConstructor
{
	GENERATED_BODY()

public:
	TEDSOUTLINER_API FOutlinerPinnedHeaderConstructor();
	~FOutlinerPinnedHeaderConstructor() override = default;

	TEDSOUTLINER_API virtual TSharedPtr<SWidget> CreateWidget(
		UE::Editor::DataStorage::ICoreProvider* DataStorage,
		UE::Editor::DataStorage::IUiProvider* DataStorageUi,
		UE::Editor::DataStorage::RowHandle TargetRow,
		UE::Editor::DataStorage::RowHandle WidgetRow,
		const UE::Editor::DataStorage::FMetaDataView& Arguments) override;
};

template<>
struct TWidgetTypeTraits<class STedsPinnedWidget>
{
	static constexpr bool SupportsInvalidation() { return true; }
};

/** Widget responsible for displaying and toggling the World Partition pinned state for a single item */
class STedsPinnedWidget : public SImage
{
	using RowHandle = UE::Editor::DataStorage::RowHandle;

public:
	SLATE_BEGIN_ARGS(STedsPinnedWidget) {}
	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs, const RowHandle& InTargetRow, const RowHandle& InWidgetRow);

protected:
	UE_API virtual FReply OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override;
	UE_API virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	UE_API FReply HandleClick();
	UE_API virtual FSlateColor GetForegroundColor() const override;

	/** Set the pinned state of InRow and every descendant in the editor hierarchy. Returns true if the pinned column existed and its value actually changed. */
	UE_API bool SetIsPinned(RowHandle InRow, bool bPinned);

	RowHandle TargetRow = UE::Editor::DataStorage::InvalidRowHandle;
	RowHandle WidgetRow = UE::Editor::DataStorage::InvalidRowHandle;

	TAttribute<bool> bIsPinnedAttr;
	TAttribute<bool> bIsSelectedAttr;

private:
	// Writes the pinned column + sync-back tag for a single row.
	static UE_API bool CommitPinnedState(UE::Editor::DataStorage::ICoreProvider& DataStorage, RowHandle Row, bool bPinned);

	// Recursive walk using the modern hierarchy data interface (when the outliner exposes one).
	UE_API bool SetPinned_Recursive(UE::Editor::DataStorage::ICoreProvider& DataStorage, RowHandle Row,
		TSharedPtr<UE::Editor::DataStorage::IHierarchyViewerDataInterface> HierarchyData, bool bPinned);

	// Legacy fallback for outliners (incl. the TEDS Outliner) that don't expose the hierarchy data interface yet.
	UE_API bool SetPinned_Recursive(UE::Editor::DataStorage::ICoreProvider& DataStorage, FSceneOutlinerTreeItemPtr TreeItem, bool bPinned);

	// Resolves the tree item for a row via the outliner referenced by the widget row.
	UE_API FSceneOutlinerTreeItemPtr GetTreeItem(RowHandle InRow) const;

	UE_API void GetSelectedRows(TArray<RowHandle>& OutSelectedRows) const;
	UE_API FName GetSelectionSetName() const;
	UE_API UTypedElementSelectionSet* GetSelectionSet() const;

	static UE_API UE::Editor::DataStorage::ICoreProvider* GetDataStorage();
};

#undef UE_API
