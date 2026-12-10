// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SExpandableArea;

namespace UE::ControlRigEditor
{
class FConstraintsDisplayModeViewModel;
class FConstraintsListViewModel;
struct FConstraintsViewModels;

/** Root widget for editing and viewing constraints in the constraints window. */
class SConstraintsEdition : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SConstraintsEdition){}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FConstraintsViewModels& InViewModels);
	
private:
	
	/** Widget displaying the list area. Needed to expand when something becomes selected in the list due to a user action.  */
	TSharedPtr<SExpandableArea> ListArea;

	/** Queried on every list rebuild to collapse the list area when the last constraint goes and expand it when the first one arrives. */
	TSharedPtr<FConstraintsListViewModel> ListViewModel;

	/** Whether any constraint existed at the last list rebuild. Only a change of this toggles the list area, so a manual expand or collapse otherwise sticks. */
	bool bHadAnyConstraints = false;

	void OnRequestShowListArea() const;

	/** Collapses or expands the list area when the world goes from having constraints to having none, or the other way around. */
	void OnListChanged();
};
}


