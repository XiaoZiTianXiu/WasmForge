// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimDetailsSearchBox.h"

#include "EditorModeManager.h"
#include "Widgets/Input/SSearchBox.h"

namespace UE::ControlRigEditor
{
	void SAnimDetailsSearchBox::Construct(const FArguments& InArgs)
	{
		OnSearchTextChangedDelegate = InArgs._OnSearchTextChanged;

		ChildSlot
		[
			SNew(SSearchBox)
			.OnTextChanged(this, &SAnimDetailsSearchBox::OnSearchTextChanged)
			.OnTextCommitted(this, &SAnimDetailsSearchBox::OnSearchTextCommitted)
		];

		// Reset the search text as if the user committed it
		OnSearchTextCommitted(FText::GetEmpty(), ETextCommit::Default);
	}

	void SAnimDetailsSearchBox::OnSearchTextChanged(const FText& NewText)
	{
		SearchText = NewText;

		OnSearchTextChangedDelegate.ExecuteIfBound();
	}

	void SAnimDetailsSearchBox::OnSearchTextCommitted(const FText& NewText, ETextCommit::Type CommitInfo)
	{
		SearchText = NewText;

		OnSearchTextChangedDelegate.ExecuteIfBound();
	}
}
