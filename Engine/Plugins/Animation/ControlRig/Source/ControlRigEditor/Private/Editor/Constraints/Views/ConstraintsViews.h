// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor/Constraints/ViewModels/ConstraintsViewModels.h"
#include "Picking/SocketPickingView.h"
#include "SConstraintsEdition.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

namespace UE::ControlRigEditor
{
/** Holds the views for the constraints editor, which display notifications, dialogs, etc. requested by the view models. */
struct FConstraintsViews
{
	/** The widget for editing the list of constraints, shown in the Constraints tab. */
	const TSharedRef<SConstraintsEdition> ConstraintsEditionWidget;

	/** Opens the socket chooser when the actor-picking view model requests it. */
	const TSharedRef<FSocketPickingView> SocketPickingView;

	explicit FConstraintsViews(const FConstraintsViewModels& InViewModels)
		: ConstraintsEditionWidget(SNew(SConstraintsEdition, InViewModels))
		, SocketPickingView(MakeShared<FSocketPickingView>(InViewModels.ActorPickingViewModel))
	{}
};
}
