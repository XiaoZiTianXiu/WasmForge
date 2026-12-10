// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HarmonixMetasound/Common.h"
#include "HarmonixDsp/AudioAnalysis/FFTAnalyzer.h"
#include "MetasoundDataReferenceMacro.h"

DECLARE_METASOUND_DATA_REFERENCE_TYPES(
	FHarmonixFFTAnalyzerResults,
	HARMONIXMETASOUND_API,
	FHarmonixFFTAnalyzerResultsTypeInfo,
	FHarmonixFFTAnalyzerResultsReadRef,
	FHarmonixFFTAnalyzerResultsWriteRef);