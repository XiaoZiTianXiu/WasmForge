// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"

namespace UE
{
namespace Geometry
{


class IHoleFiller
{
public:
	TArray<int32> NewTriangles;

	virtual ~IHoleFiller() = default;

	virtual bool Fill(int32 GroupID = -1) = 0;	
};


} // end namespace UE::Geometry
} // end namespace UE