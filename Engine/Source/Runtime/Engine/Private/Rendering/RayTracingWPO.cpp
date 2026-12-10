// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rendering/RayTracingWPO.h"

#if RHI_RAYTRACING

#include "ComponentRecreateRenderStateContext.h"
#include "ComponentReregisterContext.h"
#include "HAL/IConsoleManager.h"
#include "RenderingThread.h"
#include "Tasks/Task.h"

static TAutoConsoleVariable<int32> CVarRayTracingStaticMeshesWPO(
	TEXT("r.RayTracing.Geometry.StaticMeshes.WPO"),
	1,
	TEXT("World position offset evaluation for static meshes with EvaluateWPO enabled in ray tracing effects.\n")
	TEXT(" 0: static meshes with world position offset hidden in ray tracing.\n")
	TEXT(" 1: static meshes with world position offset visible in ray tracing, WPO evaluation enabled (default).\n")
	TEXT(" 2: static meshes with world position offset visible in ray tracing, WPO evaluation disabled.")
);

static TAutoConsoleVariable<int32> CVarRayTracingInstancesEvaluateWPO(
	TEXT("r.RayTracing.Geometry.InstancedStaticMeshes.EvaluateWPO"),
	0,
	TEXT("Whether to evaluate WPO on instanced static meshes\n")
	TEXT("  0 - never evaluate (default)\n")
	TEXT("  1 - evaluate, overriding r.RayTracing.Geometry.StaticMeshes.WPO\n")
	TEXT(" -1 - defer to r.RayTracing.Geometry.StaticMeshes.WPO")
);

static FAutoConsoleVariableSink CVarRayTracingWPOSink(FConsoleCommandDelegate::CreateLambda([]()
{
	static int32 CachedStaticMeshesWPO = CVarRayTracingStaticMeshesWPO.GetValueOnGameThread();
	static int32 CachedInstancesEvaluateWPO = CVarRayTracingInstancesEvaluateWPO.GetValueOnGameThread();

	const int32 StaticMeshesWPO = CVarRayTracingStaticMeshesWPO.GetValueOnGameThread();
	const int32 InstancesEvaluateWPO = CVarRayTracingInstancesEvaluateWPO.GetValueOnGameThread();

	if (CachedStaticMeshesWPO == StaticMeshesWPO && CachedInstancesEvaluateWPO == InstancesEvaluateWPO)
	{
		return;
	}

	CachedStaticMeshesWPO = StaticMeshesWPO;
	CachedInstancesEvaluateWPO = InstancesEvaluateWPO;

	// NV-JIRA UE-668: Do this as a task on the game thread to break up a possible
	// reentry call to USkeletalMeshComponent::PostAnimEvaluation if BP toggles this CVar
	UE::Tasks::Launch(UE_SOURCE_LOCATION, []()
	{
		// Easiest way to update all static scene proxies is to recreate them
		FlushRenderingCommands();
		FGlobalComponentReregisterContext ReregisterContext;

	}, UE::Tasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::GameThreadNormalPri);
}));

static TAutoConsoleVariable<int32> CVarRayTracingNaniteProxyMeshesWPO(
	TEXT("r.RayTracing.Geometry.NaniteProxies.WPO"),
	1,
	TEXT("Whether to evaluate world position offset in Nanite proxy meshes ray tracing representation.\n")
	TEXT("0 - disabled;\n")
	TEXT("1 - enabled (default);"),
	FConsoleVariableDelegate::CreateLambda([](IConsoleVariable* InVariable)
		{
			FGlobalComponentRecreateRenderStateContext Context;
		}),
	ECVF_RenderThreadSafe
);

FRayTracingWPOConfig ResolveRayTracingWPOConfig(const FRayTracingWPOInputs& Inputs)
{
	FRayTracingWPOConfig Config;

	if (!Inputs.bHasValidRayTracingGeometry)
	{
		return Config;
	}

	const bool bWantsWorldPositionOffset =
		Inputs.bMaterialsUseWorldPositionOffset &&
		Inputs.bEvaluateWorldPositionOffset &&
		Inputs.bEvaluateWorldPositionOffsetInRayTracing;

	if (!bWantsWorldPositionOffset)
	{
		Config.bHasRayTracingRepresentation = true;
		return Config;
	}

	const int32 StaticMeshesWPOMode = CVarRayTracingStaticMeshesWPO.GetValueOnAnyThread();

	Config.bHasRayTracingRepresentation = StaticMeshesWPOMode != 0;
	Config.bDynamicRayTracingGeometry = StaticMeshesWPOMode == 1;

	if (Inputs.bNaniteProxyMesh && CVarRayTracingNaniteProxyMeshesWPO.GetValueOnAnyThread() == 0)
	{
		Config.bDynamicRayTracingGeometry = false;
	}

	if (Inputs.bInstanced)
	{
		const int32 InstancedWPOMode = CVarRayTracingInstancesEvaluateWPO.GetValueOnAnyThread();

		// Negative means defer to whatever the static mesh policy decided, otherwise instanced primitives are forced on or off independently of it.
		if (InstancedWPOMode >= 0)
		{
			Config.bDynamicRayTracingGeometry = InstancedWPOMode != 0;
		}
	}

	// A dynamic geometry only exists to replace a static one, so it can never be the sole representation.
	Config.bDynamicRayTracingGeometry &= Config.bHasRayTracingRepresentation;

	// Applied last so the refusal is only reported for a primitive that would genuinely have been given one.
	if (!Inputs.bSupportsPerInstanceDynamicGeometry)
	{
		Config.bPerInstanceDynamicGeometryRefused = Config.bDynamicRayTracingGeometry;
		Config.bDynamicRayTracingGeometry = false;
	}

	return Config;
}

#endif // RHI_RAYTRACING
