// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Core.h"
#include "Chaos/Declares.h"
#include "Chaos/ImplicitFwd.h"
#include "ChaosDebugDraw/ChaosDDTypes.h"
#include "Math/MathFwd.h"

#define UE_API CHAOS_API

#if CHAOS_DEBUG_DRAW

namespace Chaos
{
	struct FChaosDDImplicitObject
	{
		static UE_API void Draw(
			const FConstImplicitObjectPtr& Implicit,
			const FRigidTransform3& Transform, 
			const FColor& Color, 
			float LineThickness, 
			float Duration);
	};
}

namespace Chaos::Private
{
	void ChaosDDRenderImplicitObject(
		ChaosDD::Private::IChaosDDRenderer& Renderer, 
		const FConstImplicitObjectPtr& Implicit, 
		const FRigidTransform3& Transform,
		const FColor& Color,
		float LineThickness, 
		float Duration);
}

#endif

#undef UE_API
