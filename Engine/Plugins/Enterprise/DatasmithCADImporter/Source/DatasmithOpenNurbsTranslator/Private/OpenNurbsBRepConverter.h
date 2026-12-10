// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/UnrealMathUtility.h"

class ON_Brep;
class ON_3dVector;

class IOpenNurbsBRepConverter
{
public:
	virtual bool AddBRep(ON_Brep& Brep, const ON_3dVector& Offset) = 0;
	void SetScaleFactor(double NewScaleFactor)
	{
		ensure(!FMath::IsNearlyZero(NewScaleFactor));
		ScaleFactor = NewScaleFactor;
	}

protected:
	double ScaleFactor = 1; // mm to mm 
};

