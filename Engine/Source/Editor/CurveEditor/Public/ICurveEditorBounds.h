// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

struct ICurveEditorBounds
{
	virtual ~ICurveEditorBounds()= default;

	virtual void GetInputBounds(double& OutMin, double& OutMax) const = 0;
	virtual void SetInputBounds(double InMin, double InMax) = 0;
};


struct FStaticCurveEditorBounds : ICurveEditorBounds
{
	double InputMin = 0.0;
	double InputMax = 1.0;

	virtual void GetInputBounds(double& OutMin, double& OutMax) const override final
	{
		OutMin = InputMin;
		OutMax = InputMax;
	}

	virtual void SetInputBounds(double InMin, double InMax) override final
	{
		InputMin = InMin;
		InputMax = InMax;
	}
};
