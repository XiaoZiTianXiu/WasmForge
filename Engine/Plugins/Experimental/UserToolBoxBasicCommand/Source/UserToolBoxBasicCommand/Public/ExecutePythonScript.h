// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UTBBaseCommand.h"

#include "ExecutePythonScript.generated.h"

/**
 * 
 */
UCLASS()
class USERTOOLBOXBASICCOMMAND_API UExecutePythonScript : public UUTBBaseCommand
{
	GENERATED_BODY()
public:
	UExecutePythonScript() ;
private:
	UPROPERTY(EditAnywhere,Category="Python Command")
	FFilePath	ScriptPath;

	UPROPERTY(EditAnywhere,Category="Python Command")
	FString		Args;

public:
	virtual void Execute() override;
};
