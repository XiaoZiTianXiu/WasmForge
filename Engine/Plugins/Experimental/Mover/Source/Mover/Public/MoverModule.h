// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

struct IConsoleCommand;
class UWorld;

namespace UE::Mover
{
	extern int32 DisableDataCopyInPlace;
}

class FMoverModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	void ShowTrajectory(const TArray<FString>& Args, UWorld* World);
	void ShowTrail(const TArray<FString>& Args, UWorld* World);
	void ShowCorrections(const TArray<FString>& Args, UWorld* World);
	
private:
	TArray<IConsoleCommand*> ConsoleCommands;
};
