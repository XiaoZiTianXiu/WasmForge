// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "EngineCommand.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
  void UEngineCommand::Execute()
 {
 	GEngine->Exec(GWorld, *Command);
 }