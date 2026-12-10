// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ClassTemplateEditorSubsystem.h"

#include "PCGClassTemplate.generated.h"


UCLASS(Hidden)
class UPCGNativeSettingsClassTemplate : public UPluginClassTemplate
{
	GENERATED_UCLASS_BODY()

protected:
	virtual FString GetFilename() const override;
};

UCLASS(Hidden)
class UPCGNativeNodeClassTemplate : public UPluginClassTemplate
{
	GENERATED_UCLASS_BODY()
	
protected:
	virtual FString GetFilename() const override;
};