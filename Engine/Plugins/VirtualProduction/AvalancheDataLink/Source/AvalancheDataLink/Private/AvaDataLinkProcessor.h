// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataLinkProcessor.h"
#include "AvaDataLinkProcessor.generated.h"

class IAvaSceneInterface;

UCLASS(Abstract)
class UAvaDataLinkProcessor : public UDataLinkProcessor
{
	GENERATED_BODY()

protected:
	IAvaSceneInterface* GetSceneInterface() const;
};
