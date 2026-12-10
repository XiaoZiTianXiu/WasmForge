// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/ArrayND.h"
#include "Chaos/Core.h"
#include "Chaos/Complex.h"
#include "Chaos/UniformGrid.h"

namespace Chaos
{
class FFFT3
{
public:
	using FUniformGrid = TUniformGrid<FReal, 3>;
	using FArrayNDOfComplex = TArrayND<FComplex, 3>;

public:
	static void Transform(const FUniformGrid& Grid, const TArrayND<FVec3, 3>& Velocity, FArrayNDOfComplex& u, FArrayNDOfComplex& v, FArrayNDOfComplex& w);
	static void InverseTransform(const FUniformGrid& Grid, TArrayND<FVec3, 3>& Velocity, const FArrayNDOfComplex& u, const FArrayNDOfComplex& v, const FArrayNDOfComplex& w, const bool Normalize);
	static void MakeDivergenceFree(const FUniformGrid& Grid, FArrayNDOfComplex& u, FArrayNDOfComplex& v, FArrayNDOfComplex& w);
};
}
