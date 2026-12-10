// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Package.h"
#include "DaySequenceEditorMenuContext.generated.h"

class FDaySequenceEditorToolkit;

UCLASS()
class UDaySequenceEditorMenuContext : public UObject
{
	GENERATED_BODY()
public:
	TWeakPtr<FDaySequenceEditorToolkit> Toolkit;
};
