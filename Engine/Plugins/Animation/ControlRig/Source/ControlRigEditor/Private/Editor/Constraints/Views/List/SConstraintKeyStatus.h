// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::ControlRigEditor
{
class FConstraintListItem;
class FConstraintsListViewModel;

/** Button reflecting (and toggling) the keyframe status of a constraint in the constraints list. */
class SConstraintKeyStatus : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SConstraintKeyStatus) {}
	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs,
		const TSharedPtr<FConstraintListItem>& InItem,
		const TSharedPtr<FConstraintsListViewModel>& InViewModel
		);

private:
	
	/** The constraint item this widget acts on. */
	TSharedPtr<FConstraintListItem> Item;
	/** View model used to query and mutate key status. */
	TSharedPtr<FConstraintsListViewModel> ViewModel;
	
	/** Adds an active keyframe for this constraint via the view model. */
	FReply OnClicked();

	/** Keyed/unkeyed icon based on whether the constraint has keys on its active channel. */
	const FSlateBrush* GetKeyBrush() const;
};
}