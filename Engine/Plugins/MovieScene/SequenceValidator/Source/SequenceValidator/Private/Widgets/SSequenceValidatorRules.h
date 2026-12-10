// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

namespace UE::Sequencer
{

class FSequenceValidator;
struct FSequenceValidationRuleInfo;

class SSequenceValidatorRules : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SSequenceValidatorRules)
	{}
		SLATE_ARGUMENT(TSharedPtr<const FSequenceValidator>, Validator)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:

	using FListItemPtr = TSharedPtr<FSequenceValidationRuleInfo>;

	TSharedRef<ITableRow> OnListGenerateItemRow(FListItemPtr Item, const TSharedRef<STableViewBase>& OwnerTable);

	void UpdateItemSource();

private:

	TSharedPtr<const FSequenceValidator> Validator;

	TSharedPtr<SListView<FListItemPtr>> ListView;
	TArray<FListItemPtr> ItemSource;
};

}  // namespace UE::Sequencer

