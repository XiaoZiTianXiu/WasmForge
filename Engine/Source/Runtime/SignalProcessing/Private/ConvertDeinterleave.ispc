// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

export void ConvertDeinterleave_2_2(
	const uniform float InSampleData[],
	uniform float* uniform OutputChannelPtrs[],
	const uniform float ChannelGains[],
	const uniform int NumFrames)
{
	uniform float* uniform Out0 = OutputChannelPtrs[0];
	uniform float* uniform Out1 = OutputChannelPtrs[1];
	
	const uniform float G00 = ChannelGains[0];
	const uniform float G01 = ChannelGains[1];
	const uniform float G10 = ChannelGains[2];
	const uniform float G11 = ChannelGains[3];
	
	uniform float* uniform InPtr = (uniform float* uniform)InSampleData;
	
	uniform int f = 0;
	for (; f + programCount <= NumFrames; f += programCount)
	{
		float In0, In1;
		aos_to_soa2(&InPtr[f * 2], &In0, &In1);
		
		Out0[f + programIndex] = In0 * G00 + In1 * G01;
		Out1[f + programIndex] = In0 * G10 + In1 * G11;
	}
	
	// Scalar tail for remaining frames
	for (uniform int ff = f; ff < NumFrames; ff++)
	{
		uniform float i0 = InSampleData[ff * 2];
		uniform float i1 = InSampleData[ff * 2 + 1];
		Out0[ff] = i0 * G00 + i1 * G01;
		Out1[ff] = i0 * G10 + i1 * G11;
	}
}
