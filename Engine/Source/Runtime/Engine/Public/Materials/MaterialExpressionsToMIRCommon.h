// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_EDITOR

#include "Materials/MIR/MIREmitter.h"
#include "Materials/MaterialExpressionLocalPosition.h"
#include "Materials/MaterialExpressionTextureObjectFromCollection.h"
#include "Materials/MaterialExpressionViewProperty.h"
#include "Materials/MaterialExpressionWorldPosition.h"

class UTextureCollection;

#define UE_API ENGINE_API

namespace MaterialToMIR
{

// Inverse of MIR::FType::FromMaterialValueType. Returns the EMaterialValueType that best matches the given MIR type,
// or MCT_Unknown when no exact mapping exists. Useful when an MIR value has no backing UObject (e.g. textures produced
// by an FExtern) and the legacy material API still needs an EMaterialValueType.
UE_API EMaterialValueType MaterialValueTypeFromMIRType(MIR::FType Type);

// Maps a MIR analysis stage to its EShaderFrequency mask bit, for recording which shader stages reference a uniform.
UE_API EShaderFrequencyMask StageToShaderFrequencyMask(MIR::EStage Stage);

// Verifies that Input is connected to a real expression, tracing through any reroute nodes iteratively.
// Emits a compile error via Em.Errorf if the input is unconnected (or only connected through a dangling reroute chain).
void CheckInputIsConnected(MIR::FEmitter& Em, FExpressionInput& Input, const TCHAR* InputName);

// Emits the viewport UV (float2), normalized to [0,1] across the current view rect.
UE_API MIR::FValueRef EmitViewportUV(MIR::FEmitter& Em);

// Emits the unit vector from the surface toward the camera (float3, world space).
UE_API MIR::FValueRef EmitCameraVector(MIR::FEmitter& Em);

// Emits the camera vector reflected about the pixel normal (float3, world space).
UE_API MIR::FValueRef EmitReflectionVector(MIR::FEmitter& Em);

// Emits the depth of the current pixel from the camera (float).
UE_API MIR::FValueRef EmitPixelDepth(MIR::FEmitter& Em);

// Emits the minimum corner of the object's local-space bounding box (float3).
UE_API MIR::FValueRef EmitObjectLocalBoundsMin(MIR::FEmitter& Em);

// Emits the maximum corner of the object's local-space bounding box (float3).
UE_API MIR::FValueRef EmitObjectLocalBoundsMax(MIR::FEmitter& Em);

// Emits half the size (extent) of the pre-skinned local-space bounding box (float3).
UE_API MIR::FValueRef EmitPreSkinnedLocalBoundsHalf(MIR::FEmitter& Em);

// Emits the full size of the pre-skinned local-space bounding box (float3).
UE_API MIR::FValueRef EmitPreSkinnedLocalBoundsFull(MIR::FEmitter& Em);

// Emits the minimum corner of the pre-skinned local-space bounding box (float3).
UE_API MIR::FValueRef EmitPreSkinnedLocalBoundsMin(MIR::FEmitter& Em);

// Emits the maximum corner of the pre-skinned local-space bounding box (float3).
UE_API MIR::FValueRef EmitPreSkinnedLocalBoundsMax(MIR::FEmitter& Em);

// Emits the first sub-UV frame texture coordinates for sprite particles (float2).
UE_API MIR::FValueRef EmitParticleSubUVCoords0(MIR::FEmitter& Em);

// As EmitParticleSubUVCoords0, with a dependency operand to sequence it after another value.
UE_API MIR::FValueRef EmitParticleSubUVCoords0(MIR::FEmitter& Em, MIR::FValueRef Dependency);

// Emits the second (blend-target) sub-UV frame texture coordinates for sprite particles (float2).
UE_API MIR::FValueRef EmitParticleSubUVCoords1(MIR::FEmitter& Em);

// Emits the blend factor between the two sub-UV frames for sprite particles (float).
UE_API MIR::FValueRef EmitParticleSubUVLerp(MIR::FEmitter& Em);

// Emits the tangent-to-world rotation matrix for the current pixel (float3x3).
UE_API MIR::FValueRef EmitTangentToWorld(MIR::FEmitter& Em);

// Emits the pre-view translation that converts absolute to camera-relative (translated) world space (float3).
UE_API MIR::FValueRef EmitGetPreViewTranslation(MIR::FEmitter& Em);

// Emits the object local-to-world transform as a double-float (LWC) matrix.
UE_API MIR::FValueRef EmitGetLocalToWorldDF(MIR::FEmitter& Em);

// Emits the world-to-object-local transform as a double-float (LWC) matrix.
UE_API MIR::FValueRef EmitGetWorldToLocalDF(MIR::FEmitter& Em);

// Emits the world-to-object-local transform (float4x4).
UE_API MIR::FValueRef EmitGetWorldToLocal(MIR::FEmitter& Em);

// Emits the translated-world to camera-view transform (float4x4).
UE_API MIR::FValueRef EmitTranslatedWorldToCameraView(MIR::FEmitter& Em);

// Emits the translated-world to view transform (float4x4).
UE_API MIR::FValueRef EmitTranslatedWorldToView(MIR::FEmitter& Em);

// Emits the camera-view to translated-world transform (float4x4).
UE_API MIR::FValueRef EmitCameraViewToTranslatedWorld(MIR::FEmitter& Em);

// Emits the view to translated-world transform (float4x4).
UE_API MIR::FValueRef EmitViewToTranslatedWorld(MIR::FEmitter& Em);

// Emits the world-to-particle-local space transform (float4x4).
UE_API MIR::FValueRef EmitWorldToParticle(MIR::FEmitter& Em);

// Emits the world-to-particle-local space transform via its function accessor (float4x4).
UE_API MIR::FValueRef EmitGetWorldToParticle(MIR::FEmitter& Em);

// Emits the particle-local-to-world space transform (float4x4).
UE_API MIR::FValueRef EmitParticleToWorld(MIR::FEmitter& Em);

// Emits the particle-local-to-world space transform via its function accessor (float4x4).
UE_API MIR::FValueRef EmitGetParticleToWorld(MIR::FEmitter& Em);

// Emits the world-to-instance-local transform (float4x4).
UE_API MIR::FValueRef EmitGetWorldToInstance(MIR::FEmitter& Em);

// Emits the world-to-instance-local transform as a double-float (LWC) matrix.
UE_API MIR::FValueRef EmitGetWorldToInstanceDF(MIR::FEmitter& Em);

// Emits the instance-local-to-world transform as a double-float (LWC) matrix.
UE_API MIR::FValueRef EmitGetInstanceToWorldDF(MIR::FEmitter& Em);

// Emits the instance-local-to-world transform (float4x4).
UE_API MIR::FValueRef EmitGetInstanceToWorld(MIR::FEmitter& Em);

// Emits elapsed game time in seconds (float); affected by game pause.
UE_API MIR::FValueRef EmitGameTime(MIR::FEmitter& Em);

// Emits elapsed real time in seconds (float); unaffected by game pause.
UE_API MIR::FValueRef EmitRealTime(MIR::FEmitter& Em);

// Emits +1 for front-facing (non-mirrored) fragments and -1 for mirrored ones (float).
UE_API MIR::FValueRef EmitUnMirrored(MIR::FEmitter& Em);

// Emits the current frame index modulo 8 (int), for temporal/dither effects.
UE_API MIR::FValueRef EmitStateFrameIndexMod8(MIR::FEmitter& Em);

// Emits whether the material is currently being rendered into a global illumination pass (bool).
UE_API MIR::FValueRef EmitGIReplaceState(MIR::FEmitter& Em);

// Emits the illuminance (color) of the scene's main directional light (float3).
UE_API MIR::FValueRef EmitMainDirectionalLightIlluminance(MIR::FEmitter& Em);

// Emits the world-space direction toward the scene's main directional light (float3).
UE_API MIR::FValueRef EmitMainDirectionalLightDirection(MIR::FEmitter& Em);

// Emits the screen-space ddx of the decal's texture coordinates (float2).
UE_API MIR::FValueRef EmitDecalDDX(MIR::FEmitter& Em);

// Emits the screen-space ddy of the decal's texture coordinates (float2).
UE_API MIR::FValueRef EmitDecalDDY(MIR::FEmitter& Em);

// Emits the black-body radiation color for the given temperature in Kelvin (float3).
UE_API MIR::FValueRef EmitBlackBody(MIR::FEmitter& Em, MIR::FValueRef Temperature);

// Emits the Fresnel term (float); a null Normal defaults to the world-space pixel normal.
UE_API MIR::FValueRef EmitFresnel(MIR::FEmitter& Em, MIR::FValueRef Normal, MIR::FValueRef Exponent, MIR::FValueRef BaseReflectFraction);

// Emits and returns the Texture Coordinates value with given index (i.e. TexCoord0, TexCoord1, etc).
// Note: returned type is a float2
UE_API MIR::FValueRef EmitTexCoord(MIR::FEmitter& Em, int32 Index);

// Returns Attributes for a sample of Texture through FEmitter::TextureSample*, with the attributes set that follow from the
// kind of sample: a virtual texture sample ignores r.MipMapLODBias (bIgnoreMipMapLODBias).
UE_API MIR::FTextureSampleAttributes GetTextureSampleAttributes(MIR::FEmitter& Em, MIR::FValueRef Texture, const MIR::FTextureSampleAttributes& Attributes);

// Wraps a UV value with a pass-through marker extern whose Analyze callback sets the PotentiallyManipulateTexCoords flag.
UE_API MIR::FValueRef EmitPotentiallyManipulatedTexCoord(MIR::FEmitter& Em, MIR::FValueRef SourceUV);

// Emits and returns the local space position (float3) for the requested origin and offset mode.
UE_API MIR::FValueRef EmitLocalPosition(MIR::FEmitter& Em, ELocalPositionOrigin LocalOrigin, EPositionIncludedOffsets IncludedOffsets);

// Emits and returns the world space position for the requested offset mode. 
// Returned type is a float3 (camera-relative variants) or double3 (absolute variants).
UE_API MIR::FValueRef EmitWorldPosition(MIR::FEmitter& Em, EWorldPositionIncludedOffsets WorldPositionShaderOffset);

// Sanitizes to correct float/double type and returns InWorldPosition if it is valid.
// Otherwise emits and returns the world position with appropriate camera relative or absolute origin.
UE_API MIR::FValueRef EmitWorldPositionOrDefault(MIR::FEmitter& Em, MIR::FValueRef InWorldPosition, EPositionOrigin PositionOrigin);

enum class EActorOrObjectPosition
{
	Actor, Object,
};

// Emits and returns the actor's or object's world space position. Returned type is float3
// (CameraRelative) or double3 (Absolute). The HLSL composes
// Get[Previous]<Actor|Object>[Translated]WorldPosition(Parameters) based on emission context
// (previous frame, differential). Object has no previous-frame variant.
UE_API MIR::FValueRef EmitActorOrObjectPosition(MIR::FEmitter& Em, EActorOrObjectPosition Mode, EPositionOrigin Origin);

// Emits and returns the world space pixel normal value (float3).
UE_API MIR::FValueRef EmitPixelNormalWS(MIR::FEmitter& Em);

// Emits an exposed view property (camera position, view size, field of view, …); bInvProperty returns its inverse.
UE_API MIR::FValueRef EmitViewProperty(MIR::FEmitter& Em, EMaterialExposedViewProperty Property, bool bInvProperty = false);

// Emits and returns the vertex normal value (float3).
UE_API MIR::FValueRef EmitVertexNormal(MIR::FEmitter& Em);

// Emits and returns the vertex tangent value (float3).
UE_API MIR::FValueRef EmitVertexTangent(MIR::FEmitter& Em);

// Emits and returns the custom primitive data value with given index (float).
UE_API MIR::FValueRef EmitCustomPrimitiveDataFloat1(MIR::FEmitter& Em, int32 Index);

// Emits and returns the custom primitive data value starting from given index (float4).
// This is equivalent to `Em.Vector(EmitCustomPrimitiveDataFloat1(Em, 10), ..., EmitCustomPrimitiveDataFloat1(Em, 13))`.
UE_API MIR::FValueRef EmitCustomPrimitiveDataFloat4(MIR::FEmitter& Em, int32 Index);

} // MaterialToMIR

#undef UE_API

#endif // WITH_EDITOR
