// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Axis.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Misc/Optional.h"
#include "ToolsetRegistry/ToolsetJsonConverter.h"

namespace UE::ToolsetRegistry::Tests { class FScopedSpatialConverterAxisOverride; }

namespace UE::ToolsetRegistry
{
	/**
	 * Base class for JSON converters whose behavior depends on the editor's axis display
	 * coordinate system. Centralizes the axis-conversion math and the seam used to read the current
	 * display mode, so each subclass only has to decide *when* to apply it.
	 *
	 * LUF conversion is additionally gated behind the ToolsetRegistry.EnableLUFSpatialConversion
	 * CVar (off by default), independent of the editor's own axis display setting, so the feature
	 * can be disabled in the field without a rebuild while it is validated.
	 *
	 * Tests exercise the LUF code path through FScopedSpatialConverterAxisOverride, which sets
	 * TestOverrideCoordinateSystem via friendship, rather than by swapping the shared
	 * IAxisDisplayInfo modular feature registration. That registration is also read by unrelated
	 * editor UI code (Slate widgets, viewport gizmos) that may be running concurrently in a live
	 * editor, so temporarily pointing it at a fake implementation for a test is a process-wide
	 * change with a blast radius bigger than the test itself. This keeps the override local to
	 * these converters and GatherInstructions. By default the same override also force-enables the
	 * CVar for its scope, so a test simulating LUF display mode doesn't separately need to know
	 * about the feature flag. Its bInSpatialConversionEnabled parameter simulates the CVar off.
	 */
	class FSpatialConverter : public FToolsetJsonConverter
	{
	public:
		// FToolsetRegistry::OnGatherInstructions listener. In LUF axis display, adds the instruction that
		// tells the model whether tool calls convert spatial values to and from LUF.
		static void GatherInstructions(TArray<FString>& OutInstructions);

	protected:
		// True when spatial values should convert to/from LUF: the ToolsetRegistry.EnableLUFSpatialConversion
		// CVar is on (off by default while this conversion is validated) and the editor's axis display is
		// currently set to LUF.
		static bool IsLUFSpatialConversionActive();

		// Builds the wire format for a spatial FVector. When LUF spatial conversion is active this is
		// {left, up, forward}; otherwise {x, y, z} (matching FVector's own field names). Input is
		// accepted in either shape regardless of the current display mode (see ImportLeftUpForwardVector),
		// so a caller that already knows which space its data is in doesn't need to match the editor's
		// current mode. bIsScale skips the Left/Right negation, since a scale isn't directional; the
		// field names still relabel either way.
		//
		// The Property-taking overload additionally carries over Property's own authored schema
		// description (e.g. a UPARAM's doc comment), which the shape alone wouldn't have. Use the
		// no-argument overload instead when there's no single real property to describe -- e.g.
		// FToolsetTransformConverter's translation/scale3D fields, which are the same shape for every
		// FTransform property regardless of what that property's own description says.
		static TSharedPtr<FJsonObject> VectorJsonSchema();
		static TSharedPtr<FJsonObject> VectorJsonSchema(TNotNull<const FProperty*> Property);
		static TSharedPtr<FJsonValue> VectorToJson(const FVector& EngineVector, bool bIsScale = false);

		// Same idea for FRotator: {left, up, forward} degrees when LUF spatial conversion is active
		// (matching the Details panel's own Forward/Left/Up rotation-widget labels), else {pitch, yaw, roll}.
		static TSharedPtr<FJsonObject> RotatorJsonSchema();
		static TSharedPtr<FJsonObject> RotatorJsonSchema(TNotNull<const FProperty*> Property);
		static TSharedPtr<FJsonValue> RotatorToJson(const FRotator& EngineRotator);

		// Imports a {left, up, forward} vector or rotator, a shape accepted in any display mode.
		// Unhandled when JsonObject names none of those axes, or gives one that is not a number, so the generic
		// struct import reads it instead; the value is then left untouched. Rejected when ImportFlags require every
		// axis and one is missing.
		static FToolsetJsonImportResult ImportLeftUpForwardVector(
			const TSharedPtr<FJsonObject>& JsonObject, FVector& InOutVector, bool bIsScale,
			TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags);
		static FToolsetJsonImportResult ImportLeftUpForwardRotator(
			const TSharedPtr<FJsonObject>& JsonObject, FRotator& InOutRotator,
			TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags);

		// Copies Property's own authored schema description onto Schema, if it has one. For use when
		// Schema was built by hand rather than derived from Property's own reflection (e.g. the
		// no-argument VectorJsonSchema()/RotatorJsonSchema() overloads, or FToolsetTransformConverter's
		// own top-level schema), so it isn't otherwise silently dropped.
		static void ApplyPropertyDescription(
			const TSharedPtr<FJsonObject>& Schema, TNotNull<const FProperty*> Property);

	private:
		friend class UE::ToolsetRegistry::Tests::FScopedSpatialConverterAxisOverride;

		static bool IsLUFAxisDisplay();
		static bool IsLUFSpatialConversionEnabled();

		static TOptional<EAxisList::Type> TestOverrideCoordinateSystem;
		static TOptional<bool> TestOverrideSpatialConversionEnabled;
	};
}
