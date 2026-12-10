// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CameraCalibrationFactory.h"
#include "CameraCalibration.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraCalibrationFactory)


/* UCameraCalibrationFactory
 *******************************/

UCameraCalibrationFactory::UCameraCalibrationFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UCameraCalibration::StaticClass();
}


UObject* UCameraCalibrationFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn)
{
	return NewObject<UCameraCalibration>(InParent, InClass, InName, InFlags);
};
