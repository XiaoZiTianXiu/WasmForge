// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterScreenComponent.h"
#include "Components/DisplayClusterStageGeometryComponent.h"
#include "Components/SceneComponent.h"
#include "Containers/Ticker.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Base.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterLightCardActor.h"
#include "DisplayClusterLightCardEditorScriptTypes.h"
#include "DisplayClusterLightCardEditorSubsystem.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "LightCardTemplates/DisplayClusterLightCardTemplate.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "MaterialShared.h"
#include "Math/UnrealMathUtility.h"
#include "SceneInterface.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "StageActor/DisplayClusterPositionalParams.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Parse.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Widgets/Docking/SDockTab.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::LightCardEditorTests
{
	const TCHAR* const ProjectSettingsClassPath = TEXT("/Script/DisplayClusterLightCardEditor.DisplayClusterLightCardEditorProjectSettings");
	const TCHAR* const UserSettingsClassPath = TEXT("/Script/DisplayClusterLightCardEditor.DisplayClusterLightCardEditorSettings");
	const TCHAR* const OperatorTabName = TEXT("DisplayClusterOperatorTab");
	const FName DenyListOwner = TEXT("DisplayClusterLightCardEditorScriptSpec");

	/** Values of EDisplayClusterMeshProjectionType (a plain C++ enum the settings store as uint8) */
	constexpr uint8 ProjectionModeLinear = 0;
	constexpr uint8 ProjectionModeAzimuthal = 1;
	constexpr uint8 ProjectionModeUV = 2;

	const EDisplayClusterLightCardEditorProjection AllProjections[] =
	{
		EDisplayClusterLightCardEditorProjection::Perspective,
		EDisplayClusterLightCardEditorProjection::Dome,
		EDisplayClusterLightCardEditorProjection::UV,
		EDisplayClusterLightCardEditorProjection::OrthographicFront,
		EDisplayClusterLightCardEditorProjection::OrthographicBack,
		EDisplayClusterLightCardEditorProjection::OrthographicLeft,
		EDisplayClusterLightCardEditorProjection::OrthographicRight,
		EDisplayClusterLightCardEditorProjection::OrthographicTop,
		EDisplayClusterLightCardEditorProjection::OrthographicBottom
	};

	/** The settings class objects are private to the Light Card Editor module, so the tests reach them through reflection. */
	UObject* GetSettingsCDO(const TCHAR* ClassPath)
	{
		UClass* Class = FindObject<UClass>(nullptr, ClassPath);
		return Class ? Class->GetDefaultObject() : nullptr;
	}

	template <typename TPropertyType, typename TValue>
	TValue* GetPropertyValuePtr(UObject* Object, FName PropertyName)
	{
		TPropertyType* Property = Object ? FindFProperty<TPropertyType>(Object->GetClass(), PropertyName) : nullptr;
		return Property ? Property->template ContainerPtrToValuePtr<TValue>(Object) : nullptr;
	}

	/** Whether this process renders (not -nullrhi, not a commandlet without rendering). */
	bool CanRender()
	{
		return FApp::CanEverRender() && !FParse::Param(FCommandLine::Get(), TEXT("nullrhi"));
	}
}

BEGIN_DEFINE_SPEC(FLightCardEditorScriptSpec, "DisplayCluster.Script.LightCardEditor", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterLightCardEditorSubsystem* Subsystem = nullptr;
	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;

	/** True when World is the editor world, which AfterEach must not destroy: only the actors the test spawned in it */
	bool bStageInEditorWorld = false;

	/** Actors a test spawned in the editor world */
	TArray<TWeakObjectPtr<AActor>> EditorWorldActors;
	TArray<UDisplayClusterLightCardTemplate*> CreatedTemplates;
	TArray<FString> DeniedFolders;

	/** Per-user view settings, restored after each test */
	uint8 SavedProjectionMode = 0;
	uint8 SavedRenderViewportType = 0;
	FRotator SavedOrthographicViewRotation = FRotator::ZeroRotator;
	bool bHasSavedViewSettings = false;

	/** Creates the test asset, world and stage. Returns false (with an error) on failure. */
	bool CreateStage(bool bInEditorWorld = false);

	/** Spawns a light card in the test world at the stage's view point. */
	ADisplayClusterLightCardActor* SpawnCard(const FLinearColor& Color, double Latitude, double Longitude);

	/** A unique template path in an unsaved package under /Game (template paths must be in a writable content root). */
	FString MakeTemplatePath() const;

	/** Creates a template (and remembers it for clean-up), checking the call doesn't raise. */
	UDisplayClusterLightCardTemplate* CreateTemplate(ADisplayClusterLightCardActor* LightCard, const FString& AssetPath);

	/** Calls a subsystem function and checks it raises an error that contains ExpectedText and records no transaction. */
	void ExpectRaises(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams, const FString& ExpectedText);

	/** Calls a subsystem function, checks it doesn't raise and records no transaction, and returns the parameter block. */
	void ExpectSucceedsWithoutTransaction(DisplayClusterScriptTestUtils::FScriptCallParams& Params);

	/** Sets a projection through the script function. */
	void SetProjection(EDisplayClusterLightCardEditorProjection Projection);

	/** Reads the projection through the script function. */
	EDisplayClusterLightCardEditorProjection GetProjection();

	/** Renders the stage into RenderTarget and returns its pixels (empty on failure). */
	TArray<FLinearColor> RenderAndRead(EDisplayClusterLightCardEditorProjection Projection, UTextureRenderTarget2D* RenderTarget);

	/** Places a stage in the editor world with a light card above the horizon and a UV light card, spawned as scripts do. */
	bool CreateRenderStage();

	/** Renders the Dome and UV projections of the stage and checks both images show cards and differ. */
	void TestDomeAndUVRenders();

	/** Ticks a latent test waits on; removed by AfterEach if the test ends first */
	FTSTicker::FDelegateHandle TickerHandle;

END_DEFINE_SPEC(FLightCardEditorScriptSpec)

bool FLightCardEditorScriptSpec::CreateStage(bool bInEditorWorld)
{
	Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
	if (UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr)
	{
		// Viewports of the test asset have an empty region, which the renderer reports as an error once a stage in the editor world ticks
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : AssetConfig->Cluster->Nodes)
		{
			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : Node.Value->Viewports)
			{
				Viewport.Value->Region = FDisplayClusterConfigurationRectangle(0, 0, 1920, 1080);
			}
		}
	}

	bStageInEditorWorld = bInEditorWorld;
	World = bInEditorWorld ? (GEditor ? GEditor->GetEditorWorldContext().World() : nullptr) : DisplayClusterTestUtils::CreateWorld();
	Stage = World ? DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint) : nullptr;
	if (Stage == nullptr)
	{
		AddError(TEXT("Couldn't place the test stage"));
		return false;
	}

	if (bInEditorWorld)
	{
		EditorWorldActors.Add(Stage);
	}

	return true;
}

ADisplayClusterLightCardActor* FLightCardEditorScriptSpec::SpawnCard(const FLinearColor& Color, double Latitude, double Longitude)
{
	if (World == nullptr || Stage == nullptr)
	{
		AddError(TEXT("SpawnCard needs the test stage"));
		return nullptr;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transactional;
	ADisplayClusterLightCardActor* LightCard = World->SpawnActor<ADisplayClusterLightCardActor>(SpawnParams);
	if (LightCard == nullptr)
	{
		AddError(TEXT("Couldn't spawn a light card"));
		return nullptr;
	}

	const USceneComponent* ViewPoint = Stage->GetCommonViewPoint();
	LightCard->SetActorLocation(ViewPoint ? ViewPoint->GetComponentLocation() : Stage->GetActorLocation());
	LightCard->Color = Color;
	LightCard->SetDistanceFromCenter(150.0);
	LightCard->SetLatitude(Latitude);
	LightCard->SetLongitude(Longitude);
	LightCard->UpdateLightCardMaterialInstance();
	LightCard->UpdateStageActorTransform();
	LightCard->AddToRootActor(Stage);

	if (bStageInEditorWorld)
	{
		EditorWorldActors.Add(LightCard);
	}

	return LightCard;
}

FString FLightCardEditorScriptSpec::MakeTemplatePath() const
{
	static int32 Counter = 0;
	return FString::Printf(TEXT("/Game/DisplayClusterScriptTests/LightCardEditorScriptSpec/LCT_%d_%d"), FPlatformProcess::GetCurrentProcessId(), ++Counter);
}

UDisplayClusterLightCardTemplate* FLightCardEditorScriptSpec::CreateTemplate(ADisplayClusterLightCardActor* LightCard, const FString& AssetPath)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("CreateLightCardTemplate"));
	Params.Set<ADisplayClusterLightCardActor*>(TEXT("LightCard"), LightCard);
	Params.Set<FString>(TEXT("AssetPath"), AssetPath);
	ExpectSucceedsWithoutTransaction(Params);

	UDisplayClusterLightCardTemplate** Result = Params.Find<UDisplayClusterLightCardTemplate*>(TEXT("ReturnValue"));
	UDisplayClusterLightCardTemplate* Template = Result ? *Result : nullptr;
	if (Template != nullptr)
	{
		// Rooted like DisplayClusterTestUtils::CreateDisplayClusterAsset's assets: AfterEach cleans the templates up one by one,
		// and each clean-up collects garbage, which would otherwise free the remaining templates and their packages first
		Template->AddToRoot();
		Template->GetPackage()->AddToRoot();
		CreatedTemplates.Add(Template);
	}

	return Template;
}

void FLightCardEditorScriptSpec::ExpectRaises(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams, const FString& ExpectedText)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, FunctionName);
	if (Params.GetFunction() == nullptr)
	{
		AddError(FString::Printf(TEXT("%s is not a UFunction of the subsystem"), *FunctionName.ToString()));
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

void FLightCardEditorScriptSpec::ExpectSucceedsWithoutTransaction(DisplayClusterScriptTestUtils::FScriptCallParams& Params)
{
	if (Params.GetFunction() == nullptr)
	{
		AddError(TEXT("No subsystem function to call"));
		return;
	}

	const FString FunctionName = Params.GetFunction()->GetName();
	const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);

	TestFalse(FString::Printf(TEXT("%s didn't raise (%s)"), *FunctionName, *Error), bRaised);
	TestEqual(FString::Printf(TEXT("%s recorded no transaction (not transacted by design)"), *FunctionName), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
}

void FLightCardEditorScriptSpec::SetProjection(EDisplayClusterLightCardEditorProjection Projection)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("SetLightCardEditorProjection"));
	Params.Set<EDisplayClusterLightCardEditorProjection>(TEXT("Projection"), Projection);
	ExpectSucceedsWithoutTransaction(Params);
}

EDisplayClusterLightCardEditorProjection FLightCardEditorScriptSpec::GetProjection()
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("GetLightCardEditorProjection"));
	ExpectSucceedsWithoutTransaction(Params);

	const EDisplayClusterLightCardEditorProjection* Result = Params.Find<EDisplayClusterLightCardEditorProjection>(TEXT("ReturnValue"));
	return Result ? *Result : EDisplayClusterLightCardEditorProjection::Perspective;
}

TArray<FLinearColor> FLightCardEditorScriptSpec::RenderAndRead(EDisplayClusterLightCardEditorProjection Projection, UTextureRenderTarget2D* RenderTarget)
{
	TArray<FLinearColor> Pixels;

	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("RenderStageProjection"));
	Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), Stage);
	Params.Set<EDisplayClusterLightCardEditorProjection>(TEXT("Projection"), Projection);
	Params.Set<UTextureRenderTarget2D*>(TEXT("RenderTarget"), RenderTarget);
	ExpectSucceedsWithoutTransaction(Params);

	if (!UKismetRenderingLibrary::ReadRenderTargetRaw(Stage, RenderTarget, Pixels, false))
	{
		AddError(TEXT("Couldn't read the render target"));
		Pixels.Reset();
	}

	return Pixels;
}

bool FLightCardEditorScriptSpec::CreateRenderStage()
{
	// In the editor world, as the Light Card Editor renders it; SpawnLightCard only spawns there
	if (Subsystem == nullptr || !CreateStage(/*bInEditorWorld*/ true))
	{
		return false;
	}

	// Above the horizon, so the Dome view (centred on the zenith) shows it, placed as the Light Card Editor places cards
	FDisplayClusterPositionalParams DomeCardPosition;
	DomeCardPosition.DistanceFromCenter = 300.0;
	DomeCardPosition.Latitude = 45.0;
	DomeCardPosition.Longitude = 180.0;
	DomeCardPosition.Scale = FVector2D(3.0, 3.0);
	ADisplayClusterLightCardActor* DomeCard = Subsystem->SpawnLightCard(Stage, DomeCardPosition);
	if (DomeCard == nullptr)
	{
		AddError(TEXT("SpawnLightCard returned no card"));
		return false;
	}
	EditorWorldActors.Add(DomeCard);

	// A UV light card hides its mesh outside the Light Card Editor's preview copies, from the moment it is spawned
	ADisplayClusterLightCardActor* UVCard = Subsystem->SpawnLightCard(Stage, FDisplayClusterPositionalParams(), EDisplayClusterLightCardType::UVLightCard);
	if (UVCard == nullptr)
	{
		AddError(TEXT("SpawnLightCard returned no UV card"));
		return false;
	}
	EditorWorldActors.Add(UVCard);
	UVCard->Color = FLinearColor(0.1f, 1.f, 0.2f, 1.f);
	UVCard->UpdateLightCardMaterialInstance();

	return true;
}

void FLightCardEditorScriptSpec::TestDomeAndUVRenders()
{
	UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	if (RenderTarget == nullptr)
	{
		AddError(TEXT("Couldn't create a render target"));
		return;
	}
	RenderTarget->InitCustomFormat(256, 256, PF_FloatRGBA, true);
	RenderTarget->UpdateResourceImmediate(true);

	const TArray<FLinearColor> DomePixels = RenderAndRead(EDisplayClusterLightCardEditorProjection::Dome, RenderTarget);
	const TArray<FLinearColor> UVPixels = RenderAndRead(EDisplayClusterLightCardEditorProjection::UV, RenderTarget);
	if (DomePixels.Num() != 256 * 256 || UVPixels.Num() != DomePixels.Num())
	{
		AddError(FString::Printf(TEXT("Unexpected pixel counts: Dome %d, UV %d"), DomePixels.Num(), UVPixels.Num()));
		return;
	}

	auto CountLitPixels = [](const TArray<FLinearColor>& Pixels)
	{
		int32 NumLit = 0;
		for (const FLinearColor& Pixel : Pixels)
		{
			NumLit += (Pixel.R + Pixel.G + Pixel.B) > 0.01f ? 1 : 0;
		}
		return NumLit;
	};

	int32 NumDifferent = 0;
	for (int32 Index = 0; Index < DomePixels.Num(); ++Index)
	{
		NumDifferent += DomePixels[Index].Equals(UVPixels[Index], 0.01f) ? 0 : 1;
	}

	TestTrue(TEXT("The Dome image isn't all black"), CountLitPixels(DomePixels) > 0);
	TestTrue(TEXT("The UV image isn't all black"), CountLitPixels(UVPixels) > 0);
	TestTrue(TEXT("The Dome and UV images differ"), NumDifferent > 0);
}

void FLightCardEditorScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::LightCardEditorTests;

	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterLightCardEditorSubsystem>() : nullptr;
		if (Subsystem == nullptr)
		{
			AddError(TEXT("The Light Card Editor subsystem doesn't exist"));
		}

		UObject* UserSettings = GetSettingsCDO(UserSettingsClassPath);
		const uint8* ProjectionMode = GetPropertyValuePtr<FByteProperty, uint8>(UserSettings, TEXT("ProjectionMode"));
		const uint8* RenderViewportType = GetPropertyValuePtr<FByteProperty, uint8>(UserSettings, TEXT("RenderViewportType"));
		const FRotator* OrthographicViewRotation = GetPropertyValuePtr<FStructProperty, FRotator>(UserSettings, TEXT("OrthographicViewRotation"));
		bHasSavedViewSettings = ProjectionMode && RenderViewportType && OrthographicViewRotation;
		if (bHasSavedViewSettings)
		{
			SavedProjectionMode = *ProjectionMode;
			SavedRenderViewportType = *RenderViewportType;
			SavedOrthographicViewRotation = *OrthographicViewRotation;
		}
		else
		{
			AddError(TEXT("The Light Card Editor user settings or their view properties don't exist"));
		}
	});

	AfterEach([this]()
	{
		if (TickerHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
			TickerHandle.Reset();
		}

		DisplayClusterScriptTestUtils::ResetTransactions();

		if (bHasSavedViewSettings)
		{
			UObject* UserSettings = GetSettingsCDO(UserSettingsClassPath);
			uint8* ProjectionMode = GetPropertyValuePtr<FByteProperty, uint8>(UserSettings, TEXT("ProjectionMode"));
			uint8* RenderViewportType = GetPropertyValuePtr<FByteProperty, uint8>(UserSettings, TEXT("RenderViewportType"));
			FRotator* OrthographicViewRotation = GetPropertyValuePtr<FStructProperty, FRotator>(UserSettings, TEXT("OrthographicViewRotation"));
			if (UserSettings && ProjectionMode && RenderViewportType && OrthographicViewRotation)
			{
				*ProjectionMode = SavedProjectionMode;
				*RenderViewportType = SavedRenderViewportType;
				*OrthographicViewRotation = SavedOrthographicViewRotation;
				UserSettings->SaveConfig();
			}
			bHasSavedViewSettings = false;
		}

		if (FAssetToolsModule::IsModuleLoaded())
		{
			for (const FString& DeniedFolder : DeniedFolders)
			{
				FAssetToolsModule::GetModule().Get().GetWritableFolderPermissionList()->RemoveDenyListItem(DenyListOwner, *DeniedFolder);
			}
		}
		DeniedFolders.Reset();

		for (UDisplayClusterLightCardTemplate* Template : CreatedTemplates)
		{
			if (Template)
			{
				FAssetRegistryModule::AssetDeleted(Template);
				Template->ClearFlags(RF_Public | RF_Standalone);
				DisplayClusterTestUtils::CleanUpAssetAndPackage(Template);
			}
		}
		CreatedTemplates.Reset();

		for (const TWeakObjectPtr<AActor>& EditorWorldActor : EditorWorldActors)
		{
			if (AActor* Actor = EditorWorldActor.Get())
			{
				Actor->Destroy();
			}
		}
		EditorWorldActors.Reset();

		if (World && !bStageInEditorWorld)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
		}
		World = nullptr;
		Stage = nullptr;
		bStageInEditorWorld = false;

		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}

		Subsystem = nullptr;
	});

	Describe("Templates", [this]()
	{
		It("creates a template that copies the light card, and spawns from it", [this]()
		{
			if (Subsystem == nullptr || !CreateStage())
			{
				return;
			}

			const FLinearColor CardColor(0.9f, 0.1f, 0.2f, 1.0f);
			ADisplayClusterLightCardActor* LightCard = SpawnCard(CardColor, 10.0, 170.0);
			if (LightCard == nullptr)
			{
				return;
			}
			LightCard->SetIsLightCardFlag(true);

			const FString AssetPath = MakeTemplatePath();
			UDisplayClusterLightCardTemplate* Template = CreateTemplate(LightCard, AssetPath);
			if (Template == nullptr || Template->LightCardActor == nullptr)
			{
				AddError(TEXT("CreateLightCardTemplate returned no template, or a template without a light card"));
				return;
			}

			TestEqual(TEXT("The template's package is the asset path"), Template->GetPackage()->GetName(), AssetPath);
			TestTrue(TEXT("The template is an asset"), Template->HasAllFlags(RF_Public | RF_Standalone));
			TestTrue(TEXT("The template's package is dirty"), Template->GetPackage()->IsDirty());
			TestTrue(TEXT("The template's card is a copy, not the card"), Template->LightCardActor.Get() != LightCard);
			TestTrue(TEXT("The template copies the card's color"), Template->LightCardActor->Color.Equals(CardColor));
			TestTrue(TEXT("The template copies the card's flag setting"), Template->LightCardActor->IsLightCardFlag());

			// SpawnLightCard starts from the template
			DisplayClusterScriptTestUtils::FScriptCallParams SpawnParams(Subsystem, TEXT("SpawnLightCard"));
			SpawnParams.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), Stage);
			SpawnParams.Set<EDisplayClusterLightCardType>(TEXT("Type"), EDisplayClusterLightCardType::LightCard);
			SpawnParams.Set<UDisplayClusterLightCardTemplate*>(TEXT("Template"), Template);
			FString SpawnError;
			if (DisplayClusterScriptTestUtils::CallAndCaptureScriptError(SpawnParams, SpawnError) && SpawnError.Contains(TEXT("not implemented")))
			{
				AddWarning(TEXT("SpawnLightCard isn't implemented; skipped spawning from the template"));
				return;
			}

			ADisplayClusterLightCardActor** Spawned = SpawnParams.Find<ADisplayClusterLightCardActor*>(TEXT("ReturnValue"));
			ADisplayClusterLightCardActor* SpawnedCard = Spawned ? *Spawned : nullptr;
			if (SpawnedCard == nullptr)
			{
				AddError(FString::Printf(TEXT("SpawnLightCard from the template failed: %s"), *SpawnError));
				return;
			}
			TestTrue(TEXT("A card spawned from the template has the template's color"), SpawnedCard->Color.Equals(CardColor));
		});

		It("lists templates and filters favorites", [this]()
		{
			if (Subsystem == nullptr || !CreateStage())
			{
				return;
			}

			ADisplayClusterLightCardActor* LightCard = SpawnCard(FLinearColor::White, 0.0, 180.0);
			UDisplayClusterLightCardTemplate* Template = LightCard ? CreateTemplate(LightCard, MakeTemplatePath()) : nullptr;
			if (Template == nullptr)
			{
				AddError(TEXT("Couldn't create a template"));
				return;
			}

			auto ListTemplates = [this](bool bFavoritesOnly)
			{
				DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("GetLightCardTemplates"));
				Params.Set<bool>(TEXT("bFavoritesOnly"), bFavoritesOnly);
				ExpectSucceedsWithoutTransaction(Params);
				const TArray<UDisplayClusterLightCardTemplate*>* Result = Params.Find<TArray<UDisplayClusterLightCardTemplate*>>(TEXT("ReturnValue"));
				return Result ? *Result : TArray<UDisplayClusterLightCardTemplate*>();
			};

			auto SetFavorite = [this, Template](bool bFavorite)
			{
				DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("SetLightCardTemplateFavorite"));
				Params.Set<UDisplayClusterLightCardTemplate*>(TEXT("Template"), Template);
				Params.Set<bool>(TEXT("bFavorite"), bFavorite);
				ExpectSucceedsWithoutTransaction(Params);
			};

			auto IsFavorite = [this, Template]()
			{
				DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("IsLightCardTemplateFavorite"));
				Params.Set<UDisplayClusterLightCardTemplate*>(TEXT("Template"), Template);
				ExpectSucceedsWithoutTransaction(Params);
				const bool* Result = Params.Find<bool>(TEXT("ReturnValue"));
				return Result != nullptr && *Result;
			};

			TestTrue(TEXT("Every template is listed"), ListTemplates(false).Contains(Template));

			SetFavorite(false);
			TestFalse(TEXT("The template isn't a favorite"), IsFavorite());
			TestFalse(TEXT("A template that isn't a favorite isn't listed with favorites only"), ListTemplates(true).Contains(Template));

			SetFavorite(true);
			TestTrue(TEXT("The template is a favorite"), IsFavorite());
			TestTrue(TEXT("The template's favorite flag is set"), Template->bIsFavorite);
			TestTrue(TEXT("A favorite is listed with favorites only"), ListTemplates(true).Contains(Template));
			TestTrue(TEXT("A favorite is listed with every template"), ListTemplates(false).Contains(Template));

			SetFavorite(false);
			TestFalse(TEXT("The favorite is cleared"), IsFavorite());
			TestFalse(TEXT("A cleared favorite isn't listed with favorites only"), ListTemplates(true).Contains(Template));
		});

		It("raises for a null card, an invalid path, an existing asset and a folder that isn't writable", [this]()
		{
			if (Subsystem == nullptr || !CreateStage())
			{
				return;
			}

			ADisplayClusterLightCardActor* LightCard = SpawnCard(FLinearColor::White, 0.0, 180.0);
			if (LightCard == nullptr)
			{
				return;
			}

			ExpectRaises(TEXT("CreateLightCardTemplate"), [this](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<FString>(TEXT("AssetPath"), MakeTemplatePath());
			}, TEXT("LightCard is null"));

			for (const TCHAR* InvalidPath : { TEXT(""), TEXT("NoLeadingSlash/Template"), TEXT("/Game/Has Space/Template"), TEXT("/NotAMountPoint/Template") })
			{
				ExpectRaises(TEXT("CreateLightCardTemplate"), [LightCard, InvalidPath](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
				{
					Params.Set<ADisplayClusterLightCardActor*>(TEXT("LightCard"), LightCard);
					Params.Set<FString>(TEXT("AssetPath"), InvalidPath);
				}, TEXT("is not a valid asset path"));
			}

			const FString ExistingPath = MakeTemplatePath();
			if (CreateTemplate(LightCard, ExistingPath) == nullptr)
			{
				AddError(TEXT("Couldn't create the first template"));
				return;
			}
			ExpectRaises(TEXT("CreateLightCardTemplate"), [LightCard, ExistingPath](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterLightCardActor*>(TEXT("LightCard"), LightCard);
				Params.Set<FString>(TEXT("AssetPath"), ExistingPath);
			}, TEXT("already exists"));

			const FString DeniedFolder = FString::Printf(TEXT("/Game/DisplayClusterScriptTests/LightCardEditorScriptSpecReadOnly_%d"), FPlatformProcess::GetCurrentProcessId());
			FAssetToolsModule::GetModule().Get().GetWritableFolderPermissionList()->AddDenyListItem(DenyListOwner, *DeniedFolder);
			DeniedFolders.Add(DeniedFolder);
			const FString DeniedPath = DeniedFolder + TEXT("/Template");
			ExpectRaises(TEXT("CreateLightCardTemplate"), [LightCard, DeniedPath](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterLightCardActor*>(TEXT("LightCard"), LightCard);
				Params.Set<FString>(TEXT("AssetPath"), DeniedPath);
			}, TEXT("is not writable"));
			TestNull(TEXT("Nothing was created in the folder that isn't writable"), FindObject<UObject>(nullptr, *(DeniedPath + TEXT(".Template"))));
		});

		It("raises for a null template in Is/SetLightCardTemplateFavorite", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			ExpectRaises(TEXT("IsLightCardTemplateFavorite"), nullptr, TEXT("Template is null"));
			ExpectRaises(TEXT("SetLightCardTemplateFavorite"), [](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<bool>(TEXT("bFavorite"), true);
			}, TEXT("Template is null"));
		});
	});

	Describe("Settings", [this]()
	{
		It("saves project settings edited outside the settings UI to the default config file", [this]()
		{
			UObject* ProjectSettings = GetSettingsCDO(ProjectSettingsClassPath);
			FFloatProperty* ScaleProperty = ProjectSettings ? FindFProperty<FFloatProperty>(ProjectSettings->GetClass(), TEXT("LightCardLabelScale")) : nullptr;
			if (ProjectSettings == nullptr || ScaleProperty == nullptr)
			{
				AddError(TEXT("The Light Card Editor project settings or LightCardLabelScale don't exist"));
				return;
			}

			TestTrue(TEXT("The project settings class is BlueprintType (visible to Python)"), ProjectSettings->GetClass()->HasMetaData(TEXT("BlueprintType")));

			const FString ConfigFile = ProjectSettings->GetDefaultConfigFilename();
			if (IFileManager::Get().FileExists(*ConfigFile) && IFileManager::Get().IsReadOnly(*ConfigFile))
			{
				AddInfo(FString::Printf(TEXT("%s is read-only; skipped the persistence check"), *ConfigFile));
				return;
			}

			float* Scale = ScaleProperty->ContainerPtrToValuePtr<float>(ProjectSettings);
			if (Scale == nullptr)
			{
				AddError(TEXT("LightCardLabelScale has no value"));
				return;
			}

			// What edit_property does
			auto EditScale = [ProjectSettings, ScaleProperty, Scale](float NewScale)
			{
				ProjectSettings->PreEditChange(ScaleProperty);
				*Scale = NewScale;
				FPropertyChangedEvent ChangedEvent(ScaleProperty, EPropertyChangeType::ValueSet);
				ProjectSettings->PostEditChangeProperty(ChangedEvent);
			};

			const float OriginalScale = *Scale;
			const float NewScale = OriginalScale == 1.75f ? 1.25f : 1.75f;
			const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

			EditScale(NewScale);

			FString ConfigText;
			TestTrue(TEXT("The default config file exists"), FFileHelper::LoadFileToString(ConfigText, *ConfigFile));
			const FString ExpectedEntry = FString::Printf(TEXT("LightCardLabelScale=%s"), *FString::SanitizeFloat(NewScale));
			TestTrue(FString::Printf(TEXT("%s contains %s"), *ConfigFile, *ExpectedEntry), ConfigText.Contains(ExpectedEntry));
			TestEqual(TEXT("Saving recorded no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);

			EditScale(OriginalScale);
		});

		It("saves user settings edited outside the settings UI to the user config", [this]()
		{
			UObject* UserSettings = GetSettingsCDO(UserSettingsClassPath);
			FFloatProperty* IconScaleProperty = UserSettings ? FindFProperty<FFloatProperty>(UserSettings->GetClass(), TEXT("IconScale")) : nullptr;
			float* IconScale = (UserSettings && IconScaleProperty) ? IconScaleProperty->ContainerPtrToValuePtr<float>(UserSettings) : nullptr;
			if (UserSettings == nullptr || IconScale == nullptr || GConfig == nullptr)
			{
				AddError(TEXT("The Light Card Editor user settings or IconScale don't exist"));
				return;
			}

			auto EditIconScale = [UserSettings, IconScaleProperty, IconScale](float NewValue)
			{
				UserSettings->PreEditChange(IconScaleProperty);
				*IconScale = NewValue;
				FPropertyChangedEvent ChangedEvent(IconScaleProperty, EPropertyChangeType::ValueSet);
				UserSettings->PostEditChangeProperty(ChangedEvent);
			};

			const float OriginalIconScale = *IconScale;
			const float NewIconScale = OriginalIconScale == 0.75f ? 0.25f : 0.75f;
			EditIconScale(NewIconScale);

			float SavedIconScale = 0.f;
			TestTrue(TEXT("IconScale is in the user config"), GConfig->GetFloat(UserSettingsClassPath, TEXT("IconScale"), SavedIconScale, UserSettings->GetClass()->GetConfigName()));
			TestEqual(TEXT("The user config has the new IconScale"), SavedIconScale, NewIconScale);

			EditIconScale(OriginalIconScale);
		});
	});

	Describe("View projection", [this]()
	{
		It("round-trips every projection through the user settings", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			UObject* UserSettings = GetSettingsCDO(UserSettingsClassPath);
			const uint8* ProjectionMode = GetPropertyValuePtr<FByteProperty, uint8>(UserSettings, TEXT("ProjectionMode"));
			if (ProjectionMode == nullptr)
			{
				AddError(TEXT("The user settings have no ProjectionMode"));
				return;
			}

			for (const EDisplayClusterLightCardEditorProjection Projection : AllProjections)
			{
				SetProjection(Projection);
				TestTrue(FString::Printf(TEXT("Projection %d round-trips"), static_cast<int32>(Projection)), GetProjection() == Projection);

				const uint8 ExpectedMode = Projection == EDisplayClusterLightCardEditorProjection::Dome ? ProjectionModeAzimuthal
					: Projection == EDisplayClusterLightCardEditorProjection::UV ? ProjectionModeUV
					: ProjectionModeLinear;
				TestEqual(FString::Printf(TEXT("Projection %d is saved as the user's projection mode"), static_cast<int32>(Projection)), static_cast<int32>(*ProjectionMode), static_cast<int32>(ExpectedMode));
			}
		});

		It("returns Perspective for unknown stored settings when no editor is open", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			UObject* UserSettings = GetSettingsCDO(UserSettingsClassPath);
			uint8* ProjectionMode = GetPropertyValuePtr<FByteProperty, uint8>(UserSettings, TEXT("ProjectionMode"));
			if (ProjectionMode == nullptr)
			{
				AddError(TEXT("The user settings have no ProjectionMode"));
				return;
			}

			SetProjection(EDisplayClusterLightCardEditorProjection::OrthographicFront);
			*ProjectionMode = 200;

			const EDisplayClusterLightCardEditorProjection Projection = GetProjection();
			if (Projection == EDisplayClusterLightCardEditorProjection::OrthographicFront)
			{
				AddInfo(TEXT("A Light Card Editor is open (its live view is returned); skipped the unknown-settings check"));
				return;
			}
			TestTrue(TEXT("Unknown stored settings read as Perspective"), Projection == EDisplayClusterLightCardEditorProjection::Perspective);
		});

		It("applies the projection to an open Light Card Editor", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			if (!CanRender() || !FSlateApplication::IsInitialized())
			{
				AddInfo(TEXT("No rendering or Slate (-nullrhi or a commandlet); skipped the open-editor check"));
				return;
			}

			const FTabId OperatorTabId = FTabId(FName(OperatorTabName));
			const bool bWasOpen = FGlobalTabmanager::Get()->FindExistingLiveTab(OperatorTabId).IsValid();
			TSharedPtr<SDockTab> OperatorTab = FGlobalTabmanager::Get()->TryInvokeTab(OperatorTabId);
			if (!OperatorTab.IsValid())
			{
				AddWarning(TEXT("Couldn't open the In-Camera VFX panel; skipped the open-editor check"));
				return;
			}

			UObject* UserSettings = GetSettingsCDO(UserSettingsClassPath);
			uint8* ProjectionMode = GetPropertyValuePtr<FByteProperty, uint8>(UserSettings, TEXT("ProjectionMode"));
			if (ProjectionMode != nullptr)
			{
				for (const EDisplayClusterLightCardEditorProjection Projection : { EDisplayClusterLightCardEditorProjection::OrthographicFront,
					EDisplayClusterLightCardEditorProjection::UV, EDisplayClusterLightCardEditorProjection::Dome, EDisplayClusterLightCardEditorProjection::OrthographicLeft })
				{
					SetProjection(Projection);

					// Change the stored settings behind the editor's back: the result must then come from the open viewport
					const uint8 OtherMode = Projection == EDisplayClusterLightCardEditorProjection::Dome ? ProjectionModeLinear : ProjectionModeAzimuthal;
					*ProjectionMode = OtherMode;

					TestTrue(FString::Printf(TEXT("The open editor's viewport shows projection %d"), static_cast<int32>(Projection)), GetProjection() == Projection);
				}
			}
			else
			{
				AddError(TEXT("The user settings have no ProjectionMode"));
			}

			if (!bWasOpen)
			{
				OperatorTab->RequestCloseTab();
			}
		});

		It("raises for a value that isn't a projection", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			ExpectRaises(TEXT("SetLightCardEditorProjection"), [](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<EDisplayClusterLightCardEditorProjection>(TEXT("Projection"), static_cast<EDisplayClusterLightCardEditorProjection>(200));
			}, TEXT("is not a projection"));
		});
	});

	Describe("RenderStageProjection", [this]()
	{
		It("renders non-black, different Dome and UV images of light cards spawned in the same call", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			if (!CanRender())
			{
				AddInfo(TEXT("No rendering (-nullrhi); skipped the render check"));
				return;
			}

			if (CreateRenderStage())
			{
				TestDomeAndUVRenders();
			}
		});

		LatentIt("renders non-black, different Dome and UV images of light cards that have ticked", FTimespan::FromSeconds(30), [this](const FDoneDelegate& Done)
		{
			if (Subsystem == nullptr || !CanRender())
			{
				if (Subsystem != nullptr)
				{
					AddInfo(TEXT("No rendering (-nullrhi); skipped the render check"));
				}
				Done.Execute();
				return;
			}

			if (!CreateRenderStage())
			{
				Done.Execute();
				return;
			}

			// Two frames, so the editor ticks the cards (which hides the UV card's mesh again) before the render
			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done, NumTicks = MakeShared<int32>(0)](float)
			{
				if (++(*NumTicks) < 3)
				{
					return true;
				}

				TestDomeAndUVRenders();
				TickerHandle.Reset();
				Done.Execute();
				return false;
			}));
		});

		It("raises for a null stage or render target, a zero-size render target and a value that isn't a projection", [this]()
		{
			if (Subsystem == nullptr || !CreateStage())
			{
				return;
			}

			UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
			UTextureRenderTarget2D* EmptyRenderTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
			if (RenderTarget == nullptr || EmptyRenderTarget == nullptr)
			{
				AddError(TEXT("Couldn't create the render targets"));
				return;
			}
			RenderTarget->InitCustomFormat(16, 16, PF_FloatRGBA, true);
			EmptyRenderTarget->SizeX = 0;
			EmptyRenderTarget->SizeY = 0;

			ADisplayClusterRootActor* TestStage = Stage;
			ExpectRaises(TEXT("RenderStageProjection"), [RenderTarget](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<UTextureRenderTarget2D*>(TEXT("RenderTarget"), RenderTarget);
			}, TEXT("RootActor is null"));

			ExpectRaises(TEXT("RenderStageProjection"), [TestStage](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), TestStage);
			}, TEXT("RenderTarget is null"));

			ExpectRaises(TEXT("RenderStageProjection"), [TestStage, EmptyRenderTarget](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), TestStage);
				Params.Set<UTextureRenderTarget2D*>(TEXT("RenderTarget"), EmptyRenderTarget);
			}, TEXT("zero size"));

			ExpectRaises(TEXT("RenderStageProjection"), [TestStage, RenderTarget](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), TestStage);
				Params.Set<EDisplayClusterLightCardEditorProjection>(TEXT("Projection"), static_cast<EDisplayClusterLightCardEditorProjection>(200));
				Params.Set<UTextureRenderTarget2D*>(TEXT("RenderTarget"), RenderTarget);
			}, TEXT("is not a projection"));
		});
	});

	Describe("Stage geometry map", [this]()
	{
		LatentIt("places cards flush on the stage's screen the first time the stage geometry map is drawn", FTimespan::FromSeconds(60), [this](const FDoneDelegate& Done)
		{
			if (Subsystem == nullptr || !CanRender())
			{
				if (Subsystem != nullptr)
				{
					AddInfo(TEXT("No rendering (-nullrhi); skipped the geometry map check"));
				}
				Done.Execute();
				return;
			}

			if (!CreateStage(/*bInEditorWorld*/ true) || Stage == nullptr)
			{
				Done.Execute();
				return;
			}

			// The geometry map only draws visible screens, and a placed stage's screens can start hidden
			TArray<UDisplayClusterScreenComponent*> Screens;
			Stage->GetComponents(Screens);
			if (Screens.IsEmpty() || Stage->GetStageGeometryComponent() == nullptr)
			{
				AddError(TEXT("The test stage has no screen or no stage geometry component"));
				Done.Execute();
				return;
			}

			for (UDisplayClusterScreenComponent* Screen : Screens)
			{
				Screen->SetVisibility(true);
			}

			// Wait for the screens' scene proxies, then draw the map and flush cards in four directions at once
			const TWeakObjectPtr<ADisplayClusterRootActor> WeakStage = Stage;
			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done, WeakStage, NumTicks = MakeShared<int32>(0)](float)
			{
				if (++(*NumTicks) < 3)
				{
					return true;
				}

				ADisplayClusterRootActor* LiveStage = WeakStage.Get();
				UDisplayClusterStageGeometryComponent* GeometryComponent = LiveStage ? LiveStage->GetStageGeometryComponent() : nullptr;
				UWorld* StageWorld = LiveStage ? LiveStage->GetWorld() : nullptr;
				if (LiveStage == nullptr || GeometryComponent == nullptr || StageWorld == nullptr || StageWorld->Scene == nullptr)
				{
					AddError(TEXT("The test stage is gone"));
				}
				else
				{
					// A new material with a unique constant has no compiled shaders yet, as a screen material drawn for the first time
					// in an editor session (shaders compile on demand there). The map's first draw must compile them.
					UMaterial* ScreenMaterial = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
					UMaterialExpressionConstant* UniqueConstant = NewObject<UMaterialExpressionConstant>(ScreenMaterial);
					UniqueConstant->R = FMath::FRand();
					ScreenMaterial->GetExpressionCollection().AddExpression(UniqueConstant);
					ScreenMaterial->GetEditorOnlyData()->EmissiveColor.Expression = UniqueConstant;
					ScreenMaterial->PostEditChange();

					TArray<UDisplayClusterScreenComponent*> StageScreens;
					LiveStage->GetComponents(StageScreens);
					for (UDisplayClusterScreenComponent* Screen : StageScreens)
					{
						Screen->SetMaterial(0, ScreenMaterial);
					}

					GeometryComponent->Invalidate(/*bForceImmediateRedraw*/ true);

					const FMaterialResource* MaterialResource = ScreenMaterial->GetMaterialResource(StageWorld->Scene->GetShaderPlatform());
					TestTrue(TEXT("The geometry map's first draw compiled the screen material's shaders"),
						MaterialResource != nullptr && MaterialResource->IsGameThreadShaderMapComplete());

					const float BoundingRadius = GeometryComponent->GetStageBoundingRadius();

					// An empty map leaves every card at the stage's bounding radius; a drawn map puts the one facing the screen on it
					TArray<FString> Distances;
					bool bAnyCardOnScreen = false;
					for (const double Longitude : { 0.0, 90.0, 180.0, 270.0 })
					{
						FDisplayClusterPositionalParams Position;
						Position.DistanceFromCenter = 300.0;
						Position.Longitude = Longitude;
						Position.Scale = FVector2D(0.5, 0.5);

						ADisplayClusterLightCardActor* Card = Subsystem->SpawnLightCard(LiveStage, Position);
						if (Card == nullptr)
						{
							AddError(TEXT("SpawnLightCard returned no card"));
							continue;
						}

						EditorWorldActors.Add(Card);
						Distances.Add(FString::Printf(TEXT("%.1f"), Card->DistanceFromCenter));
						bAnyCardOnScreen |= Card->DistanceFromCenter < BoundingRadius - 1.0;
					}

					TestTrue(FString::Printf(TEXT("A card facing the screen is flush with it, nearer than the bounding radius %.1f (distances: %s)"),
						BoundingRadius, *FString::Join(Distances, TEXT(", "))), bAnyCardOnScreen);
				}

				TickerHandle.Reset();
				Done.Execute();
				return false;
			}));
		});
	});

	Describe("Python", [this]()
	{
		It("exposes the Light Card Editor settings classes", [this]()
		{
			FString Result;
			bool bPythonAvailable = false;
			const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(
				TEXT("[n for n in ('DisplayClusterLightCardEditorProjectSettings', 'DisplayClusterLightCardEditorSettings') if not hasattr(__import__('unreal'), n)]"),
				Result, bPythonAvailable);
			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the settings class check"));
				return;
			}

			if (TestTrue(TEXT("The Python check ran"), bSucceeded))
			{
				TestEqual(TEXT("Both settings classes are in the unreal module"), Result, FString(TEXT("[]")));
			}
		});
	});
}

#endif
