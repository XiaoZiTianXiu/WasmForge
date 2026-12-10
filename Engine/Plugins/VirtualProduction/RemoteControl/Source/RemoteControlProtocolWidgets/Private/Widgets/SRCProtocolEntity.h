// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FProtocolBindingViewModel;

/** Widget for a given FRemoteControlProtocolEntity implementation. */
class REMOTECONTROLPROTOCOLWIDGETS_API SRCProtocolEntity : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRCProtocolEntity)
	{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FProtocolBindingViewModel>& InViewModel);

private:
	/** ViewModel for a Protocol Binding. */
	TSharedPtr<FProtocolBindingViewModel> ViewModel;

	/** Creates the widget for the current Protocol Binding implementation struct. */
	TSharedRef<SWidget> CreateStructureDetailView();
};
