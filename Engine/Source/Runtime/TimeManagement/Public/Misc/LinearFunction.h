// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::TimeManagement
{
/** Represents a linear function: f(x) = a*x + b */
struct FLinearFunction
{
	/** The a in "f(x) = a*x + b" */
	double Slope = 1;
	/** The b in "f(x) = a*x + b" */
	double Offset = 0;

	/** Computes the function value using X as input. */
	double Evaluate(double X) const 
	{ 
		return X * Slope + Offset; 
	}
};
}
