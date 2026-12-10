// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassNavMeshNavigationTrait.h"

#include "MassCommonFragments.h"
#include "MassEntityTemplateRegistry.h"
#include "MassNavigationFragments.h"
#include "MassNavMeshNavigationFragments.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassNavMeshNavigationTrait)

void UMassNavMeshNavigationTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	BuildContext.RequireFragment<FMassMoveTargetFragment>();

	BuildContext.AddFragment<FAgentRadiusFragment>();
	BuildContext.AddFragment<FAgentHeightFragment>();

	BuildContext.AddFragment<FMassNavMeshCachedPathFragment>();
	BuildContext.AddFragment<FMassNavMeshShortPathFragment>();

	BuildContext.AddFragment<FMassNavMeshBoundaryFragment>();	
}
