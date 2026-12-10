// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TP_PuzzleGameMode.h"
#include "TP_PuzzlePlayerController.h"
#include "TP_PuzzlePawn.h"

ATP_PuzzleGameMode::ATP_PuzzleGameMode()
{
	// no pawn by default
	DefaultPawnClass = ATP_PuzzlePawn::StaticClass();
	// use our own player controller class
	PlayerControllerClass = ATP_PuzzlePlayerController::StaticClass();
}
