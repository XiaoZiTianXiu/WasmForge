// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Polyline.h"

namespace UE
{
namespace Geometry
{

template<typename T>
using TPolyline3 = TPolyline<T, 3>;

typedef TPolyline3<double> FPolyline3d;
typedef TPolyline3<float> FPolyline3f;


} // end namespace UE::Geometry
} // end namespace UE
