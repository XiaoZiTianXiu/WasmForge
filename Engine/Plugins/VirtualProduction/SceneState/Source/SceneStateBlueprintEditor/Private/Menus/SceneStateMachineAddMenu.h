// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FUICommandList;
class SWidget;

namespace UE::SceneState::Editor
{

class FStateMachineAddMenu : public TSharedFromThis<FStateMachineAddMenu>
{
public:
	FStateMachineAddMenu();

	void BindCommands(const TSharedRef<FUICommandList>& InCommandList);

	static FName GetMenuName()
	{
		return TEXT("SceneStateMachineAddMenu");
	}

	TSharedRef<SWidget> GenerateWidget(); 

private:
	TSharedRef<FUICommandList> CommandList;
};

} // UE::SceneState::Editor
