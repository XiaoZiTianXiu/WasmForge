// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/ViewModelPtr.h"
//#include "NavigationToolDefines.h"
#include "Items/NavigationToolSequence.h"
#include "Templates/UniquePtr.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::SequenceNavigator
{

//class FNavigationToolSequence;
class INavigationToolView;
class SNavigationToolTreeRow;

class SNavigationToolComment : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNavigationToolComment) {}
	SLATE_END_ARGS()

	virtual ~SNavigationToolComment() override;

	void Construct(const FArguments& InArgs
		, const FNavigationToolViewModelPtr& InItem
		, const TSharedRef<INavigationToolView>& InView
		, const TSharedRef<SNavigationToolTreeRow>& InRowWidget);

protected:
	FString GetMetaDataComment() const;

	FText GetCommentText() const;
	void OnCommentTextChanged(const FText& InNewText);
	void OnCommentTextCommitted(const FText& InNewText, const ETextCommit::Type InCommitType);

	FText GetTransactionText() const;

	FNavigationToolViewModelWeakPtr WeakItem;

	TWeakPtr<INavigationToolView> WeakView;

	TWeakPtr<SNavigationToolTreeRow> WeakRowWidget;
};

} // namespace UE::SequenceNavigator
