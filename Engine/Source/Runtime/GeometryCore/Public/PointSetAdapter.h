// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VectorTypes.h"

namespace UE
{
namespace Geometry
{

using namespace UE::Math;

/**
 * TPointSetAdapter provides a very generic interface to an indexable list of points.
 * The list may be sparse, ie some indices may be invalid.
 */
template<typename RealType>
struct TPointSetAdapter
{
	/** Maximum point index */
	TFunction<int32()> MaxPointID;
	/** Number of points. If PointCount == MaxPointID, then there are no gaps in the index list */
	TFunction<int32()> PointCount;
	/** Returns true if this index valid */
	TFunction<bool(int32)> IsPoint;
	/** Get point at this index */
	TFunction<TVector<RealType>(int32)> GetPoint;

	/** Returns true if this point set has per-point normals */
	TFunction<bool()> HasNormals;
	/** Get the normal at a point index */
	TFunction<FVector3f(int32)> GetPointNormal;
};

typedef TPointSetAdapter<double> FPointSetAdapterd;
typedef TPointSetAdapter<float> FPointSetAdapterf;


} // end namespace UE::Geometry
} // end namespace UE