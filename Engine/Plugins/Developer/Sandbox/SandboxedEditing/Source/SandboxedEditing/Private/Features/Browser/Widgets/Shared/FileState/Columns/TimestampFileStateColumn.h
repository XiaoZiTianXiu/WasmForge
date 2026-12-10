// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/Browser/ViewModels/FileState/IFileStateColumnBehavior.h"
#include "Features/Browser/ViewModels/FileState/IFileStateColumnWidgetFactory.h"

namespace UE::SandboxedEditing
{
/** Displays the timestamp of the sandboxed file change. */
class FTimestampFileStateColumn : public IFileStateColumnBehavior, public IFileStateColumnWidgetFactory
{
public:
	
	//~ Begin IFileStateColumnBehavior Interface
	virtual void PopulateSearchTerms(const TSharedPtr<FFileStateItem>& InRowData, TArray<FString>& OutSearchTerms) const override;
	virtual bool CanSort() const override { return true; }
	virtual bool SortBy(const TSharedPtr<FFileStateItem>& Lhs, const TSharedPtr<FFileStateItem>& Rhs, EColumnSortMode::Type SortMode) const override;
	//~ End IFileStateColumnBehavior Interface

	//~ Begin IFileStateWidgetFactory Interface
	virtual SHeaderRow::FColumn::FArguments MakeColumnArguments() override;
	virtual TSharedRef<SWidget> MakeColumnWidget(const FMakeFileStateColumnWidgetArgs& InArgs) override;
	//~ End IFileStateWidgetFactory Interface
};
}

