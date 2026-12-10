// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Templates/TupleFwd.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Interface.h"

#include "MovieSceneConsoleVariableTrackInterface.generated.h"

UINTERFACE(MinimalAPI)
class UMovieSceneConsoleVariableTrackInterface : public UInterface
{
	GENERATED_BODY()
};

class IMovieSceneConsoleVariableTrackInterface
{
public:
	GENERATED_BODY()

	virtual void GetConsoleVariablesForTrack(bool bOnlyIncludeChecked, TArray<TTuple<FString, FString>>& OutVariables) = 0;
	virtual bool IsConsoleVariableEnabled(const FString& ConsoleVariableName) = 0;
};
