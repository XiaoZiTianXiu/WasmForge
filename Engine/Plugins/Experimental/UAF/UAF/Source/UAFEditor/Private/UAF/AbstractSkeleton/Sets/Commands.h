// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"
#include "UAFStyle.h"

class FUICommandInfo;

namespace UE::UAF::Editor
{
	class FSetBindingEditorCommands : public TCommands<FSetBindingEditorCommands>
	{
	public:
		FSetBindingEditorCommands()
			: TCommands<FSetBindingEditorCommands>
			(
				TEXT("SetBindingEditorCommands"),
				NSLOCTEXT("SetBindingEditorCommands", "SetBindingEditorCommands", "Set Binding Editor Commands"),
				NAME_None,
				FUAFStyle::Get().GetStyleSetName()
			)
		{
		}

		virtual void RegisterCommands() override;

		TSharedPtr<FUICommandInfo> UnbindSelection;
		TSharedPtr<FUICommandInfo> SelectWithChildren;
	};

}