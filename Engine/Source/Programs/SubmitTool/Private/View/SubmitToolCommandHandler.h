// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


class FModelInterface;
class FUICommandList;

class FSubmitToolCommandHandler
{
public:
	void AddToCommandList(FModelInterface * InModelInterface, TSharedRef<FUICommandList> CommandList);

private:

#if !UE_BUILD_SHIPPING
	void OnWidgetReflectCommandPressed();
	void OnForceCrashCommandPressed();
#endif

	void OnHelpCommandPressed();
	void OnExitCommandPressed();

private:
	FModelInterface* ModelInterface;
};