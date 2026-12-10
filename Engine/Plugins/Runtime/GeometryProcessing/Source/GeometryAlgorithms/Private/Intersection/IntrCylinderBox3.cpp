// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Intersection/IntrCylinderBox3.h"

#include "BoxTypes.h"

#include "GteUtil.h"

THIRD_PARTY_INCLUDES_START
#include "ThirdParty/GTEngine/Mathematics/GteIntrAlignedBox3Cylinder3.h"
THIRD_PARTY_INCLUDES_END

template <typename RealType>
bool UE::Geometry::DoesCylinderIntersectBox(
	const UE::Geometry::TAxisAlignedBox3<RealType>& Box,
	const UE::Geometry::TVector<RealType>& CylinderCenter,
	const UE::Geometry::TVector<RealType>& CylinderDirection,
	RealType CylinderRadius,
	RealType CylinderHeight)
{
	using namespace UE::Geometry;

	if (Box.IsEmpty())
	{
		return false;
	}

	typedef gte::TIQuery<RealType, gte::AlignedBox3<RealType>, gte::Cylinder3<RealType>> QueryType;
	QueryType Query;
	struct QueryType::Result Output = Query(
		gte::AlignedBox3<RealType>(Convert(Box.Min), Convert(Box.Max)),
		gte::Cylinder3(gte::Line3<RealType>(Convert(CylinderCenter), Convert(CylinderDirection)), CylinderRadius, CylinderHeight));
	return Output.intersect;
}

template bool GEOMETRYALGORITHMS_API UE::Geometry::DoesCylinderIntersectBox(
	const UE::Geometry::TAxisAlignedBox3<float>& Box,
	const UE::Geometry::TVector<float>& CylinderCenter,
	const UE::Geometry::TVector<float>& CylinderDirection,
	float CylinderRadius,
	float CylinderHeight);
template bool GEOMETRYALGORITHMS_API UE::Geometry::DoesCylinderIntersectBox(
	const UE::Geometry::TAxisAlignedBox3<double>& Box,
	const UE::Geometry::TVector<double>& CylinderCenter,
	const UE::Geometry::TVector<double>& CylinderDirection,
	double CylinderRadius,
	double CylinderHeight);