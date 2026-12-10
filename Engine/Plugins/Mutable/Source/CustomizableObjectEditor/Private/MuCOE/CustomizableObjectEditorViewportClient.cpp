// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableObjectEditorViewportClient.h"

#include "AnimPreviewInstance.h"
#include "MuCOE/CustomizableObjectInstanceBakingUtils.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "AssetViewerSettings.h"
#include "CanvasTypes.h"
#include "Components/SphereReflectionCaptureComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ContentBrowserModule.h"
#include "Components/DynamicMeshComponent.h"
#include "CustomizableObjectEditor.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMeshBuilder.h"
#include "Editor/EditorPerProjectUserSettings.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Editor/UnrealEdTypes.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "GameFramework/WorldSettings.h"
#include "IContentBrowserSingleton.h"
#include "InputKeyEventArgs.h"
#include "MaterialDomain.h"
#include "Misc/AxisDisplayInfo.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/ConfigCacheIni.h"
#include "MuCO/CustomizableObjectInstance.h"
#include "MuCO/CustomizableObjectInstancePrivate.h"
#include "MuCO/CustomizableObjectSystem.h"
#include "MuCO/MutablePrimitiveTypeUtils.h"
#include "MuCO/CustomizableSkeletalMeshActor.h"
#include "MuCO/CustomizableSkeletalComponent.h"
#include "MuCOE/CustomizableObjectPreviewScene.h"
#include "MuCOE/ICustomizableObjectInstanceEditor.h"
#include "MuCOE/MutablePrimitivePreview.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"
#include "MuCOE/Nodes/CustomizableObjectNodeModifierClipMorph.h"
#include "MuCOE/Nodes/CustomizableObjectNodeModifierClipWithMesh.h"
#include "MuCOE/Nodes/CustomizableObjectNodeModifierTransformInMesh.h"
#include "MuCOE/Nodes/CustomizableObjectNodeProjectorConstant.h"
#include "MuCOE/UnrealEditorPortabilityHelpers.h"
#include "MuR/PrimitiveExpr.h"
#include "Preferences/PersonaOptions.h"
#include "PrimitiveDrawingUtils.h"
#include "SceneView.h"
#include "SkeletalDebugRendering.h"
#include "UnrealWidget.h"
#include "MuCO/CustomizableObjectMipDataProvider.h"
#include "MuCOE/UnrealBakeHelpers.h"
#include "MuCO/CustomizableObjectPrivate.h"
#include "MuCO/LoadUtils.h"
#include "Nodes/CONodeClipMeshWithMesh.h"
#include "Nodes/CONodeClipSkeletalMeshWithSkeletalMesh.h"
#include "Nodes/CONodeTransformInMesh.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Notifications/SNotificationList.h"

class FMaterialRenderProxy;
class UFont;
class UMaterialExpression;
class UTextureMipDataProviderFactory;

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor" 


namespace EMutableAnimationPlaybackSpeeds
{
	// Speed scales for animation playback, must match EMutableAnimationPlaybackSpeeds::Type
	float Values[EMutableAnimationPlaybackSpeeds::NumPlaybackSpeeds] = { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f, 2.0f, 5.0f, 10.0f, 0.f };
}


namespace
{
	/** Colour the primitive is filled with when the plugin config does not name one.
	 *
	 * Kept dark and well short of opaque: the primitive is read against the mesh it clips, which it has to stay out of
	 * the way of rather than dominate. The material is unlit, so this is emitted as written instead of being brought
	 * down by the scene's lighting the way a lit surface would be. */
	const FLinearColor DefaultPrimitiveFillColor(0.02f, 0.02f, 0.02f, 0.40f);


	/** The fields of an authored primitive primitive the viewport reads and the transform handles write,
	 *  resolved in one place so that no caller has to know which primitive keeps what.
	 *
	 * A null pointer says the primitive has no such field: a sphere has no orientation, a plane has no size. The
	 * two ways of orienting a primitive are kept apart rather than unified, because a plane's normal leaves its
	 * roll free and round tripping it through a rotation would let that roll drift. */
	struct FPrimitiveFields
	{
		FVector3f* Position = nullptr;
		FRotator3f* Rotation = nullptr;
		FVector3f* Normal = nullptr;

		/** Half size of a box along each of its axes. */
		FVector3f* BoxRadius = nullptr;

		/** Girth of a sphere or a capsule. */
		float* Radius = nullptr;

		float* HalfHeight = nullptr;
	};


	FPrimitiveFields GetPrimitiveFields(TInstancedStruct<FCustomizableObjectPrimitive>& Primitive)
	{
		FPrimitiveFields Fields;

		if (FCustomizableObjectPlane* Plane = Primitive.GetMutablePtr<FCustomizableObjectPlane>())
		{
			Fields.Position = &Plane->Position;
			Fields.Normal = &Plane->Normal;
		}
		else if (FCustomizableObjectSphere* Sphere = Primitive.GetMutablePtr<FCustomizableObjectSphere>())
		{
			Fields.Position = &Sphere->Position;
			Fields.Radius = &Sphere->Radius;
		}
		else if (FCustomizableObjectBox* Box = Primitive.GetMutablePtr<FCustomizableObjectBox>())
		{
			Fields.Position = &Box->Position;
			Fields.Rotation = &Box->Rotation;
			Fields.BoxRadius = &Box->Radius;
		}
		else if (FCustomizableObjectCapsule* Capsule = Primitive.GetMutablePtr<FCustomizableObjectCapsule>())
		{
			Fields.Position = &Capsule->Position;
			Fields.Rotation = &Capsule->Rotation;
			Fields.Radius = &Capsule->Radius;
			Fields.HalfHeight = &Capsule->HalfHeight;
		}

		// FCustomizableObjectEmptyPrimitive, an unset value and a derived struct this does not know about all leave
		// every field null, which reads as a primitive with nothing to draw and nothing to drag.
		return Fields;
	}


	/** Apply one frame of a widget drag to the primitive.
	 *
	 * The deltas arrive in the basis the handles were drawn with, which is the primitive's own orientation, so
	 * they are applied to the fields as they come. The rigid primitives have no scale, so the scale handle drives
	 * whichever size field each one actually has. */
	void ApplyPrimitiveGizmoDelta(TInstancedStruct<FCustomizableObjectPrimitive>& Primitive, UE::Widget::EWidgetMode WidgetMode, const FVector& Drag, const FRotator& Rot, const FVector& Scale)
	{
		const FPrimitiveFields Fields = GetPrimitiveFields(Primitive);

		switch (WidgetMode)
		{
		case UE::Widget::WM_Translate:
			{
				if (Fields.Position)
				{
					*Fields.Position += FVector3f(Drag);
				}

				break;
			}

		case UE::Widget::WM_Rotate:
			{
				if (Fields.Normal)
				{
					*Fields.Normal = FVector3f(Rot.RotateVector(FVector(*Fields.Normal))).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
				}
				else if (Fields.Rotation)
				{
					const FQuat4f Delta(Rot.Quaternion());
					*Fields.Rotation = (Delta * Fields.Rotation->Quaternion()).Rotator();
				}

				break;
			}

		case UE::Widget::WM_Scale:
			{
				if (Fields.BoxRadius)
				{
					*Fields.BoxRadius = (*Fields.BoxRadius + FVector3f(Scale)).ComponentMax(FVector3f::ZeroVector);
				}

				// Along the capsule axis the handle grows the length, across it the girth. A sphere has one size,
				// so every axis of the handle feeds it.
				if (Fields.Radius)
				{
					const double RadiusDelta = Fields.HalfHeight ? Scale.X + Scale.Y : Scale.X + Scale.Y + Scale.Z;
					*Fields.Radius = FMath::Max(*Fields.Radius + static_cast<float>(RadiusDelta), 0.0f);
				}

				if (Fields.HalfHeight)
				{
					*Fields.HalfHeight = FMath::Max(*Fields.HalfHeight + static_cast<float>(Scale.Z), 0.0f);
				}

				break;
			}

		default:
			break;
		}
	}
}


FCustomizableObjectEditorViewportClient::FCustomizableObjectEditorViewportClient(TWeakPtr<ICustomizableObjectInstanceEditor> InCustomizableObjectEditor, FEditorModeTools* InModeTools, FPreviewScene* InPreviewScene, const TSharedPtr<SEditorViewport>& EditorViewportWidget)
	: FEditorViewportClient(InModeTools, InPreviewScene, EditorViewportWidget)
	, CustomizableObjectEditorPtr(InCustomizableObjectEditor)
	, CustomizableObject(nullptr)
{
	// load config
	ConfigOption = UPersonaOptions::StaticClass()->GetDefaultObject<UPersonaOptions>();
	check (ConfigOption);

	bUsingOrbitCamera = true;

	bDrawUVs = false;
	Widget->SetDefaultVisibility(false);
	bCameraLock = true;
	bDrawSky = true;

	bSetOrbitalOnPerspectiveMode = bCameraLock;

	SetCameraSpeedSettings(FEditorViewportCameraSpeedSettings(1.0f));

	bShowBones = false;
	
	DrawHelper.bDrawPivot = false;
	DrawHelper.bDrawWorldBox = false;
	DrawHelper.bDrawKillZ = false;
	DrawHelper.bDrawGrid = false;
	DrawHelper.GridColorAxis = FColor(160, 160, 160);
	DrawHelper.GridColorMajor = FColor(144, 144, 144);
	DrawHelper.GridColorMinor = FColor(128, 128, 128);
	DrawHelper.PerspectiveGridSize = 2048.0f;
	DrawHelper.NumCells = DrawHelper.PerspectiveGridSize / (32);
	UpdateShowGrid(true);
	UpdateShowSky(true);

	SetViewMode(VMI_Lit);

	EngineShowFlags.SetSeparateTranslucency(true);
	EngineShowFlags.SetSnap(0);
	EngineShowFlags.SetCompositeEditorPrimitives(true);

	EngineShowFlags.ScreenSpaceReflections = 1;
	EngineShowFlags.AmbientOcclusion = 1;
	EngineShowFlags.Grid = ConfigOption->bShowGrid;

	OverrideNearClipPlane(1.0f);
	
	// now add the ClipMorph plane
	ClipMorphNode = nullptr;
	bClipMorphLocalStartOffset = true;

	// clip mesh StaticMesh preview
	ClipMeshStaticMeshComp = NewObject<UStaticMeshComponent>(GetTransientPackage(), NAME_None, RF_Transactional);
	PreviewScene->AddComponent(ClipMeshStaticMeshComp, FTransform());
	ClipMeshStaticMeshComp->SetVisibility(false);

	// clip mesh SkeletalMesh preview
	ClipMeshSkeletalMeshComp = NewObject<USkeletalMeshComponent>(GetTransientPackage(), NAME_None, RF_Transactional);
	PreviewScene->AddComponent(ClipMeshSkeletalMeshComp, FTransform());
	ClipMeshStaticMeshComp->SetVisibility(false);

	// Primitive surface
	PrimitiveMeshComp = NewObject<UDynamicMeshComponent>(GetTransientPackage(), NAME_None, RF_Transactional);
	PreviewScene->AddComponent(PrimitiveMeshComp, FTransform());
	PrimitiveMeshComp->SetVisibility(false);
	PrimitiveMeshComp->SetShadowsEnabled(false);

	// The box primitives are flat faces meeting at hard angles, and shared vertex normals would round off every
	// one of their edges.
	PrimitiveMeshComp->SetEnableFlatShading(true);

	FString PrimitiveMaterialName;
	FString PrimitiveColorText;

	// Assign ClipMesh and ClipMorph Materials from the plugin config
	FConfigFile* PluginConfig = GConfig->FindConfigFileWithBaseName("Mutable");
	if (PluginConfig)
	{
		FString ClipMorphMaterialName;
		PluginConfig->GetString(TEXT("EditorDefaults"), TEXT("ClipMorphMaterialName"), ClipMorphMaterialName);
		if (!ClipMorphMaterialName.IsEmpty())
		{
			ClipMorphMaterial = TStrongObjectPtr<UMaterial>(UE::Mutable::Private::LoadObject<UMaterial>(nullptr, *ClipMorphMaterialName));
			ensure(ClipMorphMaterial);
		}

		// Clip mesh with mesh  material
		FString ClipMeshMaterialName;
		PluginConfig->GetString(TEXT("EditorDefaults"), TEXT("ClipMeshMaterialName"), ClipMeshMaterialName);
		if (!ClipMeshMaterialName.IsEmpty())
		{
			ClipMeshMaterial = TStrongObjectPtr<UMaterial>(UE::Mutable::Private::LoadObject<UMaterial>(nullptr, *ClipMeshMaterialName));
			ensure(ClipMeshMaterial);
		}

		// Primitive fill material and colour
		PluginConfig->GetString(TEXT("EditorDefaults"), TEXT("PrimitiveMaterialName"), PrimitiveMaterialName);
		PluginConfig->GetString(TEXT("EditorDefaults"), TEXT("PrimitiveColor"), PrimitiveColorText);
	}

	if (!ClipMorphMaterial)
	{
		ClipMorphMaterial = TStrongObjectPtr<UMaterial>(UMaterial::GetDefaultMaterial(MD_Surface));
	}

	if (!ClipMeshMaterial)
	{
		ClipMeshMaterial = TStrongObjectPtr<UMaterial>(UMaterial::GetDefaultMaterial(MD_Surface));
	}

	// Unlit is what makes the volume look the same in every view mode, rather than depending on how much light
	// this preview scene happens to put into the translucency lighting volume, and DebugMeshMaterial drives both
	// its colour and its opacity from a single vector parameter named Color.
	if (PrimitiveMaterialName.IsEmpty())
	{
		PrimitiveMaterialName = TEXT("/Engine/EngineDebugMaterials/DebugMeshMaterial.DebugMeshMaterial");
	}

	// InitFromString clears what it writes into before parsing, so a malformed entry has to be kept away from the
	// default rather than allowed to overwrite it with black.
	FLinearColor PrimitiveFillColor = DefaultPrimitiveFillColor;
	if (FLinearColor ConfiguredColor; !PrimitiveColorText.IsEmpty())
	{
		if (ConfiguredColor.InitFromString(PrimitiveColorText))
		{
			PrimitiveFillColor = ConfiguredColor;
		}
		else
		{
			ensureMsgf(false, TEXT("Failed to parse the primitive colour '%s'."), *PrimitiveColorText);
		}
	}

	if (UMaterialInterface* PrimitiveParent = UE::Mutable::Private::LoadObject<UMaterialInterface>(nullptr, *PrimitiveMaterialName))
	{
		PrimitiveMaterial = TStrongObjectPtr<UMaterialInstanceDynamic>(UMaterialInstanceDynamic::Create(PrimitiveParent, GetTransientPackage()));
		PrimitiveMaterial->SetVectorParameterValue(TEXT("Color"), PrimitiveFillColor);

		PrimitiveMeshComp->SetOverrideRenderMaterial(PrimitiveMaterial.Get());
	}
	else
	{
		ensureMsgf(false, TEXT("Failed to load the primitive material '%s'."), *PrimitiveMaterialName);
	}


	constexpr float FOVMin = 5.f;
	constexpr float FOVMax = 170.f;
	ViewFOV = FMath::Clamp<float>(53.43f, FOVMin, FOVMax);

	SetRealtime(true);
	if (GEditor->PlayWorld)
	{
		AddRealtimeOverride(false, LOCTEXT("RealtimeOverrideMessage_InstanceViewport", "Instance Viewport")); // We are PIE, don't start in realtime mode
	}
	
	// Lighting 
	SelectedLightComponent = nullptr;
	
	StateChangeShowGeometryDataFlag = false;

	// Register delegate to update the show flags when the post-processing is turned on or off
	UAssetViewerSettings::Get()->OnAssetViewerSettingsChanged().AddRaw(this, &FCustomizableObjectEditorViewportClient::OnAssetViewerSettingsChanged);
	// Set correct flags according to current profile settings
	SetAdvancedShowFlagsForScene(UAssetViewerSettings::Get()->Profiles[GetMutableDefault<UEditorPerProjectUserSettings>()->AssetViewerProfileIndex].bPostProcessingEnabled);

	// Set profile so changes in scene lighting affect and match this editor too
	UEditorPerProjectUserSettings* PerProjectSettings = GetMutableDefault<UEditorPerProjectUserSettings>();
	UAssetViewerSettings* DefaultSettings = UAssetViewerSettings::Get();
	PerProjectSettings->AssetViewerProfileIndex = DefaultSettings->Profiles.IsValidIndex(PerProjectSettings->AssetViewerProfileIndex) ? PerProjectSettings->AssetViewerProfileIndex : 0;
	int32 ProfileIndex = PerProjectSettings->AssetViewerProfileIndex;
	FAdvancedPreviewScene* PreviewSceneCasted = static_cast<FAdvancedPreviewScene*>(PreviewScene);
	PreviewSceneCasted->SetProfileIndex(ProfileIndex);

	TransparentPlaneMaterialXY = TStrongObjectPtr<UMaterial>((UMaterial*)StaticLoadObject(UMaterial::StaticClass(), NULL, TEXT("/Engine/EditorMaterials/WidgetVertexColorMaterial.WidgetVertexColorMaterial"), NULL, LOAD_None, NULL));
}


FCustomizableObjectEditorViewportClient::~FCustomizableObjectEditorViewportClient()
{
	UAssetViewerSettings::Get()->OnAssetViewerSettingsChanged().RemoveAll(this);
}


void DrawEllipse(FPrimitiveDrawInterface* PDI, const FVector& Base, const FVector& X, const FVector& Y, const FLinearColor& Color, float Radius1, float Radius2, int32 NumSides, uint8 DepthPriority, float Thickness, float DepthBias, bool bScreenSpace)
{
	const float	AngleDelta = 2.0f * PI / NumSides;
	FVector	LastVertex = Base + X * Radius1;

	for (int32 SideIndex = 0; SideIndex < NumSides; SideIndex++)
	{
		const FVector Vertex = Base + (X * FMath::Cos(AngleDelta * (SideIndex + 1)) * Radius1 + Y * FMath::Sin(AngleDelta * (SideIndex + 1)) * Radius2);
		PDI->DrawLine(LastVertex, Vertex, Color, DepthPriority, Thickness, DepthBias, bScreenSpace);
		LastVertex = Vertex;
	}
}


void FCustomizableObjectEditorViewportClient::Draw(const FSceneView* View, FPrimitiveDrawInterface* PDI)
{
	FEditorViewportClient::Draw(View, PDI);
	
	switch (WidgetType)
	{
	case EWidgetType::Light:
		{
			check(SelectedLightComponent);

			if (USpotLightComponent* SpotLightComp = Cast<USpotLightComponent>(SelectedLightComponent))
			{
				FTransform TransformNoScale = SpotLightComp->GetComponentToWorld();
				TransformNoScale.RemoveScaling();

				// Draw point light source shape
				DrawWireCapsule(PDI, TransformNoScale.GetTranslation(), -TransformNoScale.GetUnitAxis(EAxis::Z), TransformNoScale.GetUnitAxis(EAxis::Y), TransformNoScale.GetUnitAxis(EAxis::X),
					FColor(231, 239, 0, 255), SpotLightComp->SourceRadius, 0.5f * SpotLightComp->SourceLength + SpotLightComp->SourceRadius, 25, SDPG_World);

				// Draw outer light cone
				DrawWireSphereCappedCone(PDI, TransformNoScale, SpotLightComp->AttenuationRadius, SpotLightComp->OuterConeAngle, 32, 8, 10, FColor(200, 255, 255), SDPG_World);

				// Draw inner light cone (if non-zero)
				if (SpotLightComp->InnerConeAngle > UE_KINDA_SMALL_NUMBER)
				{
					DrawWireSphereCappedCone(PDI, TransformNoScale, SpotLightComp->AttenuationRadius, SpotLightComp->InnerConeAngle, 32, 8, 10, FColor(150, 200, 255), SDPG_World);
				}
			}
			else if (UPointLightComponent* PointLightComp = Cast<UPointLightComponent>(SelectedLightComponent))
			{
				FTransform LightTM = PointLightComp->GetComponentToWorld();

				// Draw light radius
				DrawWireSphereAutoSides(PDI, FTransform(LightTM.GetTranslation()), FColor(200, 255, 255), PointLightComp->AttenuationRadius, SDPG_World);

				// Draw point light source shape
				DrawWireCapsule(PDI, LightTM.GetTranslation(), -LightTM.GetUnitAxis(EAxis::Z), LightTM.GetUnitAxis(EAxis::Y), LightTM.GetUnitAxis(EAxis::X),
					FColor(231, 239, 0, 255), PointLightComp->SourceRadius, 0.5f * PointLightComp->SourceLength + PointLightComp->SourceRadius, 25, SDPG_World);
			}
			
			break;
		}
	case EWidgetType::Primitive:
		// The primitive surface is a component in the preview scene, so there is nothing to draw here. Rebuilding it
		// happens in Tick.
		break;

	case EWidgetType::ClipMorph:
		{
			const float MaxSphereRadius = GetPreviewMeshRadius();

			float PlaneRadius1 = MaxSphereRadius * 0.1f;
			float PlaneRadius2 = PlaneRadius1 * 0.5f;

			FMatrix PlaneMatrix = FMatrix(ClipMorphNormal, ClipMorphYAxis, ClipMorphXAxis, ClipMorphOrigin + ClipMorphOffset);

			// Start Plane
			DrawDirectionalArrow(PDI, PlaneMatrix, FColor::Red, MorphLength, MorphLength * 0.1f, 0, 0.1f);
			DrawBox(PDI, PlaneMatrix, FVector(0.01f, PlaneRadius1, PlaneRadius1), ClipMorphMaterial->GetRenderProxy(), 0);

			// End Plane + Ellipse
			PlaneMatrix.SetOrigin(ClipMorphOrigin + ClipMorphOffset + ClipMorphNormal * MorphLength);
			DrawBox(PDI, PlaneMatrix, FVector(0.01f, PlaneRadius2, PlaneRadius2), ClipMorphMaterial->GetRenderProxy(), 0);
			DrawEllipse(PDI, ClipMorphOrigin + ClipMorphOffset + ClipMorphNormal * MorphLength, ClipMorphXAxis, ClipMorphYAxis, FColor::Red, Radius1, Radius2, 15, 1, 0.f, 0, false);
			
			break;
		}

	case EWidgetType::Projector:
		{
			const FColor Color = WidgetColorDelegate.IsBound() ?
			WidgetColorDelegate.Execute() :
			FColor::Green;

			const ECustomizableObjectProjectorType ProjectorType = ProjectorTypeDelegate.IsBound() ?
				ProjectorTypeDelegate.Execute() :
				ECustomizableObjectProjectorType::Planar;

			const FVector WidgetScale = WidgetScaleDelegate.IsBound() ?
				WidgetScaleDelegate.Execute() :
				FVector::OneVector;

			const float CylindricalAngle = WidgetAngleDelegate.IsBound() ? 
				FMath::DegreesToRadians<float>(WidgetAngleDelegate.Execute()) :
				0.0f;

			const FVector CorrectedWidgetScale = FVector(WidgetScale.Z, WidgetScale.X, WidgetScale.Y);

			switch (ProjectorType)
			{
				case ECustomizableObjectProjectorType::Planar:
				{
					FVector Min = FVector(0.f, -0.5f, -0.5f);
					FVector Max = FVector(1.0f, 0.5f, 0.5f);
					FBox Box = FBox(Min * CorrectedWidgetScale, Max * CorrectedWidgetScale);
					FMatrix Mat = GetWidgetCoordSystem();
					Mat.SetOrigin(GetWidgetLocation());
					DrawWireBox(PDI, Mat, Box, Color, 1, 0.f);
					break;
				}
				case ECustomizableObjectProjectorType::Cylindrical:
				{
					// Draw the cylinder
					FMatrix Mat = GetWidgetCoordSystem();
					FVector Location = GetWidgetLocation();
					Mat.SetOrigin(Location);
					FVector TransformedX = Mat.TransformVector(FVector(1, 0, 0));
					FVector TransformedY = Mat.TransformVector(FVector(0, 1, 0));
					FVector TransformedZ = Mat.TransformVector(FVector(0, 0, 1));

					FVector Min = FVector(0.f, -0.5f, -0.5f);
					FVector Max = FVector(1.0f, 0.5f, 0.5f);
					FBox Box = FBox(Min * CorrectedWidgetScale, Max * CorrectedWidgetScale);
					FVector BoxExtent = Box.GetExtent();
					float CylinderHalfHeight = BoxExtent.X;
					//float CylinderRadius = (BoxExtent.Y + BoxExtent.Z) * 0.5f;
					float CylinderRadius = FMath::Abs(BoxExtent.Y);

					DrawWireCylinder(PDI, Location + TransformedX * CylinderHalfHeight, TransformedY, TransformedZ, TransformedX, Color, CylinderRadius, CylinderHalfHeight, 16, SDPG_World, 0.1f, 0, false);

					// Draw the arcs: the locations are Location with an offset towards the local forward direction
					FVector Location0 = Location - TransformedX * CylinderHalfHeight * 0.8f + TransformedX * CylinderHalfHeight;
					FVector Location1 = Location + TransformedX * CylinderHalfHeight * 0.8f + TransformedX * CylinderHalfHeight;
					FMatrix Mat0 = Mat;
					FMatrix Mat1 = Mat;
					Mat0.SetOrigin(Location0);
					Mat1.SetOrigin(Location1);
					DrawCylinderArc(PDI, Mat0, FVector(0.0f, 0.0f, 0.0f), FVector(0, 1, 0), FVector(0, 0, 1), FVector(1, 0, 0),  CylinderRadius, CylinderHalfHeight * 0.1f, 16, TransparentPlaneMaterialXY->GetRenderProxy(), SDPG_World, FColor(255, 85, 0, 192), CylindricalAngle);
					DrawCylinderArc(PDI, Mat1, FVector(0.0f, 0.0f, 0.0f), FVector(0, 1, 0), FVector(0, 0, 1), FVector(1, 0, 0), CylinderRadius, CylinderHalfHeight * 0.1f, 16, TransparentPlaneMaterialXY->GetRenderProxy(), SDPG_World, FColor(255, 85, 0, 192), CylindricalAngle);
					break;
				}
				case ECustomizableObjectProjectorType::Wrapping:
		        {
		            FVector Min = FVector(0.f, -0.5f, -0.5f);
		            FVector Max = FVector(1.0f, 0.5f, 0.5f);
		            FBox Box = FBox(Min * CorrectedWidgetScale, Max * CorrectedWidgetScale);
		            FMatrix Mat = GetWidgetCoordSystem();
		            Mat.SetOrigin(GetWidgetLocation());
		            DrawWireBox(PDI, Mat, Box, Color, 1, 0.f);
					break;
				}
				default:
				{
					check(false);
					break;
				}
			}
			break;
		}

	case EWidgetType::ClipMesh:
	case EWidgetType::Hidden:
		break;

	default:
		unimplemented(); // Case not implemented	
	}
	

	if (bShowBones)
	{
		for (const TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Key : SkeletalMeshComponents)
		{
			const UDebugSkelMeshComponent* Component = Key.Value.Get();
			if (Component)
			{
				DrawMeshBones(Component, PDI);
			}
		}
	}

	if (bShowDebugClothing)
	{
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("p.ChaosClothEditor.DebugDrawPhysMeshWired"));
		check(CVar);
		const bool bPreviousValue = CVar->GetBool();
		CVar->Set(true);
		
		for (const TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Key : SkeletalMeshComponents)
		{
			UDebugSkelMeshComponent* Component = Key.Value.Get();
			if (Component)
			{
				Component->DebugDrawClothing(PDI);
			}
		}
		
		CVar->Set(bPreviousValue);
	}
}


void FCustomizableObjectEditorViewportClient::Tick(float DeltaSeconds)
{
	FEditorViewportClient::Tick(DeltaSeconds);

	if (WidgetType == EWidgetType::Primitive)
	{
		UpdatePrimitiveWidgetVisibility();
		UpdatePrimitiveSurface();
	}
}


void FCustomizableObjectEditorViewportClient::Draw(FViewport* InViewport, FCanvas* Canvas)
{
	// Defensive check to avoid unreal crashing inside render if the mesh is degenerated
	for (const TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Key : SkeletalMeshComponents)
	{
		UDebugSkelMeshComponent* Component = Key.Value.Get();

		if (Component && Component->GetSkinnedAsset() && Component->GetSkinnedAsset()->GetLODNum() == 0)
		{
			Component->SetSkeletalMesh(nullptr);
		}
	}

	// Configure the initial orbital position of the camera
	if (!bIsCameraSetup)
	{
		if (!Actor.IsValid())
		{
			return;
		}

		FVector Center;
		FVector Extents;
		Actor.Get()->GetActorBounds(false, Center, Extents, true);

		bIsCameraSetup = Extents.X * Extents.Y * Extents.Z > 0.0;

		static FRotator CustomOrbitRotation(-33.75, -135, 0);
		FVector CustomOrbitZoom(0, Extents.GetMax() * 2.5 / (75.0 * PI / 360.0), 0);

		SetCameraSetup(Center, CustomOrbitRotation, CustomOrbitZoom, Center, FVector::Zero(), {} /** Not used since orbital is enable just after. */);
		EnableCameraLock(true);
	}


	FEditorViewportClient::Draw(InViewport, Canvas);

	FSceneViewFamilyContext ViewFamily( FSceneViewFamily::ConstructionValues( InViewport, GetScene(), EngineShowFlags ));

	if(bDrawUVs)
	{
		constexpr int32 YPos = 24;
		DrawUVs(InViewport, Canvas, YPos);
	}

	if (StateChangeShowGeometryDataFlag)
	{
		ShowInstanceGeometryInformation(Canvas);
	}
}

namespace
{
	template<typename Real>
	FVector2D ClampUVRange(Real U, Real V)
	{
		return FVector2D( FMath::Wrap(U, Real(0), Real(1)), FMath::Wrap(V, Real(0), Real(1)) );
	}
}

void FCustomizableObjectEditorViewportClient::DrawUVs(FViewport* InViewport, FCanvas* InCanvas, int32 InTextYPos)
{
	const FName ComponentName = UVDrawComponentName;
	const uint32 LODLevel = UVDrawLODIndex; 	// TODO use the overriden LOD level
	const int32 SectionIndex = UVDrawSectionIndex;
	const int32 UVChannel = UVDrawUVIndex;

	//draw a string showing what UV channel and LOD is being displayed
	InCanvas->DrawShadowedString( 
		6,
		InTextYPos,
		*FText::Format( NSLOCTEXT("CustomizableObjectEditor", "UVOverlay_F", "Showing UV channel {0} for LOD {1}"), FText::AsNumber(UVChannel), FText::AsNumber(LODLevel) ).ToString(),
		GEngine->GetSmallFont(),
		FLinearColor::White
		);
	InTextYPos += 18;

	//calculate scaling
	const uint32 BorderWidth = 5;
	const uint32 MinY = InTextYPos + BorderWidth;
	const uint32 MinX = BorderWidth;
	const FVector2D UVBoxOrigin(MinX, MinY);
	const FVector2D BoxOrigin( MinX - 1, MinY - 1 );
	const FVector2D ViewportSize = FVector2D(InViewport->GetSizeXY())/InCanvas->GetDPIScale(); // Remove Window (OS) scale.
	const uint32 UVBoxScale = FMath::Min(ViewportSize.X - MinX, ViewportSize.Y - MinY) - BorderWidth;
	const uint32 BoxSize = UVBoxScale + 2;
	const FVector2D Box[ 4 ] = {
		BoxOrigin,									// topleft
		BoxOrigin + FVector2D( BoxSize, 0 ),		// topright
		BoxOrigin + FVector2D( BoxSize, BoxSize ),	// bottomright
		BoxOrigin + FVector2D( 0, BoxSize ),		// bottomleft
	};
	
	//draw texture border
	FLinearColor BorderColor = FLinearColor::White;
	FBatchedElements* BatchedElements = InCanvas->GetBatchedElements(FCanvas::ET_Line);
	FHitProxyId HitProxyId = InCanvas->GetHitProxyId();

	// Reserve line vertices (4 border lines, then up to the maximum number of graph lines)
	BatchedElements->AddReserveLines( 4 );

	// Left
	BatchedElements->AddLine( FVector( Box[ 0 ], 0.0f ), FVector( Box[ 1 ], 0.0f ), BorderColor, HitProxyId );
	BatchedElements->AddLine( FVector( Box[ 1 ], 0.0f ), FVector( Box[ 2 ], 0.0f ), BorderColor, HitProxyId );
	BatchedElements->AddLine( FVector( Box[ 2 ], 0.0f ), FVector( Box[ 3 ], 0.0f ), BorderColor, HitProxyId );
	BatchedElements->AddLine( FVector( Box[ 3 ], 0.0f ), FVector( Box[ 0 ], 0.0f ), BorderColor, HitProxyId );

	if (SkeletalMeshComponents.Num())
	{
		TWeakObjectPtr<UDebugSkelMeshComponent>* ComponentPtr = SkeletalMeshComponents.Find(ComponentName);
		if (ComponentPtr && ComponentPtr->IsValid())
		{
			TWeakObjectPtr<USkeletalMeshComponent> SkeletalMeshComponent = *ComponentPtr;

			if (!SkeletalMeshComponent.IsValid() || !SkeletalMeshComponent->GetSkinnedAsset())
			{
				return;
			}

			const FSkeletalMeshRenderData* MeshRes = SkeletalMeshComponent->GetSkinnedAsset()->GetResourceForRendering();
			if (!MeshRes->LODRenderData.IsValidIndex(LODLevel))
			{
				return;
			}
			
			if (UVChannel >= 0 && UVChannel < static_cast<int32>(MeshRes->LODRenderData[LODLevel].GetNumTexCoords()))
			{
				// Find material index from name
				const FSkeletalMeshLODRenderData& lodModel = MeshRes->LODRenderData[LODLevel];

				if (!lodModel.RenderSections.IsValidIndex(SectionIndex))
				{
					return;
				}

				const FStaticMeshVertexBuffer& Vertices = lodModel.StaticVertexBuffers.StaticMeshVertexBuffer;

				TArray<uint32> Indices;
				lodModel.MultiSizeIndexContainer.GetIndexBuffer(Indices);

				uint32 NumTriangles = lodModel.RenderSections[SectionIndex].NumTriangles;
				int IndexIndex = lodModel.RenderSections[SectionIndex].BaseIndex;

				BatchedElements->AddReserveLines(NumTriangles * 3);

				for (uint32 FaceIndex = 0
					; FaceIndex < NumTriangles
					; ++FaceIndex, IndexIndex += 3)
				{
					FVector2D UV1(Vertices.GetVertexUV(Indices[IndexIndex + 0], UVChannel));
					FVector2D UV2(Vertices.GetVertexUV(Indices[IndexIndex + 1], UVChannel));
					FVector2D UV3(Vertices.GetVertexUV(Indices[IndexIndex + 2], UVChannel));

					// Draw lines in black unless the UVs are outside of the 0.0 - 1.0 range.  For out-of-bounds
					// UVs, we'll draw the line segment in red

					// If we are supporting a version lower than LWC get the right real type. 
					using Vector2DRealType = TDecay<decltype(DeclVal<FVector2D>().X)>::Type;

					constexpr Vector2DRealType Zero = static_cast<Vector2DRealType>(0);

					UV1 = ClampUVRange(UV1.X, UV1.Y) * UVBoxScale + UVBoxOrigin;
					UV2 = ClampUVRange(UV2.X, UV2.Y) * UVBoxScale + UVBoxOrigin;
					UV3 = ClampUVRange(UV3.X, UV3.Y) * UVBoxScale + UVBoxOrigin;

					BatchedElements->AddLine( FVector(UV1, Zero), FVector(UV2, Zero), BorderColor, HitProxyId );
					BatchedElements->AddLine( FVector(UV2, Zero), FVector(UV3, Zero), BorderColor, HitProxyId );
					BatchedElements->AddLine( FVector(UV3, Zero), FVector(UV1, Zero), BorderColor, HitProxyId );
				}
			}
		}
	}
}


void FCustomizableObjectEditorViewportClient::ShowGizmoClipMorph(UCustomizableObjectNodeModifierClipMorph& NodeMeshClipMorph)
{
	SetWidgetType(EWidgetType::ClipMorph);

	ClipMorphNode = &NodeMeshClipMorph;

	bClipMorphLocalStartOffset = NodeMeshClipMorph.bLocalStartOffset;
	MorphLength = NodeMeshClipMorph.B;
	Radius1 = NodeMeshClipMorph.Radius;
	Radius2 = NodeMeshClipMorph.Radius2;
	RotationAngle = NodeMeshClipMorph.RotationAngle;
	ClipMorphOrigin = NodeMeshClipMorph.Origin;
	ClipMorphLocalOffset = NodeMeshClipMorph.StartOffset;

	NodeMeshClipMorph.FindLocalAxes(ClipMorphXAxis, ClipMorphYAxis, ClipMorphNormal);

	if (bClipMorphLocalStartOffset)
	{
		ClipMorphOffset = ClipMorphLocalOffset.X * ClipMorphXAxis
			+ ClipMorphLocalOffset.Y * ClipMorphYAxis
			+ ClipMorphLocalOffset.Z * ClipMorphNormal;
	}
	else
	{
		ClipMorphOffset = ClipMorphLocalOffset;
	}
}


void FCustomizableObjectEditorViewportClient::HideGizmoClipMorph()
{
	if (WidgetType == EWidgetType::ClipMorph)
	{
		SetWidgetType(EWidgetType::Hidden);
	}
}


void FCustomizableObjectEditorViewportClient::ShowGizmoClipMesh(UCustomizableObjectNode& InClipMeshNode, FTransform* InClipMeshTransform, UObject& InClipMesh, int32 LODIndex, int32 SectionIndex, int32 MaterialSlotIndex)
{
	HideGizmoClipMesh(); 

	SetWidgetType(EWidgetType::ClipMesh);

	ClipMesh = TStrongObjectPtr<UObject>(&InClipMesh);
	ClipMeshNode = TStrongObjectPtr<UObject>(&InClipMeshNode);
	ClipMeshTransform = InClipMeshTransform;

	check(!TransformExternallyChangedDelegateHandle.IsValid())
	if (UCustomizableObjectNodeModifierClipWithMesh* NodeModifierClipWithMesh = Cast<UCustomizableObjectNodeModifierClipWithMesh>(ClipMeshNode.Get()))
	{
		TransformExternallyChangedDelegateHandle = NodeModifierClipWithMesh->TransformChangedDelegate.AddSP(this, &FCustomizableObjectEditorViewportClient::UpdateGizmoClipMeshTransform);
	}
	else if (UCustomizableObjectNodeModifierTransformInMesh* NodeModifierTransformInMesh = Cast<UCustomizableObjectNodeModifierTransformInMesh>(ClipMeshNode.Get()))
	{
		TransformExternallyChangedDelegateHandle = NodeModifierTransformInMesh->TransformChangedDelegate.AddSP(this, &FCustomizableObjectEditorViewportClient::UpdateGizmoClipMeshTransform);
	}
	else if (UCONodeClipMeshWithMesh* NodeClipMeshWithMesh = Cast<UCONodeClipMeshWithMesh>(ClipMeshNode.Get()))
	{
		TransformExternallyChangedDelegateHandle = NodeClipMeshWithMesh->TransformChangedDelegate.AddSP(this, &FCustomizableObjectEditorViewportClient::UpdateGizmoClipMeshTransform);
	}
	else if (UCONodeClipSkeletalMeshWithSkeletalMesh* NodeClipSkeletalMeshWithSkeletalMesh = Cast<UCONodeClipSkeletalMeshWithSkeletalMesh>(ClipMeshNode.Get()))
	{
		TransformExternallyChangedDelegateHandle = NodeClipSkeletalMeshWithSkeletalMesh->TransformChangedDelegate.AddSP(this, &FCustomizableObjectEditorViewportClient::UpdateGizmoClipMeshTransform);
	}
	else if (UCONodeTransformInMesh* NodeTransformInMesh = Cast<UCONodeTransformInMesh>(ClipMeshNode.Get()))
	{
		TransformExternallyChangedDelegateHandle = NodeTransformInMesh->TransformChangedDelegate.AddSP(this, &FCustomizableObjectEditorViewportClient::UpdateGizmoClipMeshTransform);
	}
	else
	{
		unimplemented();
	}

	UMaterial* TargetMaterial = ClipMeshMaterial.Get();
	
	if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(&InClipMesh))
	{
		ClipMeshStaticMeshComp->SetStaticMesh(StaticMesh);
		ClipMeshStaticMeshComp->SetVisibility(true);
		ClipMeshStaticMeshComp->SetWorldTransform(*ClipMeshTransform);
		ClipMeshStaticMeshComp->EmptyOverrideMaterials();
		
		if (MaterialSlotIndex >= 0)
		{
			ClipMeshStaticMeshComp->SetMaterial(MaterialSlotIndex, TargetMaterial);
		}
		else
		{
			const int32 StaticMaterialCount = StaticMesh->GetStaticMaterials().Num();
			for (int32 SlotIndex = 0; SlotIndex < StaticMaterialCount; SlotIndex++)
			{
				ClipMeshStaticMeshComp->SetMaterial(SlotIndex, TargetMaterial);
			}
		}
		
		ClipMeshStaticMeshComp->SetSectionPreview(SectionIndex);
	}
	else if (USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(&InClipMesh))
	{
		ClipMeshSkeletalMeshComp->SetSkeletalMesh(SkeletalMesh);
		ClipMeshSkeletalMeshComp->SetVisibility(true);
		ClipMeshSkeletalMeshComp->SetWorldTransform(*ClipMeshTransform);
		ClipMeshSkeletalMeshComp->SetForcedLOD(LODIndex);
		ClipMeshSkeletalMeshComp->EmptyOverrideMaterials();
		
		if (MaterialSlotIndex >= 0)
		{
			ClipMeshSkeletalMeshComp->SetMaterial(MaterialSlotIndex, TargetMaterial);
		}
		else
		{
			const int32 StaticMaterialCount = SkeletalMesh->GetNumMaterials();
			for (int32 SlotIndex = 0; SlotIndex < StaticMaterialCount; SlotIndex++)
			{
				ClipMeshSkeletalMeshComp->SetMaterial(SlotIndex, TargetMaterial);
			}
		}
		
		ClipMeshSkeletalMeshComp->SetSectionPreview(SectionIndex);
	}
	else
	{
		unimplemented();
	}
}


void FCustomizableObjectEditorViewportClient::UpdateGizmoClipMeshTransform(const FTransform& InTransform)
{
	if (ClipMesh->IsA(UStaticMesh::StaticClass()))
	{
		ClipMeshStaticMeshComp->SetWorldTransform(InTransform);
	}
	else if (ClipMesh->IsA(USkeletalMesh::StaticClass()))
	{
		ClipMeshSkeletalMeshComp->SetWorldTransform(InTransform);
	}
}


void FCustomizableObjectEditorViewportClient::HideGizmoClipMesh()
{
	if (WidgetType == EWidgetType::ClipMesh)
	{
		ClipMeshStaticMeshComp->SetVisibility(false);
		ClipMeshSkeletalMeshComp->SetVisibility(false);

		// Unbound the control that allows the user to move the widget from the details view
		if (ensure(TransformExternallyChangedDelegateHandle.IsValid()))
		{
			if (UCustomizableObjectNodeModifierClipWithMesh* NodeModifierClipWithMesh = Cast<UCustomizableObjectNodeModifierClipWithMesh>(ClipMeshNode.Get()))
			{
				NodeModifierClipWithMesh->TransformChangedDelegate.Remove(TransformExternallyChangedDelegateHandle);
			}
			else if (UCustomizableObjectNodeModifierTransformInMesh* NodeModifierTransformInMesh = Cast<UCustomizableObjectNodeModifierTransformInMesh>(ClipMeshNode.Get()))
			{
				NodeModifierTransformInMesh->TransformChangedDelegate.Remove(TransformExternallyChangedDelegateHandle);
			}
			else if (UCONodeClipMeshWithMesh* NodeClipMeshWithMesh = Cast<UCONodeClipMeshWithMesh>(ClipMeshNode.Get()))
			{
				NodeClipMeshWithMesh->TransformChangedDelegate.Remove(TransformExternallyChangedDelegateHandle);
			}
			else if (UCONodeClipSkeletalMeshWithSkeletalMesh* NodeClipSkeletalMeshWithSkeletalMesh = Cast<UCONodeClipSkeletalMeshWithSkeletalMesh>(ClipMeshNode.Get()))
			{
				NodeClipSkeletalMeshWithSkeletalMesh->TransformChangedDelegate.Remove(TransformExternallyChangedDelegateHandle);
			}
			else if (UCONodeTransformInMesh* NodeTransformInMesh = Cast<UCONodeTransformInMesh>(ClipMeshNode.Get()))
			{
				NodeTransformInMesh->TransformChangedDelegate.Remove(TransformExternallyChangedDelegateHandle);
			}
			else
			{
				unimplemented();
			}

			TransformExternallyChangedDelegateHandle.Reset();
		}

		SetWidgetType(EWidgetType::Hidden);
	}
}


void FCustomizableObjectEditorViewportClient::ShowGizmoPrimitive(UCustomizableObjectNode& Node, TInstancedStruct<FCustomizableObjectPrimitive>* Primitive, bool bIsParameterDefault)
{
	SetWidgetType(EWidgetType::Primitive);

	PrimitiveNode = TStrongObjectPtr<UObject>(&Node);
	PrimitiveValue = Primitive;
	bPrimitiveIsParameterDefault = bIsParameterDefault;

	// Force the next Tick to rebuild rather than trust a hash left over from the previously selected node.
	PrimitiveSurfaceHash = 0;
	PrimitiveMeshComp->SetVisibility(true);

	UpdatePrimitiveWidgetVisibility();
}


void FCustomizableObjectEditorViewportClient::HideGizmoPrimitive()
{
	if (WidgetType == EWidgetType::Primitive)
	{
		PrimitiveNode.Reset();
		PrimitiveValue = nullptr;

		ClearPrimitiveSurface();

		SetWidgetType(EWidgetType::Hidden);
	}
}


void FCustomizableObjectEditorViewportClient::ShowGizmoProjector(
	const FWidgetLocationDelegate& InWidgetLocationDelegate,
	const FOnWidgetLocationChangedDelegate& InOnWidgetLocationChangedDelegate,
	const FWidgetDirectionDelegate& InWidgetDirectionDelegate,
	const FOnWidgetDirectionChangedDelegate& InOnWidgetDirectionChangedDelegate,
	const FWidgetUpDelegate& InWidgetUpDelegate, const FOnWidgetUpChangedDelegate& InOnWidgetUpChangedDelegate,
	const FWidgetScaleDelegate& InWidgetScaleDelegate, const FOnWidgetScaleChangedDelegate& InOnWidgetScaleChangedDelegate,
	const FWidgetAngleDelegate& InWidgetAngleDelegate, const FProjectorTypeDelegate& InProjectorTypeDelegate,
	const FWidgetColorDelegate& InWidgetColorDelegate,
	const FWidgetTrackingStartedDelegate& InWidgetTrackingStartedDelegate)
{
	SetWidgetType(EWidgetType::Projector);

	WidgetLocationDelegate = InWidgetLocationDelegate;
	OnWidgetLocationChangedDelegate = InOnWidgetLocationChangedDelegate;
	WidgetDirectionDelegate = InWidgetDirectionDelegate;
	OnWidgetDirectionChangedDelegate = InOnWidgetDirectionChangedDelegate;
	WidgetUpDelegate = InWidgetUpDelegate;
	OnWidgetUpChangedDelegate = InOnWidgetUpChangedDelegate;
	WidgetScaleDelegate = InWidgetScaleDelegate;
	OnWidgetScaleChangedDelegate = InOnWidgetScaleChangedDelegate;
	WidgetAngleDelegate = InWidgetAngleDelegate;
	ProjectorTypeDelegate = InProjectorTypeDelegate;
	WidgetColorDelegate = InWidgetColorDelegate;
	WidgetTrackingStartedDelegate = InWidgetTrackingStartedDelegate;
}


void FCustomizableObjectEditorViewportClient::HideGizmoProjector()
{
	if (WidgetType == EWidgetType::Projector)
	{
		SetWidgetType(EWidgetType::Hidden);
	}
}


void FCustomizableObjectEditorViewportClient::ShowGizmoLight(ULightComponent& Light)
{
	SelectedLightComponent = &Light;
	
	SetWidgetType(EWidgetType::Light);
}


void FCustomizableObjectEditorViewportClient::HideGizmoLight()
{
	if (WidgetType == EWidgetType::Light)
	{
		SetWidgetType(EWidgetType::Hidden);
	}
}


void FCustomizableObjectEditorViewportClient::CreatePreviewActor(const TWeakObjectPtr<UCustomizableObjectInstance>& InInstance)
{
	if (Actor)
	{
		Actor->Destroy();
		SkeletalMeshComponents.Reset();
	}

	Actor.Reset(GetWorld()->SpawnActor<ASkeletalMeshActor>());

	bUpdated = false;
	
	InInstance->PreSetSkeletalMeshNativeDelegate.AddSP(SharedThis(this), &FCustomizableObjectEditorViewportClient::OnPreSetSkeletalMesh);
	InInstance->UpdatedNativeDelegate.AddSP(SharedThis(this), &FCustomizableObjectEditorViewportClient::OnInstanceUpdate);
	
	Invalidate();
}


TMap<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& FCustomizableObjectEditorViewportClient::GetPreviewMeshComponents()
{
	return SkeletalMeshComponents;
}


void FCustomizableObjectEditorViewportClient::SetPreviewAnimationAsset(UAnimationAsset* AnimAsset)
{
	for (TPair<FName,TWeakObjectPtr<UDebugSkelMeshComponent>>& Entry : SkeletalMeshComponents)
	{
		UDebugSkelMeshComponent* SkeletalMeshComponent = Entry.Value.Get();
		if (!SkeletalMeshComponent)
		{
			continue;
		}
			
		if (AnimAsset)
		{
			// Early out if the new preview asset is the same as the current one, to avoid replaying from the beginning, etc...
			if (SkeletalMeshComponent->PreviewInstance &&
				AnimAsset == SkeletalMeshComponent->PreviewInstance->GetCurrentAsset() &&
				SkeletalMeshComponent->IsPreviewOn())
			{
				return;
			}

			// Treat it as invalid if it's got a bogus skeleton pointer
			if (AnimAsset->GetSkeleton() == nullptr)
			{
				return;
			}
		}

		SkeletalMeshComponent->EnablePreview(true, AnimAsset);
	}
}


void FCustomizableObjectEditorViewportClient::OnPreSetSkeletalMesh(const FPreSetSkeletalMeshParams& Params)
{
	TObjectPtr<UCustomizableObjectInstance> Instance = Params.Instance;
	if (!Instance)
	{
		return;
	}

	const UCustomizableObject* CO = Instance->GetCustomizableObject();
	if (!CO)
	{
		return;
	}

	// Remove components that are no longer there
	TArray<FName> ToRemove;
	ToRemove.Reserve(SkeletalMeshComponents.Num());
	for (const TPair<FName,TWeakObjectPtr<UDebugSkelMeshComponent>>& Item : SkeletalMeshComponents)
	{
		// TODO: This will not work with different types of components like grooms or panel clothing.
		bool bInstanceHasComponent = Instance->GetComponentMeshSkeletalMesh(Item.Key) != nullptr;

		if (!bInstanceHasComponent)
		{ 
			if (UDebugSkelMeshComponent* Comp = Item.Value.Get())
			{
				Comp->DestroyComponent();
			}
			ToRemove.Add(Item.Key);
		}
	}

	for (const FName Name: ToRemove)
	{
		SkeletalMeshComponents.Remove(Name);
	}

	// Capture the current state of the playing animations so we can re-aply them once the update is performed.
	// This is required as, in some cases, we do reset the pose of the component skeletal mesh as part of the update.
	SavedPerComponentAnimationState.Reset();
	for (const TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Entry : SkeletalMeshComponents)
	{
		const UDebugSkelMeshComponent* Component = Entry.Value.Get();
		if (!Component || !Component->PreviewInstance)
		{
			continue;
		}

		FAnimationState CurrentAnimationState;
		CurrentAnimationState.AnimationAsset = Component->PreviewInstance->GetCurrentAsset();
		CurrentAnimationState.Time = Component->PreviewInstance->GetCurrentTime();
		CurrentAnimationState.bPlaying = Component->PreviewInstance->IsPlaying();
		CurrentAnimationState.bLooping = Component->PreviewInstance->IsLooping();
		
		// Cache the animation state for later
		SavedPerComponentAnimationState.Add(Entry.Key, CurrentAnimationState);
	}

	// Add new components
	for (UE::Mutable::Private::FComponentId ComponentId = 0; ComponentId < CO->GetComponentCount(); ++ComponentId)
	{
		const FName Name = CO->GetPrivate()->GetComponentName(ComponentId);
		if (Instance->GetComponentMeshSkeletalMesh(Name))
		{
			if (!SkeletalMeshComponents.Contains(Name))
			{
				// We need to add it.
				UDebugSkelMeshComponent* DebugComponent = NewObject<UDebugSkelMeshComponent>(Actor.Get(), Name, RF_Transient);
				DebugComponent->bCastInsetShadow = true; // For better quality shadows in the editor previews, more similar to the in-game ones
				DebugComponent->bCanHighlightSelectedSections = false;
				DebugComponent->bComponentUseFixedSkelBounds = true; // First bounds computed would be using physics asset
				DebugComponent->bSyncAttachParentLOD = false; // Needed for the "LOD Auto" display mode to work in the preview
				DebugComponent->MarkRenderStateDirty();
				DebugComponent->AttachToComponent(Actor->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
				DebugComponent->RegisterComponent();

				SkeletalMeshComponents.Add(Name, DebugComponent);

				UCustomizableSkeletalComponent* CustomizableComponent = NewObject<UCustomizableSkeletalComponent>(DebugComponent);
				CustomizableComponent->SetSkipSetReferenceSkeletalMesh(true);
				CustomizableComponent->SetCustomizableObjectInstance(Instance);
				CustomizableComponent->SetComponentName(Name);
				CustomizableComponent->AttachToComponent(DebugComponent, FAttachmentTransformRules::KeepRelativeTransform);
				CustomizableComponent->RegisterComponent();

				DebugComponent->bDisableClothSimulation = bDisableClothSimulation;
				DebugComponent->bDrawNormals = bDrawNormals;
				DebugComponent->bDrawTangents = bDrawTangents;
				DebugComponent->bDrawBinormals = bDrawBinormals;
			}
		}
	}
}


void FCustomizableObjectEditorViewportClient::OnInstanceUpdate(UCustomizableObjectInstance* Instance)
{
	if (!bUpdated)
	{
		bUpdated = true;
		
		SetAnimation(CustomizableObjectEditorPtr.Pin()->GetCustomSettings()->Animation);
	}
	else
	{
		// Restore playback state for any component whose AnimPreviewInstance was reinitialized by the mesh swap from the Instance update.
		RestorePreviewAnimationStates();
	}
	
	Invalidate();
	
	if (Actor)
	{
		if (Instance->GetPrivate()->SkeletalMeshStatus != ESkeletalMeshStatus::Success)
		{
			Actor->GetRootComponent()->SetVisibility(false, true);
		}
		Actor->GetRootComponent()->UpdateBounds();
	}
}


void FCustomizableObjectEditorViewportClient::SetDrawUVOverlay()
{
	bDrawUVs = !bDrawUVs;
	Invalidate();
}


void FCustomizableObjectEditorViewportClient::SetDrawUV(const FName ComponentName, const int32 LODIndex, const int32 SectionIndex, const int32 UVIndex)
{
	UVDrawComponentName = ComponentName;
	UVDrawLODIndex = LODIndex;
	UVDrawSectionIndex = SectionIndex;
	UVDrawUVIndex = UVIndex;

	Invalidate();
}


bool FCustomizableObjectEditorViewportClient::IsSetDrawUVOverlayChecked() const
{
	return bDrawUVs;
}

void FCustomizableObjectEditorViewportClient::UpdateShowGrid(bool bKeepOldValue)
{
	UAssetViewerSettings* Settings = UAssetViewerSettings::Get();
	int32 ProfileIndex = GetMutableDefault<UEditorPerProjectUserSettings>()->AssetViewerProfileIndex;

	bool bNewShowGridValue = true;

	if (Settings->Profiles.IsValidIndex(ProfileIndex))
	{
		bool bOldShowGridValue = Settings->Profiles[ProfileIndex].bShowFloor;

		if (bKeepOldValue)
		{
			// Do not toggle the value when the viewport is being constructed
			bNewShowGridValue = bOldShowGridValue;
		}
		else
		{
			// Toggle it when actually changing the option
			bNewShowGridValue = !bOldShowGridValue;
		}

		Settings->Profiles[ProfileIndex].bShowFloor = bNewShowGridValue;
	}
	
	DrawHelper.bDrawGrid = bNewShowGridValue;

	FAdvancedPreviewScene* AdvancedScene = static_cast<FAdvancedPreviewScene*>(PreviewScene);
	if (AdvancedScene != nullptr)
	{
		AdvancedScene->SetFloorVisibility(DrawHelper.bDrawGrid,true);
	}

	EngineShowFlags.Grid = DrawHelper.bDrawGrid;

	Invalidate();
}

void FCustomizableObjectEditorViewportClient::UpdateShowGridFromButton()
{
	UpdateShowGrid(false);
}

bool FCustomizableObjectEditorViewportClient::IsShowGridChecked() const
{
	return DrawHelper.bDrawGrid;
}

void FCustomizableObjectEditorViewportClient::UpdateShowSky(bool bKeepOldValue)
{
	UAssetViewerSettings* Settings = UAssetViewerSettings::Get();
	int32 ProfileIndex = GetMutableDefault<UEditorPerProjectUserSettings>()->AssetViewerProfileIndex;

	if (Settings->Profiles.IsValidIndex(ProfileIndex))
	{
		bool bOldDrawSky = Settings->Profiles[ProfileIndex].bShowEnvironment;

		if (bKeepOldValue)
		{
			bDrawSky = bOldDrawSky;
		}
		else
		{
			bDrawSky = !bOldDrawSky;
		}

		Settings->Profiles[ProfileIndex].bShowEnvironment = bDrawSky;
	}

	FAdvancedPreviewScene* PreviewSceneCasted = static_cast<FAdvancedPreviewScene*>(PreviewScene);
	PreviewSceneCasted->SetEnvironmentVisibility(bDrawSky, true);

	Invalidate();
}

void FCustomizableObjectEditorViewportClient::UpdateShowSkyFromButton()
{
	UpdateShowSky(false);
}

bool FCustomizableObjectEditorViewportClient::IsShowSkyChecked() const
{
	return bDrawSky;
}

void FCustomizableObjectEditorViewportClient::SetShowBounds()
{
	EngineShowFlags.Bounds = 1 - EngineShowFlags.Bounds;
	Invalidate();
}


bool FCustomizableObjectEditorViewportClient::InputKey(const FInputKeyEventArgs& EventArgs)
{
	const bool bMouseButtonDown = EventArgs.Viewport->KeyState(EKeys::LeftMouseButton) || EventArgs.Viewport->KeyState(EKeys::MiddleMouseButton) || EventArgs.Viewport->KeyState(EKeys::RightMouseButton);

	if (EventArgs.Event == IE_Pressed && !bMouseButtonDown)
	{
		if (EventArgs.Key == EKeys::F)
		{
			if (Actor.IsValid())
			{
				FVector Center;
				FVector Extents;
				Actor.Get()->GetActorBounds(false, Center, Extents, true);

				FocusViewportOnBox(FBox(Center - Extents, Center + Extents), true);
                return true;
			}
		
		}
		else if (WidgetType != EWidgetType::Hidden) // Do not change the type when hidden.
		{
			if (EventArgs.Key == EKeys::W)
			{
				SetWidgetMode(UE::Widget::WM_Translate);
				return true;
			}
			else if (EventArgs.Key == EKeys::E)
			{
				SetWidgetMode(UE::Widget::WM_Rotate);
				return true;
			}
			else if (EventArgs.Key == EKeys::R)
			{
				SetWidgetMode(UE::Widget::WM_Scale);
				return true;
			}	
		}
		else if (EventArgs.Key == EKeys::Q) // Not sure why, pressing Q the super class hides the widget.
		{
			SetWidgetType(EWidgetType::Hidden);
			return true;
		}
	}

	// Pass keys to standard controls, if we didn't consume input
	return FEditorViewportClient::InputKey(EventArgs);
}


bool FCustomizableObjectEditorViewportClient::InputWidgetDelta(FViewport* InViewport, EAxisList::Type CurrentAxis, FVector& Drag, FRotator& Rot, FVector& Scale)
{
	if (CurrentAxis == EAxisList::None)
	{
		return false;
	}

	const UE::Widget::EWidgetMode WidgetMode = GetWidgetMode();
	
	switch (WidgetType)
	{
	case EWidgetType::Projector:
		{
			if (WidgetLocationDelegate.IsBound() && OnWidgetLocationChangedDelegate.IsBound())
			{
				if (Drag != FVector::ZeroVector)
				{
					OnWidgetLocationChangedDelegate.Execute(WidgetLocationDelegate.Execute() + Drag);				
				}
			}

			if (WidgetDirectionDelegate.IsBound() && OnWidgetDirectionChangedDelegate.IsBound())
			{
				const FVector WidgetDirection = WidgetDirectionDelegate.Execute();
				const FVector NewWidgetDirection = Rot.RotateVector(WidgetDirection);

				if (WidgetDirection != NewWidgetDirection)
				{
					OnWidgetDirectionChangedDelegate.Execute(NewWidgetDirection);				
				}
			}

			if (WidgetUpDelegate.IsBound() && OnWidgetUpChangedDelegate.IsBound())
			{
				const FVector WidgetUp = WidgetUpDelegate.Execute();
				const FVector NewWidgetUp = Rot.RotateVector(WidgetUp);

				if (WidgetUp != NewWidgetUp)
				{
					OnWidgetUpChangedDelegate.Execute(NewWidgetUp);				
				}
			}

			if (WidgetScaleDelegate.IsBound() && OnWidgetScaleChangedDelegate.IsBound())
			{
				const FVector CorrectedScale(Scale.Y, Scale.Z, Scale.X);
				if (CorrectedScale != FVector::ZeroVector)
				{
					OnWidgetScaleChangedDelegate.Execute(WidgetScaleDelegate.Execute() + CorrectedScale);
				}
			}
		
			return true;
		}
		
	case EWidgetType::ClipMorph:
		{
			if (WidgetMode == UE::Widget::WM_Translate)
			{
				if (CurrentAxis == EAxisList::Screen) // true when selecting the widget center
				{
					CurrentAxis = EAxisList::XYZ;
				}
				
				if (CurrentAxis & EAxisList::Z)
				{
					const float dragZ = bClipMorphLocalStartOffset ? FVector::DotProduct(Drag, ClipMorphNormal) : Drag.Z;
					ClipMorphLocalOffset.Z += dragZ;
					ClipMorphOffset += (bClipMorphLocalStartOffset) ? dragZ * ClipMorphNormal : FVector(0,0,dragZ);
				}

				if(CurrentAxis & EAxisList::X)
				{
					const float dragX = bClipMorphLocalStartOffset ? FVector::DotProduct(Drag, ClipMorphXAxis) : Drag.X;
					ClipMorphLocalOffset.X += dragX;
					ClipMorphOffset += (bClipMorphLocalStartOffset) ? dragX * ClipMorphXAxis : FVector(dragX, 0, 0);
				}

				if (CurrentAxis & EAxisList::Y)
				{
					const float dragY = bClipMorphLocalStartOffset ? FVector::DotProduct(Drag, ClipMorphYAxis) : Drag.Y;
					ClipMorphLocalOffset.Y += dragY;
					ClipMorphOffset += (bClipMorphLocalStartOffset) ? dragY * ClipMorphYAxis : FVector(0, dragY, 0);
				}
				
				ClipMorphNode->StartOffset = ClipMorphLocalOffset;
			}
			else if (WidgetMode == UE::Widget::WM_Rotate)
			{
				bool bClipMorphViewPortRotation = false;

				if (CurrentAxis == EAxisList::X)
				{
					bClipMorphViewPortRotation = true;
					float Angle = ClipMorphNode->bInvertNormal ? Rot.GetComponentForAxis(EAxis::X) : -Rot.GetComponentForAxis(EAxis::X);
					ClipMorphNormal = ClipMorphNormal.RotateAngleAxis(Angle, ClipMorphXAxis);
				}
				else if (CurrentAxis == EAxisList::Y)
				{
					bClipMorphViewPortRotation = true;
					float Angle = Rot.GetComponentForAxis(EAxis::Y);
					ClipMorphNormal = ClipMorphNormal.RotateAngleAxis(Angle, ClipMorphYAxis);
				}

				if (bClipMorphViewPortRotation)
				{
					ClipMorphNormal.Normalize();
					ClipMorphNode->Normal = ClipMorphNormal;
					ClipMorphNode->FindLocalAxes(ClipMorphXAxis, ClipMorphYAxis, ClipMorphNormal);

					if (bClipMorphLocalStartOffset)
					{
						ClipMorphLocalOffset.Z = FVector::DotProduct(ClipMorphOffset, ClipMorphNormal);
						ClipMorphLocalOffset.Y = FVector::DotProduct(ClipMorphOffset, ClipMorphYAxis);
						ClipMorphLocalOffset.X = FVector::DotProduct(ClipMorphOffset, ClipMorphXAxis);
					}

					ClipMorphNode->StartOffset = ClipMorphLocalOffset;
				}
			}

			return true;
		}
	case EWidgetType::ClipMesh:
		{
			if (WidgetMode == UE::Widget::WM_Translate)
			{
				ClipMeshTransform->AddToTranslation(Drag);
			}
			else if (WidgetMode == UE::Widget::WM_Rotate)
			{
				ClipMeshTransform->ConcatenateRotation(Rot.Quaternion());
			}
			if (WidgetMode == UE::Widget::WM_Scale)
			{
				ClipMeshTransform->SetScale3D(ClipMeshTransform->GetScale3D() + Scale);
			}

			ClipMeshStaticMeshComp->Modify();
			ClipMeshSkeletalMeshComp->Modify();
			ClipMeshStaticMeshComp->SetWorldTransform(*ClipMeshTransform);
			ClipMeshSkeletalMeshComp->SetWorldTransform(*ClipMeshTransform);

			return true;
		}
		
	case EWidgetType::Primitive:
		{
			if (!PrimitiveValue)
			{
				return false;
			}

			ApplyPrimitiveGizmoDelta(*PrimitiveValue, WidgetMode, Drag, Rot, Scale);

			return true;
		}

	case EWidgetType::Light:
		{
			if (WidgetMode == UE::Widget::WM_Translate)
			{
				SelectedLightComponent->AddWorldOffset(Drag);
				SelectedLightComponent->MarkForNeededEndOfFrameRecreate();
			}
			else if (WidgetMode == UE::Widget::WM_Rotate)
			{
				SelectedLightComponent->AddWorldRotation(Rot.Quaternion());
				SelectedLightComponent->MarkForNeededEndOfFrameRecreate();
			}

			return true;
		}
		
	case EWidgetType::Hidden:
		{
			return false;
		}
		
	default:
		{
			unimplemented()
			return false;
		}
	}	
}


void FCustomizableObjectEditorViewportClient::TrackingStarted(const FInputEventState& InInputState, bool bIsDraggingWidget, bool bNudge)
{
	if (!bIsDraggingWidget || !InInputState.IsLeftMouseButtonPressed() || (Widget->GetCurrentAxis() & EAxisList::All) == 0)
	{
		return;
	}
	
	(void)HandleBeginTransform();
}


void FCustomizableObjectEditorViewportClient::TrackingStopped()
{
	(void)HandleEndTransform();
}

bool FCustomizableObjectEditorViewportClient::BeginTransform(const FGizmoState& InState)
{
	return HandleBeginTransform();
}

bool FCustomizableObjectEditorViewportClient::EndTransform(const FGizmoState& InState)
{
	return HandleEndTransform();
}

bool FCustomizableObjectEditorViewportClient::HandleBeginTransform()
{
	switch (WidgetType)
	{
	case EWidgetType::Projector:
	case EWidgetType::ClipMorph:
	case EWidgetType::ClipMesh:
	case EWidgetType::Primitive:
	case EWidgetType::Light:
		{
			bManipulating = true;

			const UE::Widget::EWidgetMode WidgetMode = GetWidgetMode();
				
			if (WidgetMode == UE::Widget::WM_Translate)
			{
				GEditor->BeginTransaction(LOCTEXT("CustomizableObjectEditor_Translate", "Translate"));
			}
			else if (WidgetMode == UE::Widget::WM_Rotate)
			{
				GEditor->BeginTransaction(LOCTEXT("CustomizableObjectEditor_Rotate", "Rotate"));
			}
			else if (WidgetMode == UE::Widget::WM_Scale)
			{
				GEditor->BeginTransaction(LOCTEXT("CustomizableObjectEditor_Scale", "Scale"));
			}

			break;
		}
		
	case EWidgetType::Hidden:
		break;
	default:
		unimplemented();
	}
	
	switch (WidgetType)
	{
	case EWidgetType::Projector:
		WidgetTrackingStartedDelegate.ExecuteIfBound();
		break;
	case EWidgetType::ClipMorph:
		ClipMorphNode->Modify();
		break;
	case EWidgetType::ClipMesh:
		ClipMeshNode->Modify();
		break;
	case EWidgetType::Primitive:
		// Capture before the first delta arrives, so the drag runs against the basis the handles were drawn with.
		PrimitiveDragCoordSystem = ComputePrimitiveCoordSystem();

		if (UObject* Node = PrimitiveNode.Get())
		{
			Node->Modify();
		}
		break;
	case EWidgetType::Light:
		SelectedLightComponent->Modify();
		break;
	case EWidgetType::Hidden:
		return true;
	default:
		unimplemented();
	}
	return false;
}

bool FCustomizableObjectEditorViewportClient::HandleEndTransform()
{
	switch (WidgetType)
	{
	case EWidgetType::Projector:
	case EWidgetType::ClipMorph:
	case EWidgetType::ClipMesh:
	case EWidgetType::Primitive:
	case EWidgetType::Light:
		if (bManipulating)
		{
			bManipulating = false;
			GEditor->EndTransaction();
			return true;
		}
		
		break;
		
	case EWidgetType::Hidden:
		return true;
	default:
		unimplemented();
	}
	return false;
}


FVector FCustomizableObjectEditorViewportClient::GetWidgetLocation() const
{
	switch (WidgetType)
	{
	case EWidgetType::Projector:
		return WidgetLocationDelegate.IsBound() ?WidgetLocationDelegate.Execute() : FVector::ZeroVector;
		
	case EWidgetType::ClipMorph:
		return ClipMorphOrigin + ClipMorphOffset;

	case EWidgetType::ClipMesh:
		return ClipMeshTransform->GetTranslation();

	case EWidgetType::Primitive:
		{
			const FVector3f* Position = PrimitiveValue ? GetPrimitiveFields(*PrimitiveValue).Position : nullptr;

			return Position ? FVector(*Position) : FVector::ZeroVector;
		}

	case EWidgetType::Light:
		return SelectedLightComponent->GetComponentLocation();

	case EWidgetType::Hidden:
		return FVector::ZeroVector;

	default:
		unimplemented()
		return FVector::ZeroVector;
	}
}


FMatrix FCustomizableObjectEditorViewportClient::GetWidgetCoordSystem() const
{
	switch (WidgetType)
	{
	case EWidgetType::Projector:
		{
			const FVector WidgetDirection = WidgetDirectionDelegate.IsBound() ?
				WidgetDirectionDelegate.Execute() :
				FVector::ForwardVector;

			const FVector WidgetUp = WidgetUpDelegate.IsBound() ?
				WidgetUpDelegate.Execute() :
				FVector::UpVector;
	
			const FVector YVector = FVector::CrossProduct(WidgetDirection, WidgetUp);
			return FMatrix(WidgetDirection, YVector, WidgetUp, FVector::ZeroVector);
		}		
	case EWidgetType::ClipMorph:
		{
			if (bClipMorphLocalStartOffset)
			{
				return FMatrix(-ClipMorphXAxis, -ClipMorphYAxis, -ClipMorphNormal, FVector::ZeroVector);
			}
			else
			{			
				return FMatrix(FVector(1, 0, 0), FVector(0,1,0), FVector(0,0,1), FVector::ZeroVector);
			}
		}
		
	case EWidgetType::ClipMesh:
		{
			return ClipMeshTransform->ToMatrixNoScale().RemoveTranslation();
		}

	case EWidgetType::Primitive:
		// Held fixed while dragging so the handles stay where they were grabbed.
		return bManipulating ? PrimitiveDragCoordSystem : ComputePrimitiveCoordSystem();

	case EWidgetType::Light:
		{
			FMatrix Rotation = SelectedLightComponent->GetComponentTransform().ToMatrixNoScale();
			Rotation.SetOrigin(FVector::ZeroVector);
			return Rotation;
		}
		
	case EWidgetType::Hidden:
		{
			return FMatrix::Identity;
		}

	default:
		{
			unimplemented()
			return FMatrix::Identity;
		}
	}
}


ECoordSystem FCustomizableObjectEditorViewportClient::GetWidgetCoordSystemSpace() const
{
	return ModeTools->GetCoordSystem();
}


void FCustomizableObjectEditorViewportClient::SetWidgetCoordSystemSpace(ECoordSystem NewCoordSystem)
{
	ModeTools->SetCoordSystem(NewCoordSystem);
	Invalidate();
}

void FCustomizableObjectEditorViewportClient::SetViewportType(ELevelViewportType InViewportType)
{
	// Getting camera mode on perspective view
	if (ViewportType == ELevelViewportType::LVT_Perspective)
	{
		bSetOrbitalOnPerspectiveMode = bCameraLock;
	}

	// Set Camera mode
	if (InViewportType == ELevelViewportType::LVT_Perspective || ViewportType == ELevelViewportType::LVT_Perspective)
	{
		if (InViewportType == ELevelViewportType::LVT_Perspective)
		{
			SetCameraMode(bSetOrbitalOnPerspectiveMode);
		}
		else
		{
			SetCameraMode(false);
		}
	}

	// Set Camera view
	FEditorViewportClient::SetViewportType(InViewportType);
}



bool FCustomizableObjectEditorViewportClient::CanSetWidgetMode(UE::Widget::EWidgetMode NewMode) const
{
	if (WidgetType == EWidgetType::Primitive)
	{
		if (!PrimitiveValue)
		{
			return false;
		}

		const FPrimitiveFields Fields = GetPrimitiveFields(*PrimitiveValue);

		// A plane has no size and a sphere has no orientation. Withhold the handle rather than offer one the user
		// can grab to no effect.
		if (NewMode == UE::Widget::WM_Scale)
		{
			return Fields.Radius || Fields.BoxRadius;
		}

		if (NewMode == UE::Widget::WM_Rotate)
		{
			return Fields.Normal || Fields.Rotation;
		}
	}

	return true;
}


void FCustomizableObjectEditorViewportClient::SetAnimation(UAnimationAsset* Animation)
{
	for (TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Entry : SkeletalMeshComponents)
	{
		UDebugSkelMeshComponent* PreviewMeshComponent = Entry.Value.Get();
		if (!PreviewMeshComponent)
		{
			continue;
		}

		PreviewMeshComponent->EnablePreview(true, Animation);
	}
}


void FCustomizableObjectEditorViewportClient::RestorePreviewAnimationStates()
{
	for (const TPair<FName, FAnimationState>& SavedAnimationState : SavedPerComponentAnimationState)
	{
		UAnimationAsset* AnimationAsset = SavedAnimationState.Value.AnimationAsset.Get();
		if (!AnimationAsset)
		{
			continue;
		}
		
		const TWeakObjectPtr<UDebugSkelMeshComponent>* Entry = SkeletalMeshComponents.Find(SavedAnimationState.Key);
		UDebugSkelMeshComponent* DebugComponent = Entry ? Entry->Get() : nullptr;
		if (!DebugComponent)
		{
			continue;
		}

		// Only restore components whose playback was actually reset by the mesh swap.
		const bool bWasReset =
			!DebugComponent->IsPreviewOn() ||
			DebugComponent->PreviewInstance == nullptr ||
			DebugComponent->PreviewInstance->GetCurrentAsset() != AnimationAsset;

		if (!bWasReset)
		{
			continue;
		}

		DebugComponent->EnablePreview(true, AnimationAsset);
		if (DebugComponent->PreviewInstance)
		{
			DebugComponent->PreviewInstance->SetLooping(SavedAnimationState.Value.bLooping);
			DebugComponent->PreviewInstance->SetPlaying(SavedAnimationState.Value.bPlaying);
			DebugComponent->PreviewInstance->SetPosition(SavedAnimationState.Value.Time, false);
		}
	}

	// Animation state reset, free the captured data
	SavedPerComponentAnimationState.Reset();
}


void FCustomizableObjectEditorViewportClient::AddLightToScene(ULightComponent* AddedLight)
{
	if (!AddedLight)
	{
		return;
	}

	LightComponents.Add(AddedLight);
	PreviewScene->AddComponent(AddedLight, AddedLight->GetComponentTransform());
}


void FCustomizableObjectEditorViewportClient::RemoveLightFromScene(ULightComponent* RemovedLight)
{
	if (!RemovedLight)
	{
		return;
	}

	LightComponents.Remove(RemovedLight);
	PreviewScene->RemoveComponent(RemovedLight);
}


void FCustomizableObjectEditorViewportClient::RemoveAllLightsFromScene()
{
	for (ULightComponent* Light : LightComponents)
	{
		PreviewScene->RemoveComponent(Light);
	}

	LightComponents.Empty();
}


//-------------------------------------------------------------------------------------------------

class SMutableSelectFolderDlg : public SWindow
{
public:
	SLATE_BEGIN_ARGS(SMutableSelectFolderDlg)
	{
	}

	SLATE_ARGUMENT(FText, DefaultAssetPath)
	SLATE_ARGUMENT(FText, DefaultFileName)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Displays the dialog in a blocking fashion */
	EAppReturnType::Type ShowModal();
	
	/** Get the object that contins all the user provided settings. It gets filled when the user interacts with the UI so it is always up to date. */
	FBakingConfiguration GetCustomBakingConfiguration() const;

protected:
	void OnPathChange(const FString& NewPath);
	FReply OnButtonClick(EAppReturnType::Type ButtonID);
	
	void OnNameChange(const FText& NewName, ETextCommit::Type CommitInfo);
	
	void OnExportAllResourcesValueChanged(ECheckBoxState InCheckboxState);
	void OnGenerateConstantMaterialInstancesValueChanged(ECheckBoxState InCheckboxState);
	void OnRemoveRestrictedCharactersValueChanged(ECheckBoxState InCheckboxState);

	void OnSkeletalMeshPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo);
	void OnSkeletonPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo);
	void OnPhysicsAssetPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo);
	void OnLODSettingsPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo);
	void OnTexturePrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo);
	void OnMaterialPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo);
	void OnMaterialInstancePrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo);
	void OnMaterialDynamicInstancePrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo);
	void OnMaterialConstantInstancePrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo);


	EAppReturnType::Type UserResponse = EAppReturnType::Cancel; 
	
	FBakingConfiguration BakeConfiguration;
};


//-------------------------------------------------------------------------------------------------


void FCustomizableObjectEditorViewportClient::BakeInstance()
{
	// TODO: UE-314349 Try merging both code paths that end up calling the "CustomizableObjectInstanceBakingUtils" file to remove COI and CO defensive code
	
	// The baking utils would reject a second bake, but only after BakeTempInstance had been replaced below.
	if (BakeTempInstance)
	{
		UE_LOGF(LogMutable, Error, "Another instance is being baked at this time.");
		return;
	}

	// Early exit if no instance is set in the editor 
	UCustomizableObjectInstance* Instance = CustomizableObjectEditorPtr.Pin()->GetPreviewInstance();
	if (!Instance)
	{
		UE_LOGF(LogMutable, Error, "No Mutable Customizable Object instance was found in the current editor.");
		return;
	}
	
	// Call the instance CO compilation async method
	TObjectPtr<UCustomizableObject> InstanceToBakeCO = Instance->GetCustomizableObject();
	if (!InstanceToBakeCO)
	{
		UE_LOGF(LogMutable, Error, "The Customizable Object instance provided for the baking does not have a Customizable Object set.");
		return;
	}

	// Store a clone of the initial COI so it is kept alive during the runtime of the bake
	BakeTempInstance = TStrongObjectPtr<UCustomizableObjectInstance>(Instance->Clone());
	
	// Request the async compilation of the CO so we can later perform the update safely
	if (ensure(BakeTempInstance))
	{
		FCompileNativeDelegate OnCompilationCallbackNative;
		OnCompilationCallbackNative.BindSP(this, &FCustomizableObjectEditorViewportClient::OnCOForBakingCompilationEnd);
		ScheduleCOCompilationForBaking(*BakeTempInstance, OnCompilationCallbackNative );
	}
}


void FCustomizableObjectEditorViewportClient::OnCOForBakingCompilationEnd(const FCompileCallbackParams& InCompileCallbackParams)
{
	if (InCompileCallbackParams.bRequestFailed || InCompileCallbackParams.bErrors)
	{
		UE_LOGF(LogMutable, Warning , "The Customizable Object failed the compilation. Skipping instance baking");
		BakeTempInstance = nullptr;
		return;
	}
	
	if (ensure(BakeTempInstance))
	{
		// Call the instance update async method
    	FInstanceUpdateNativeDelegate UpdateDelegate;
    	UpdateDelegate.AddSP(this, &FCustomizableObjectEditorViewportClient::OnInstanceForBakingUpdate);
    	ScheduleInstanceUpdateForBaking(*BakeTempInstance, UpdateDelegate);
	}
}


void FCustomizableObjectEditorViewportClient::OnInstanceForBakingUpdate(const FUpdateContext& Result)
{
	// Early exit if update result is not success
	if (!UCustomizableObjectSystem::IsUpdateResultValid(Result.UpdateResult))
	{
		UE_LOGF(LogMutable, Warning , "Instance finished update with an error state : %ls. Skipping instance baking", *UEnum::GetValueAsString(Result.UpdateResult));
		BakeTempInstance = nullptr;
		return;
	}

	// Let the user set some configurations at the editor level
	if (ensure(BakeTempInstance))
	{
		const UCustomizableObject* CO = BakeTempInstance->GetCustomizableObject();
		check(CO)
		const FText DefaultFileName = FText::Format(LOCTEXT("DefaultFileNameForBakeInstance", "{0}"), CO ? FText::AsCultureInvariant(CO->GetName()) : FText::GetEmpty());
	
		TSharedRef<SMutableSelectFolderDlg> FolderDlg =
			SNew(SMutableSelectFolderDlg)
			.DefaultAssetPath(FText())
			.DefaultFileName(DefaultFileName);
	
		if (FolderDlg->ShowModal() != EAppReturnType::Cancel)
		{
			BakeCustomizableObjectInstance(
				*BakeTempInstance,
				FolderDlg->GetCustomBakingConfiguration(),
				false);
		}
	
		BakeTempInstance = nullptr;
	}
}


void FCustomizableObjectEditorViewportClient::StateChangeShowGeometryData()
{
	StateChangeShowGeometryDataFlag = !StateChangeShowGeometryDataFlag;
	Invalidate();
}


void FCustomizableObjectEditorViewportClient::ShowInstanceGeometryInformation(FCanvas* InCanvas)
{
	float YOffset = 50.0f;
	int32 ComponentIndex = 0;

	// Show total number of triangles and vertices
	for (TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Entry : SkeletalMeshComponents)
	{
		UDebugSkelMeshComponent* SkeletalMeshComponent = Entry.Value.Get();

		if (SkeletalMeshComponent && SkeletalMeshComponent->GetSkinnedAsset())
		{
			const FSkeletalMeshRenderData* MeshRes = SkeletalMeshComponent->GetSkinnedAsset()->GetResourceForRendering();
			int32 NumLODLevel = MeshRes->LODRenderData.Num();

			for (int32 i = 0; i < NumLODLevel; ++i)
			{
				int32 NumTriangles = 0;
				int32 NumVertices = 0;
				const FSkeletalMeshLODRenderData& lodModel = MeshRes->LODRenderData[i];
				for (int32 j = 0; j < lodModel.RenderSections.Num(); ++j)
				{
					NumTriangles += lodModel.RenderSections[j].NumTriangles;
					NumVertices += lodModel.RenderSections[j].NumVertices;
				}

				//draw a string showing what UV channel and LOD is being displayed
				InCanvas->DrawShadowedString(
					6.0f,
					YOffset,
					*FText::Format(NSLOCTEXT("CustomizableObjectEditor", "ComponentGeometryReport", "Component {3} LOD {0} has {1} vertices and {2} triangles"),
						FText::AsNumber(i), FText::AsNumber(NumVertices), FText::AsNumber(NumTriangles), FText::AsNumber(ComponentIndex)).ToString(),
					GEngine->GetSmallFont(),
					FLinearColor::White
				);

				YOffset += 20.0f;
			}
		}

		YOffset += 40.0f;
		ComponentIndex++;
	}
}


void FCustomizableObjectEditorViewportClient::SetCustomizableObject(UCustomizableObject* CustomizableObjectParameter)
{
	CustomizableObject = CustomizableObjectParameter;
}


void FCustomizableObjectEditorViewportClient::DrawShadowedString(FCanvas* Canvas, float StartX, float StartY, const FLinearColor& Color, float TextScale, FString String)
{
	UFont* StatFont = nullptr;

	if (TextScale > 2.0f)
	{
		StatFont = GEngine->GetLargeFont();
	}
	else if (TextScale > 1.0f)
	{
		StatFont = GEngine->GetMediumFont();
	}
	else
	{
		StatFont = GEngine->GetSmallFont();
	}

	Canvas->DrawShadowedString(StartX, StartY, *String, StatFont, Color);
}


void FCustomizableObjectEditorViewportClient::SetAdvancedShowFlagsForScene(const bool bAdvancedShowFlags)
{
	if (bAdvancedShowFlags)
	{
		EngineShowFlags.EnableAdvancedFeatures();
	}
	else
	{
		EngineShowFlags.DisableAdvancedFeatures();
	}
}


void FCustomizableObjectEditorViewportClient::OnAssetViewerSettingsChanged(const FName& InPropertyName)
{
	UAssetViewerSettings* Settings = UAssetViewerSettings::Get();
	int32 ProfileIndex = GetMutableDefault<UEditorPerProjectUserSettings>()->AssetViewerProfileIndex;

	if (InPropertyName == GET_MEMBER_NAME_CHECKED(FPreviewSceneProfile, bPostProcessingEnabled) || InPropertyName == NAME_None)
	{
		if (Settings->Profiles.IsValidIndex(ProfileIndex))
		{
			SetAdvancedShowFlagsForScene(Settings->Profiles[ProfileIndex].bPostProcessingEnabled);
		}
	}

	else if (InPropertyName == GET_MEMBER_NAME_CHECKED(FPreviewSceneProfile, bShowEnvironment))
	{
		if (Settings->Profiles.IsValidIndex(ProfileIndex))
		{
			bDrawSky = Settings->Profiles[ProfileIndex].bShowEnvironment;
		}
		else
		{
			bDrawSky = !bDrawSky;
		}
	}

	else if (InPropertyName == GET_MEMBER_NAME_CHECKED(FPreviewSceneProfile, bShowFloor))
	{
		if (Settings->Profiles.IsValidIndex(ProfileIndex))
		{
			DrawHelper.bDrawGrid = Settings->Profiles[ProfileIndex].bShowFloor;
		}
		else
		{
			DrawHelper.bDrawGrid = !DrawHelper.bDrawGrid;
		}

		EngineShowFlags.Grid = DrawHelper.bDrawGrid;

		Invalidate();
	}
}


float FCustomizableObjectEditorViewportClient::GetPreviewMeshRadius() const
{
	float MaxSphereRadius = 0.0f;

	for (const TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Key : SkeletalMeshComponents)
	{
		if (const UDebugSkelMeshComponent* Component = Key.Value.Get())
		{
			MaxSphereRadius = FMath::Max(MaxSphereRadius, static_cast<float>(Component->Bounds.SphereRadius));
		}
	}

	return MaxSphereRadius > 0.0f ? MaxSphereRadius : 1.0f;
}


FMatrix FCustomizableObjectEditorViewportClient::ComputePrimitiveCoordSystem() const
{
	if (!PrimitiveValue)
	{
		return FMatrix::Identity;
	}

	const FPrimitiveFields Fields = GetPrimitiveFields(*PrimitiveValue);

	if (Fields.Normal)
	{
		// Line the handles up with the normal so the rotate ring turns the plane the way it looks.
		const FVector Normal = FVector(*Fields.Normal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);

		FVector TangentX;
		FVector TangentY;
		Normal.FindBestAxisVectors(TangentX, TangentY);

		return FMatrix(TangentX, TangentY, Normal, FVector::ZeroVector);
	}

	return Fields.Rotation
		? FRotationMatrix(FRotator(*Fields.Rotation))
		: FMatrix::Identity;
}



FBox FCustomizableObjectEditorViewportClient::GetPrimitiveUniverseBounds(const FVector& PrimitivePosition) const
{
	FBox Bounds(ForceInit);

	for (const TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Key : SkeletalMeshComponents)
	{
		if (const UDebugSkelMeshComponent* Component = Key.Value.Get())
		{
			Bounds += Component->Bounds.GetBox();
		}
	}

	Bounds += PrimitivePosition;

	if (!Bounds.IsValid)
	{
		constexpr double FallbackExtent = 100.0;
		Bounds = FBox::BuildAABB(FVector::ZeroVector, FVector(FallbackExtent));
	}

	// A plane sitting on a face of the box would leave the mesh it cuts exactly on the surface of the preview, so
	// keep the box clear of anything the user placed.
	constexpr double MarginFraction = 0.1;
	constexpr double MinMargin = 1.0;

	return Bounds.ExpandBy(FMath::Max(Bounds.GetExtent().GetMax() * MarginFraction, MinMargin));
}


void FCustomizableObjectEditorViewportClient::UpdatePrimitiveWidgetVisibility()
{
	// An empty primitive has nowhere to put the handles. Re-evaluated every frame rather than only when the node is
	// selected, because the primitive type can be picked while the node stays selected, which is what a freshly
	// created node always does.
	Widget->SetDefaultVisibility(PrimitiveValue && GetPrimitiveFields(*PrimitiveValue).Position != nullptr);
}


void FCustomizableObjectEditorViewportClient::UpdatePrimitiveSurface()
{
	if (!PrimitiveValue)
	{
		ClearPrimitiveSurface();

		return;
	}

	const FVector3f* Position = GetPrimitiveFields(*PrimitiveValue).Position;
	const FBox UniverseBounds = GetPrimitiveUniverseBounds(Position ? FVector(*Position) : FVector::ZeroVector);

	// Converting the authored struct is cheap; generating the surface from it is what the hash keeps off the frame
	// while nothing is changing. The bounds size the plane, so a mesh swap that moves them has to rebuild too.
	const UE::Mutable::Private::FPrimitiveExpr Primitive = PrimitiveUtils::MakePrimitiveExpr(*PrimitiveValue);

	const uint32 Hash = HashCombine(UE::Mutable::Private::ComputeHash(Primitive), GetTypeHash(UniverseBounds));
	if (Hash == PrimitiveSurfaceHash)
	{
		return;
	}

	PrimitiveSurfaceHash = Hash;

	UE::Geometry::FDynamicMesh3 PrimitiveMesh;
	BuildPrimitiveMesh(Primitive, UniverseBounds, PrimitiveMesh);

	PrimitiveMeshComp->SetMesh(MoveTemp(PrimitiveMesh));
}


void FCustomizableObjectEditorViewportClient::ClearPrimitiveSurface()
{
	PrimitiveSurfaceHash = 0;
	bPrimitiveIsParameterDefault = false;

	// Emptied rather than just hidden, so selecting another primitive node cannot flash the previous one's surface
	// for the frame before the rebuild lands.
	PrimitiveMeshComp->SetMesh(UE::Geometry::FDynamicMesh3());
	PrimitiveMeshComp->SetVisibility(false);
}


void FCustomizableObjectEditorViewportClient::DrawCylinderArc(FPrimitiveDrawInterface* PDI, const FMatrix& CylToWorld, const FVector& Base, const FVector& XAxis, const FVector& YAxis, const FVector& ZAxis, float Radius, float HalfHeight, uint32 Sides, const FMaterialRenderProxy* MaterialRenderProxy, uint8 DepthPriority, FColor Color, float MaxAngle)
{
	TArray<FDynamicMeshVertex> MeshVerts;
	TArray<uint32> MeshIndices;

	const float	AngleDelta = MaxAngle / (Sides - 1);
	const float Offset = 0.5f * MaxAngle;

	FVector2f TC = FVector2f(0.0f, 0.0f);
	float TCStep = 1.0f / (Sides - 1);

	FVector TopOffset = HalfHeight * ZAxis;
	int32 BaseVertIndex = MeshVerts.Num();

	//Compute vertices for base circle.
	for (uint32 SideIndex = 0; SideIndex < Sides; SideIndex++)
	{
		const FVector Vertex = Base + (XAxis * FMath::Cos(AngleDelta * SideIndex - Offset) + YAxis * FMath::Sin(AngleDelta * SideIndex - Offset)) * Radius;
		FVector Normal = Vertex - Base;
		Normal.Normalize();

		FDynamicMeshVertex MeshVertex;
		MeshVertex.Position = FVector3f(Vertex - TopOffset);
		MeshVertex.TextureCoordinate[0] = TC;
		MeshVertex.SetTangents((FVector3f)-ZAxis, FVector3f((-ZAxis) ^ Normal), (FVector3f)Normal);
		MeshVertex.Color = Color;
		MeshVerts.Add(MeshVertex); //Add bottom vertex

		TC.X += TCStep;
	}

	TC = FVector2f(0.0f, 1.0f);

	//Compute vertices for the top circle
	for (uint32 SideIndex = 0; SideIndex < Sides; SideIndex++)
	{
		const FVector Vertex = Base + (XAxis * FMath::Cos(AngleDelta * SideIndex - Offset) + YAxis * FMath::Sin(AngleDelta * SideIndex - Offset)) * Radius;
		FVector Normal = Vertex - Base;
		Normal.Normalize();

		FDynamicMeshVertex MeshVertex;
		MeshVertex.Position = FVector3f(Vertex + TopOffset);	// LWC_TODO: Precision Loss
		MeshVertex.TextureCoordinate[0] = TC;
		MeshVertex.SetTangents((FVector3f)-ZAxis, FVector3f((-ZAxis) ^ Normal), (FVector3f)Normal);
		MeshVertex.Color = Color;
		MeshVerts.Add(MeshVertex); //Add top vertex

		TC.X += TCStep;
	}

	//Add sides.
	for (uint32 SideIndex = 0; SideIndex < (Sides - 1); SideIndex++)
	{
		int32 V0 = BaseVertIndex + SideIndex;
		int32 V1 = BaseVertIndex + ((SideIndex + 1) % Sides);
		int32 V2 = V0 + Sides;
		int32 V3 = V1 + Sides;

		MeshIndices.Add(V0);
		MeshIndices.Add(V2);
		MeshIndices.Add(V1);

		MeshIndices.Add(V2);
		MeshIndices.Add(V3);
		MeshIndices.Add(V1);
	}

	FDynamicMeshBuilder MeshBuilder(PDI->View->GetFeatureLevel());
	MeshBuilder.AddVertices(MeshVerts);
	MeshBuilder.AddTriangles(MeshIndices);

	MeshBuilder.Draw(PDI, CylToWorld, MaterialRenderProxy, DepthPriority, 0.f);
}


bool FCustomizableObjectEditorViewportClient::GetFloorVisibility()
{
	FAdvancedPreviewScene* AdvancedScene = static_cast<FAdvancedPreviewScene*>(PreviewScene);
	if (AdvancedScene != nullptr)
	{
		const UStaticMeshComponent* FloorMeshComponent = AdvancedScene->GetFloorMeshComponent();
		if (FloorMeshComponent != nullptr)
		{
			return FloorMeshComponent->IsVisible();
		}
	}

	return false;
}


void FCustomizableObjectEditorViewportClient::SetFloorVisibility(bool Value)
{
	FAdvancedPreviewScene* AdvancedScene = static_cast<FAdvancedPreviewScene*>(PreviewScene);
	if (AdvancedScene != nullptr)
	{
		AdvancedScene->SetFloorVisibility(Value);
	}
}


bool FCustomizableObjectEditorViewportClient::GetGridVisibility()
{
	return DrawHelper.bDrawGrid;
}


bool FCustomizableObjectEditorViewportClient::GetEnvironmentMeshVisibility()
{
	FCustomizableObjectPreviewScene* CustomizableObjectPreviewScene = static_cast<FCustomizableObjectPreviewScene*>(PreviewScene);
	if (CustomizableObjectPreviewScene != nullptr)
	{
		return CustomizableObjectPreviewScene->GetSkyComponent()->IsVisible();
	}

	return false;
}


void FCustomizableObjectEditorViewportClient::SetEnvironmentMeshVisibility(uint32 Value)
{
	FCustomizableObjectPreviewScene* CustomizableObjectPreviewScene = static_cast<FCustomizableObjectPreviewScene*>(PreviewScene);
	if (CustomizableObjectPreviewScene != nullptr)
	{
		CustomizableObjectPreviewScene->GetSkyComponent()->SetVisibility(Value == 1, true);
	}

	Invalidate();
}

bool FCustomizableObjectEditorViewportClient::IsOrbitalCameraActive() const
{
	return bCameraLock;
}

void FCustomizableObjectEditorViewportClient::SetCameraMode(bool Value)
{
	EnableCameraLock(Value);
}


void FCustomizableObjectEditorViewportClient::SetShowBones()
{
	bShowBones = !bShowBones;
}


bool FCustomizableObjectEditorViewportClient::IsShowingBones() const
{
	return bShowBones;
}


const TArray<ULightComponent*>& FCustomizableObjectEditorViewportClient::GetLightComponents() const
{
	return LightComponents;
}


void FCustomizableObjectEditorViewportClient::SetPlaybackSpeedMode(EMutableAnimationPlaybackSpeeds::Type InMode)
{
	AnimationPlaybackSpeedMode = InMode;

	if (const UWorld* World = GetWorld())
	{
		const float AnimationSpeed = (InMode == EMutableAnimationPlaybackSpeeds::Custom) ? GetCustomAnimationSpeed() : EMutableAnimationPlaybackSpeeds::Values[AnimationPlaybackSpeedMode];
		World->GetWorldSettings()->TimeDilation = AnimationSpeed;
	}
}


void FCustomizableObjectEditorViewportClient::SetCustomAnimationSpeed(float Speed)
{
	CustomAnimationSpeed = Speed;
	SetPlaybackSpeedMode(EMutableAnimationPlaybackSpeeds::Custom);
}


float FCustomizableObjectEditorViewportClient::GetCustomAnimationSpeed() const
{
	return CustomAnimationSpeed;
}


EMutableAnimationPlaybackSpeeds::Type FCustomizableObjectEditorViewportClient::GetPlaybackSpeedMode() const
{
	return AnimationPlaybackSpeedMode;
}


void FCustomizableObjectEditorViewportClient::OnShowDisplayInfo()
{
	bShowDisplayInfo = !bShowDisplayInfo;
	
	Invalidate();
}


bool FCustomizableObjectEditorViewportClient::IsShowingMeshInfo() const
{
	return bShowDisplayInfo;
}


void FCustomizableObjectEditorViewportClient::OnEnableClothSimulation()
{
	bDisableClothSimulation = !bDisableClothSimulation;
	
	for (TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Entry : SkeletalMeshComponents)
	{
		UDebugSkelMeshComponent* SkeletalMeshComponent = Entry.Value.Get();
		if (SkeletalMeshComponent)
		{
			SkeletalMeshComponent->bDisableClothSimulation = bDisableClothSimulation;
		}
	}

	Invalidate();
}


bool FCustomizableObjectEditorViewportClient::IsClothSimulationEnabled() const
{
	return bDisableClothSimulation;	
}


void FCustomizableObjectEditorViewportClient::OnDebugDrawPhysMeshWired()
{
	bShowDebugClothing = !bShowDebugClothing;
	
	Invalidate();
}


bool FCustomizableObjectEditorViewportClient::IsDebugDrawPhysMeshWired() const
{
	return bShowDebugClothing;
}


FText MergeLine(const FText& InText, const FText& InNewLine)
{
	if (InText.IsEmpty())
	{
		return InNewLine;
	}

	return FText::Format(LOCTEXT("ViewportTextNewlineFormatter", "{0}\n{1}"), InText, InNewLine);
}


// Based on FAnimationViewportClient::GetDisplayInfo(bool)
FText FCustomizableObjectEditorViewportClient::GetMeshInfoText() const
{
	FText TextValue;
	bool bFirst = true;

	for (const TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Entry : SkeletalMeshComponents)
	{
		UDebugSkelMeshComponent* PreviewMeshComponent = Entry.Value.Get();
		
		if (!PreviewMeshComponent)
		{
			continue;
		}

		FSkeletalMeshRenderData* SkelMeshResource = PreviewMeshComponent->GetSkeletalMeshRenderData();
		if (!SkelMeshResource)
		{
			continue;
		}

		const int32 LODIndex = FMath::Clamp(PreviewMeshComponent->GetPredictedLODLevel(), 0, SkelMeshResource->LODRenderData.Num() - 1);
		FSkeletalMeshLODRenderData& LODData = SkelMeshResource->LODRenderData[LODIndex];

		// Draw stats about the mesh
		const int32 NumBonesInUse = LODData.RequiredBones.Num();
		const int32 NumBonesMappedToVerts = LODData.ActiveBoneIndices.Num();
		const int32 NumSectionsInUse = LODData.RenderSections.Num();

		// Calculate polys based on non clothing sections so we don't duplicate the counts.
		uint32 NumTotalTriangles = 0;
		int32 NumSections = LODData.RenderSections.Num();
		for(int32 SectionIndex = 0; SectionIndex < NumSections; SectionIndex++)
		{
			NumTotalTriangles += LODData.RenderSections[SectionIndex].NumTriangles;
		}

		if (!bFirst)
		{
			TextValue = FText::Format(LOCTEXT("MeshInfoComponentSeparation", "{0}\n"), TextValue);
		}
		bFirst = false;
		
		TextValue = MergeLine(TextValue, FText::Format(LOCTEXT("MeshInfoFormat", "Component: {0}, LOD: {1}, Bones: {2} (Mapped to Vertices: {3}), Polys: {4}"),
			FText::FromString(Entry.Key.ToString()),
			FText::AsNumber(LODIndex),
			FText::AsNumber(NumBonesInUse),
			FText::AsNumber(NumBonesMappedToVerts),
			FText::AsNumber(NumTotalTriangles)));

		for (int32 SectionIndex = 0; SectionIndex < LODData.RenderSections.Num(); SectionIndex++)
		{
			int32 SectionVerts = LODData.RenderSections[SectionIndex].GetNumVertices();

			FText SectionDisabledText = LODData.RenderSections[SectionIndex].bDisabled ? LOCTEXT("SectionIsDisbable", " Disabled") : FText::GetEmpty();
			TextValue = MergeLine(TextValue, FText::Format(LOCTEXT("SectionFormat", " [Section {0}]{1} Verts: {2}, Bones: {3}, Max Influences: {4}"),
				FText::AsNumber(SectionIndex),
				SectionDisabledText,
				FText::AsNumber(SectionVerts),
				FText::AsNumber(LODData.RenderSections[SectionIndex].BoneMap.Num()),
				FText::AsNumber(LODData.RenderSections[SectionIndex].MaxBoneInfluences)
				));
		}

		TextValue = MergeLine(TextValue, FText::Format(LOCTEXT("TotalVerts", "TOTAL Verts: {0}"),
			FText::AsNumber(LODData.GetNumVertices())));

		TextValue = MergeLine(TextValue, FText::Format(LOCTEXT("Sections", "Sections: {0}"),
			NumSectionsInUse
			));

		TArray<FTransform> LocalBoneTransforms = PreviewMeshComponent->GetBoneSpaceTransforms();
		if (PreviewMeshComponent->BonesOfInterest.Num() > 0)
		{
			int32 BoneIndex = PreviewMeshComponent->BonesOfInterest[0];
			FTransform ReferenceTransform = PreviewMeshComponent->GetReferenceSkeleton().GetRefBonePose()[BoneIndex];
			FTransform LocalTransform = LocalBoneTransforms[BoneIndex];
			FTransform ComponentTransform = PreviewMeshComponent->GetDrawTransform(BoneIndex);

			auto GetDisplayTransform = [](const FTransform& InTransform) -> FText
			{
				FRotator R(InTransform.GetRotation());
				FVector T(InTransform.GetTranslation());
				FVector S(InTransform.GetScale3D());

				FString Output = FString::Printf(TEXT("Rotation: X(Roll) %f Y(Pitch)  %f Z(Yaw) %f\r\n"), R.Roll, R.Pitch, R.Yaw);
				Output += FString::Printf(TEXT("Translation: %f %f %f\r\n"), T.X, T.Y, T.Z);
				Output += FString::Printf(TEXT("Scale3D: %f %f %f\r\n"), S.X, S.Y, S.Z);

				return FText::FromString(Output);
			};

			TextValue = MergeLine(TextValue, FText::Format(LOCTEXT("LocalTransform", "Local: {0}"), GetDisplayTransform(LocalTransform)));

			TextValue = MergeLine(TextValue, FText::Format(LOCTEXT("ComponentTransform", "Component: {0}"), GetDisplayTransform(ComponentTransform)));

			TextValue = MergeLine(TextValue, FText::Format(LOCTEXT("ReferenceTransform", "Reference: {0}"), GetDisplayTransform(ReferenceTransform)));
		}

		TextValue = MergeLine(TextValue, FText::Format(LOCTEXT("ApproximateSize", "Approximate Size: {0}"),
			AxisDisplayInfo::FormatSpatialExtentText(PreviewMeshComponent->Bounds.BoxExtent * 2.0f)));

		uint32 NumNotiesWithErrors = PreviewMeshComponent->AnimNotifyErrors.Num();
		for (uint32 i = 0; i < NumNotiesWithErrors; ++i)
		{
			uint32 NumErrors = PreviewMeshComponent->AnimNotifyErrors[i].Errors.Num();
			for (uint32 ErrorIdx = 0; ErrorIdx < NumErrors; ++ErrorIdx)
			{
				TextValue = MergeLine(TextValue, FText::FromString(PreviewMeshComponent->AnimNotifyErrors[i].Errors[ErrorIdx]));
			}
		}	
	}
	
	return TextValue;
}


void FCustomizableObjectEditorViewportClient::ToggleShowNormals()
{
	bDrawNormals = !bDrawNormals;
	
	for (TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Entry : SkeletalMeshComponents)
	{
		UDebugSkelMeshComponent* SkeletalMeshComponent = Entry.Value.Get();
		if (SkeletalMeshComponent)
		{
			SkeletalMeshComponent->bDrawNormals = bDrawNormals;
			SkeletalMeshComponent->MarkRenderStateDirty();
		}
	}

	Invalidate();
}


bool FCustomizableObjectEditorViewportClient::IsSetShowNormalsChecked() const
{
	return bDrawNormals;
}


void FCustomizableObjectEditorViewportClient::ToggleShowTangents()
{
	bDrawTangents = !bDrawTangents;

	for (TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Entry : SkeletalMeshComponents)
	{
		UDebugSkelMeshComponent* SkeletalMeshComponent = Entry.Value.Get();
		if (SkeletalMeshComponent)
		{
			SkeletalMeshComponent->bDrawTangents = bDrawTangents;
			SkeletalMeshComponent->MarkRenderStateDirty();
		}
	}

	Invalidate();
}


bool FCustomizableObjectEditorViewportClient::IsSetShowTangentsChecked() const
{
	return bDrawTangents;
}


void FCustomizableObjectEditorViewportClient::ToggleShowBinormals()
{
	bDrawBinormals = !bDrawBinormals;
	
	for (TPair<FName, TWeakObjectPtr<UDebugSkelMeshComponent>>& Entry : SkeletalMeshComponents)
	{
		UDebugSkelMeshComponent* SkeletalMeshComponent = Entry.Value.Get();
		if (SkeletalMeshComponent)
		{
			SkeletalMeshComponent->bDrawBinormals = bDrawBinormals;
			SkeletalMeshComponent->MarkRenderStateDirty();
		}
	}
	
	GetWorld()->SendAllEndOfFrameUpdates();

	Invalidate();
}


bool FCustomizableObjectEditorViewportClient::IsSetShowBinormalsChecked() const
{
	return bDrawBinormals;
}


void FCustomizableObjectEditorViewportClient::DrawMeshBones(const UDebugSkelMeshComponent* MeshComponent, FPrimitiveDrawInterface* PDI)
{
	if (!MeshComponent ||
		!MeshComponent->GetSkeletalMeshAsset() ||
		MeshComponent->GetNumDrawTransform() == 0 ||
		MeshComponent->SkeletonDrawMode == ESkeletonDrawMode::Hidden)
	{
		return;
	}

	TArray<FTransform> WorldTransforms;
	WorldTransforms.AddUninitialized(MeshComponent->GetNumDrawTransform());

	TArray<FLinearColor> BoneColors;
	BoneColors.AddUninitialized(MeshComponent->GetNumDrawTransform());
	
	const TArray<FBoneIndexType>& DrawBoneIndices = MeshComponent->GetDrawBoneIndices();
	for (int32 Index = 0; Index < DrawBoneIndices.Num(); ++Index)
	{
		const int32 BoneIndex = DrawBoneIndices[Index];
		WorldTransforms[BoneIndex] = MeshComponent->GetDrawTransform(BoneIndex) * MeshComponent->GetComponentTransform();
		BoneColors[BoneIndex] = MeshComponent->GetBoneColor(BoneIndex);
	}

	// color virtual bones
	const FLinearColor VirtualBoneColor = GetDefault<UPersonaOptions>()->VirtualBoneColor;
	for (const int16 VirtualBoneIndex : MeshComponent->GetReferenceSkeleton().GetRequiredVirtualBones())
	{
		BoneColors[VirtualBoneIndex] = VirtualBoneColor;
	}

	constexpr bool bForceDraw = false;

	// don't allow selection if the skeleton draw mode is greyed out
	//const bool bAddHitProxy = MeshComponent->SkeletonDrawMode != ESkeletonDrawMode::GreyedOut;

	FSkelDebugDrawConfig DrawConfig;
	DrawConfig.BoneDrawMode = EBoneDrawMode::All;
	DrawConfig.BoneDrawSize = 1.0f;
	DrawConfig.bAddHitProxy = false;
	DrawConfig.bForceDraw = bForceDraw;
	DrawConfig.DefaultBoneColor = GetMutableDefault<UPersonaOptions>()->DefaultBoneColor;
	DrawConfig.AffectedBoneColor = GetMutableDefault<UPersonaOptions>()->AffectedBoneColor;
	DrawConfig.SelectedBoneColor = GetMutableDefault<UPersonaOptions>()->SelectedBoneColor;
	DrawConfig.ParentOfSelectedBoneColor = GetMutableDefault<UPersonaOptions>()->ParentOfSelectedBoneColor;

	//No user interaction right now
	TArray<TRefCountPtr<HHitProxy>> HitProxies;

	SkeletalDebugRendering::DrawBones(
		PDI,
		MeshComponent->GetComponentLocation(),
		DrawBoneIndices,
		MeshComponent->GetReferenceSkeleton(),
		WorldTransforms,
		MeshComponent->BonesOfInterest,
		BoneColors,
		HitProxies,
		DrawConfig
	);
}


void FCustomizableObjectEditorViewportClient::SetWidgetType(EWidgetType Type)
{
	WidgetType = Type;
	
	SetWidgetMode(UE::Widget::WM_Translate);
	Widget->SetDefaultVisibility(Type != EWidgetType::Hidden);
}	


/////////////////////////////////////////////////
// select folder dialog \todo: move to its own file
//////////////////////////////////////////////////
void SMutableSelectFolderDlg::Construct(const FArguments& InArgs)
{
	// Output Path handling
	BakeConfiguration.OutputPath = FPackageName::GetLongPackagePath(InArgs._DefaultAssetPath.ToString());
	if (BakeConfiguration.OutputPath.IsEmpty())
	{
		BakeConfiguration.OutputPath = TEXT("/Game");
	}
	
	// File name
	BakeConfiguration.OutputFilesBaseName = InArgs._DefaultFileName.ToString();

	FPathPickerConfig PathPickerConfig;
	PathPickerConfig.DefaultPath = BakeConfiguration.OutputPath;
	PathPickerConfig.OnPathSelected = FOnPathSelected::CreateSP(this, &SMutableSelectFolderDlg::OnPathChange);
	PathPickerConfig.bAddDefaultPath = true;

	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");

	SWindow::Construct(SWindow::FArguments()
		.Title(LOCTEXT("SMutableSelectFolderDlg_Title", "Select target folder for baked resources"))
		.SupportsMinimize(false)
		.SupportsMaximize(false)
		//.SizingRule( ESizingRule::Autosized )
		.ClientSize(FVector2D(450, 700))
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot() // Add user input block
			.Padding(2)
			[
				SNew(SBorder)
				.BorderImage(UE_MUTABLE_GET_BRUSH("ToolPanel.GroupBorder"))
				[
					SNew(SVerticalBox)

					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(LOCTEXT("SelectPath", "Select Path"))
						.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 14, "Regular"))
					]

					+ SVerticalBox::Slot()
					.FillHeight(1)
					.Padding(3)
					[
						ContentBrowserModule.Get().CreatePathPicker(PathPickerConfig)
					]

					// FileName
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						[
							SNew(STextBlock)
							.Text(LOCTEXT("FileName", "File Name"))
							.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 14, "Regular"))
						]

						+ SHorizontalBox::Slot()
						[
							SNew(SEditableTextBox)
							.Text(InArgs._DefaultFileName)
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnNameChange)
							.MinDesiredWidth(250)
						]
					]
				]
			]

			+ SVerticalBox::Slot()
			.Padding(2)
			.AutoHeight()
			[
				SNew(SExpandableArea)
				.InitiallyCollapsed(false)
				.AreaTitle(LOCTEXT("FilePrefixSettingsTitle", "File Prefix Settings"))
				.AreaTitleFont(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 12, "Regular"))
				.BodyContent()
				[
					SNew(SVerticalBox)
					
					// SKM 
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("SkeletalMeshPrefix", "Skeletal Mesh"))
						]

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(SEditableTextBox)
							.Text(FText::FromString(BakeConfiguration.SkeletalMeshAssetPrefix))
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnSkeletalMeshPrefixStringChange)
							.MinDesiredWidth(20)
						]
					]


					// Skeleton 
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("SkeletonPrefix", "Skeleton"))
						]

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(SEditableTextBox)
							.Text(FText::FromString(BakeConfiguration.SkeletonAssetPrefix))
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnSkeletonPrefixStringChange)
							.MinDesiredWidth(20)
						]
					]

					// Physics asset 
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("PhysicsAssetPrefix", "Physics Asset"))
						]

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(SEditableTextBox)
							.Text(FText::FromString(BakeConfiguration.PhysicsAssetPrefix))
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnPhysicsAssetPrefixStringChange)
							.MinDesiredWidth(20)
						]
					]

					// LOD Settings
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("LODSettingsPrefix", "LOD Settings"))
						]

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(SEditableTextBox)
							.Text(FText::FromString(BakeConfiguration.LODSettingsAssetPrefix))
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnLODSettingsPrefixStringChange)
							.MinDesiredWidth(20)
						]
					]

					// Texture
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("TexturePrefix", "Texture"))
						]

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(SEditableTextBox)
							.Text(FText::FromString(BakeConfiguration.TextureAssetPrefix))
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnTexturePrefixStringChange)
							.MinDesiredWidth(20)
						]
					]

					// Material
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("MaterialPrefix", "Material"))
						]

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(SEditableTextBox)
							.Text(FText::FromString(BakeConfiguration.MaterialAssetPrefix))
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnMaterialPrefixStringChange)
							.MinDesiredWidth(20)
						]
					]

					// Material Instance
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("MaterialInstancePrefix", "Material Instance"))
						]

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(SEditableTextBox)
							.Text(FText::FromString(BakeConfiguration.MaterialInstanceAssetPrefix))
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnMaterialInstancePrefixStringChange)
							.MinDesiredWidth(20)
						]
					]

					// Material Dynamic Instance
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("MaterialDynamicInstance", "Material Dynamic Instance"))
						]

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(SEditableTextBox)
							.Text(FText::FromString(BakeConfiguration.MaterialDynamicInstanceAssetPrefix))
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnMaterialDynamicInstancePrefixStringChange)
							.MinDesiredWidth(20)
						]
					]

					// Material Constant Instance
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("MaterialConstantInstancePrefix", "Material Constant Instance"))
						]

						+ SHorizontalBox::Slot()
						.VAlign(VAlign_Center)
						[
							SNew(SEditableTextBox)
							.Text(FText::FromString(BakeConfiguration.MaterialConstantInstanceAssetPrefix))
							.OnTextCommitted(this, &SMutableSelectFolderDlg::OnMaterialConstantInstancePrefixStringChange)
							.MinDesiredWidth(20)
						]
					]
				]
			]

			+ SVerticalBox::Slot()
			.Padding(2)
			.AutoHeight()
			[
				SNew(SExpandableArea)
				.AreaTitle(LOCTEXT("OtherSettingsTitle", "Other Settings"))
				.AreaTitleFont(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 12, "Regular"))
				.BodyContent()
				[
					SNew(SVerticalBox)

					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)
						
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("ExportAllUsedResources", "Export all used resources  "))
							.ToolTipText(LOCTEXT("Export all used Resources", "All the resources used by the object will be baked/stored in the target folder. Otherwise, only the assets that Mutable modifies will be baked/stored."))
						]
						
						+ SHorizontalBox::Slot()
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Center)
						.AutoWidth()
						[
							SNew(SCheckBox)
							.ToolTipText(LOCTEXT("ExportAllResources", "Export all resources"))
							.HAlign(HAlign_Right)
							.IsChecked(BakeConfiguration.bExportAllResourcesOnBake ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
							.OnCheckStateChanged(this, &SMutableSelectFolderDlg::OnExportAllResourcesValueChanged)
						]
					]
				
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)
						
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("GenerateConstantMaterialInstances", "Generate Constant Material Instances  "))
							.ToolTipText(LOCTEXT("Generate Constant Material Instances", "All the material instances in the baked skeletal meshes will be constant instead of dynamic. They cannot be changed at runtime but they are lighter and required for UEFN."))
						]
						
						+ SHorizontalBox::Slot()
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Center)
						.AutoWidth()
						[
							SNew(SCheckBox)
							.ToolTipText(LOCTEXT("GenerateConstantMaterialInstances_Checkbox", "Generate Constant Material Instances"))
							.HAlign(HAlign_Right)
							.IsChecked(BakeConfiguration.bGenerateConstantMaterialInstancesOnBake ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
							.OnCheckStateChanged(this, &SMutableSelectFolderDlg::OnGenerateConstantMaterialInstancesValueChanged)
						]
					]

					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(2)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("RemoveRestrictedCharacters", "Remove Restricted Characters  "))
							.ToolTipText(LOCTEXT("RemoveRestrictedCharacters_Tooltip", "Replaces invalid characters in the final composed resource names with '_'."))
						]

						+ SHorizontalBox::Slot()
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Center)
						.AutoWidth()
						[
							SNew(SCheckBox)
							.ToolTipText(LOCTEXT("RemoveRestrictedCharacters_Checkbox", "Remove Restricted Characters"))
							.HAlign(HAlign_Right)
							.IsChecked(BakeConfiguration.bReplaceRestrictedCharacters ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
							.OnCheckStateChanged(this, &SMutableSelectFolderDlg::OnRemoveRestrictedCharactersValueChanged)
						]
					]
				]
			]

	+ SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Right)
		.Padding(5)
		[
			SNew(SUniformGridPanel)
			.SlotPadding(UE_MUTABLE_GET_MARGIN("StandardDialog.SlotPadding"))
			.MinDesiredSlotWidth(UE_MUTABLE_GET_FLOAT("StandardDialog.MinDesiredSlotWidth"))
			.MinDesiredSlotHeight(UE_MUTABLE_GET_FLOAT("StandardDialog.MinDesiredSlotHeight"))
			+ SUniformGridPanel::Slot(0, 0)
			[
				SNew(SButton)
				.HAlign(HAlign_Center)
				.ContentPadding(UE_MUTABLE_GET_MARGIN("StandardDialog.ContentPadding"))
				.Text(LOCTEXT("OK", "OK"))
				.OnClicked(this, &SMutableSelectFolderDlg::OnButtonClick, EAppReturnType::Ok)
			]
			+ SUniformGridPanel::Slot(1, 0)
			[
				SNew(SButton)
				.HAlign(HAlign_Center)
				.ContentPadding(UE_MUTABLE_GET_MARGIN("StandardDialog.ContentPadding"))
				.Text(LOCTEXT("Cancel", "Cancel"))
				.OnClicked(this, &SMutableSelectFolderDlg::OnButtonClick, EAppReturnType::Cancel)
			]
		]
	]);
}


void SMutableSelectFolderDlg::OnPathChange(const FString& NewPath)
{
	BakeConfiguration.OutputPath = NewPath;
}


FReply SMutableSelectFolderDlg::OnButtonClick(EAppReturnType::Type ButtonID)
{
	UserResponse = ButtonID;

	RequestDestroyWindow();

	return FReply::Handled();
}


void SMutableSelectFolderDlg::OnNameChange(const FText& NewName, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.OutputFilesBaseName = NewName.ToString();
}


void SMutableSelectFolderDlg::OnExportAllResourcesValueChanged(ECheckBoxState InCheckboxState)
{
	BakeConfiguration.bExportAllResourcesOnBake = InCheckboxState == ECheckBoxState::Checked;
}


void SMutableSelectFolderDlg::OnGenerateConstantMaterialInstancesValueChanged(ECheckBoxState InCheckboxState)
{
	BakeConfiguration.bGenerateConstantMaterialInstancesOnBake = InCheckboxState == ECheckBoxState::Checked;
}


void SMutableSelectFolderDlg::OnRemoveRestrictedCharactersValueChanged(ECheckBoxState InCheckboxState)
{
	BakeConfiguration.bReplaceRestrictedCharacters = InCheckboxState == ECheckBoxState::Checked;
}


void SMutableSelectFolderDlg::OnSkeletalMeshPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.SkeletalMeshAssetPrefix = NewPrefix.ToString();
}


void SMutableSelectFolderDlg::OnSkeletonPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.SkeletonAssetPrefix = NewPrefix.ToString();
}


void SMutableSelectFolderDlg::OnPhysicsAssetPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.PhysicsAssetPrefix = NewPrefix.ToString();
}


void SMutableSelectFolderDlg::OnLODSettingsPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.LODSettingsAssetPrefix = NewPrefix.ToString();
}


void SMutableSelectFolderDlg::OnTexturePrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.TextureAssetPrefix = NewPrefix.ToString();
}	


void SMutableSelectFolderDlg::OnMaterialPrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.MaterialAssetPrefix = NewPrefix.ToString();
}	


void SMutableSelectFolderDlg::OnMaterialInstancePrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.MaterialInstanceAssetPrefix = NewPrefix.ToString();
}	


void SMutableSelectFolderDlg::OnMaterialDynamicInstancePrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.MaterialDynamicInstanceAssetPrefix = NewPrefix.ToString();
}	
	

void SMutableSelectFolderDlg::OnMaterialConstantInstancePrefixStringChange(const FText& NewPrefix, ETextCommit::Type CommitInfo)
{
	BakeConfiguration.MaterialConstantInstanceAssetPrefix = NewPrefix.ToString();
}	


EAppReturnType::Type SMutableSelectFolderDlg::ShowModal()
{
	GEditor->EditorAddModalWindow(SharedThis(this));
	return UserResponse;
}


FBakingConfiguration SMutableSelectFolderDlg::GetCustomBakingConfiguration() const
{
	return BakeConfiguration;
}

#undef LOCTEXT_NAMESPACE 

