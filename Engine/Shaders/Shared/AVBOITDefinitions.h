// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
	AVBOITDefinitions.h: constants shared between the AVBOIT shaders and C++ code.
*/

#pragma once

// Depth-warp LUT entry: bits 0..15 = physical slice index (prefix sum of occupancy),
// bit 16 = this virtual slice is occupied, bits 17..21 = adaptive halving shift.
// The LUT is always indexed at the finest virtual resolution; the GPU warp build
// merges 2^shift finest slices per physical slice and records the shift per entry
// so the depth curve constants never change. CPU-built LUTs re-parametrize the
// curve instead and write shift 0.
#define AVBOIT_WARP_PHYS_MASK       0xFFFFu
#define AVBOIT_WARP_OCCUPIED_BIT    0x10000u
#define AVBOIT_WARP_SHIFT_OFFSET    17u
#define AVBOIT_WARP_SHIFT_MASK      0x1Fu

// Flags mirrored between FAVBOITParameters::Flags (HLSL) and EAVBOITFlags (C++).
#define AVBOIT_FLAG_ENABLED         0x1u
#define AVBOIT_FLAG_ADAPTIVE        0x2u
#define AVBOIT_FLAG_RGB             0x4u
#define AVBOIT_FLAG_DEBUG_WEIGHT    0x8u
#define AVBOIT_FLAG_DEBUG_ADD       0x10u
#define AVBOIT_FLAG_DEBUG_MUL       0x20u
#define AVBOIT_FLAG_DEBUG_SLICE     0x40u
#define AVBOIT_FLAG_WAVE_MERGE      0x80u
#define AVBOIT_FLAG_CHROMA_SKEW     0x100u
#define AVBOIT_FLAG_SAMPLE_POINT_Z  0x200u
#define AVBOIT_FLAG_SPLAT_COVERAGE  0x400u

// Coverage-weighted extinction splat (r.AVBOIT.SplatCoverage): MSAA SV_Coverage on the HW paths, conservative raster
// with analytic coverage in the Nanite SW path. 0 (default) compiles it out, leaving the binary splat.
#ifndef AVBOIT_SPLAT_COVERAGE
#define AVBOIT_SPLAT_COVERAGE       0
#endif

// MSAA samples of the HW splat targets.
#if AVBOIT_SPLAT_COVERAGE
#define AVBOIT_SPLAT_MSAA_SAMPLES   4
#else
#define AVBOIT_SPLAT_MSAA_SAMPLES   1
#endif

// r.AVBOIT.Visualize modes.
#define AVBOIT_VIS_STATS            1
#define AVBOIT_VIS_EXTINCTION       2
#define AVBOIT_VIS_LUT              3
#define AVBOIT_VIS_ZERODEPTH        4
#define AVBOIT_VIS_CURVE            5
#define AVBOIT_VIS_WARP             6
#define AVBOIT_VIS_WEIGHT           7
#define AVBOIT_VIS_ACCUM            8
#define AVBOIT_VIS_RESOLVE          9
#define AVBOIT_VIS_RASTERMODE       10
