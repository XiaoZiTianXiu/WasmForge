// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifdef __cplusplus
#define CURVESKINNING_STATIC_ASSERT(bCondition, Message) static_assert(bCondition, Message)
#else
#define CURVESKINNING_STATIC_ASSERT(bCondition, Message)
#endif

#if defined(__cplusplus)
#define CURVESKINNING_UINT_TYPE unsigned int
#else
#define CURVESKINNING_UINT_TYPE uint
#endif

#define CURVESKINNING_BUFFER_REST_OFFSET_BITS 22
#define CURVESKINNING_BUFFER_REST_OFFSET_MAX ((1 << CURVESKINNING_BUFFER_REST_OFFSET_BITS) - 1)

#define CURVESKINNING_BUFFER_DEFORMED_OFFSET_BITS 22
#define CURVESKINNING_BUFFER_DEFORMED_OFFSET_MAX ((1 << CURVESKINNING_BUFFER_DEFORMED_OFFSET_BITS) - 1)

#define CURVESKINNING_MAX_CURVES 0xFFFF
#define CURVESKINNING_MAX_POINTS_PER_CURVE 0xFF

// Number of scalar floats per curve point (float3 position = 3 floats = 12 bytes).
// Use CURVESKINNING_FLOATS_PER_POINT in C++ arithmetic, CURVESKINNING_BYTES_PER_POINT
// in HLSL byte-address buffer arithmetic.
#define CURVESKINNING_FLOATS_PER_POINT 3
#define CURVESKINNING_BYTES_PER_POINT  12

#define CURVESKINNING_HEADER_SIZE_IN_BYTES 16u

#if !defined(__cplusplus) && !COMPILER_SUPPORTS_HLSL2021
struct FCurveSkinningHeader
{
	uint RestBufferOffset;
	uint NumPointsPerCurve;
	uint DeformedBufferOffset;
	uint CurrentSlot;
	uint NumCurves;
	uint PrevDeformedBufferOffset;
};

FCurveSkinningHeader UnpackCurveSkinningHeader(uint4 In)
{
	FCurveSkinningHeader Out;	
	Out.RestBufferOffset		= BitFieldExtractU32(In.x, CURVESKINNING_BUFFER_REST_OFFSET_BITS, 0u);
	Out.NumPointsPerCurve		= BitFieldExtractU32(In.x, 8u, CURVESKINNING_BUFFER_REST_OFFSET_BITS);
	Out.DeformedBufferOffset	= BitFieldExtractU32(In.y, CURVESKINNING_BUFFER_DEFORMED_OFFSET_BITS, 0u);
	Out.CurrentSlot				= BitFieldExtractU32(In.y, 1u, CURVESKINNING_BUFFER_DEFORMED_OFFSET_BITS);	
	Out.NumCurves				= BitFieldExtractU32(In.z, 16u, 0u);
	Out.PrevDeformedBufferOffset= BitFieldExtractU32(In.w, CURVESKINNING_BUFFER_DEFORMED_OFFSET_BITS, 0u);
	return Out;
}
#else
struct FCurveSkinningHeader
{
	CURVESKINNING_UINT_TYPE RestBufferOffset         : CURVESKINNING_BUFFER_REST_OFFSET_BITS;
	CURVESKINNING_UINT_TYPE NumPointsPerCurve        : 8;

	CURVESKINNING_UINT_TYPE DeformedBufferOffset     : CURVESKINNING_BUFFER_DEFORMED_OFFSET_BITS;
	CURVESKINNING_UINT_TYPE CurrentSlot              : 1;

	CURVESKINNING_UINT_TYPE NumCurves                : 16;
	CURVESKINNING_UINT_TYPE Unused                   : 16;

	CURVESKINNING_UINT_TYPE PrevDeformedBufferOffset : CURVESKINNING_BUFFER_DEFORMED_OFFSET_BITS;
	CURVESKINNING_UINT_TYPE Unused2                  : 10;
};
#endif
CURVESKINNING_STATIC_ASSERT(sizeof(FCurveSkinningHeader) == CURVESKINNING_HEADER_SIZE_IN_BYTES, "FCurveSkinningHeader must be 16 bytes");

#if !defined(__cplusplus)
FCurveSkinningHeader LoadCurveSkinningHeader(ByteAddressBuffer InBuffer, uint InPrimitiveIndex)
{
	#if !COMPILER_SUPPORTS_HLSL2021
	// When HLSL2021 is not support sizeof silently fails, so use the explicit header size 
	return UnpackCurveSkinningHeader(InBuffer.Load<uint4>(InPrimitiveIndex * CURVESKINNING_HEADER_SIZE_IN_BYTES));
	#else
	return InBuffer.Load<FCurveSkinningHeader>(InPrimitiveIndex * (uint)sizeof(FCurveSkinningHeader));
	#endif
}

float3 LoadCurveSkinningRestPosition(ByteAddressBuffer InBuffer, FCurveSkinningHeader InHeader, uint InCurveIndex, uint InPointIndex)
{
	// RestBufferOffset is expressed in number of "float"
	const uint AddressInBytes = InHeader.RestBufferOffset * 4u/*sizeof(float)*/ + (InCurveIndex * InHeader.NumPointsPerCurve + InPointIndex) * CURVESKINNING_BYTES_PER_POINT;
	return asfloat(InBuffer.Load3(AddressInBytes));
}

float3 LoadCurveSkinningDeformedPosition(ByteAddressBuffer InBuffer, FCurveSkinningHeader InHeader, uint InCurveIndex, uint InPointIndex, bool bPrevious)
{
	// DeformedBufferOffset and PrevDeformedBufferOffset are expressed in number of "float"
	const uint BaseOffset = (bPrevious ? InHeader.PrevDeformedBufferOffset : InHeader.DeformedBufferOffset) * 4u/*sizeof(float)*/; // Both Offset are in number of "float"
	const uint AddressInBytes = BaseOffset + (InCurveIndex * InHeader.NumPointsPerCurve + InPointIndex) * CURVESKINNING_BYTES_PER_POINT;
	return asfloat(InBuffer.Load3(AddressInBytes));
}

void StoreCurveSkinningDeformedPosition(RWByteAddressBuffer InBuffer, FCurveSkinningHeader InHeader, uint InCurveIndex, uint InPointIndex, bool bPrevious, float3 InPosition)
{
	// DeformedBufferOffset and PrevDeformedBufferOffset are expressed in number of "float"
	const uint BaseOffset = (bPrevious ? InHeader.PrevDeformedBufferOffset : InHeader.DeformedBufferOffset) * 4u/*sizeof(float)*/; // Both Offset are in number of "float"
	const uint AddressInBytes = BaseOffset + (InCurveIndex * InHeader.NumPointsPerCurve + InPointIndex) * CURVESKINNING_BYTES_PER_POINT;
	InBuffer.Store3(AddressInBytes, asuint(InPosition));
}
#endif