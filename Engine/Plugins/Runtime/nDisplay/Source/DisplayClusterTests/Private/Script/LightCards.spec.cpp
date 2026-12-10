// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "Blueprints/DisplayClusterBlueprintLib.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "Components/DisplayClusterLabelComponent.h"
#include "Components/DisplayClusterScreenComponent.h"
#include "Components/MeshComponent.h"
#include "DisplayClusterChromakeyCardActor.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterLightCardActor.h"
#include "DisplayClusterLightCardEditorSubsystem.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "LightCardTemplates/DisplayClusterLightCardTemplate.h"
#include "Misc/AutomationTest.h"
#include "StageActor/IDisplayClusterStageActor.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::LightCardsTests
{
	const TCHAR* const ProjectSettingsClassPath = TEXT("/Script/DisplayClusterLightCardEditor.DisplayClusterLightCardEditorProjectSettings");

	/** The Light Card Editor project settings object (its class is private to the Light Card Editor module). */
	UObject* GetProjectSettings()
	{
		UClass* SettingsClass = FindObject<UClass>(nullptr, ProjectSettingsClassPath);
		return SettingsClass ? SettingsClass->GetDefaultObject() : nullptr;
	}

	/** A soft object setting of the project settings, e.g. DefaultLightCardTemplate. */
	FSoftObjectPtr* FindSoftObjectSetting(FName SettingName)
	{
		UObject* Settings = GetProjectSettings();
		FSoftObjectProperty* Property = Settings ? FindFProperty<FSoftObjectProperty>(Settings->GetClass(), SettingName) : nullptr;
		return Property ? Property->ContainerPtrToValuePtr<FSoftObjectPtr>(Settings) : nullptr;
	}

	TSet<ADisplayClusterLightCardActor*> FindCards(const ADisplayClusterRootActor* Stage)
	{
		TSet<ADisplayClusterLightCardActor*> Cards;
		UDisplayClusterBlueprintLib::FindLightCardsForRootActor(Stage, Cards);
		return Cards;
	}

	bool IsInShowOnlyList(const ADisplayClusterRootActor* Stage, const AActor* Card)
	{
		const UDisplayClusterConfigurationData* ConfigData = Stage ? Stage->GetConfigData() : nullptr;
		return ConfigData && ConfigData->StageSettings.Lightcard.ShowOnlyList.Actors.ContainsByPredicate([Card](const TSoftObjectPtr<AActor>& Actor)
		{
			return Actor.Get() == Card;
		});
	}

	int32 GetSortPriority(const ADisplayClusterLightCardActor* Card)
	{
		TArray<UMeshComponent*> MeshComponents;
		if (Card)
		{
			Card->GetLightCardMeshComponents(MeshComponents);
		}

		return (MeshComponents.Num() > 0 && MeshComponents[0]) ? MeshComponents[0]->TranslucencySortPriority : MIN_int32;
	}

	FDisplayClusterPositionalParams MakePosition(double Latitude, double Longitude, double Spin, const FVector2D& Scale)
	{
		FDisplayClusterPositionalParams Position;
		Position.DistanceFromCenter = 250.0;
		Position.Latitude = Latitude;
		Position.Longitude = Longitude;
		Position.Spin = Spin;
		Position.Scale = Scale;
		Position.RadialOffset = 0.0;
		return Position;
	}

	/** The angles and scale of a card position; always-flush cards change the distance, pitch and yaw. */
	bool AnglesAndScaleEqual(const FDisplayClusterPositionalParams& A, const FDisplayClusterPositionalParams& B)
	{
		return FMath::IsNearlyEqual(A.Latitude, B.Latitude, 1e-3)
			&& FMath::IsNearlyEqual(A.Longitude, B.Longitude, 1e-3)
			&& FMath::IsNearlyEqual(A.Spin, B.Spin, 1e-3)
			&& A.Scale.Equals(B.Scale, 1e-3);
	}

	bool LabelSettingsEqual(const FDisplayClusterLightCardLabelSettings& A, const FDisplayClusterLightCardLabelSettings& B)
	{
		return A.bVisible == B.bVisible && FMath::IsNearlyEqual(A.Scale, B.Scale) && A.bShowInEditor == B.bShowInEditor && A.bShowInGame == B.bShowInGame;
	}
}

BEGIN_DEFINE_SPEC(FLightCardsScriptSpec, "DisplayCluster.Script.LightCards", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;
	UDisplayClusterLightCardEditorSubsystem* Subsystem = nullptr;

	FDisplayClusterLightCardLabelSettings SavedLabelSettings;
	FSoftObjectPtr SavedDefaultLightCardTemplate;
	FSoftObjectPtr SavedDefaultFlagTemplate;

	/**
	 * Adds an ICVFX camera component with its own chromakey color to the stage's asset and recompiles it. The placed stage
	 * is replaced (Stage is updated), so components found earlier are stale: find them again with FindICVFXCamera.
	 */
	UDisplayClusterICVFXCameraComponent* AddICVFXCamera(ADisplayClusterRootActor* InStage, FName Name, const FLinearColor& ChromakeyColor);

	/** The ICVFX camera component of the placed stage with this name, or null. */
	UDisplayClusterICVFXCameraComponent* FindICVFXCamera(FName Name) const;

	/** Makes a light card template (transient) holding a copy of Source, or no actor if Source is null. */
	UDisplayClusterLightCardTemplate* MakeTemplate(ADisplayClusterLightCardActor* Source);

	/** Unregisters the stage's screen components, so the stage has no stage geometry. */
	void UnregisterScreens(ADisplayClusterRootActor* InStage);

	/**
	 * Calls a subsystem function through script, and checks it raises an error containing ExpectedText and records no
	 * transaction.
	 */
	void ExpectRaise(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams, const FString& ExpectedText);

END_DEFINE_SPEC(FLightCardsScriptSpec)

UDisplayClusterICVFXCameraComponent* FLightCardsScriptSpec::AddICVFXCamera(ADisplayClusterRootActor* InStage, FName Name, const FLinearColor& ChromakeyColor)
{
	UDisplayClusterBlueprint* StageBlueprint = InStage ? Cast<UDisplayClusterBlueprint>(InStage->GetClass()->ClassGeneratedBy) : nullptr;
	USimpleConstructionScript* ConstructionScript = StageBlueprint ? StageBlueprint->SimpleConstructionScript.Get() : nullptr;
	if (ConstructionScript == nullptr || World == nullptr)
	{
		return nullptr;
	}

	// The camera is added to the asset, as in the editor: chromakey cards name their cameras by component property, so
	// an instance component added to the placed stage could never be referenced
	USCS_Node* Node = ConstructionScript->CreateNode(UDisplayClusterICVFXCameraComponent::StaticClass(), Name);
	UDisplayClusterICVFXCameraComponent* CameraTemplate = Node ? Cast<UDisplayClusterICVFXCameraComponent>(Node->ComponentTemplate) : nullptr;
	if (CameraTemplate == nullptr)
	{
		return nullptr;
	}

	CameraTemplate->CameraSettings.Chromakey.ChromakeySettingsSource = EDisplayClusterConfigurationICVFX_ChromakeySettingsSource::ICVFXCamera;
	CameraTemplate->CameraSettings.Chromakey.ChromakeyColor = ChromakeyColor;
	ConstructionScript->AddNode(Node);
	FKismetEditorUtilities::CompileBlueprint(StageBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);

	// Compiling replaces the placed stage with a new instance
	Stage = nullptr;
	for (TActorIterator<ADisplayClusterRootActor> It(World); It; ++It)
	{
		if (It->GetClass() == StageBlueprint->GeneratedClass)
		{
			Stage = *It;
			break;
		}
	}

	if (Stage == nullptr)
	{
		return nullptr;
	}

	return FindICVFXCamera(Name);
}

UDisplayClusterICVFXCameraComponent* FLightCardsScriptSpec::FindICVFXCamera(FName Name) const
{
	if (Stage == nullptr)
	{
		return nullptr;
	}

	TArray<UDisplayClusterICVFXCameraComponent*> Cameras;
	Stage->GetComponents(Cameras);
	UDisplayClusterICVFXCameraComponent* const* Camera = Cameras.FindByPredicate([Name](const UDisplayClusterICVFXCameraComponent* Candidate)
	{
		return Candidate->GetFName() == Name;
	});

	return Camera ? *Camera : nullptr;
}

UDisplayClusterLightCardTemplate* FLightCardsScriptSpec::MakeTemplate(ADisplayClusterLightCardActor* Source)
{
	const FName TemplateName = MakeUniqueObjectName(GetTransientPackage(), UDisplayClusterLightCardTemplate::StaticClass(), TEXT("ScriptTestTemplate"));
	UDisplayClusterLightCardTemplate* Template = NewObject<UDisplayClusterLightCardTemplate>(GetTransientPackage(), TemplateName, RF_Transient);
	if (Template && Source)
	{
		// As FDisplayClusterLightCardEditor::CreateLightCardTemplate does
		Template->LightCardActor = Cast<ADisplayClusterLightCardActor>(StaticDuplicateObject(Source, Template));
	}

	return Template;
}

void FLightCardsScriptSpec::UnregisterScreens(ADisplayClusterRootActor* InStage)
{
	TArray<UDisplayClusterScreenComponent*> Screens;
	if (InStage)
	{
		InStage->GetComponents(Screens);
	}

	for (UDisplayClusterScreenComponent* Screen : Screens)
	{
		if (Screen && Screen->IsRegistered())
		{
			Screen->UnregisterComponent();
		}
	}
}

void FLightCardsScriptSpec::ExpectRaise(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams, const FString& ExpectedText)
{
	if (Subsystem == nullptr)
	{
		AddError(TEXT("The Light Card Editor subsystem doesn't exist"));
		return;
	}

	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, FunctionName);
	if (Params.GetFunction() == nullptr)
	{
		AddError(FString::Printf(TEXT("%s is not a UFunction of the Light Card Editor subsystem"), *FunctionName.ToString()));
		return;
	}

	if (SetParams)
	{
		SetParams(Params);
	}

	const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	TestTrue(FString::Printf(TEXT("%s raised"), *FunctionName.ToString()), bRaised);
	TestTrue(FString::Printf(TEXT("%s's error '%s' contains '%s'"), *FunctionName.ToString(), *Error, *ExpectedText), Error.Contains(ExpectedText));
	TestEqual(FString::Printf(TEXT("%s recorded no transaction"), *FunctionName.ToString()), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
}

void FLightCardsScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::LightCardsTests;
	using FScriptCallParams = DisplayClusterScriptTestUtils::FScriptCallParams;

	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterLightCardEditorSubsystem>() : nullptr;
		if (Subsystem)
		{
			SavedLabelSettings = Subsystem->GetLightCardLabelSettings();
		}

		if (const FSoftObjectPtr* DefaultLightCardTemplate = FindSoftObjectSetting(TEXT("DefaultLightCardTemplate")))
		{
			SavedDefaultLightCardTemplate = *DefaultLightCardTemplate;
		}

		if (const FSoftObjectPtr* DefaultFlagTemplate = FindSoftObjectSetting(TEXT("DefaultFlagTemplate")))
		{
			SavedDefaultFlagTemplate = *DefaultFlagTemplate;
		}

		// No default templates unless a test sets one, so spawned cards are plain cards
		if (FSoftObjectPtr* DefaultLightCardTemplate = FindSoftObjectSetting(TEXT("DefaultLightCardTemplate")))
		{
			DefaultLightCardTemplate->Reset();
		}

		if (FSoftObjectPtr* DefaultFlagTemplate = FindSoftObjectSetting(TEXT("DefaultFlagTemplate")))
		{
			DefaultFlagTemplate->Reset();
		}

		// The asset factory adds a screen component, which gives the stage its geometry
		Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
		World = DisplayClusterTestUtils::CreateWorld();
		Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
	});

	AfterEach([this]()
	{
		// Restore the project label settings (transacted, so before the undo history is cleared)
		if (Subsystem && Stage && !LabelSettingsEqual(Subsystem->GetLightCardLabelSettings(), SavedLabelSettings) && SavedLabelSettings.Scale > 0.f)
		{
			Subsystem->SetLightCardLabelSettings(Stage, SavedLabelSettings);
		}

		if (FSoftObjectPtr* DefaultLightCardTemplate = FindSoftObjectSetting(TEXT("DefaultLightCardTemplate")))
		{
			*DefaultLightCardTemplate = SavedDefaultLightCardTemplate;
		}

		if (FSoftObjectPtr* DefaultFlagTemplate = FindSoftObjectSetting(TEXT("DefaultFlagTemplate")))
		{
			*DefaultFlagTemplate = SavedDefaultFlagTemplate;
		}

		DisplayClusterScriptTestUtils::ResetTransactions();

		Stage = nullptr;

		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}

		if (World)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		}
	});

	Describe("SpawnLightCard", [this]()
	{
		It("spawns a light card on the stage at the position, in one undo step", [this]()
		{
			if (Subsystem == nullptr || Stage == nullptr)
			{
				AddError(TEXT("Missing the subsystem or the test stage"));
				return;
			}

			const FDisplayClusterPositionalParams Position = MakePosition(10.0, 200.0, 15.0, FVector2D(2.0, 1.0));
			ADisplayClusterLightCardActor* Card = nullptr;

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Card, Position]()
				{
					Card = Subsystem->SpawnLightCard(Stage, Position);
				},
				[this, &Card]()
				{
					TestFalse(TEXT("Undo removed the card from the stage"), Card != nullptr && FindCards(Stage).Contains(Card));
				},
				[this, &Card, Position]()
				{
					if (Card == nullptr)
					{
						AddError(TEXT("SpawnLightCard returned null"));
						return;
					}

					TestTrue(TEXT("The card is on the stage"), FindCards(Stage).Contains(Card));
					TestTrue(TEXT("The stage owns the card"), Card->GetRootActorOwner() == Stage);
					TestNull(TEXT("The card isn't attached to the stage"), Card->GetAttachParentActor());
					TestTrue(TEXT("The card is at the position"), AnglesAndScaleEqual(Card->GetPositionalParams(), Position));
					TestEqual(TEXT("The card is a light card"), Subsystem->GetLightCardType(Card), EDisplayClusterLightCardType::LightCard);
				});

			TestTrue(TEXT("The transaction records the card"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(Card));
		});

		It("spawns each type with the right flags", [this]()
		{
			if (Subsystem == nullptr || Stage == nullptr)
			{
				AddError(TEXT("Missing the subsystem or the test stage"));
				return;
			}

			const FDisplayClusterPositionalParams Position = MakePosition(20.0, 150.0, 0.0, FVector2D(1.0, 1.0));

			ADisplayClusterLightCardActor* LightCard = Subsystem->SpawnLightCard(Stage, Position, EDisplayClusterLightCardType::LightCard);
			ADisplayClusterLightCardActor* Flag = Subsystem->SpawnLightCard(Stage, Position, EDisplayClusterLightCardType::Flag);
			ADisplayClusterLightCardActor* UVCard = Subsystem->SpawnLightCard(Stage, Position, EDisplayClusterLightCardType::UVLightCard);
			if (LightCard == nullptr || Flag == nullptr || UVCard == nullptr)
			{
				AddError(TEXT("SpawnLightCard returned null"));
				return;
			}

			TestFalse(TEXT("A light card isn't a flag"), LightCard->IsLightCardFlag());
			TestFalse(TEXT("A light card isn't in UV space"), LightCard->IsUVActor());

			TestTrue(TEXT("A flag is a flag"), Flag->IsLightCardFlag());
			TestFalse(TEXT("A flag isn't in UV space"), Flag->IsUVActor());
			TestTrue(TEXT("A flag without a template is black"), Flag->Color.Equals(FLinearColor(0.f, 0.f, 0.f), 1e-4f));
			TestEqual(TEXT("GetLightCardType reads a flag"), Subsystem->GetLightCardType(Flag), EDisplayClusterLightCardType::Flag);

			TestTrue(TEXT("A UV light card is in UV space"), UVCard->IsUVActor());
			TestFalse(TEXT("A UV light card isn't a flag"), UVCard->IsLightCardFlag());
			TestTrue(TEXT("A UV light card is at UV (0.5, 0.5)"), UVCard->GetUVCoordinates().Equals(FVector2D(0.5, 0.5)));
			TestEqual(TEXT("GetLightCardType reads a UV light card"), Subsystem->GetLightCardType(UVCard), EDisplayClusterLightCardType::UVLightCard);

			const TSet<ADisplayClusterLightCardActor*> Cards = FindCards(Stage);
			TestTrue(TEXT("Every type is on the stage"), Cards.Contains(LightCard) && Cards.Contains(Flag) && Cards.Contains(UVCard));
		});

		It("copies a template's properties", [this]()
		{
			if (Subsystem == nullptr || Stage == nullptr)
			{
				AddError(TEXT("Missing the subsystem or the test stage"));
				return;
			}

			const FDisplayClusterPositionalParams Position = MakePosition(5.0, 180.0, 0.0, FVector2D(1.0, 1.0));
			ADisplayClusterLightCardActor* Source = Subsystem->SpawnLightCard(Stage, Position);
			if (Source == nullptr)
			{
				AddError(TEXT("SpawnLightCard returned null"));
				return;
			}

			const FLinearColor TemplateColor(0.8f, 0.1f, 0.2f, 1.f);
			Source->Color = TemplateColor;
			UDisplayClusterLightCardTemplate* Template = MakeTemplate(Source);

			ADisplayClusterLightCardActor* Card = Subsystem->SpawnLightCard(Stage, Position, EDisplayClusterLightCardType::LightCard, Template);
			if (Card == nullptr)
			{
				AddError(TEXT("SpawnLightCard with a template returned null"));
				return;
			}

			TestTrue(TEXT("The card has the template's color"), Card->Color.Equals(TemplateColor, 1e-4f));
			TestTrue(TEXT("The card is a new actor"), Card != Source);
			TestTrue(TEXT("The card is on the stage"), FindCards(Stage).Contains(Card));
		});

		It("uses the project's default template when Template is null", [this]()
		{
			if (Subsystem == nullptr || Stage == nullptr)
			{
				AddError(TEXT("Missing the subsystem or the test stage"));
				return;
			}

			const FDisplayClusterPositionalParams Position = MakePosition(5.0, 180.0, 0.0, FVector2D(1.0, 1.0));
			ADisplayClusterLightCardActor* Source = Subsystem->SpawnLightCard(Stage, Position);
			FSoftObjectPtr* DefaultFlagTemplate = FindSoftObjectSetting(TEXT("DefaultFlagTemplate"));
			if (Source == nullptr || DefaultFlagTemplate == nullptr)
			{
				AddError(TEXT("Missing the source card or the DefaultFlagTemplate setting"));
				return;
			}

			const FLinearColor TemplateColor(0.1f, 0.6f, 0.9f, 1.f);
			Source->Color = TemplateColor;
			*DefaultFlagTemplate = FSoftObjectPtr(MakeTemplate(Source));

			ADisplayClusterLightCardActor* Flag = Subsystem->SpawnLightCard(Stage, Position, EDisplayClusterLightCardType::Flag);
			if (Flag == nullptr)
			{
				AddError(TEXT("SpawnLightCard returned null"));
				return;
			}

			TestTrue(TEXT("The flag has the default flag template's color (not black)"), Flag->Color.Equals(TemplateColor, 1e-4f));
			TestTrue(TEXT("The card is a flag"), Flag->IsLightCardFlag());
		});

		It("raises for a null stage", [this]()
		{
			ExpectRaise(TEXT("SpawnLightCard"), nullptr, TEXT("RootActor is null"));
		});

		It("raises for a stage that isn't in an editor world", [this]()
		{
			UClass* StageClass = Blueprint ? Blueprint->GetGeneratedClass() : nullptr;
			ADisplayClusterRootActor* StageTemplate = StageClass ? Cast<ADisplayClusterRootActor>(StageClass->GetDefaultObject()) : nullptr;
			if (StageTemplate == nullptr)
			{
				AddError(TEXT("The test asset has no class default object"));
				return;
			}

			ExpectRaise(TEXT("SpawnLightCard"), [StageTemplate](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), StageTemplate);
			}, TEXT("is not in a level of an editor world"));
		});

		It("raises for a template without a light card", [this]()
		{
			UDisplayClusterLightCardTemplate* EmptyTemplate = MakeTemplate(nullptr);
			ADisplayClusterRootActor* InStage = Stage;
			ExpectRaise(TEXT("SpawnLightCard"), [InStage, EmptyTemplate](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), InStage);
				Params.Set<UDisplayClusterLightCardTemplate*>(TEXT("Template"), EmptyTemplate);
			}, TEXT("has no light card actor"));
		});

		It("raises for a chromakey template spawned as a UV light card", [this]()
		{
			if (Subsystem == nullptr || Stage == nullptr)
			{
				AddError(TEXT("Missing the subsystem or the test stage"));
				return;
			}

			ADisplayClusterChromakeyCardActor* Chromakey = Subsystem->SpawnChromakeyCard(Stage, MakePosition(0.0, 180.0, 0.0, FVector2D(1.0, 1.0)), {});
			UDisplayClusterLightCardTemplate* ChromakeyTemplate = MakeTemplate(Chromakey);
			ADisplayClusterRootActor* InStage = Stage;
			ExpectRaise(TEXT("SpawnLightCard"), [InStage, ChromakeyTemplate](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), InStage);
				Params.Set<EDisplayClusterLightCardType>(TEXT("Type"), EDisplayClusterLightCardType::UVLightCard);
				Params.Set<UDisplayClusterLightCardTemplate*>(TEXT("Template"), ChromakeyTemplate);
			}, TEXT("can't be a UV light card"));
		});
	});

	Describe("SpawnChromakeyCard", [this]()
	{
		It("uses the named ICVFX camera and takes its chromakey color, in one undo step", [this]()
		{
			const FLinearColor ColorA(0.1f, 0.2f, 0.9f, 1.f);
			UDisplayClusterICVFXCameraComponent* CameraA = AddICVFXCamera(Stage, TEXT("ScriptTestCameraA"), ColorA);
			UDisplayClusterICVFXCameraComponent* CameraB = AddICVFXCamera(Stage, TEXT("ScriptTestCameraB"), FLinearColor(0.9f, 0.1f, 0.1f, 1.f));
			CameraA = FindICVFXCamera(TEXT("ScriptTestCameraA"));
			if (Subsystem == nullptr || CameraA == nullptr || CameraB == nullptr)
			{
				AddError(TEXT("Missing the subsystem or the test cameras"));
				return;
			}

			ADisplayClusterChromakeyCardActor* Card = nullptr;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Card]()
				{
					Card = Subsystem->SpawnChromakeyCard(Stage, MakePosition(0.0, 180.0, 0.0, FVector2D(1.0, 1.0)), { TEXT("ScriptTestCameraA") });
				},
				[this, &Card]()
				{
					TestFalse(TEXT("Undo removed the chromakey card from the stage"), Card != nullptr && FindCards(Stage).Contains(Card));
				},
				[this, &Card, CameraA, CameraB, ColorA]()
				{
					if (Card == nullptr)
					{
						AddError(TEXT("SpawnChromakeyCard returned null"));
						return;
					}

					TestTrue(TEXT("The chromakey card is on the stage"), FindCards(Stage).Contains(Card));
					TestTrue(TEXT("Camera A uses the card"), Card->IsReferencedByICVFXCamera(CameraA));
					TestFalse(TEXT("Camera B doesn't use the card"), Card->IsReferencedByICVFXCamera(CameraB));
					TestTrue(TEXT("The card has camera A's chromakey color"), Card->Color.Equals(ColorA, 1e-3f));
					TestFalse(TEXT("The card isn't white"), Card->Color.Equals(FLinearColor::White, 1e-3f));
				});

			TestTrue(TEXT("The transaction records the card"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(Card));
		});

		It("uses every ICVFX camera of the stage when the list is empty", [this]()
		{
			UDisplayClusterICVFXCameraComponent* CameraA = AddICVFXCamera(Stage, TEXT("ScriptTestCameraA"), FLinearColor(0.f, 1.f, 0.f, 1.f));
			UDisplayClusterICVFXCameraComponent* CameraB = AddICVFXCamera(Stage, TEXT("ScriptTestCameraB"), FLinearColor(0.f, 0.f, 1.f, 1.f));
			CameraA = FindICVFXCamera(TEXT("ScriptTestCameraA"));
			if (Subsystem == nullptr || CameraA == nullptr || CameraB == nullptr)
			{
				AddError(TEXT("Missing the subsystem or the test cameras"));
				return;
			}

			ADisplayClusterChromakeyCardActor* Card = Subsystem->SpawnChromakeyCard(Stage, MakePosition(0.0, 180.0, 0.0, FVector2D(1.0, 1.0)), {});
			if (Card == nullptr)
			{
				AddError(TEXT("SpawnChromakeyCard returned null"));
				return;
			}

			TestTrue(TEXT("Camera A uses the card"), Card->IsReferencedByICVFXCamera(CameraA));
			TestTrue(TEXT("Camera B uses the card"), Card->IsReferencedByICVFXCamera(CameraB));
			TestTrue(TEXT("The card has the cameras' average chromakey color"), Card->Color.Equals(FLinearColor(0.f, 0.5f, 0.5f, 1.f), 1e-3f));
		});

		It("raises for an unknown ICVFX camera", [this]()
		{
			AddICVFXCamera(Stage, TEXT("ScriptTestCameraA"), FLinearColor::Green);
			ADisplayClusterRootActor* InStage = Stage;
			ExpectRaise(TEXT("SpawnChromakeyCard"), [InStage](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), InStage);
				Params.Set<TArray<FString>>(TEXT("ICVFXCameras"), { TEXT("NoSuchCamera") });
			}, TEXT("'NoSuchCamera' is not an ICVFX camera"));
		});

		It("raises for a null stage", [this]()
		{
			ExpectRaise(TEXT("SpawnChromakeyCard"), nullptr, TEXT("RootActor is null"));
		});
	});

	Describe("Get/SetLightCardType", [this]()
	{
		It("converts between types, in one undo step each", [this]()
		{
			ADisplayClusterLightCardActor* Card = Subsystem ? Subsystem->SpawnLightCard(Stage, MakePosition(10.0, 160.0, 0.0, FVector2D(1.0, 1.0))) : nullptr;
			if (Card == nullptr)
			{
				AddError(TEXT("SpawnLightCard returned null"));
				return;
			}

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, Card]()
				{
					Subsystem->SetLightCardType(Card, EDisplayClusterLightCardType::Flag);
				},
				[this, Card]()
				{
					TestEqual(TEXT("Undo made it a light card again"), Subsystem->GetLightCardType(Card), EDisplayClusterLightCardType::LightCard);
				},
				[this, Card]()
				{
					TestEqual(TEXT("The card is a flag"), Subsystem->GetLightCardType(Card), EDisplayClusterLightCardType::Flag);
				});

			TestTrue(TEXT("The transaction records the card"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(Card));

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, Card]()
				{
					Subsystem->SetLightCardType(Card, EDisplayClusterLightCardType::UVLightCard);
				},
				[this, Card]()
				{
					TestEqual(TEXT("Undo made it a flag again"), Subsystem->GetLightCardType(Card), EDisplayClusterLightCardType::Flag);
				},
				[this, Card]()
				{
					TestEqual(TEXT("The card is a UV light card"), Subsystem->GetLightCardType(Card), EDisplayClusterLightCardType::UVLightCard);
					TestFalse(TEXT("A UV light card isn't a flag"), Card->IsLightCardFlag());
					TestTrue(TEXT("The card stays on the stage"), FindCards(Stage).Contains(Card));
				});

			Subsystem->SetLightCardType(Card, EDisplayClusterLightCardType::LightCard);
			TestEqual(TEXT("The card is a light card again"), Subsystem->GetLightCardType(Card), EDisplayClusterLightCardType::LightCard);
			TestFalse(TEXT("It left UV space"), Card->IsUVActor());
		});

		It("puts a card converted to UV on top of the stage's UV cards", [this]()
		{
			const FDisplayClusterPositionalParams Position = MakePosition(10.0, 160.0, 0.0, FVector2D(1.0, 1.0));
			ADisplayClusterLightCardActor* ExistingUVCard = Subsystem ? Subsystem->SpawnLightCard(Stage, Position, EDisplayClusterLightCardType::UVLightCard) : nullptr;
			ADisplayClusterLightCardActor* Card = Subsystem ? Subsystem->SpawnLightCard(Stage, Position) : nullptr;
			if (ExistingUVCard == nullptr || Card == nullptr)
			{
				AddError(TEXT("SpawnLightCard returned null"));
				return;
			}

			Subsystem->SetLightCardType(Card, EDisplayClusterLightCardType::UVLightCard);
			TestTrue(TEXT("The converted card sorts above the existing UV card"), GetSortPriority(Card) > GetSortPriority(ExistingUVCard));
		});

		It("raises for a chromakey card set to UV", [this]()
		{
			ADisplayClusterChromakeyCardActor* Chromakey = Subsystem ? Subsystem->SpawnChromakeyCard(Stage, MakePosition(0.0, 180.0, 0.0, FVector2D(1.0, 1.0)), {}) : nullptr;
			if (Chromakey == nullptr)
			{
				AddError(TEXT("SpawnChromakeyCard returned null"));
				return;
			}

			ExpectRaise(TEXT("SetLightCardType"), [Chromakey](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterLightCardActor*>(TEXT("LightCard"), Chromakey);
				Params.Set<EDisplayClusterLightCardType>(TEXT("Type"), EDisplayClusterLightCardType::UVLightCard);
			}, TEXT("can't be a UV light card"));
			TestFalse(TEXT("The chromakey card stays out of UV space"), Chromakey->IsUVActor());
		});

		It("raises for a null card", [this]()
		{
			ExpectRaise(TEXT("GetLightCardType"), nullptr, TEXT("LightCard is null"));
			ExpectRaise(TEXT("SetLightCardType"), nullptr, TEXT("LightCard is null"));
		});
	});

	Describe("Add/RemoveLightCardFromStage", [this]()
	{
		It("moves a card from one stage to another, in one undo step", [this]()
		{
			ADisplayClusterRootActor* StageB = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
			ADisplayClusterLightCardActor* Card = Subsystem ? Subsystem->SpawnLightCard(Stage, MakePosition(10.0, 160.0, 0.0, FVector2D(1.0, 1.0))) : nullptr;
			if (StageB == nullptr || Card == nullptr)
			{
				AddError(TEXT("Missing the second stage or the card"));
				return;
			}

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, Card, StageB]()
				{
					Subsystem->AddLightCardToStage(Card, StageB);
				},
				[this, Card, StageB]()
				{
					TestTrue(TEXT("Undo gave the card back to stage A"), Card->GetRootActorOwner() == Stage);
					TestTrue(TEXT("Stage A lists the card"), FindCards(Stage).Contains(Card));
					TestFalse(TEXT("Stage B doesn't list the card"), FindCards(StageB).Contains(Card));
				},
				[this, Card, StageB]()
				{
					TestTrue(TEXT("Stage B owns the card"), Card->GetRootActorOwner() == StageB);
					TestTrue(TEXT("Stage B lists the card"), FindCards(StageB).Contains(Card));
					TestFalse(TEXT("Stage A doesn't list the card"), FindCards(Stage).Contains(Card));
				});

			TestTrue(TEXT("The transaction records stage B's config"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(StageB->GetConfigData()));
		});

		It("removes a card and its legacy ShowOnlyList entry, in one undo step", [this]()
		{
			ADisplayClusterLightCardActor* Card = Subsystem ? Subsystem->SpawnLightCard(Stage, MakePosition(10.0, 160.0, 0.0, FVector2D(1.0, 1.0))) : nullptr;
			UDisplayClusterConfigurationData* ConfigData = Stage ? Stage->GetConfigData() : nullptr;
			if (Card == nullptr || ConfigData == nullptr)
			{
				AddError(TEXT("Missing the card or the stage config"));
				return;
			}

			// A pre-5.2 card is listed in the stage's ShowOnlyList
			ConfigData->StageSettings.Lightcard.ShowOnlyList.Actors.Add(TSoftObjectPtr<AActor>(Card));

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, Card]()
				{
					Subsystem->RemoveLightCardFromStage(Card);
				},
				[this, Card]()
				{
					TestTrue(TEXT("Undo gave the card back to the stage"), Card->GetRootActorOwner() == Stage);
					TestTrue(TEXT("Undo restored the ShowOnlyList entry"), IsInShowOnlyList(Stage, Card));
				},
				[this, Card]()
				{
					TestNull(TEXT("The card has no stage"), Card->GetRootActorOwner());
					TestFalse(TEXT("The ShowOnlyList entry is removed"), IsInShowOnlyList(Stage, Card));
					TestFalse(TEXT("The stage doesn't list the card"), FindCards(Stage).Contains(Card));
					TestTrue(TEXT("The card still exists"), IsValid(Card));
				});

			TestTrue(TEXT("The transaction records the stage config"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(ConfigData));
		});

		It("raises when the card isn't on a stage", [this]()
		{
			ADisplayClusterLightCardActor* Card = Subsystem ? Subsystem->SpawnLightCard(Stage, MakePosition(10.0, 160.0, 0.0, FVector2D(1.0, 1.0))) : nullptr;
			if (Card == nullptr)
			{
				AddError(TEXT("SpawnLightCard returned null"));
				return;
			}

			Subsystem->RemoveLightCardFromStage(Card);
			ExpectRaise(TEXT("RemoveLightCardFromStage"), [Card](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterLightCardActor*>(TEXT("LightCard"), Card);
			}, TEXT("is not on a stage"));
		});

		It("raises for null arguments", [this]()
		{
			ADisplayClusterRootActor* InStage = Stage;
			ExpectRaise(TEXT("AddLightCardToStage"), [InStage](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), InStage);
			}, TEXT("LightCard is null"));

			ADisplayClusterLightCardActor* Card = Subsystem ? Subsystem->SpawnLightCard(Stage, MakePosition(10.0, 160.0, 0.0, FVector2D(1.0, 1.0))) : nullptr;
			ExpectRaise(TEXT("AddLightCardToStage"), [Card](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterLightCardActor*>(TEXT("LightCard"), Card);
			}, TEXT("RootActor is null"));

			ExpectRaise(TEXT("RemoveLightCardFromStage"), nullptr, TEXT("LightCard is null"));
		});
	});

	Describe("Get/SetLightCardPosition", [this]()
	{
		It("moves, spins and scales a card, in one undo step", [this]()
		{
			ADisplayClusterLightCardActor* Card = Subsystem ? Subsystem->SpawnLightCard(Stage, MakePosition(10.0, 160.0, 0.0, FVector2D(1.0, 1.0))) : nullptr;
			if (Card == nullptr)
			{
				AddError(TEXT("SpawnLightCard returned null"));
				return;
			}

			// Keeps the distance, pitch and yaw as given, so the whole position round-trips
			Card->SetAlwaysFlushToWall(false);

			const FDisplayClusterPositionalParams Before = Subsystem->GetLightCardPosition(Card);
			FDisplayClusterPositionalParams After = MakePosition(-20.0, 95.0, 30.0, FVector2D(0.5, 3.0));
			After.Pitch = 5.0;
			After.Yaw = -10.0;

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, Card, After]()
				{
					Subsystem->SetLightCardPosition(Card, After);
				},
				[this, Card, Before]()
				{
					TestTrue(TEXT("Undo restored the position"), Subsystem->GetLightCardPosition(Card) == Before);
				},
				[this, Card, After]()
				{
					TestTrue(TEXT("The card is at the new position"), Subsystem->GetLightCardPosition(Card) == After);

					const FTransform Expected = IDisplayClusterStageActor::PositionalParamsToActorTransform(After, Card->GetOrigin());
					TestTrue(TEXT("The card's stage transform matches the position"), Card->GetStageActorTransform().GetLocation().Equals(Expected.GetLocation(), 0.1));
				});

			TestTrue(TEXT("The transaction records the card"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(Card));
		});

		It("raises for UV light cards", [this]()
		{
			ADisplayClusterLightCardActor* UVCard = Subsystem ? Subsystem->SpawnLightCard(Stage, FDisplayClusterPositionalParams(), EDisplayClusterLightCardType::UVLightCard) : nullptr;
			if (UVCard == nullptr)
			{
				AddError(TEXT("SpawnLightCard returned null"));
				return;
			}

			ExpectRaise(TEXT("GetLightCardPosition"), [UVCard](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterLightCardActor*>(TEXT("LightCard"), UVCard);
			}, TEXT("is a UV light card"));

			ExpectRaise(TEXT("SetLightCardPosition"), [UVCard](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterLightCardActor*>(TEXT("LightCard"), UVCard);
			}, TEXT("is a UV light card"));
		});

		It("raises for a null card", [this]()
		{
			ExpectRaise(TEXT("GetLightCardPosition"), nullptr, TEXT("LightCard is null"));
			ExpectRaise(TEXT("SetLightCardPosition"), nullptr, TEXT("LightCard is null"));
		});
	});

	Describe("Position conversions", [this]()
	{
		It("round-trips a world location through a card position", [this]()
		{
			const USceneComponent* ViewPoint = Stage ? Stage->GetCommonViewPoint() : nullptr;
			if (Subsystem == nullptr || ViewPoint == nullptr)
			{
				AddError(TEXT("Missing the subsystem or the stage's view point"));
				return;
			}

			const FVector ViewOrigin = ViewPoint->GetComponentLocation();
			const FVector WorldLocation = ViewOrigin + FVector(300.0, 40.0, 60.0);

			const FDisplayClusterPositionalParams Position = Subsystem->WorldLocationToLightCardPosition(Stage, WorldLocation);
			TestTrue(TEXT("The card is away from the view origin"), Position.DistanceFromCenter > 1.0);

			const FTransform CardTransform = Subsystem->LightCardPositionToWorldTransform(Stage, Position);
			const FVector ExpectedDirection = (WorldLocation - ViewOrigin).GetSafeNormal();
			const FVector CardDirection = (CardTransform.GetLocation() - ViewOrigin).GetSafeNormal();
			TestTrue(TEXT("The card is in the direction of the world location"), FVector::DotProduct(ExpectedDirection, CardDirection) > 0.999);
		});

		It("maps the center of the Dome view to the stage's zenith and the center of the Perspective view to its front", [this]()
		{
			if (Subsystem == nullptr || Stage == nullptr)
			{
				AddError(TEXT("Missing the subsystem or the test stage"));
				return;
			}

			// The Light Card Editor's default dome camera looks up, with the horizon around the edge of the view
			const FDisplayClusterPositionalParams DomeCenter = Subsystem->ViewPointToLightCardPosition(Stage, EDisplayClusterLightCardEditorProjection::Dome, FVector2D(0.5, 0.5));
			TestTrue(FString::Printf(TEXT("The dome center is overhead (latitude %f)"), DomeCenter.Latitude), DomeCenter.Latitude > 80.0);

			// Its default perspective camera looks along the stage's forward axis, which is longitude 180
			const FDisplayClusterPositionalParams PerspectiveCenter = Subsystem->ViewPointToLightCardPosition(Stage, EDisplayClusterLightCardEditorProjection::Perspective, FVector2D(0.5, 0.5));
			TestTrue(FString::Printf(TEXT("The perspective center is ahead (latitude %f, longitude %f)"), PerspectiveCenter.Latitude, PerspectiveCenter.Longitude),
				FMath::Abs(PerspectiveCenter.Latitude) < 1.0 && FMath::Abs(PerspectiveCenter.Longitude - 180.0) < 1.0);
		});

		It("raises for the UV projection and points outside the view", [this]()
		{
			ADisplayClusterRootActor* InStage = Stage;
			ExpectRaise(TEXT("ViewPointToLightCardPosition"), [InStage](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), InStage);
				Params.Set<EDisplayClusterLightCardEditorProjection>(TEXT("Projection"), EDisplayClusterLightCardEditorProjection::UV);
				Params.Set<FVector2D>(TEXT("ViewPoint"), FVector2D(0.5, 0.5));
			}, TEXT("UV projection"));

			ExpectRaise(TEXT("ViewPointToLightCardPosition"), [InStage](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), InStage);
				Params.Set<EDisplayClusterLightCardEditorProjection>(TEXT("Projection"), EDisplayClusterLightCardEditorProjection::Dome);
				Params.Set<FVector2D>(TEXT("ViewPoint"), FVector2D(1.5, 0.5));
			}, TEXT("outside the view"));
		});

		It("raises when the stage has no geometry", [this]()
		{
			UnregisterScreens(Stage);
			ADisplayClusterRootActor* InStage = Stage;

			ExpectRaise(TEXT("WorldLocationToLightCardPosition"), [InStage](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), InStage);
				Params.Set<FVector>(TEXT("WorldLocation"), FVector(500.0, 0.0, 0.0));
			}, TEXT("has no stage geometry"));

			ExpectRaise(TEXT("ViewPointToLightCardPosition"), [InStage](FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), InStage);
				Params.Set<EDisplayClusterLightCardEditorProjection>(TEXT("Projection"), EDisplayClusterLightCardEditorProjection::Dome);
				Params.Set<FVector2D>(TEXT("ViewPoint"), FVector2D(0.5, 0.5));
			}, TEXT("misses the stage"));
		});

		It("raises for a null stage", [this]()
		{
			ExpectRaise(TEXT("WorldLocationToLightCardPosition"), nullptr, TEXT("RootActor is null"));
			ExpectRaise(TEXT("LightCardPositionToWorldTransform"), nullptr, TEXT("RootActor is null"));
			ExpectRaise(TEXT("ViewPointToLightCardPosition"), nullptr, TEXT("RootActor is null"));
		});
	});

	Describe("Label settings", [this]()
	{
		It("stores the settings and applies them to every card of the stage, in one undo step", [this]()
		{
			ADisplayClusterLightCardActor* CardA = Subsystem ? Subsystem->SpawnLightCard(Stage, MakePosition(10.0, 160.0, 0.0, FVector2D(1.0, 1.0))) : nullptr;
			ADisplayClusterLightCardActor* CardB = Subsystem ? Subsystem->SpawnLightCard(Stage, MakePosition(-10.0, 200.0, 0.0, FVector2D(1.0, 1.0)), EDisplayClusterLightCardType::Flag) : nullptr;
			if (CardA == nullptr || CardB == nullptr)
			{
				AddError(TEXT("SpawnLightCard returned null"));
				return;
			}

			const FDisplayClusterLightCardLabelSettings Before = Subsystem->GetLightCardLabelSettings();

			FDisplayClusterLightCardLabelSettings After;
			After.bVisible = !Before.bVisible;
			After.Scale = 2.5f;
			After.bShowInEditor = true;
			After.bShowInGame = false;

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, After]()
				{
					Subsystem->SetLightCardLabelSettings(Stage, After);
				},
				[this, Before]()
				{
					TestTrue(TEXT("Undo restored the label settings"), LabelSettingsEqual(Subsystem->GetLightCardLabelSettings(), Before));
				},
				[this, After]()
				{
					TestTrue(TEXT("The label settings are stored"), LabelSettingsEqual(Subsystem->GetLightCardLabelSettings(), After));
				});

			for (ADisplayClusterLightCardActor* Card : { CardA, CardB })
			{
				const UDisplayClusterLabelComponent* Label = Card->GetLabelComponent();
				if (Label == nullptr)
				{
					AddError(TEXT("A card has no label component"));
					continue;
				}

				TestEqual(TEXT("The card's label visibility is applied"), Label->IsVisible(), After.bVisible);
				TestEqual(TEXT("The card's label scale is applied"), Label->GetWidgetScale(), After.Scale);
				TestTrue(TEXT("The card's label flags are applied"), Label->GetLabelFlags() == EDisplayClusterLabelFlags::DisplayInEditor);
			}

			TestTrue(TEXT("The transaction records a card"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(CardA));

			// New cards take the stored settings
			ADisplayClusterLightCardActor* NewCard = Subsystem->SpawnLightCard(Stage, MakePosition(0.0, 180.0, 0.0, FVector2D(1.0, 1.0)));
			const UDisplayClusterLabelComponent* NewLabel = NewCard ? NewCard->GetLabelComponent() : nullptr;
			if (NewLabel == nullptr)
			{
				AddError(TEXT("The new card has no label component"));
				return;
			}

			TestEqual(TEXT("A new card's label scale follows the settings"), NewLabel->GetWidgetScale(), After.Scale);
			TestTrue(TEXT("A new card's label flags follow the settings"), NewLabel->GetLabelFlags() == EDisplayClusterLabelFlags::DisplayInEditor);
		});

		It("raises for a scale <= 0 and a null stage", [this]()
		{
			ADisplayClusterRootActor* InStage = Stage;
			ExpectRaise(TEXT("SetLightCardLabelSettings"), [InStage](FScriptCallParams& Params)
			{
				FDisplayClusterLightCardLabelSettings Settings;
				Settings.Scale = 0.f;
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), InStage);
				Params.Set<FDisplayClusterLightCardLabelSettings>(TEXT("Settings"), Settings);
			}, TEXT("Scale must be > 0"));

			ExpectRaise(TEXT("SetLightCardLabelSettings"), nullptr, TEXT("RootActor is null"));
		});
	});
}

#endif
