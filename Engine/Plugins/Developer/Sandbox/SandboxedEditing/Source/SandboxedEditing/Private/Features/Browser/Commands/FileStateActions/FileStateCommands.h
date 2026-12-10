// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::SandboxedEditing
{
/** Commands used for actions performed on sandboxed files (usually on selected items in SFileStateListView). */
class FFileStateCommands : public TCommands<FFileStateCommands>
{
public:
	
	FFileStateCommands();
	
	//~ Begin TCommands Interface
	virtual void RegisterCommands() override;
	//~ End TCommands Interface
	
	/** Opens the content browser to this file*/
	TSharedPtr<FUICommandInfo> BrowseToAsset;
	/** Shows sandbox root directory in the system file explorer. */
	TSharedPtr<FUICommandInfo> ShowRootInExplorer;
	/** Shows the file's sandboxed counterpart in the system file explorer. */
	TSharedPtr<FUICommandInfo> ShowFileInExplorer;
	
	/** Persists the selected files. */
	TSharedPtr<FUICommandInfo> PersistSelected;
};
}

