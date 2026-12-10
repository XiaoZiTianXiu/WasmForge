// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class ISequencer;

class SExposeBindingWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SExposeBindingWidget){}
	SLATE_END_ARGS()


	void Construct(const FArguments& InArgs, TWeakPtr<ISequencer> InWeakSequencer);

private:

	void Reconstruct();

	void OnNewTextCommitted(const FText& InNewText, ETextCommit::Type CommitType);

	void ExposeAsName(FName InNewName);

	FReply RemoveFromExposedName(FName InNameToRemove);

private:

	/** The sequencer UI instance that is currently open */
	TWeakPtr<ISequencer> WeakSequencer;
};