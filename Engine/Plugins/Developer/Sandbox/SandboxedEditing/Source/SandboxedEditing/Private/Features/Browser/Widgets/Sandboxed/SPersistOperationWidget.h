// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::SandboxedEditing
{
class FStaticFileStateViewModel;
class FPersistOperationViewModel;

/** Displays all UI for persisting a sandbox */
class SPersistOperationWidget : public SCompoundWidget
{
public:
	
	SLATE_BEGIN_ARGS(SPersistOperationWidget){}
	SLATE_END_ARGS()
	
	void Construct(const FArguments& InArgs, const TSharedRef<FPersistOperationViewModel>& InViewModel);
	
private:
	
	/** Gets the view model being visualized. */
	TSharedPtr<FPersistOperationViewModel> ViewModel;

	bool IsPersistButtonEnabled() const;
	TSharedRef<SWidget> MakeButtonArea();

	FReply OnClickPersist() const;
	FReply OnClickCancel() const;
};
}

