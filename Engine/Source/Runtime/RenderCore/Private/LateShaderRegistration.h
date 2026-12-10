// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/Function.h"

class FShaderPipelineType;
class FShaderType;
class FVertexFactoryType;

#if WITH_EDITOR
namespace UE::LateShaderRegistration::Private
{
	/**
	 * True once shader types are initialized with late registration enabled. Types constructed then are staged instead
	 * of linked into the type lists, name maps and sorted arrays: code that walks those assumes it can read every
	 * type's source. ProcessLateShaderRegistrations publishes a staged type, by calling Publish, once it can.
	 */
	bool ShouldStageLateTypes();
	void StageLateType(FShaderType* Type, TUniqueFunction<void()>&& Publish);
	void StageLateType(FVertexFactoryType* Type, TUniqueFunction<void()>&& Publish);
	void StageLateType(FShaderPipelineType* Type, TUniqueFunction<void()>&& Publish);

	/** For destructors: true if Type was staged and never published. Forgets it. */
	bool UnstageLateType(const FShaderType* Type);
	bool UnstageLateType(const FVertexFactoryType* Type);
	bool UnstageLateType(const FShaderPipelineType* Type);
}

/**
 * Takes a published type back out of the type lists, name maps and sorted arrays and stages it as a late type, to be
 * published again by ProcessLateShaderRegistrations. Defined next to each type's registration. Game thread only.
 */
struct FLateShaderRegistrationAccess
{
	static void Restage(FShaderType* Type);
	static void Restage(FVertexFactoryType* Type);
	static void Restage(FShaderPipelineType* Type);
};
#endif // WITH_EDITOR
