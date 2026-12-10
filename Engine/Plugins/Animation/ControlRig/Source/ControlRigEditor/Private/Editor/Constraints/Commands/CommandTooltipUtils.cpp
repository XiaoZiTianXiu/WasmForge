// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CommandTooltipUtils.h"

#include "Framework/Commands/UICommandInfo.h"
#include "IDocumentation.h"

namespace UE::ControlRigEditor
{
TSharedRef<SToolTip> CreateToolTip(TAttribute<FText> InToolTipText, const TSharedPtr<FUICommandInfo>& InCommand)
{
	const TSharedRef<IDocumentation> Documentation = IDocumentation::Get();
	if (!InCommand.IsValid())
	{
		return Documentation->CreateToolTip(MoveTemp(InToolTipText), nullptr, FString(), FString());
	}

	// Read the shortcut lazily so the tooltip reflects any rebinding. The link / excerpt name point at a documentation
	// excerpt named after the command; when none is authored the tooltip simply shows the text and the shortcut.
	const TAttribute<FText> Shortcut = TAttribute<FText>::CreateLambda([InCommand]
	{
		return InCommand->GetInputText();
	});

	return Documentation->CreateToolTip(
		MoveTemp(InToolTipText),
		nullptr,
		FString(TEXT("Shared/")) + InCommand->GetBindingContext().ToString(),
		InCommand->GetCommandName().ToString(),
		Shortcut
		);
}
}
