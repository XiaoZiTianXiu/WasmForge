// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	DirectionalLightComponent.cpp: DirectionalLightComponent implementation.
=============================================================================*/

#include "Components/DirectionalLightComponent.h"
#include "Components/DirectionalLightSceneProxy.h"
#include "LightSceneProxy.h"
#include "Math/InverseRotationMatrix.h"
#include "UObject/ConstructorHelpers.h"
#include "RenderUtils.h"
#include "SceneInterface.h"
#include "SceneView.h"
#include "Engine/Texture2D.h"
#include "SceneManagement.h"
#include "Engine/DirectionalLight.h"
#include "UObject/UE5MainStreamObjectVersion.h"
#include "UObject/UE5ReleaseStreamObjectVersion.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DirectionalLightComponent)

static float GMaxCSMRadiusToAllowPerObjectShadows = 8000;
static FAutoConsoleVariableRef CVarMaxCSMRadiusToAllowPerObjectShadows(
	TEXT("r.MaxCSMRadiusToAllowPerObjectShadows"),
	GMaxCSMRadiusToAllowPerObjectShadows,
	TEXT("Only stationary lights with a CSM radius smaller than this will create per object shadows for dynamic objects.")
	);

static TAutoConsoleVariable<float> CVarPerObjectCastDistanceRadiusScale(
	TEXT("r.Shadow.PerObjectCastDistanceRadiusScale"),
	8.0f,
	TEXT("PerObjectCastDistanceRadiusScale The scale factor multiplied with the radius of the object to calculate the maximum distance a per-object directional shadow can reach. This will only take effect after a certain (large) radius. Default is 8 times the object radius."),
	ECVF_RenderThreadSafe
	);
static TAutoConsoleVariable<float> CVarPerObjectCastDistanceMin(
	TEXT("r.Shadow.PerObjectCastDistanceMin"),
	(float)UE_FLOAT_HUGE_DISTANCE / 32.0f,
	TEXT("Minimum cast distance for Per-Object shadows, i.e., CastDistDance = Max(r.Shadow.PerObjectCastDistanceRadiusScale * object-radius, r.Shadow.PerObjectCastDistanceMin).\n")
	TEXT("  Default: UE_FLOAT_HUGE_DISTANCE / 32.0f"),
	ECVF_RenderThreadSafe
	);

ENGINE_API int32 GFarShadowStaticMeshLODBias = 0;
FAutoConsoleVariableRef CVarFarShadowStaticMeshLODBias(
	TEXT("r.Shadow.FarShadowStaticMeshLODBias"),
	GFarShadowStaticMeshLODBias,
	TEXT("Notice: only selected geometry types (static meshes and landscapes) respect this value."),
	ECVF_Scalability | ECVF_RenderThreadSafe
);

// Computes a shadow culling volume (convex hull) based on a set of 8 vertices and a light direction
void ComputeShadowCullingVolume(bool bReverseCulling, const FVector* CascadeFrustumVerts, const FVector& LightDirection, FConvexVolume& ConvexVolumeOut, FPlane& NearPlaneOut, FPlane& FarPlaneOut) 
{
	// Pairs of plane indices from SubFrustumPlanes whose intersections
	// form the edges of the frustum.
	static const int32 AdjacentPlanePairs[12][2] =
	{
		{0,2}, {0,4}, {0,1}, {0,3},
		{2,3}, {4,2}, {1,4}, {3,1},
		{2,5}, {4,5}, {1,5}, {3,5}
	};
	// Maps a plane pair index to the index of the two frustum corners
	// which form the end points of the plane intersection.
	static const int32 LineVertexIndices[12][2] =
	{
		{0,1}, {1,3}, {3,2}, {2,0},
		{0,4}, {1,5}, {3,7}, {2,6},
		{4,5}, {5,7}, {7,6}, {6,4}
	};

	TArray<FPlane, TInlineAllocator<6>> Planes;

	// Find the view frustum subsection planes which face away from the light and add them to the bounding volume
	FPlane SubFrustumPlanes[6];
	if (!bReverseCulling)
	{
		SubFrustumPlanes[0] = FPlane(CascadeFrustumVerts[3], CascadeFrustumVerts[2], CascadeFrustumVerts[0]); // Near
		SubFrustumPlanes[1] = FPlane(CascadeFrustumVerts[7], CascadeFrustumVerts[6], CascadeFrustumVerts[2]); // Left
		SubFrustumPlanes[2] = FPlane(CascadeFrustumVerts[0], CascadeFrustumVerts[4], CascadeFrustumVerts[5]); // Right
		SubFrustumPlanes[3] = FPlane(CascadeFrustumVerts[2], CascadeFrustumVerts[6], CascadeFrustumVerts[4]); // Top
		SubFrustumPlanes[4] = FPlane(CascadeFrustumVerts[5], CascadeFrustumVerts[7], CascadeFrustumVerts[3]); // Bottom
		SubFrustumPlanes[5] = FPlane(CascadeFrustumVerts[4], CascadeFrustumVerts[6], CascadeFrustumVerts[7]); // Far
	}
	else
	{
		SubFrustumPlanes[0] = FPlane(CascadeFrustumVerts[0], CascadeFrustumVerts[2], CascadeFrustumVerts[3]); // Near
		SubFrustumPlanes[1] = FPlane(CascadeFrustumVerts[2], CascadeFrustumVerts[6], CascadeFrustumVerts[7]); // Left
		SubFrustumPlanes[2] = FPlane(CascadeFrustumVerts[5], CascadeFrustumVerts[4], CascadeFrustumVerts[0]); // Right
		SubFrustumPlanes[3] = FPlane(CascadeFrustumVerts[4], CascadeFrustumVerts[6], CascadeFrustumVerts[2]); // Top
		SubFrustumPlanes[4] = FPlane(CascadeFrustumVerts[3], CascadeFrustumVerts[7], CascadeFrustumVerts[5]); // Bottom
		SubFrustumPlanes[5] = FPlane(CascadeFrustumVerts[7], CascadeFrustumVerts[6], CascadeFrustumVerts[4]); // Far
	}

	NearPlaneOut = SubFrustumPlanes[0];
	FarPlaneOut = SubFrustumPlanes[5];

	// Add the planes from the camera's frustum which form the back face of the frustum when in light space.
	for (int32 i = 0; i < 6; i++)
	{
		FVector Normal(SubFrustumPlanes[i]);
		float d = Normal | LightDirection;
		if (d < 0.0f)
		{
			Planes.Add(SubFrustumPlanes[i]);
		}
	}

	// Now add the planes which form the silhouette edges of the camera frustum in light space.
	for (int32 i = 0; i < 12; i++)
	{
		FVector NormalA(SubFrustumPlanes[AdjacentPlanePairs[i][0]]);
		FVector NormalB(SubFrustumPlanes[AdjacentPlanePairs[i][1]]);

		float DotA = NormalA | LightDirection;
		float DotB = NormalB | LightDirection;

		// If the signs of the dot product are different
		if (DotA * DotB < 0.0f)
		{
			// Planes are opposing, so this is an edge. 
			// Extrude the plane along the light direction, and add it to the array.

			FVector A = CascadeFrustumVerts[LineVertexIndices[i][0]];
			FVector B = CascadeFrustumVerts[LineVertexIndices[i][1]];
			// Scale the 3rd vector by the length of AB for precision
			FVector C = A + LightDirection * (A - B).Size();

			// Account for winding
			if ((DotA >= 0.0f) != bReverseCulling)
			{
				Planes.Add(FPlane(A, B, C));
			}
			else
			{
				Planes.Add(FPlane(B, A, C));
			}
		}
	}
	ConvexVolumeOut = FConvexVolume(Planes);
}

float ComputeWholeSceneDynamicShadowRadius(EComponentMobility::Type Mobility, float DynamicShadowDistanceMovableLight, float DynamicShadowDistanceStationaryLight)
{
	const bool bAllowStaticLighting = IsStaticLightingAllowed();

	if (Mobility == EComponentMobility::Movable || !bAllowStaticLighting)
	{
		return DynamicShadowDistanceMovableLight;
	}
	else
	{
		return DynamicShadowDistanceStationaryLight;
	}
}

FDirectionalLightSceneProxy::FDirectionalLightSceneProxy(const UDirectionalLightComponent* Component) :
	FLightSceneProxy(Component),
	ShadowCascadeBiasDistribution(Component->ShadowCascadeBiasDistribution),
	bEnableLightShaftOcclusion(Component->bEnableLightShaftOcclusion),
	bUseInsetShadowsForMovableObjects(Component->bUseInsetShadowsForMovableObjects),
	OcclusionMaskDarkness(Component->OcclusionMaskDarkness),
	OcclusionDepthRange(Component->OcclusionDepthRange),
	LightShaftOverrideDirection(Component->LightShaftOverrideDirection),
	bPerPixelTransmittanceEnabled(Component->bPerPixelAtmosphereTransmittance),
	SunDiscOuterSpaceLuminance(FLinearColor::White),
	TransmittanceTowardSun(FLinearColor::White),
	DynamicShadowCascades(Component->DynamicShadowCascades > 0 ? Component->DynamicShadowCascades : 0),
	CascadeDistributionExponent(Component->CascadeDistributionExponent),
	CascadeTransitionFraction(Component->CascadeTransitionFraction),
	ShadowDistanceFadeoutFraction(Component->ShadowDistanceFadeoutFraction),
	DistanceFieldShadowDistance(Component->bUseRayTracedDistanceFieldShadows ? Component->DistanceFieldShadowDistance : 0),
	ForwardShadingPriority(Component->ForwardShadingPriority),
	LightSourceAngle(Component->LightSourceAngle),
	LightSourceSoftAngle(Component->LightSourceSoftAngle),
	ShadowSourceAngleFactor(Component->ShadowSourceAngleFactor),
	TraceDistance(FMath::Clamp(Component->TraceDistance, 1000.0f, 1000000.0f)),
	bCastShadowsOnClouds(Component->bCastShadowsOnClouds),
	bCastShadowsOnAtmosphere(Component->bCastShadowsOnAtmosphere),
	bCastCloudShadows(Component->bCastCloudShadows),
	CloudShadowExtent(Component->CloudShadowExtent),
	CloudShadowStrength(Component->CloudShadowStrength),
	CloudShadowOnAtmosphereStrength(Component->CloudShadowOnAtmosphereStrength),
	CloudShadowOnSurfaceStrength(Component->CloudShadowOnSurfaceStrength),
	CloudShadowDepthBias(Component->CloudShadowDepthBias),
	CloudShadowMapResolutionScale(Component->CloudShadowMapResolutionScale),
	CloudShadowRaySampleCountScale(Component->CloudShadowRaySampleCountScale),
	CloudScatteredLuminanceScale(Component->CloudScatteredLuminanceScale),
	bPerPixelAtmosphereTransmittance(Component->bPerPixelAtmosphereTransmittance)
{
	LightShaftOverrideDirection.Normalize();

	WholeSceneDynamicShadowRadius = ComputeWholeSceneDynamicShadowRadius(Component->Mobility, Component->DynamicShadowDistanceMovableLight, Component->DynamicShadowDistanceStationaryLight);

	const float FarCascadeSize = Component->FarShadowDistance - WholeSceneDynamicShadowRadius;

	// 100 is just some number to avoid cascades of 0 size, the user still can still create many tiny cascades (very inefficient)
	if (Component->FarShadowCascadeCount && FarCascadeSize > 100.0f)
	{
		FarShadowDistance = Component->FarShadowDistance;
		FarShadowCascadeCount = Component->FarShadowCascadeCount;
	}

	{
		const FSceneInterface* Scene = Component->GetScene();
		if (Scene && IsMobilePlatform(Scene->GetShaderPlatform()))
		{
			// mobile uses whole-scene CSM for dynamic objects whenever modulated shadows are disabled
			bUseWholeSceneCSMForMovableObjects = Component->Mobility == EComponentMobility::Stationary && !Component->bCastModulatedShadows;
		}
		else
		{
			// ensure bUseWholeSceneCSMForMovableObjects is only be used with the forward renderer.
			const bool bUsingDeferredRenderer = Scene == nullptr ? true : Scene->GetShadingPath() == EShadingPath::Deferred;
			bUseWholeSceneCSMForMovableObjects = Component->Mobility == EComponentMobility::Stationary && !Component->bUseInsetShadowsForMovableObjects && !bUsingDeferredRenderer;
		}
		// Modulated shadow is only supported on mobile forward
		bCastModulatedShadows = Component->bCastModulatedShadows && (Scene == nullptr || !IsMobileDeferredShadingEnabled(Scene->GetShaderPlatform()));
	}

	ModulatedShadowColor = FLinearColor(Component->ModulatedShadowColor);
	ShadowAmount = Component->ShadowAmount;
}

void FDirectionalLightSceneProxy::GetLightShaderParameters(FLightRenderParameters& LightParameters, uint32 Flags) const
{
	LightParameters.WorldPosition = FVector::ZeroVector;
	LightParameters.InvRadius = 0.0f;
	LightParameters.FalloffExponent = 0.0f;

	LightParameters.Color = GetSunIlluminanceAccountingForSkyAtmospherePerPixelTransmittance();

	LightParameters.Direction = (FVector3f)-GetDirection();
	LightParameters.Tangent = (FVector3f)-GetDirection();

	LightParameters.SpotAngles = FVector2f::ZeroVector;
	LightParameters.SpecularScale = FMath::Clamp(SpecularScale, 0.f, 1.f);
	LightParameters.DiffuseScale = FMath::Clamp(DiffuseScale, 0.f, 1.f);
	LightParameters.SourceRadius = FMath::Sin(0.5f * FMath::DegreesToRadians(LightSourceAngle));
	LightParameters.SoftSourceRadius = FMath::Sin(0.5f * FMath::DegreesToRadians(LightSourceSoftAngle));
	LightParameters.SourceLength = 0.0f;
	LightParameters.RectLightBarnCosAngle = 0.0f;
	LightParameters.RectLightBarnLength = -2.0f;
	LightParameters.RectLightAtlasUVOffset = FVector2f::ZeroVector;
	LightParameters.RectLightAtlasUVScale = FVector2f::ZeroVector;
	LightParameters.RectLightAtlasMaxLevel = FLightRenderParameters::GetRectLightAtlasInvalidMIPLevel();
	LightParameters.IESAtlasIndex = INDEX_NONE;
	LightParameters.LightFunctionAtlasLightIndex = GetLightFunctionAtlasLightIndex();
	LightParameters.bAffectsTranslucentLighting = AffectsTranslucentLighting() ? 1 : 0;
	LightParameters.InverseExposureBlend = 0.0f;
}

FVector FDirectionalLightSceneProxy::GetLightPositionForLightShafts(FVector ViewOrigin) const
{
	const FVector EffectiveDirection = LightShaftOverrideDirection.SizeSquared() > 0 ? LightShaftOverrideDirection : GetDirection();
	return ViewOrigin - EffectiveDirection * WORLD_MAX;
}

bool FDirectionalLightSceneProxy::ShouldCreatePerObjectShadowsForDynamicObjects() const
{
	return FLightSceneProxy::ShouldCreatePerObjectShadowsForDynamicObjects()
		// Only create per-object shadows for dynamic objects if the CSM range is under some threshold
		// When the CSM range is very small, CSM is just being used to provide high resolution / animating shadows near the player,
		// But dynamic objects outside the CSM range would not have a shadow (or ones inside the range that cast a shadow out of the CSM area of influence).
		&& WholeSceneDynamicShadowRadius < GMaxCSMRadiusToAllowPerObjectShadows
		&& bUseInsetShadowsForMovableObjects && !bUseWholeSceneCSMForMovableObjects;
}

bool FDirectionalLightSceneProxy::GetPerObjectProjectedShadowInitializer(const FBoxSphereBounds& SubjectBounds, FPerObjectProjectedShadowInitializer& OutInitializer) const
{
	OutInitializer.PreShadowTranslation = -SubjectBounds.Origin;
	OutInitializer.WorldToLight = FInverseRotationMatrix(FVector(WorldToLight.M[0][0], WorldToLight.M[1][0], WorldToLight.M[2][0]).GetSafeNormal().Rotation());
	OutInitializer.Scales = FVector2D(1.0f / SubjectBounds.SphereRadius, 1.0f / SubjectBounds.SphereRadius);
	OutInitializer.SubjectBounds = FBoxSphereBounds(FVector::ZeroVector, SubjectBounds.BoxExtent, SubjectBounds.SphereRadius);
	OutInitializer.WAxis = FVector4(0, 0, 0, 1);
	OutInitializer.MinLightW = -UE_OLD_HALF_WORLD_MAX;
	// Reduce casting distance on a directional light
	// This is necessary to improve floating point precision in several places, especially when deriving frustum verts from InvReceiverMatrix
	// This takes the object size into account to ensure that large objects get an extended distance
	OutInitializer.MaxDistanceToCastInLightW = FMath::Clamp(SubjectBounds.SphereRadius * CVarPerObjectCastDistanceRadiusScale.GetValueOnRenderThread(), CVarPerObjectCastDistanceMin.GetValueOnRenderThread(), (float)WORLD_MAX);

	return true;
}

UDirectionalLightComponent::UDirectionalLightComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
#if WITH_EDITORONLY_DATA
	if (!IsRunningCommandlet())
	{
		static ConstructorHelpers::FObjectFinder<UTexture2D> StaticTexture(TEXT("/Engine/EditorResources/LightIcons/S_LightDirectional"));
		static ConstructorHelpers::FObjectFinder<UTexture2D> DynamicTexture(TEXT("/Engine/EditorResources/LightIcons/S_LightDirectionalMove"));

		StaticEditorTexture = StaticTexture.Object;
		StaticEditorTextureScale = 0.5f;
		DynamicEditorTexture = DynamicTexture.Object;
		DynamicEditorTextureScale = 0.5f;
	}
#endif

	Intensity = 10;

	bEnableLightShaftOcclusion = false;
	OcclusionDepthRange = 100000.f;
	OcclusionMaskDarkness = 0.05f;

	ShadowCascadeBiasDistribution = 1;
	WholeSceneDynamicShadowRadius_DEPRECATED = 20000.0f;
	DynamicShadowDistanceStationaryLight = 0.f;

	ForwardShadingPriority = 0;
	// For 5.0 double dynamic shadow distance by default & enable DF shadows.
	// Note, we reset this to old defaults in Serialize for lights created with older versions of the engine.
	DynamicShadowDistanceMovableLight = 40000.0f;
	DistanceFieldShadowDistance = 51200.0f;
	DynamicShadowCascades = 4;
	bUseRayTracedDistanceFieldShadows = true;

	TraceDistance = 10000.0f;
	FarShadowDistance = 300000.0f;
	LightSourceAngle = 0.5357f;		// Angle of earth's sun
	LightSourceSoftAngle = 0.0f;
	ShadowSourceAngleFactor = 1.0f;


	CascadeDistributionExponent = 3.0f;
	CascadeTransitionFraction = 0.1f;
	ShadowDistanceFadeoutFraction = 0.1f;
	IndirectLightingIntensity = 1.0f;
	CastTranslucentShadows = true;
	bUseInsetShadowsForMovableObjects = true;
	bCastVolumetricShadow = true;

	ModulatedShadowColor = FColor(128, 128, 128);
	ShadowAmount = 1.0f;

	bUsedAsAtmosphereSunLight_DEPRECATED = false;
	bAtmosphereSunLight = true;
	AtmosphereSunLightIndex = 0;
	AtmosphereSunDiskColorScale = FLinearColor::White;

	bCastShadowsOnClouds = 0;
	bCastShadowsOnAtmosphere = 0;
	bCastCloudShadows = 0;
	CloudShadowExtent = 150.0f;
	CloudShadowMapResolutionScale = 1.0f;
	CloudShadowRaySampleCountScale = 1.0f;
	CloudShadowStrength = 1.0f;
	CloudShadowOnAtmosphereStrength = 1.0f;
	CloudShadowOnSurfaceStrength = 1.0f;
	CloudShadowDepthBias = 0.0f;
	CloudScatteredLuminanceScale = FLinearColor::White;
	bPerPixelAtmosphereTransmittance = 0;
}

#if WITH_EDITOR
/**
 * Called after property has changed via e.g. property window or set command.
 *
 * @param	PropertyThatChanged	FProperty that has been changed, NULL if unknown
 */
void UDirectionalLightComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	LightmassSettings.LightSourceAngle = FMath::Max(LightmassSettings.LightSourceAngle, 0.0f);
	LightmassSettings.IndirectLightingSaturation = FMath::Max(LightmassSettings.IndirectLightingSaturation, 0.0f);
	LightmassSettings.ShadowExponent = FMath::Clamp(LightmassSettings.ShadowExponent, .5f, 8.0f);

	DynamicShadowDistanceMovableLight = FMath::Max(DynamicShadowDistanceMovableLight, 0.0f);
	DynamicShadowDistanceStationaryLight = FMath::Max(DynamicShadowDistanceStationaryLight, 0.0f);
	ShadowCascadeBiasDistribution = FMath::Clamp(ShadowCascadeBiasDistribution, 0.f, 1.f);

	DynamicShadowCascades = FMath::Clamp(DynamicShadowCascades, 0, 10);
	FarShadowCascadeCount = FMath::Clamp(FarShadowCascadeCount, 0, 10);
	CascadeDistributionExponent = FMath::Clamp(CascadeDistributionExponent, .1f, 10.0f);
	CascadeTransitionFraction = FMath::Clamp(CascadeTransitionFraction, UE_KINDA_SMALL_NUMBER, 0.3f);
	ShadowDistanceFadeoutFraction = FMath::Clamp(ShadowDistanceFadeoutFraction, 0.0f, 1.0f);
	// max range is larger than UI
	ShadowBias = FMath::Clamp(ShadowBias, 0.0f, 10.0f);
	ShadowSlopeBias = FMath::Clamp(ShadowSlopeBias, 0.0f, 10.0f);
	ShadowAmount = FMath::Clamp(ShadowAmount, 0.0f, 1.0f);

	Super::PostEditChangeProperty(PropertyChangedEvent);
}

bool UDirectionalLightComponent::CanEditChange(const FProperty* InProperty) const
{
	if (InProperty)
	{
		const bool bAllowStaticLighting = IsStaticLightingAllowed();

		FString PropertyName = InProperty->GetName();

		const float WholeSceneDynamicShadowRadius = ComputeWholeSceneDynamicShadowRadius(Mobility, DynamicShadowDistanceMovableLight, DynamicShadowDistanceStationaryLight);

		const bool bShadowCascades = CastShadows
			&& CastDynamicShadows 
			&& WholeSceneDynamicShadowRadius > 0
			&& Mobility != EComponentMobility::Static;

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, bUseInsetShadowsForMovableObjects))
		{
			return CastShadows && CastDynamicShadows && DynamicShadowDistanceStationaryLight > 0 && Mobility == EComponentMobility::Stationary;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, DynamicShadowDistanceMovableLight))
		{
			const bool bUseMovableLightDistance = (Mobility == EComponentMobility::Movable) || (Mobility == EComponentMobility::Stationary && !bAllowStaticLighting);
			return CastShadows && CastDynamicShadows && bUseMovableLightDistance;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, DynamicShadowDistanceStationaryLight))
		{
			const bool bUseStationaryLightDistance = (Mobility == EComponentMobility::Stationary) && bAllowStaticLighting;
			return CastShadows && CastDynamicShadows && bUseStationaryLightDistance;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, DynamicShadowCascades)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CascadeDistributionExponent)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CascadeTransitionFraction)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, ShadowDistanceFadeoutFraction)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, FarShadowCascadeCount))
		{
			return bShadowCascades;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, FarShadowDistance))
		{
			return bShadowCascades && FarShadowCascadeCount > 0;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, DistanceFieldShadowDistance)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, TraceDistance))
		{
			static const auto CVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("r.GenerateMeshDistanceFields"));
			bool bCanEdit = CastShadows && CastDynamicShadows && bUseRayTracedDistanceFieldShadows && Mobility != EComponentMobility::Static && CVar->GetValueOnGameThread() != 0;
			return bCanEdit;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, OcclusionMaskDarkness)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, OcclusionDepthRange))
		{
			return bEnableLightShaftOcclusion;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, bCastModulatedShadows))
		{
			return bUseInsetShadowsForMovableObjects;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, ModulatedShadowColor))
		{
			return bUseInsetShadowsForMovableObjects && bCastModulatedShadows;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CloudShadowExtent)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CloudShadowMapResolutionScale)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CloudShadowRaySampleCountScale)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CloudShadowStrength)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CloudShadowOnAtmosphereStrength)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CloudShadowOnSurfaceStrength)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CloudShadowDepthBias))
		{
			return bCastCloudShadows && bAtmosphereSunLight;
		}
		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, bCastCloudShadows)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, bCastShadowsOnAtmosphere)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, CloudScatteredLuminanceScale)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, bPerPixelAtmosphereTransmittance)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, AtmosphereSunLightIndex)
			|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, AtmosphereSunDiskColorScale))
		{
			return bAtmosphereSunLight;
		}
		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(UDirectionalLightComponent, bCastShadowsOnClouds))
		{
			return bAtmosphereSunLight && AtmosphereSunLightIndex == 0;	// AtmosphereLight1 has opaque shadow on cloud disabled.
		}


	}

	return Super::CanEditChange(InProperty);
}

#endif // WITH_EDITOR

FLightSceneProxy* UDirectionalLightComponent::CreateSceneProxy() const
{
	if (!IsPSOPrecaching())
	{
		return new FDirectionalLightSceneProxy(this);
	}
	return nullptr;
}

FVector4 UDirectionalLightComponent::GetLightPosition() const
{
	return FVector4(-GetDirection() * WORLD_MAX, 0 );
}

/**
* @return ELightComponentType for the light component class 
*/
ELightComponentType UDirectionalLightComponent::GetLightType() const
{
	return LightType_Directional;
}

float UDirectionalLightComponent::GetUniformPenumbraSize() const
{
	if (LightmassSettings.bUseAreaShadowsForStationaryLight)
	{
		// Interpret distance as shadow factor directly
		return 1.0f;
	}
	else
	{
		// Heuristic to derive uniform penumbra size from light source angle
		return FMath::Clamp(LightmassSettings.LightSourceAngle * .05f, .0001f, 1.0f);
	}
}

void UDirectionalLightComponent::SetDynamicShadowDistanceMovableLight(float NewValue)
{
	if (DynamicShadowDistanceMovableLight != NewValue)
	{
		DynamicShadowDistanceMovableLight = NewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetDynamicShadowDistanceStationaryLight(float NewValue)
{
	if (DynamicShadowDistanceStationaryLight != NewValue)
	{
		DynamicShadowDistanceStationaryLight = NewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetDynamicShadowCascades(int32 NewValue)
{
	if (DynamicShadowCascades != NewValue)
	{
		DynamicShadowCascades = NewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetCascadeDistributionExponent(float NewValue)
{
	if (CascadeDistributionExponent != NewValue)
	{
		CascadeDistributionExponent = NewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetCascadeTransitionFraction(float NewValue)
{
	if (CascadeTransitionFraction != NewValue)
	{
		CascadeTransitionFraction = NewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetShadowDistanceFadeoutFraction(float NewValue)
{
	if (ShadowDistanceFadeoutFraction != NewValue)
	{
		ShadowDistanceFadeoutFraction = NewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetShadowCascadeBiasDistribution(float NewValue)
{
	if (ShadowCascadeBiasDistribution != NewValue)
	{
		ShadowCascadeBiasDistribution = NewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetEnableLightShaftOcclusion(bool bNewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& bEnableLightShaftOcclusion != bNewValue)
	{
		bEnableLightShaftOcclusion = bNewValue;
		UpdateProxy([bEnableLightShaftOcclusion = (bool)bEnableLightShaftOcclusion](FLightSceneProxy* Proxy)
			{
				FDirectionalLightSceneProxy* DirectionalLightSceneProxy = (FDirectionalLightSceneProxy*)Proxy;
				DirectionalLightSceneProxy->bEnableLightShaftOcclusion = bEnableLightShaftOcclusion;
			});
	}
}

void UDirectionalLightComponent::SetOcclusionMaskDarkness(float NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& OcclusionMaskDarkness != NewValue)
	{
		OcclusionMaskDarkness = NewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetOcclusionDepthRange(float NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& OcclusionDepthRange != NewValue)
	{
		OcclusionDepthRange = NewValue;
		MarkRenderStateDirty();
	}
}
void UDirectionalLightComponent::SetLightShaftOverrideDirection(FVector NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& LightShaftOverrideDirection != NewValue)
	{
		LightShaftOverrideDirection = NewValue;
		UpdateProxy([LightShaftOverrideDirection = LightShaftOverrideDirection](FLightSceneProxy* Proxy)
			{
				FDirectionalLightSceneProxy* DirectionalLightSceneProxy = (FDirectionalLightSceneProxy*)Proxy;
				DirectionalLightSceneProxy->LightShaftOverrideDirection = LightShaftOverrideDirection;
			});
	}
}

void UDirectionalLightComponent::SetLightSourceAngle(float NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& LightSourceAngle != NewValue)
	{
		LightSourceAngle = NewValue;
		UpdateProxy([LightSourceAngle = LightSourceAngle](FLightSceneProxy* Proxy)
			{
				FDirectionalLightSceneProxy* DirectionalLightSceneProxy = (FDirectionalLightSceneProxy*)Proxy;
				DirectionalLightSceneProxy->LightSourceAngle = LightSourceAngle;
			});
	}
}

void UDirectionalLightComponent::SetLightSourceSoftAngle(float NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& LightSourceSoftAngle != NewValue)
	{
		LightSourceSoftAngle = NewValue;
		UpdateProxy([LightSourceSoftAngle = LightSourceSoftAngle](FLightSceneProxy* Proxy)
			{
				FDirectionalLightSceneProxy* DirectionalLightSceneProxy = (FDirectionalLightSceneProxy*)Proxy;
				DirectionalLightSceneProxy->LightSourceSoftAngle = LightSourceSoftAngle;
			});
	}
}

void UDirectionalLightComponent::SetShadowSourceAngleFactor(float NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& ShadowSourceAngleFactor != NewValue)
	{
		ShadowSourceAngleFactor = NewValue;
		UpdateProxy([ShadowSourceAngleFactor = ShadowSourceAngleFactor](FLightSceneProxy* Proxy)
			{
				FDirectionalLightSceneProxy* DirectionalLightSceneProxy = (FDirectionalLightSceneProxy*)Proxy;
				DirectionalLightSceneProxy->ShadowSourceAngleFactor = ShadowSourceAngleFactor;
			});
	}
}

void UDirectionalLightComponent::SetShadowAmount(float NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& ShadowAmount != NewValue)
	{
		ShadowAmount = NewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetAtmosphereSunLight(bool bNewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& bAtmosphereSunLight != bNewValue)
	{
		bAtmosphereSunLight = bNewValue;
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetAtmosphereSunLightIndex(int32 NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& AtmosphereSunLightIndex != NewValue)
	{
		AtmosphereSunLightIndex = FMath::Max(0, NewValue);
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::SetAtmosphereSunDiskColorScale(FLinearColor NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& AtmosphereSunDiskColorScale != NewValue)
	{
		AtmosphereSunDiskColorScale = NewValue;
		UpdateProxy([AtmosphereSunDiskColorScale = AtmosphereSunDiskColorScale](FLightSceneProxy* Proxy)
			{
				FDirectionalLightSceneProxy* DirectionalLightSceneProxy = (FDirectionalLightSceneProxy*)Proxy;
				DirectionalLightSceneProxy->SetAtmosphereSunDiskColorScale(AtmosphereSunDiskColorScale);
			});
	}
}

void UDirectionalLightComponent::SetForwardShadingPriority(int32 NewValue)
{
	if (AreDynamicDataChangesAllowed()
		&& ForwardShadingPriority != NewValue)
	{
		ForwardShadingPriority = FMath::Max(0, NewValue);
		MarkRenderStateDirty();
	}
}

void UDirectionalLightComponent::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FUE5ReleaseStreamObjectVersion::GUID);
	Ar.UsingCustomVersion(FUE5MainStreamObjectVersion::GUID);

	if (Ar.IsLoading())
	{
		// Reset to older defaults if the light was created with a previous version of the engine & not set up by a blueprint.
		if (Ar.CustomVer(FUE5ReleaseStreamObjectVersion::GUID) < FUE5ReleaseStreamObjectVersion::UpdatedDirectionalLightShadowDefaults 
			&& !GetArchetype()->IsInBlueprint())
		{			
			DynamicShadowDistanceMovableLight = 20000.0f;
			DistanceFieldShadowDistance = 30000.0f;
			DynamicShadowCascades = 3;
			bUseRayTracedDistanceFieldShadows = false;
		}
	}

	Super::Serialize(Ar);

	if(Ar.UEVer() < VER_UE4_REMOVE_LIGHT_MOBILITY_CLASSES)
	{
		// If outer is a DirectionalLight, we use the ADirectionalLight::LoadedFromAnotherClass path
		if( GetOuter() != NULL && !GetOuter()->IsA(ADirectionalLight::StaticClass()) )
		{
			if(Mobility == EComponentMobility::Movable)
			{
				DynamicShadowDistanceMovableLight = WholeSceneDynamicShadowRadius_DEPRECATED; 
			}
			else if(Mobility == EComponentMobility::Stationary)
			{
				DynamicShadowDistanceStationaryLight = WholeSceneDynamicShadowRadius_DEPRECATED;
			}
		}
	}

	if ((Ar.CustomVer(FUE5MainStreamObjectVersion::GUID) < FUE5MainStreamObjectVersion::DirLightsAreAtmosphereLightsByDefault))
	{
		bAtmosphereSunLight = bUsedAsAtmosphereSunLight_DEPRECATED;
	}
}

void UDirectionalLightComponent::InvalidateLightingCacheDetailed(bool bInvalidateBuildEnqueuedLighting, bool bTranslationOnly)
{
	// Directional lights don't care about translation
	if (!bTranslationOnly)
	{
		Super::InvalidateLightingCacheDetailed(bInvalidateBuildEnqueuedLighting, bTranslationOnly);
	}
}

ELightUnits UDirectionalLightComponent::GetLightUnits() const { return ELightUnits::Unitless; /* Lux */ }