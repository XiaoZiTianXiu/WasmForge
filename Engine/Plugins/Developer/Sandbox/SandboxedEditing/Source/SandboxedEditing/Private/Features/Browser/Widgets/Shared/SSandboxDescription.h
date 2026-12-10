// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/SlateDelegates.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SExpandableArea;
class SMultiLineEditableTextBox;

namespace UE::SandboxedEditing
{
class FSandboxMetaDataViewModel;

/** Allows editing a description. The description is displayed in an expandable area to save space. */
class SSandboxDescription : public SCompoundWidget
{
public:
	
	SLATE_BEGIN_ARGS(SSandboxDescription) {}
		/** Path to the sandbox for which the description is being edited. Returning unset disables the edit box. */
		SLATE_ATTRIBUTE(TOptional<FString>, SandboxPath)
	SLATE_END_ARGS()
	
	void Construct(const FArguments& InArgs, const TSharedRef<FSandboxMetaDataViewModel>& InMetaDataViewModel);
	
private:
	
	/** Used to edit the description. */
	TSharedPtr<FSandboxMetaDataViewModel> MetaDataViewModel;
	
	/** Path to the sandbox for which the description is being edited. */
	TAttribute<TOptional<FString>> SandboxPathAttr;
	
	/** Contains the description text */
	TSharedPtr<SMultiLineEditableTextBox> DescriptionTextCtrl;
	
	FText GetDescription() const;
	void OnDescriptionCommitted(const FText& InNewDescription, ETextCommit::Type InType) const;
};
}

