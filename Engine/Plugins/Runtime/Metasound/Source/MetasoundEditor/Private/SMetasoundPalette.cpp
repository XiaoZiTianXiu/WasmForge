// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SMetasoundPalette.h"
#include "MetasoundEditorGraphSchema.h"

void SMetasoundPalette::Construct(const FArguments& InArgs)
{
	SGraphPalette::Construct(SGraphPalette::FArguments().AutoExpandActionMenu(true));
}

void SMetasoundPalette::CollectAllActions(FGraphActionListBuilderBase& OutAllActions)
{
	if (const UMetasoundEditorGraphSchema* Schema = GetDefault<UMetasoundEditorGraphSchema>())
	{
		FGraphActionMenuBuilder ActionMenuBuilder;
		Schema->GetPaletteActions(ActionMenuBuilder);
		OutAllActions.Append(ActionMenuBuilder);
	}
}
