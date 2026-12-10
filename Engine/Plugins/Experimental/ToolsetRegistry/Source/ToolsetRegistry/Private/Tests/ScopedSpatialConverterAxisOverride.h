// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolsetRegistry/SpatialConverter.h"

namespace UE::ToolsetRegistry::Tests
{
	/**
	 * Forces the axis display coordinate system that FSpatialConverter reads to a fixed value for the
	 * lifetime of this object, then restores the previous override state.
	 *
	 * See FSpatialConverter's class comment for why this uses a private test hook instead of
	 * swapping the shared IAxisDisplayInfo modular feature.
	 *
	 * By default also force-enables the ToolsetRegistry.EnableLUFSpatialConversion CVar for the scope's
	 * lifetime, since that CVar is off by default: a test simulating LUF display mode wants to
	 * exercise the LUF path regardless of the flag's real, out-of-editor-config value, without
	 * every such test separately having to know the feature is gated. Pass
	 * bInSpatialConversionEnabled = false to simulate LUF display with the CVar off.
	 */
	class FScopedSpatialConverterAxisOverride
	{
	public:
		explicit FScopedSpatialConverterAxisOverride(EAxisList::Type InCoordinateSystem, bool bInSpatialConversionEnabled = true)
			: PreviousOverride(FSpatialConverter::TestOverrideCoordinateSystem)
			, PreviousSpatialConversionOverride(FSpatialConverter::TestOverrideSpatialConversionEnabled)
		{
			FSpatialConverter::TestOverrideCoordinateSystem = InCoordinateSystem;
			FSpatialConverter::TestOverrideSpatialConversionEnabled = bInSpatialConversionEnabled;
		}

		~FScopedSpatialConverterAxisOverride()
		{
			FSpatialConverter::TestOverrideCoordinateSystem = PreviousOverride;
			FSpatialConverter::TestOverrideSpatialConversionEnabled = PreviousSpatialConversionOverride;
		}

		FScopedSpatialConverterAxisOverride(const FScopedSpatialConverterAxisOverride&) = delete;
		FScopedSpatialConverterAxisOverride& operator=(const FScopedSpatialConverterAxisOverride&) = delete;

	private:
		TOptional<EAxisList::Type> PreviousOverride;
		TOptional<bool> PreviousSpatialConversionOverride;
	};
}
