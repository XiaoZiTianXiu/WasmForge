// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CommandsStyle.h"
#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

/**
 * 
 */
class INEDITORDOCUMENTATION_API FDocumentationCommands : public TCommands<FDocumentationCommands>
{
public:
	FDocumentationCommands() : TCommands<FDocumentationCommands>(TEXT("InEditorDocumentation"), NSLOCTEXT("Contexts", "InEditorDocumentation", "InEditorDocumentation Plugin"), NAME_None, FCommandsStyle::GetStyleSetName())
	{
	}

	// TCommands<...> implementation
	virtual void RegisterCommands() override;
	// TCommands<...> implementation

public:
	TSharedPtr<FUICommandInfo> OpenTutorial;
	TSharedPtr<FUICommandInfo> OpenSearch;
};