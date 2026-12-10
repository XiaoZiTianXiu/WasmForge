// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class ISlateMetaData;

/**
 * A static helper class which is used to easily construct various types of AutomationDriver specific SlateMetaData.
 */
class FDriverMetaData
{
public:

	/**
	 * @return the automation driver specific metadata type for specifying an Id for a widget
	 */
	static SLATE_API TSharedRef<ISlateMetaData> Id(FName Tag);
};
