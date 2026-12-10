// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UI/Signature/IRCSignatureColumn.h"

class FRCSignatureTreeFieldItem;
struct FRCSignatureActionType;

class FRCSignatureActionColumn : public IRCSignatureColumn
{
public:
	explicit FRCSignatureActionColumn(const TAttribute<bool>& InLiveMode);

private:
	//~ Begin IRCSignatureColumn
	virtual FName GetColumnId() const override;
	virtual bool ShouldShowColumnByDefault() const override;
	virtual SHeaderRow::FColumn::FArguments ConstructHeaderRowColumn() override;
	virtual TSharedRef<SWidget> ConstructRowWidget(TSharedPtr<FRCSignatureTreeItemBase> InItem, const TSharedRef<SRCSignatureTree>& InList, const TSharedRef<SRCSignatureRow>& InRow) override;
	//~ End IRCSignatureColumn

	void RefreshActionTypes(const TSharedRef<FRCSignatureTreeFieldItem>& InFieldItem);

	TArray<TSharedPtr<FRCSignatureActionType>> ActionTypes; 

	TAttribute<bool> LiveMode;
};
