// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterLightCardEditorSubsystem.h"

#include "DisplayClusterLightCardEditorLog.h"
#include "DisplayClusterLightCardEditorScriptUtils.h"
#include "DisplayClusterScriptErrors.h"
#include "IDisplayClusterLightCardEditor.h"
#include "LightCardTemplates/DisplayClusterLightCardTemplate.h"
#include "Settings/DisplayClusterLightCardEditorSettings.h"

#include "Blueprints/DisplayClusterBlueprintLib.h"
#include "Components/DisplayClusterChromakeyCardStageActorComponent.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "Components/DisplayClusterLabelComponent.h"
#include "Components/DisplayClusterScreenComponent.h"
#include "Components/DisplayClusterStageActorComponent.h"
#include "Components/DisplayClusterStageGeometryComponent.h"
#include "DisplayClusterChromakeyCardActor.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterLightCardActor.h"
#include "DisplayClusterLightCardEditorHelper.h"
#include "DisplayClusterRootActor.h"
#include "StageActor/IDisplayClusterStageActor.h"

#include "Components/MeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "SceneView.h"
#include "ScopedTransaction.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "DisplayClusterLightCardEditorSubsystem_Cards"

namespace UE::DisplayClusterLightCardEditor::Script
{
	FProjectionViewSettings GetProjectionViewSettings(EDisplayClusterLightCardEditorProjection Projection)
	{
		// Matches FDisplayClusterLightCardEditorViewportClient::ResetProjectionViewConfigurations and the view orientation commands
		FProjectionViewSettings Settings;
		switch (Projection)
		{
		case EDisplayClusterLightCardEditorProjection::Perspective:
			Settings.ProjectionType = EDisplayClusterMeshProjectionType::Linear;
			Settings.ViewportType = LVT_Perspective;
			Settings.ViewRotation = FVector::ForwardVector.Rotation();
			Settings.FOV = 90.f;
			break;

		case EDisplayClusterLightCardEditorProjection::Dome:
			// The dome view looks up at the zenith, with the horizon around the edge
			Settings.ProjectionType = EDisplayClusterMeshProjectionType::Azimuthal;
			Settings.ViewportType = LVT_Perspective;
			Settings.ViewRotation = FVector::UpVector.Rotation();
			Settings.FOV = 130.f;
			break;

		case EDisplayClusterLightCardEditorProjection::UV:
			Settings.ProjectionType = EDisplayClusterMeshProjectionType::UV;
			Settings.ViewportType = LVT_OrthoFreelook;
			Settings.ViewRotation = FVector::ForwardVector.Rotation();
			Settings.FOV = 45.f;
			break;

		default:
		{
			Settings.ProjectionType = EDisplayClusterMeshProjectionType::Linear;
			Settings.ViewportType = LVT_OrthoFreelook;
			Settings.FOV = 90.f;

			FVector ViewDirection = FVector::UpVector;
			switch (Projection)
			{
			case EDisplayClusterLightCardEditorProjection::OrthographicFront:
				ViewDirection = FVector(1.0, 0.0, 0.0);
				break;
			case EDisplayClusterLightCardEditorProjection::OrthographicBack:
				ViewDirection = FVector(-1.0, 0.0, 0.0);
				break;
			case EDisplayClusterLightCardEditorProjection::OrthographicLeft:
				ViewDirection = FVector(0.0, -1.0, 0.0);
				break;
			case EDisplayClusterLightCardEditorProjection::OrthographicRight:
				ViewDirection = FVector(0.0, 1.0, 0.0);
				break;
			case EDisplayClusterLightCardEditorProjection::OrthographicBottom:
				ViewDirection = FVector(0.0, 0.0, -1.0);
				break;
			default:
				break;
			}

			Settings.ViewRotation = ViewDirection.Rotation();
			break;
		}
		}

		return Settings;
	}

	EDisplayClusterLightCardEditorProjection GetScriptProjection(EDisplayClusterMeshProjectionType ProjectionType, ELevelViewportType ViewportType, const FRotator& ViewRotation)
	{
		if (ProjectionType == EDisplayClusterMeshProjectionType::UV)
		{
			return EDisplayClusterLightCardEditorProjection::UV;
		}

		if (ProjectionType == EDisplayClusterMeshProjectionType::Azimuthal)
		{
			return EDisplayClusterLightCardEditorProjection::Dome;
		}

		if (ViewportType == LVT_Perspective)
		{
			return EDisplayClusterLightCardEditorProjection::Perspective;
		}

		// The orthographic face whose view direction is closest to ViewRotation
		const EDisplayClusterLightCardEditorProjection OrthographicFaces[] =
		{
			EDisplayClusterLightCardEditorProjection::OrthographicTop,
			EDisplayClusterLightCardEditorProjection::OrthographicBottom,
			EDisplayClusterLightCardEditorProjection::OrthographicLeft,
			EDisplayClusterLightCardEditorProjection::OrthographicRight,
			EDisplayClusterLightCardEditorProjection::OrthographicFront,
			EDisplayClusterLightCardEditorProjection::OrthographicBack
		};

		const FVector ViewDirection = ViewRotation.Vector();
		EDisplayClusterLightCardEditorProjection BestFace = EDisplayClusterLightCardEditorProjection::OrthographicTop;
		double BestDot = -2.0;
		for (const EDisplayClusterLightCardEditorProjection Face : OrthographicFaces)
		{
			const double Dot = FVector::DotProduct(GetProjectionViewSettings(Face).ViewRotation.Vector(), ViewDirection);
			if (Dot > BestDot)
			{
				BestDot = Dot;
				BestFace = Face;
			}
		}

		return BestFace;
	}
}

namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private
{
	using UE::DisplayCluster::Script::RaiseError;

	/** Below this flush distance (cm) the stage geometry map has no geometry in the direction. */
	constexpr double MinFlushDistance = 1.0;

	/** Size in pixels of the virtual Light Card Editor view used to convert view points. */
	constexpr int32 VirtualViewSize = 1024;

	bool CheckNotNull(const TCHAR* FunctionName, const UObject* Object, const TCHAR* ArgumentName)
	{
		if (Object == nullptr)
		{
			RaiseError(FString::Printf(TEXT("%s: %s is null"), FunctionName, ArgumentName));
			return false;
		}

		return true;
	}

	/** Stages in a level of an editor world can take new cards; templates and running game or PIE stages can't. */
	bool CheckRootActorInEditorWorld(const TCHAR* FunctionName, const ADisplayClusterRootActor* RootActor)
	{
		if (!CheckNotNull(FunctionName, RootActor, TEXT("RootActor")))
		{
			return false;
		}

		const UWorld* World = RootActor->GetWorld();
		if (RootActor->IsTemplate() || World == nullptr || RootActor->GetLevel() == nullptr || World->IsPlayInEditor() || World->HasBegunPlay())
		{
			RaiseError(FString::Printf(TEXT("%s: stage %s is not in a level of an editor world"), FunctionName, *RootActor->GetPathName()));
			return false;
		}

		return true;
	}

	/** The transform light cards of the stage orbit around: the stage's view point, with the stage's rotation. */
	FTransform GetStageOrigin(const ADisplayClusterRootActor& RootActor)
	{
		const USceneComponent* ViewPoint = RootActor.GetCommonViewPoint();
		const FVector Location = ViewPoint ? ViewPoint->GetComponentLocation() : RootActor.GetActorLocation();
		return FTransform(RootActor.GetActorRotation(), Location);
	}

	/** Whether the stage has screens or projection meshes, which the stage geometry map is made of. */
	bool HasStageGeometry(const ADisplayClusterRootActor& RootActor)
	{
		TArray<FString> ProjectionMeshNames;
		if (const UDisplayClusterConfigurationData* ConfigData = RootActor.GetConfigData())
		{
			ConfigData->GetReferencedMeshNames(ProjectionMeshNames);
		}

		bool bFound = false;
		RootActor.ForEachComponent<UPrimitiveComponent>(false, [&bFound, &ProjectionMeshNames](const UPrimitiveComponent* Component)
		{
			if (bFound || Component == nullptr || !Component->IsRegistered())
			{
				return;
			}

			bFound = Component->IsA<UDisplayClusterScreenComponent>()
				|| (Component->IsA<UStaticMeshComponent>() && ProjectionMeshNames.Contains(Component->GetName()));
		});

		return bFound;
	}

	/** Redraws the stage geometry map (and isosphere) if forced or if it was never drawn. */
	void UpdateStageGeometry(ADisplayClusterRootActor& RootActor, bool bForce)
	{
		if (UDisplayClusterStageGeometryComponent* Geometry = RootActor.GetStageGeometryComponent())
		{
			if (bForce || !Geometry->IsGeometryMapValid())
			{
				Geometry->Invalidate(true);
			}
		}
	}

	/**
	 * The card position flush to the stage geometry in the direction of WorldLocation from the stage's view origin.
	 * Same math as ADisplayClusterRootActor::MakeStageActorFlushToWall. Returns false with OutError set if there is no geometry there.
	 */
	bool ComputeFlushPosition(ADisplayClusterRootActor& RootActor, const FVector& WorldLocation, FDisplayClusterPositionalParams& OutPosition, FString& OutError)
	{
		const FTransform Origin = GetStageOrigin(RootActor);
		if ((WorldLocation - Origin.GetLocation()).IsNearlyZero())
		{
			OutError = FString::Printf(TEXT("%s is the view origin of stage %s, so it has no direction"), *WorldLocation.ToString(), *RootActor.GetActorNameOrLabel());
			return false;
		}

		const UDisplayClusterStageGeometryComponent* Geometry = RootActor.GetStageGeometryComponent();
		if (Geometry == nullptr || !HasStageGeometry(RootActor))
		{
			OutError = FString::Printf(TEXT("stage %s has no stage geometry (screens or projection meshes)"), *RootActor.GetActorNameOrLabel());
			return false;
		}

		FVector FlushPosition = FVector::ZeroVector;
		FVector FlushNormal = FVector::ZeroVector;
		const bool bFoundGeometry = RootActor.GetFlushPositionAndNormal(WorldLocation, FlushPosition, FlushNormal);
		const FVector LocalPosition = Origin.InverseTransformPosition(FlushPosition);
		const double Distance = FMath::Min(LocalPosition.Length(), static_cast<double>(Geometry->GetStageBoundingRadius()));
		if (!bFoundGeometry || Distance < MinFlushDistance)
		{
			OutError = FString::Printf(TEXT("stage %s has no stage geometry in the direction of %s"), *RootActor.GetActorNameOrLabel(), *WorldLocation.ToString());
			return false;
		}

		const FVector LocalNormal = FRotationMatrix::MakeFromX(LocalPosition.GetSafeNormal()).InverseTransformVector(Origin.InverseTransformVectorNoScale(FlushNormal));
		const FRotator NormalRotation = FRotationMatrix::MakeFromX(-LocalNormal).Rotator();

		double Latitude = 90.0 - FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(LocalPosition.Z / LocalPosition.Length(), -1.0, 1.0)));
		double Longitude = FMath::RadiansToDegrees(FMath::Atan2(LocalPosition.Y, LocalPosition.X)) - 180.0;
		IDisplayClusterStageActor::ClampLatitudeAndLongitude(Latitude, Longitude);

		OutPosition = FDisplayClusterPositionalParams();
		OutPosition.DistanceFromCenter = Distance;
		OutPosition.Latitude = Latitude;
		OutPosition.Longitude = Longitude;
		OutPosition.Pitch = NormalRotation.Pitch;
		OutPosition.Yaw = NormalRotation.Yaw;
		return true;
	}

	/** The label settings stored in the project settings, for RootActor. */
	FDisplayClusterLabelConfiguration MakeLabelConfiguration(ADisplayClusterRootActor* RootActor)
	{
		const UDisplayClusterLightCardEditorProjectSettings* Settings = GetDefault<UDisplayClusterLightCardEditorProjectSettings>();

		FDisplayClusterLabelConfiguration LabelConfiguration;
		LabelConfiguration.RootActor = RootActor;
		LabelConfiguration.bVisible = Settings ? Settings->bDisplayLightCardLabels : false;
		LabelConfiguration.Scale = Settings ? Settings->LightCardLabelScale : 1.f;
		LabelConfiguration.LabelFlags = Settings ? Settings->LightCardLabelFlags : (EDisplayClusterLabelFlags::DisplayInGame | EDisplayClusterLabelFlags::DisplayInEditor);
		return LabelConfiguration;
	}

	/** Applies the project's label settings to a card; UV cards have no label, so it is hidden. */
	void ApplyLabelSettings(ADisplayClusterLightCardActor& LightCard, ADisplayClusterRootActor* RootActor)
	{
		if (LightCard.IsUVActor())
		{
			UDisplayClusterLabelComponent* LabelComponent = LightCard.GetLabelComponent();
			if (LabelComponent && LabelComponent->IsVisible())
			{
				LabelComponent->Modify();
				LabelComponent->SetVisibility(false);
			}
			return;
		}

		LightCard.ShowLightCardLabel(MakeLabelConfiguration(RootActor));
	}

	/** Makes the card flush to the stage geometry, as the editor does after a move, if the card is always flush to the wall. */
	void MakeFlushIfAlwaysFlush(ADisplayClusterLightCardActor& LightCard, ADisplayClusterRootActor* RootActor)
	{
		if (RootActor == nullptr || LightCard.IsUVActor() || !LightCard.IsAlwaysFlushToWall() || !HasStageGeometry(*RootActor))
		{
			return;
		}

		UpdateStageGeometry(*RootActor, false);
		RootActor->MakeStageActorFlushToWall(&LightCard);
	}

	/** Sends the property notifications the Light Card Editor sends after it moves a card (FDisplayClusterLightCardEditorHelper::PostEditChangePropertiesForMovedActor). */
	void NotifyCardMoved(ADisplayClusterLightCardActor& LightCard)
	{
		IDisplayClusterStageActor::FPositionalPropertyArray PropertyPairs;
		LightCard.GetPositionalProperties(PropertyPairs);

		for (const IDisplayClusterStageActor::FPropertyPair& PropertyPair : PropertyPairs)
		{
			FPropertyChangedEvent PropertyChangedEvent(PropertyPair.Value, EPropertyChangeType::ValueSet);
			FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(&LightCard, PropertyChangedEvent);
		}

		// As the helper does: lets Multi-User see the move
		LightCard.PostEditMove(false);
	}

	/** Places a (non-UV) card at Position around the stage's view origin. Call Modify() on the card first. */
	void PlaceCard(ADisplayClusterLightCardActor& LightCard, ADisplayClusterRootActor* RootActor, const FDisplayClusterPositionalParams& Position)
	{
		LightCard.SetPositionalParams(Position);
		LightCard.UpdateStageActorTransform();
		MakeFlushIfAlwaysFlush(LightCard, RootActor);
	}

	/** Stages the card is on: its owner, and every stage of its world that lists it in the legacy light card ShowOnlyList. */
	TArray<ADisplayClusterRootActor*> FindStagesOf(ADisplayClusterLightCardActor& LightCard)
	{
		TArray<ADisplayClusterRootActor*> Stages;
		if (ADisplayClusterRootActor* Owner = LightCard.GetRootActorOwner())
		{
			Stages.Add(Owner);
		}

		if (UWorld* World = LightCard.GetWorld())
		{
			for (TActorIterator<ADisplayClusterRootActor> It(World); It; ++It)
			{
				ADisplayClusterRootActor* Stage = *It;
				const UDisplayClusterConfigurationData* ConfigData = Stage ? Stage->GetConfigData() : nullptr;
				if (ConfigData && ConfigData->StageSettings.Lightcard.ShowOnlyList.Actors.ContainsByPredicate([&LightCard](const TSoftObjectPtr<AActor>& Actor)
					{
						return Actor.Get() == &LightCard;
					}))
				{
					Stages.AddUnique(Stage);
				}
			}
		}

		return Stages;
	}

	/** Removes the card from Stages, recording every object it changes. */
	void DetachFromStages(ADisplayClusterLightCardActor& LightCard, const TArray<ADisplayClusterRootActor*>& Stages)
	{
		// RemoveFromRootActor edits the stages' ShowOnlyList and the stage actor component without Modify()
		for (ADisplayClusterRootActor* Stage : Stages)
		{
			if (UDisplayClusterConfigurationData* ConfigData = Stage ? Stage->GetConfigData() : nullptr)
			{
				ConfigData->Modify();
			}
		}

		if (UDisplayClusterStageActorComponent* StageActorComponent = LightCard.GetStageActorComponent())
		{
			StageActorComponent->Modify();
		}

		LightCard.RemoveFromRootActor();

		// RemoveFromRootActor only cleans the owner's list when the card has an owner
		for (ADisplayClusterRootActor* Stage : Stages)
		{
			if (UDisplayClusterConfigurationData* ConfigData = Stage ? Stage->GetConfigData() : nullptr)
			{
				ConfigData->StageSettings.Lightcard.ShowOnlyList.Actors.RemoveAll([&LightCard](const TSoftObjectPtr<AActor>& Actor)
				{
					return Actor.Get() == &LightCard;
				});
			}
		}
	}

	/** Records the card's mesh components, whose translucency sort priority AddToRootActor changes for UV cards. */
	void ModifyMeshComponents(ADisplayClusterLightCardActor& LightCard)
	{
		TArray<UMeshComponent*> MeshComponents;
		LightCard.GetLightCardMeshComponents(MeshComponents);
		for (UMeshComponent* MeshComponent : MeshComponents)
		{
			if (MeshComponent)
			{
				MeshComponent->Modify();
			}
		}
	}

	/** Adds the card to the stage as the Light Card Editor does, and applies the project's label settings. */
	void AttachToStage(ADisplayClusterLightCardActor& LightCard, ADisplayClusterRootActor& RootActor)
	{
		ModifyMeshComponents(LightCard);

		if (ADisplayClusterChromakeyCardActor* ChromakeyCard = Cast<ADisplayClusterChromakeyCardActor>(&LightCard))
		{
			// Also assigns every ICVFX camera of the stage and takes their chromakey color
			ChromakeyCard->AddToRootActor(&RootActor);
			ChromakeyCard->PostEditChange();
		}
		else
		{
			// Modifies the stage config, adds the card and calls PostEditChange
			const FDisplayClusterLightCardEditorHelper::FAddLightCardArgs AddLightCardArgs;
			FDisplayClusterLightCardEditorHelper::AddLightCardsToRootActor({ &LightCard }, &RootActor, AddLightCardArgs);
		}

		ApplyLabelSettings(LightCard, &RootActor);
	}

	/** Raises unless Template holds a light card actor that can be spawned as Type. */
	bool CheckTemplate(const TCHAR* FunctionName, const UDisplayClusterLightCardTemplate& Template, EDisplayClusterLightCardType Type)
	{
		const AActor* TemplateActor = Template.GetTemplateActor();
		if (TemplateActor == nullptr || !TemplateActor->IsA<ADisplayClusterLightCardActor>())
		{
			RaiseError(FString::Printf(TEXT("%s: template %s has no light card actor"), FunctionName, *Template.GetPathName()));
			return false;
		}

		if (Type == EDisplayClusterLightCardType::UVLightCard && TemplateActor->IsA<ADisplayClusterChromakeyCardActor>())
		{
			RaiseError(FString::Printf(TEXT("%s: template %s holds a chromakey card, which can't be a UV light card"), FunctionName, *Template.GetPathName()));
			return false;
		}

		return true;
	}

	/** Spawns a card of Class (or from Template) on the stage, as FDisplayClusterLightCardEditor::SpawnActor does. Call inside a transaction. */
	ADisplayClusterLightCardActor* SpawnCard(ADisplayClusterRootActor& RootActor, TSubclassOf<AActor> ActorClass, const UDisplayClusterLightCardTemplate* Template,
		const TCHAR* ActorName, bool bUVSpace)
	{
		ULevel* Level = RootActor.GetLevel();
		if (Level == nullptr)
		{
			return nullptr;
		}

		// Records the level's actor list, so undo removes the card (a template spawn doesn't go through UWorld::SpawnActor)
		Level->Modify();

		FDisplayClusterLightCardEditorHelper::FSpawnActorArgs SpawnArgs;
		SpawnArgs.RootActor = &RootActor;
		SpawnArgs.ActorClass = ActorClass;
		SpawnArgs.Template = Template;
		SpawnArgs.ActorName = ActorName;
		SpawnArgs.Level = Level;
		SpawnArgs.ProjectionMode = bUVSpace ? EDisplayClusterMeshProjectionType::UV : EDisplayClusterMeshProjectionType::Azimuthal;
		SpawnArgs.AddLightCardArgs.LabelConfiguration = MakeLabelConfiguration(&RootActor);

		// Adds light cards to the stage (AddLightCardsToRootActor) and chromakey cards with AddToRootActor
		return Cast<ADisplayClusterLightCardActor>(FDisplayClusterLightCardEditorHelper::SpawnStageActor(SpawnArgs));
	}

	/** Restricts a chromakey card to the given ICVFX cameras of its stage (AddToRootActor assigns all of them). */
	void RestrictChromakeyCameras(ADisplayClusterChromakeyCardActor& ChromakeyCard, ADisplayClusterRootActor& RootActor, const TArray<UDisplayClusterICVFXCameraComponent*>& Cameras)
	{
		UDisplayClusterChromakeyCardStageActorComponent* StageActorComponent = Cast<UDisplayClusterChromakeyCardStageActorComponent>(ChromakeyCard.GetStageActorComponent());
		FArrayProperty* CamerasProperty = FindFProperty<FArrayProperty>(UDisplayClusterChromakeyCardStageActorComponent::StaticClass(), TEXT("ICVFXCameras"));
		if (StageActorComponent == nullptr || CamerasProperty == nullptr)
		{
			UE_LOGF(DisplayClusterLightCardEditorLog, Warning, "Chromakey card %ls has no ICVFX camera list; it uses every ICVFX camera of its stage", *ChromakeyCard.GetActorNameOrLabel());
			return;
		}

		TArray<FSoftComponentReference> KeptReferences = StageActorComponent->GetICVFXCameras();
		const int32 NumRemoved = KeptReferences.RemoveAll([&RootActor, &Cameras](const FSoftComponentReference& Reference)
		{
			return !Cameras.Contains(Cast<UDisplayClusterICVFXCameraComponent>(Reference.GetComponent(&RootActor)));
		});
		if (NumRemoved == 0)
		{
			return;
		}

		// The field is protected and edited by the details panel only. Setting it through reflection sends the panel's change
		// notifications; the component class is final and not exported, so its PostEditChangeProperty can't be called here.
		StageActorComponent->Modify();
		const EPropertyAccessResultFlags Result = PropertyAccessUtil::SetPropertyValue_Object(CamerasProperty, StageActorComponent, CamerasProperty,
			&KeptReferences, INDEX_NONE, PropertyAccessUtil::EditorReadOnlyFlags, EPropertyAccessChangeNotifyMode::Default);
		if (Result != EPropertyAccessResultFlags::Success)
		{
			UE_LOGF(DisplayClusterLightCardEditorLog, Warning, "Couldn't restrict the ICVFX cameras of chromakey card %ls; it uses every ICVFX camera of its stage", *ChromakeyCard.GetActorNameOrLabel());
		}
	}
}

ADisplayClusterLightCardActor* UDisplayClusterLightCardEditorSubsystem::SpawnLightCard(ADisplayClusterRootActor* RootActor, const FDisplayClusterPositionalParams& Position, EDisplayClusterLightCardType Type, UDisplayClusterLightCardTemplate* Template)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckRootActorInEditorWorld(TEXT("SpawnLightCard"), RootActor))
	{
		return nullptr;
	}

	if (Template && !CheckTemplate(TEXT("SpawnLightCard"), *Template, Type))
	{
		return nullptr;
	}

	// Without a template, use the project's default template for the type, as the Light Card Editor does
	const UDisplayClusterLightCardTemplate* TemplateToUse = Template;
	if (TemplateToUse == nullptr)
	{
		const UDisplayClusterLightCardEditorProjectSettings* Settings = GetDefault<UDisplayClusterLightCardEditorProjectSettings>();
		const UDisplayClusterLightCardTemplate* DefaultTemplate = Settings == nullptr ? nullptr
			: (Type == EDisplayClusterLightCardType::Flag ? Settings->DefaultFlagTemplate : Settings->DefaultLightCardTemplate).LoadSynchronous();

		const AActor* DefaultTemplateActor = DefaultTemplate ? DefaultTemplate->GetTemplateActor() : nullptr;
		const bool bUsableDefault = DefaultTemplateActor && DefaultTemplateActor->IsA<ADisplayClusterLightCardActor>()
			&& !(Type == EDisplayClusterLightCardType::UVLightCard && DefaultTemplateActor->IsA<ADisplayClusterChromakeyCardActor>());
		if (DefaultTemplate && !bUsableDefault)
		{
			UE_LOGF(DisplayClusterLightCardEditorLog, Warning, "SpawnLightCard: the project's default template %ls can't be used; spawning a plain card", *DefaultTemplate->GetPathName());
		}

		TemplateToUse = bUsableDefault ? DefaultTemplate : nullptr;
	}

	const bool bUVSpace = Type == EDisplayClusterLightCardType::UVLightCard;
	const TCHAR* ActorName = Type == EDisplayClusterLightCardType::Flag ? TEXT("Flag") : (bUVSpace ? TEXT("UVLightCard") : TEXT("LightCard"));

	FScopedTransaction Transaction(LOCTEXT("SpawnLightCard", "Spawn Light Card"), !GIsTransacting);

	ADisplayClusterLightCardActor* LightCard = SpawnCard(*RootActor, ADisplayClusterLightCardActor::StaticClass(), TemplateToUse, ActorName, bUVSpace);
	if (LightCard == nullptr)
	{
		Transaction.Cancel();
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("SpawnLightCard: failed to spawn a light card on stage %s"), *RootActor->GetActorNameOrLabel()));
		return nullptr;
	}

	LightCard->Modify();

	// The type decides the flags, also when the template had others
	LightCard->SetIsLightCardFlag(Type == EDisplayClusterLightCardType::Flag);
	if (LightCard->IsUVActor() != bUVSpace)
	{
		LightCard->SetIsUVActor(bUVSpace);
	}

	if (Type == EDisplayClusterLightCardType::Flag && TemplateToUse == nullptr)
	{
		// As FDisplayClusterLightCardEditor::AddNewFlag does
		LightCard->Color = FLinearColor(0.f, 0.f, 0.f);
	}

	LightCard->SetOrigin(GetStageOrigin(*RootActor));
	if (bUVSpace)
	{
		LightCard->SetUVCoordinates(FVector2D(0.5, 0.5));
		LightCard->UpdateStageActorTransform();
	}
	else
	{
		PlaceCard(*LightCard, RootActor, Position);
	}

	LightCard->RefreshAfterTypeChange();
	ApplyLabelSettings(*LightCard, RootActor);
	NotifyCardMoved(*LightCard);

	return LightCard;
}

ADisplayClusterChromakeyCardActor* UDisplayClusterLightCardEditorSubsystem::SpawnChromakeyCard(ADisplayClusterRootActor* RootActor, const FDisplayClusterPositionalParams& Position, const TArray<FString>& ICVFXCameras)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckRootActorInEditorWorld(TEXT("SpawnChromakeyCard"), RootActor))
	{
		return nullptr;
	}

	TArray<UDisplayClusterICVFXCameraComponent*> StageCameras;
	RootActor->GetComponents(StageCameras);

	TArray<UDisplayClusterICVFXCameraComponent*> SelectedCameras;
	for (const FString& CameraName : ICVFXCameras)
	{
		UDisplayClusterICVFXCameraComponent* const* Camera = StageCameras.FindByPredicate([&CameraName](const UDisplayClusterICVFXCameraComponent* StageCamera)
		{
			return StageCamera && StageCamera->GetName() == CameraName;
		});

		if (Camera == nullptr)
		{
			TArray<FString> CameraNames;
			for (const UDisplayClusterICVFXCameraComponent* StageCamera : StageCameras)
			{
				if (StageCamera)
				{
					CameraNames.Add(StageCamera->GetName());
				}
			}

			UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("SpawnChromakeyCard: '%s' is not an ICVFX camera of stage %s (its ICVFX cameras: %s)"),
				*CameraName, *RootActor->GetActorNameOrLabel(), CameraNames.IsEmpty() ? TEXT("none") : *FString::Join(CameraNames, TEXT(", "))));
			return nullptr;
		}

		SelectedCameras.AddUnique(*Camera);
	}

	FScopedTransaction Transaction(LOCTEXT("SpawnChromakeyCard", "Spawn Chromakey Card"), !GIsTransacting);

	ADisplayClusterChromakeyCardActor* ChromakeyCard = Cast<ADisplayClusterChromakeyCardActor>(
		SpawnCard(*RootActor, ADisplayClusterChromakeyCardActor::StaticClass(), nullptr, TEXT("ChromakeyCard"), false));
	if (ChromakeyCard == nullptr)
	{
		Transaction.Cancel();
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("SpawnChromakeyCard: failed to spawn a chromakey card on stage %s"), *RootActor->GetActorNameOrLabel()));
		return nullptr;
	}

	ChromakeyCard->Modify();

	if (!SelectedCameras.IsEmpty() && SelectedCameras.Num() < StageCameras.Num())
	{
		RestrictChromakeyCameras(*ChromakeyCard, *RootActor, SelectedCameras);
	}

	ChromakeyCard->SetOrigin(GetStageOrigin(*RootActor));
	PlaceCard(*ChromakeyCard, RootActor, Position);
	ChromakeyCard->RefreshAfterTypeChange();
	NotifyCardMoved(*ChromakeyCard);

	// The card's property-changed handler recomputes its color from the cameras that now use it
	ChromakeyCard->PostEditChange();

	return ChromakeyCard;
}

EDisplayClusterLightCardType UDisplayClusterLightCardEditorSubsystem::GetLightCardType(ADisplayClusterLightCardActor* LightCard)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("GetLightCardType"), LightCard, TEXT("LightCard")))
	{
		return EDisplayClusterLightCardType::LightCard;
	}

	if (LightCard->IsUVActor())
	{
		return EDisplayClusterLightCardType::UVLightCard;
	}

	return LightCard->IsLightCardFlag() ? EDisplayClusterLightCardType::Flag : EDisplayClusterLightCardType::LightCard;
}

void UDisplayClusterLightCardEditorSubsystem::SetLightCardType(ADisplayClusterLightCardActor* LightCard, EDisplayClusterLightCardType Type)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("SetLightCardType"), LightCard, TEXT("LightCard")))
	{
		return;
	}

	const bool bToUVSpace = Type == EDisplayClusterLightCardType::UVLightCard;
	if (bToUVSpace && LightCard->IsA<ADisplayClusterChromakeyCardActor>())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("SetLightCardType: %s is a chromakey card, which can't be a UV light card"), *LightCard->GetActorNameOrLabel()));
		return;
	}

	if (GetLightCardType(LightCard) == Type)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetLightCardType", "Set Light Card Type"), !GIsTransacting);

	FProperty* UVProperty = FindFProperty<FProperty>(ADisplayClusterLightCardActor::StaticClass(), GET_MEMBER_NAME_CHECKED(ADisplayClusterLightCardActor, bIsUVLightCard));

	LightCard->Modify();

	// Leaving or entering UV space re-adds the card, so AddToRootActor puts a new UV card on top of the stage's UV cards
	ADisplayClusterRootActor* RootActor = LightCard->GetRootActorOwner();
	const bool bReAdd = RootActor != nullptr && LightCard->IsUVActor() != bToUVSpace;
	if (bReAdd)
	{
		DetachFromStages(*LightCard, { RootActor });
	}

	LightCard->SetIsLightCardFlag(Type == EDisplayClusterLightCardType::Flag);
	LightCard->SetIsUVActor(bToUVSpace);

	if (bReAdd)
	{
		AttachToStage(*LightCard, *RootActor);
	}

	FPropertyChangedEvent PropertyChangedEvent(UVProperty, EPropertyChangeType::ValueSet);
	LightCard->PostEditChangeProperty(PropertyChangedEvent);

	LightCard->RefreshAfterTypeChange();
	ApplyLabelSettings(*LightCard, RootActor);
}

void UDisplayClusterLightCardEditorSubsystem::AddLightCardToStage(ADisplayClusterLightCardActor* LightCard, ADisplayClusterRootActor* RootActor)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("AddLightCardToStage"), LightCard, TEXT("LightCard")) || !CheckNotNull(TEXT("AddLightCardToStage"), RootActor, TEXT("RootActor")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("AddLightCardToStage", "Add Light Card to Stage"), !GIsTransacting);

	LightCard->Modify();

	const TArray<ADisplayClusterRootActor*> CurrentStages = FindStagesOf(*LightCard);
	if (!CurrentStages.IsEmpty())
	{
		DetachFromStages(*LightCard, CurrentStages);
	}

	AttachToStage(*LightCard, *RootActor);
}

void UDisplayClusterLightCardEditorSubsystem::RemoveLightCardFromStage(ADisplayClusterLightCardActor* LightCard)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("RemoveLightCardFromStage"), LightCard, TEXT("LightCard")))
	{
		return;
	}

	const TArray<ADisplayClusterRootActor*> Stages = FindStagesOf(*LightCard);
	if (Stages.IsEmpty())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("RemoveLightCardFromStage: %s is not on a stage"), *LightCard->GetActorNameOrLabel()));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveLightCardFromStage", "Remove Light Card from Stage"), !GIsTransacting);

	LightCard->Modify();
	DetachFromStages(*LightCard, Stages);

	// Lets the In-Camera VFX panel drop the card, as AddLightCardsToRootActor does when adding
	LightCard->PostEditChange();
}

FDisplayClusterPositionalParams UDisplayClusterLightCardEditorSubsystem::GetLightCardPosition(ADisplayClusterLightCardActor* LightCard)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("GetLightCardPosition"), LightCard, TEXT("LightCard")))
	{
		return FDisplayClusterPositionalParams();
	}

	if (LightCard->IsUVActor())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("GetLightCardPosition: %s is a UV light card; read its uv_coordinates instead"), *LightCard->GetActorNameOrLabel()));
		return FDisplayClusterPositionalParams();
	}

	return LightCard->GetPositionalParams();
}

void UDisplayClusterLightCardEditorSubsystem::SetLightCardPosition(ADisplayClusterLightCardActor* LightCard, const FDisplayClusterPositionalParams& Position)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("SetLightCardPosition"), LightCard, TEXT("LightCard")))
	{
		return;
	}

	if (LightCard->IsUVActor())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("SetLightCardPosition: %s is a UV light card; set its uv_coordinates instead"), *LightCard->GetActorNameOrLabel()));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetLightCardPosition", "Move Light Card"), !GIsTransacting);

	// The helper's move functions call Modify() after moving; record the card before changing it
	LightCard->Modify();
	PlaceCard(*LightCard, LightCard->GetRootActorOwner(), Position);
	NotifyCardMoved(*LightCard);
}

FDisplayClusterPositionalParams UDisplayClusterLightCardEditorSubsystem::WorldLocationToLightCardPosition(ADisplayClusterRootActor* RootActor, const FVector& WorldLocation)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("WorldLocationToLightCardPosition"), RootActor, TEXT("RootActor")))
	{
		return FDisplayClusterPositionalParams();
	}

	UpdateStageGeometry(*RootActor, true);

	FDisplayClusterPositionalParams Position;
	FString Error;
	if (!ComputeFlushPosition(*RootActor, WorldLocation, Position, Error))
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("WorldLocationToLightCardPosition: ") + Error);
		return FDisplayClusterPositionalParams();
	}

	return Position;
}

FTransform UDisplayClusterLightCardEditorSubsystem::LightCardPositionToWorldTransform(ADisplayClusterRootActor* RootActor, const FDisplayClusterPositionalParams& Position)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("LightCardPositionToWorldTransform"), RootActor, TEXT("RootActor")))
	{
		return FTransform::Identity;
	}

	return IDisplayClusterStageActor::PositionalParamsToActorTransform(Position, GetStageOrigin(*RootActor));
}

FDisplayClusterPositionalParams UDisplayClusterLightCardEditorSubsystem::ViewPointToLightCardPosition(ADisplayClusterRootActor* RootActor, EDisplayClusterLightCardEditorProjection Projection, const FVector2D& ViewPoint)
{
	using namespace UE::DisplayClusterLightCardEditor::Script;
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("ViewPointToLightCardPosition"), RootActor, TEXT("RootActor")))
	{
		return FDisplayClusterPositionalParams();
	}

	const FProjectionViewSettings ViewSettings = GetProjectionViewSettings(Projection);
	if (ViewSettings.ProjectionType == EDisplayClusterMeshProjectionType::UV)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("ViewPointToLightCardPosition: the UV projection has no card positions; set a UV light card's uv_coordinates directly"));
		return FDisplayClusterPositionalParams();
	}

	if (ViewPoint.X < 0.0 || ViewPoint.X > 1.0 || ViewPoint.Y < 0.0 || ViewPoint.Y > 1.0)
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("ViewPointToLightCardPosition: view point %s is outside the view; X and Y must be in [0, 1]"), *ViewPoint.ToString()));
		return FDisplayClusterPositionalParams();
	}

	UpdateStageGeometry(*RootActor, true);

	// The editor's default camera for the projection, at the stage's view origin and relative to the stage's rotation
	const FTransform Origin = GetStageOrigin(*RootActor);
	const FRotator ViewRotation = (Origin.GetRotation() * ViewSettings.ViewRotation.Quaternion()).Rotator();

	// A helper without a root actor: only its view math is used, so it doesn't override the stage's preview settings
	FDisplayClusterLightCardEditorHelper Helper;
	Helper.SetProjectionMode(ViewSettings.ProjectionType);
	Helper.SetIsOrthographic(ViewSettings.IsOrthographic());

	FSceneViewInitOptions ViewInitOptions;
	Helper.GetSceneViewInitOptions(ViewInitOptions, ViewSettings.FOV, FIntPoint(VirtualViewSize, VirtualViewSize), Origin.GetLocation(), ViewRotation);

	FSceneViewFamily ViewFamily(FSceneViewFamily::ConstructionValues(nullptr, nullptr, FEngineShowFlags(ESFIM_Editor)).SetTime(FGameTime()));
	ViewInitOptions.ViewFamily = &ViewFamily;
	const FSceneView SceneView(ViewInitOptions);

	const FIntPoint PixelPosition(
		FMath::Clamp(FMath::FloorToInt32(ViewPoint.X * VirtualViewSize), 0, VirtualViewSize - 1),
		FMath::Clamp(FMath::FloorToInt32(ViewPoint.Y * VirtualViewSize), 0, VirtualViewSize - 1));

	FVector RayOrigin = FVector::ZeroVector;
	FVector RayDirection = FVector::ZeroVector;
	Helper.PixelToWorld(SceneView, PixelPosition, RayOrigin, RayDirection);

	FVector Target = FVector::ZeroVector;
	if (ViewSettings.IsOrthographic())
	{
		// Orthographic rays are parallel; find where this one meets the stage, and aim at that point from the view origin
		float HitDistance = 0.f;
		if (RayDirection.IsNearlyZero() || !RootActor->GetDistanceToStageGeometry(RayOrigin, RayDirection, HitDistance))
		{
			UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("ViewPointToLightCardPosition: view point %s misses the geometry of stage %s"), *ViewPoint.ToString(), *RootActor->GetActorNameOrLabel()));
			return FDisplayClusterPositionalParams();
		}

		Target = RayOrigin + RayDirection.GetSafeNormal() * HitDistance;
	}
	else
	{
		Target = Origin.GetLocation() + RayDirection.GetSafeNormal() * 100.0;
	}

	FDisplayClusterPositionalParams Position;
	FString Error;
	if (!ComputeFlushPosition(*RootActor, Target, Position, Error))
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("ViewPointToLightCardPosition: view point %s misses the stage: %s"), *ViewPoint.ToString(), *Error));
		return FDisplayClusterPositionalParams();
	}

	return Position;
}

FDisplayClusterLightCardLabelSettings UDisplayClusterLightCardEditorSubsystem::GetLightCardLabelSettings()
{
	FDisplayClusterLightCardLabelSettings LabelSettings;

	if (const UDisplayClusterLightCardEditorProjectSettings* Settings = GetDefault<UDisplayClusterLightCardEditorProjectSettings>())
	{
		LabelSettings.bVisible = Settings->bDisplayLightCardLabels;
		LabelSettings.Scale = Settings->LightCardLabelScale;
		LabelSettings.bShowInEditor = EnumHasAnyFlags(Settings->LightCardLabelFlags, EDisplayClusterLabelFlags::DisplayInEditor);
		LabelSettings.bShowInGame = EnumHasAnyFlags(Settings->LightCardLabelFlags, EDisplayClusterLabelFlags::DisplayInGame);
	}

	return LabelSettings;
}

void UDisplayClusterLightCardEditorSubsystem::SetLightCardLabelSettings(ADisplayClusterRootActor* RootActor, const FDisplayClusterLightCardLabelSettings& Settings)
{
	using namespace UE::DisplayClusterLightCardEditor::Script::Cards::Private;

	if (!CheckNotNull(TEXT("SetLightCardLabelSettings"), RootActor, TEXT("RootActor")))
	{
		return;
	}

	if (!(Settings.Scale > 0.f))
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("SetLightCardLabelSettings: Scale must be > 0, got %f"), Settings.Scale));
		return;
	}

	UDisplayClusterLightCardEditorProjectSettings* ProjectSettings = GetMutableDefault<UDisplayClusterLightCardEditorProjectSettings>();
	if (ProjectSettings == nullptr)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("SetLightCardLabelSettings: the Light Card Editor project settings don't exist"));
		return;
	}

	EDisplayClusterLabelFlags LabelFlags = EDisplayClusterLabelFlags::None;
	if (Settings.bShowInEditor)
	{
		EnumAddFlags(LabelFlags, EDisplayClusterLabelFlags::DisplayInEditor);
	}
	if (Settings.bShowInGame)
	{
		EnumAddFlags(LabelFlags, EDisplayClusterLabelFlags::DisplayInGame);
	}

	// Like the toolbar's label toggle (FDisplayClusterLightCardEditor::ShowLightCardLabels), plus the flags and scale
	FScopedTransaction Transaction(LOCTEXT("SetLightCardLabelSettings", "Set Light Card Labels"), !GIsTransacting);

	ProjectSettings->Modify();
	ProjectSettings->LightCardLabelFlags = LabelFlags;

	// Stores visibility and scale in the project settings and applies them to every card of the stage
	IDisplayClusterLightCardEditor::FLabelArgs LabelArgs;
	LabelArgs.RootActor = RootActor;
	LabelArgs.bVisible = Settings.bVisible;
	LabelArgs.Scale = Settings.Scale;
	LabelArgs.LabelFlags = LabelFlags;
	IDisplayClusterLightCardEditor::Get().ShowLabels(LabelArgs);
}

#undef LOCTEXT_NAMESPACE
