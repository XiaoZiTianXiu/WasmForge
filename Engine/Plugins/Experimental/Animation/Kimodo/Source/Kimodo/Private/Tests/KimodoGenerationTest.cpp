// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// dante-generated-test: run_id=standalone-20260907T112115Z

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AnimGenOfflineTestFixtures.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineCharacterSource.h"
#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "LevelEditorViewport.h"
#include "Misc/FileHelper.h"
#include "UnrealClient.h"
#include "LevelSequence.h"
#include "Misc/Paths.h"
#include "UObject/SavePackage.h"
#include "UObject/Linker.h"
#include "AnimGenOfflineComponentLocator.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Components/SceneComponent.h"
#include "Components/MeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Components/SkinnedMeshComponent.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Engine/EngineTypes.h"
#include "Templates/UniquePtr.h"
#include "UObject/UnrealType.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "MovieSceneSequence.h"
#include "MovieSceneObjectBindingID.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "ScopedTransaction.h"
#include "Editor.h"
#include "Tests/AutomationCommon.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "GameFramework/Actor.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Channels/MovieSceneChannelData.h"
#include "Engine/SkeletalMesh.h"
#include "ISequencer.h"
#include "KimodoPoseGenerator.h"
#include "KimodoPoseGeneratorEditor.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MovieScene.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "String/LexFromString.h"
#include "ReferenceSkeleton.h"
#include "AnimGenOfflineFootContactData.h"

namespace UE::Kimodo::Tests
{
	static bool ConfigureKellanConstructionScript(FAutomationTestBase& Test, UBlueprint& Blueprint)
	{
		UEdGraph* Graph = FBlueprintEditorUtils::FindUserConstructionScript(&Blueprint);
		if (!Graph)
		{
			Test.AddError(TEXT("The assembled character requires a construction graph."));
			return false;
		}
		const UEdGraphSchema_K2* Schema = Cast<UEdGraphSchema_K2>(Graph->GetSchema());
		UK2Node_FunctionEntry* Entry = nullptr;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			Entry = Cast<UK2Node_FunctionEntry>(Node);
			if (Entry)
			{
				break;
			}
		}
		UFunction* LeaderFunction = USkinnedMeshComponent::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(USkinnedMeshComponent, SetLeaderPoseComponent));
		UFunction* MaterialFunction = UMeshComponent::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UMeshComponent, CreateDynamicMaterialInstance));
		if (!Schema || !Entry || !LeaderFunction || !MaterialFunction)
		{
			Test.AddError(TEXT("The assembled character construction functions could not be resolved."));
			return false;
		}
		UK2Node_VariableGet* BodyGetter = NewObject<UK2Node_VariableGet>(Graph);
		BodyGetter->VariableReference.SetSelfMember("Body");
		Graph->AddNode(BodyGetter, false, false);
		BodyGetter->CreateNewGuid();
		BodyGetter->AllocateDefaultPins();
		UK2Node_VariableGet* FaceGetter = NewObject<UK2Node_VariableGet>(Graph);
		FaceGetter->VariableReference.SetSelfMember("Face");
		Graph->AddNode(FaceGetter, false, false);
		FaceGetter->CreateNewGuid();
		FaceGetter->AllocateDefaultPins();
		UK2Node_CallFunction* LeaderCall = NewObject<UK2Node_CallFunction>(Graph);
		LeaderCall->SetFromFunction(LeaderFunction);
		Graph->AddNode(LeaderCall, false, false);
		LeaderCall->CreateNewGuid();
		LeaderCall->AllocateDefaultPins();
		UK2Node_CallFunction* MaterialCall = NewObject<UK2Node_CallFunction>(Graph);
		MaterialCall->SetFromFunction(MaterialFunction);
		Graph->AddNode(MaterialCall, false, false);
		MaterialCall->CreateNewGuid();
		MaterialCall->AllocateDefaultPins();
		UEdGraphPin* EntryThen = Entry->FindPin(UEdGraphSchema_K2::PN_Then);
		UEdGraphPin* LeaderExecute = LeaderCall->FindPin(UEdGraphSchema_K2::PN_Execute);
		UEdGraphPin* LeaderThen = LeaderCall->FindPin(UEdGraphSchema_K2::PN_Then);
		UEdGraphPin* LeaderSelf = LeaderCall->FindPin(UEdGraphSchema_K2::PN_Self);
		UEdGraphPin* LeaderBody = LeaderCall->FindPin(FName("NewLeaderBoneComponent"));
		UEdGraphPin* MaterialExecute = MaterialCall->FindPin(UEdGraphSchema_K2::PN_Execute);
		UEdGraphPin* MaterialSelf = MaterialCall->FindPin(UEdGraphSchema_K2::PN_Self);
		UEdGraphPin* BodyValue = BodyGetter->GetValuePin();
		UEdGraphPin* FaceValue = FaceGetter->GetValuePin();
		if (!EntryThen || !LeaderExecute || !LeaderThen || !LeaderSelf || !LeaderBody ||
			!MaterialExecute || !MaterialSelf || !BodyValue || !FaceValue)
		{
			Test.AddError(TEXT("The assembled character construction pins could not be resolved."));
			return false;
		}
		EntryThen->BreakAllPinLinks();
		if (!Schema->TryCreateConnection(EntryThen, LeaderExecute) ||
			!Schema->TryCreateConnection(FaceValue, LeaderSelf) ||
			!Schema->TryCreateConnection(BodyValue, LeaderBody) ||
			!Schema->TryCreateConnection(LeaderThen, MaterialExecute) ||
			!Schema->TryCreateConnection(BodyValue, MaterialSelf))
		{
			Test.AddError(TEXT("The assembled character construction graph could not be connected."));
			return false;
		}
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
		FKismetEditorUtilities::CompileBlueprint(&Blueprint);
		if (!Blueprint.GeneratedClass || Blueprint.Status == BS_Error)
		{
			Test.AddError(TEXT("The assembled character construction graph did not compile."));
			return false;
		}
		return true;
	}

	static bool CreateAssembledCharacterBlueprint(FAutomationTestBase& Test,
		TStrongObjectPtr<UBlueprint>& BlueprintStorage)
	{
		USkeletalMesh* BodyMesh = LoadObject<USkeletalMesh>(nullptr,
			TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Meshes/SKM_Manny.SKM_Manny"));
		USkeletalMesh* FaceMesh = LoadObject<USkeletalMesh>(nullptr,
			TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Meshes/SKM_Quinn.SKM_Quinn"));
		if (!BodyMesh || !FaceMesh)
		{
			Test.AddError(TEXT("The assembled character requires the plugin Manny and Quinn meshes."));
			return false;
		}
		const FString PackageName = TEXT("/AnimGenOffline/Tests/AssembledCharacter_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			Test.AddError(TEXT("The assembled character package could not be created."));
			return false;
		}
		BlueprintStorage.Reset(FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), Package, "BP_AssembledCharacter", BPTYPE_Normal));
		UBlueprint* Blueprint = BlueprintStorage.Get();
		if (!Blueprint)
		{
			Test.AddError(TEXT("The assembled character Blueprint could not be created."));
			return false;
		}
		USimpleConstructionScript* ConstructionScript = Blueprint->SimpleConstructionScript;
		if (!ConstructionScript)
		{
			Test.AddError(TEXT("The assembled character requires a construction script."));
			return false;
		}
		USCS_Node* RootNode = ConstructionScript->CreateNode(USceneComponent::StaticClass(), "SceneRoot");
		USCS_Node* BodyNode = ConstructionScript->CreateNode(USkeletalMeshComponent::StaticClass(), "Body");
		USCS_Node* FaceNode = ConstructionScript->CreateNode(USkeletalMeshComponent::StaticClass(), "Face");
		USCS_Node* AttachmentNode = ConstructionScript->CreateNode(USceneComponent::StaticClass(), "KimodoAttachmentProbe");
		if (!RootNode || !BodyNode || !FaceNode || !AttachmentNode)
		{
			Test.AddError(TEXT("The assembled character component nodes could not be created."));
			return false;
		}
		USceneComponent* Root = Cast<USceneComponent>(RootNode->ComponentTemplate);
		USkeletalMeshComponent* Body = Cast<USkeletalMeshComponent>(BodyNode->ComponentTemplate);
		USkeletalMeshComponent* Face = Cast<USkeletalMeshComponent>(FaceNode->ComponentTemplate);
		USceneComponent* Attachment = Cast<USceneComponent>(AttachmentNode->ComponentTemplate);
		if (!Root || !Body || !Face || !Attachment)
		{
			Test.AddError(TEXT("The assembled character component templates could not be created."));
			return false;
		}
		Root->SetMobility(EComponentMobility::Movable);
		Body->SetSkeletalMeshAsset(BodyMesh);
		Body->SetMobility(EComponentMobility::Movable);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->SetRelativeTransform(FTransform(FRotator(0.0, -90.0, 0.0), FVector(0.0, 0.0, 25.0)));
		Face->SetSkeletalMeshAsset(FaceMesh);
		Face->SetMobility(EComponentMobility::Movable);
		Face->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Face->SetVisibility(false);
		Attachment->SetMobility(EComponentMobility::Movable);
		Attachment->SetRelativeTransform(FTransform(FQuat::Identity, FVector(3.0, 2.0, 1.0), FVector(0.25, 0.05, 0.05)));
		ConstructionScript->AddNode(RootNode);
		RootNode->AddChildNode(BodyNode);
		BodyNode->AddChildNode(FaceNode);
		BodyNode->AddChildNode(AttachmentNode);
		AttachmentNode->AttachToName = "hand_r";
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		if (!Blueprint->GeneratedClass || Blueprint->Status == BS_Error)
		{
			Test.AddError(TEXT("The assembled character Blueprint did not compile."));
			return false;
		}
		if (!ConfigureKellanConstructionScript(Test, *Blueprint))
		{
			return false;
		}
		Package->SetDirtyFlag(false);
		return true;
	}

	static bool ValidateKellanFavorite(FAutomationTestBase& Test, AActor& PreviewActor, const FAnimGenOfflineCharacterSettings& Settings)
	{
		using namespace UE::AnimGenOffline;
		UPackage* FavoritePackage = CreatePackage(*(TEXT("/Temp/KellanFavorite_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		if (!FavoritePackage)
		{
			Test.AddError(TEXT("The Kellan favorite package could not be created."));
			return false;
		}
		TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> Favorite(NewObject<UAnimGenOfflineCharacterFavoriteAsset>(
			FavoritePackage, "KellanFavorite", RF_Public | RF_Standalone));
		if (!Favorite.Get())
		{
			Test.AddError(TEXT("The Kellan favorite could not be created."));
			return false;
		}
		Favorite->Favorite.Settings = Settings;
		Favorite->Favorite.FavoriteId = "KimodoKellanFavoriteTest";
		Favorite->Favorite.Name = TEXT("Kellan");
		TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> ReopenedFavorite;
		TStrongObjectPtr<UPackage> ReopenedPackage;
		const FString SaveFilename = FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("KellanFavorite_"), TEXT(".uasset"));
		ON_SCOPE_EXIT
		{
			for (UAnimGenOfflineCharacterFavoriteAsset* Asset : {Favorite.Get(), ReopenedFavorite.Get()})
			{
				if (Asset)
				{
					FAssetRegistryModule::AssetDeleted(Asset);
					Asset->ClearFlags(RF_Public | RF_Standalone);
					Asset->GetPackage()->SetDirtyFlag(false);
				}
			}
			ReopenedFavorite.Reset();
			Favorite.Reset();
			if (UPackage* LoadedPackage = ReopenedPackage.Get())
			{
				ResetLoaders(LoadedPackage);
			}
			ReopenedPackage.Reset();
			IFileManager::Get().Delete(*SaveFilename);
		};
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		if (!Test.TestTrue(TEXT("Kellan favorite saves its Blueprint class and character settings"), UPackage::SavePackage(FavoritePackage, Favorite.Get(), *SaveFilename, SaveArgs)))
		{
			return false;
		}
		ReopenedPackage.Reset(CreatePackage(*(TEXT("/Temp/KellanFavoriteReopened_") + FGuid::NewGuid().ToString(EGuidFormats::Digits))));
		if (!ReopenedPackage.Get() || !LoadPackage(ReopenedPackage.Get(), *SaveFilename, LOAD_ForDiff))
		{
			Test.AddError(TEXT("The Kellan favorite could not be reloaded from its saved package."));
			return false;
		}
		ReopenedFavorite.Reset(FindObject<UAnimGenOfflineCharacterFavoriteAsset>(ReopenedPackage.Get(), TEXT("KellanFavorite")));
		UAnimGenOfflineCharacterFavoriteAsset* LoadedFavorite = ReopenedFavorite.Get();
		if (!LoadedFavorite || LoadedFavorite == Favorite.Get())
		{
			Test.AddError(TEXT("Kellan favorite reload must deserialize a distinct asset."));
			return false;
		}
		Test.TestTrue(TEXT("Kellan favorite settings survive save and reopen"), LoadedFavorite->Favorite.Settings == Settings);
		FAnimGenOfflinePreparedCharacter Recreated;
		if (!Recreated.Prepare(LoadedFavorite->Favorite.Settings))
		{
			Test.AddError(Recreated.GetError().ToString());
			return false;
		}
		AActor* RecreatedActor = Recreated.GetActor();
		if (!RecreatedActor)
		{
			Test.AddError(TEXT("The saved Kellan favorite did not create its Blueprint defaults."));
			return false;
		}
		USkeletalMeshComponent* PreviewMesh = Settings.MainMesh.ResolveComponent(PreviewActor);
		USkeletalMeshComponent* RecreatedMesh = LoadedFavorite->Favorite.Settings.MainMesh.ResolveComponent(*RecreatedActor);
		if (!PreviewMesh || !RecreatedMesh)
		{
			Test.AddError(TEXT("The saved Kellan favorite must resolve its selected Body component."));
			return false;
		}
		Test.TestTrue(TEXT("The saved favorite constructs a separate actor of the same Blueprint class"),
			RecreatedActor != &PreviewActor && RecreatedActor->GetClass() == PreviewActor.GetClass());
		Test.TestTrue(TEXT("The selected mesh uses the Blueprint default asset"), RecreatedMesh->GetSkeletalMeshAsset() == PreviewMesh->GetSkeletalMeshAsset());
		Test.TestTrue(TEXT("The selected mesh keeps its Blueprint default offset"), RecreatedMesh->GetRelativeTransform().Equals(PreviewMesh->GetRelativeTransform()));
		TInlineComponentArray<USkeletalMeshComponent*> Components(RecreatedActor);
		Test.TestEqual(TEXT("The saved favorite constructs both Blueprint skeletal meshes"), Components.Num(), 2);
		USkeletalMeshComponent* Face = nullptr;
		for (USkeletalMeshComponent* Component : Components)
		{
			if (Component && Component->GetFName() == "Face")
			{
				Face = Component;
				break;
			}
		}
		if (!Face)
		{
			Test.AddError(TEXT("The saved Kellan favorite must construct its Face component."));
			return false;
		}
		Test.TestTrue(TEXT("Blueprint construction connects the Face to the selected Body"), Face->LeaderPoseComponent.Get() == RecreatedMesh);
		return true;
	}

	// Auto-generate stays quiet through the live updates this turns off, since the generation manager's
	// suppression scope lives in an AnimGenOffline private header this module cannot reach.
	class FGenerationCharacter
	{
	public:
		UE::AnimGenOffline::Tests::FAnimGenOfflineTestLevelSequence Sequence;
		UE::AnimGenOffline::FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		TStrongObjectPtr<UKimodoPoseGeneratorEditor> Editor;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		bool bSavedLiveUpdates;
		TStrongObjectPtr<UBlueprint> ActorBlueprint;

		explicit FGenerationCharacter(const FString& Name)
			: Sequence(Name)
			, bSavedLiveUpdates(GetDefault<UAnimGenOfflineEditorUserState>()->IsLiveUpdateEnabled())
		{
			GetMutableDefault<UAnimGenOfflineEditorUserState>()->SetLiveUpdateEnabled(false);
		}

		~FGenerationCharacter()
		{
			Sequence.Close();
			if (GEditor)
			{
				GEditor->ResetTransaction(FText::FromString(TEXT("Kimodo generation test teardown")));
			}
			if (UBlueprint* Blueprint = ActorBlueprint.Get())
			{
				Blueprint->ClearFlags(RF_Public | RF_Standalone);
				Blueprint->GetPackage()->SetDirtyFlag(false);
				for (UClass* FixtureClass : {Blueprint->GeneratedClass.Get(), Blueprint->SkeletonGeneratedClass.Get()})
				{
					if (FixtureClass)
					{
						FixtureClass->ClearFlags(RF_Public | RF_Standalone);
					}
				}
			}
			ActorBlueprint.Reset();
			GetMutableDefault<UAnimGenOfflineEditorUserState>()->SetLiveUpdateEnabled(bSavedLiveUpdates);
		}

		void ConfigureRealGeneration()
		{
			UKimodoPoseGenerator* Generator = Editor ? Editor->GetKimodoPoseGenerator() : nullptr;
			if (!Generator)
			{
				return;
			}
			Generator->SetRandomSeed(12345);
			Generator->SetNumVariations(1);
			Generator->SetAnimDescription(TEXT("A person stands still."));
			Generator->SetQualityMode(EAnimGenOfflineQualityMode::Override);
			Generator->SetDiffusionSteps(20);
			Generator->SetPostProcessing(true);
		}

		bool Initialize(FAutomationTestBase& Test, bool bAssembledCharacter = false)
		{
			if (!Test.TestTrue(TEXT("Test sequence is open"), Sequence.IsOpen()))
			{
				return false;
			}
			const UKimodoPoseGenerator* Defaults = GetDefault<UKimodoPoseGenerator>();
			UE::AnimGenOffline::FAnimGenOfflineAddCharacterOptions Options;
			Options.PoseGeneratorClass = UKimodoPoseGenerator::StaticClass();
			Options.SkeletalMeshPath = Defaults->GetGenerationSkeletalMeshPath();
			Options.bCreateSpline = false;
			Options.bAddTransformTrack = false;
			Options.bSetupLayeredControlRig = false;
			if (bAssembledCharacter)
			{
				if (!CreateAssembledCharacterBlueprint(Test, ActorBlueprint))
				{
					return false;
				}
				UBlueprint* Blueprint = ActorBlueprint.Get();
				if (!Blueprint || !Blueprint->GeneratedClass)
				{
					Test.AddError(TEXT("The assembled character requires a compiled Blueprint class."));
					return false;
				}
				FAnimGenOfflineCharacterSettings Settings;
				Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
				Settings.ActorClassPath = FSoftClassPath(Blueprint->GeneratedClass);
				UE::AnimGenOffline::FAnimGenOfflinePreparedCharacter PreparedCharacter;
				if (!PreparedCharacter.Prepare(Settings))
				{
					Test.AddError(PreparedCharacter.GetError().ToString());
					return false;
				}
				AActor* PreviewActor = PreparedCharacter.GetActor();
				if (!PreviewActor)
				{
					Test.AddError(TEXT("Kellan preparation did not produce an actor."));
					return false;
				}
				TInlineComponentArray<USkeletalMeshComponent*> Components(PreviewActor);
				USkeletalMeshComponent* Body = nullptr;
				for (USkeletalMeshComponent* Component : Components)
				{
					if (Component && Component->GetFName() == "Body")
					{
						Body = Component;
						break;
					}
				}
				if (!Body || !Settings.MainMesh.InitializeFromComponent(*PreviewActor, *Body))
				{
					Test.AddError(TEXT("Kellan requires its reproducible Body component."));
					return false;
				}
				Settings.SkeletalMeshPath = FSoftObjectPath(Body->GetSkeletalMeshAsset());
				Settings.PoseGeneratorClass = FSoftClassPath(UKimodoPoseGenerator::StaticClass());
				Settings.RigSelection = EAnimGenOfflineRigSelection::FK;
				Settings.bCreateSpline = false;
				Settings.bAddTransformTrack = false;
				Settings.bSetupLayeredControlRig = false;
				if (!ValidateKellanFavorite(Test, *PreviewActor, Settings))
				{
					return false;
				}
				UE::AnimGenOffline::FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
				Input.PreparedActor = PreviewActor;
				Input.MainMesh = Settings.MainMesh;
				Input.CharacterSettings.InitializeAs<FAnimGenOfflineCharacterSettings>(Settings);
				UKimodoPoseGenerator* PoseGenerator = NewObject<UKimodoPoseGenerator>(GetTransientPackage());
				if (!PoseGenerator)
				{
					Test.AddError(TEXT("The assembled character requires a Kimodo generator."));
					return false;
				}
				PoseGenerator->SetFlags(RF_Transactional);
				Input.PoseGenerator = PoseGenerator;
				Input.bCreateDefaultPoseGenerator = false;
				Input.bCreateSpline = false;
				Input.bAddTransformTrack = false;
				Input.bSetupLayeredControlRig = false;
				if (!UE::AnimGenOffline::FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Creation))
				{
					Test.AddError(Input.Error.IsEmpty() ? TEXT("Kellan character creation failed.") : Input.Error.ToString());
					return false;
				}
			}
			else if (!Test.TestTrue(TEXT("Kimodo character is created"), UE::AnimGenOffline::FAnimGenOfflineMenuActions::AddCharacter(Options, Creation)))
			{
				return false;
			}
			UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			if (!Section || !Test.TestTrue(TEXT("Created character is complete"), Creation.IsValid()) ||
				!Test.TestNotNull(TEXT("Created generator section is alive"), Section))
			{
				return false;
			}
			UKimodoPoseGenerator* Generator = Cast<UKimodoPoseGenerator>(Section->GetPoseGenerator());
			if (!Generator)
			{
				Test.AddError(TEXT("Kimodo generator is unavailable"));
				return false;
			}
			Generator->SetMovementSource(EAnimGenOfflineMovementSource::GeneratedAnimation);
			Editor.Reset(UKimodoPoseGeneratorEditor::MakeInstance(GetTransientPackage()));
			Editor->SetPoseGenerator(Generator);
			Editor->Init();
			Mesh.Reset(Editor->GetGenerationSkeletalMesh());
			return Test.TestTrue(TEXT("SOMA generation mesh is available"), Mesh.IsValid());
		}
	};

	// Both offline modes must be on, so an opt-in slow test can never reach the network for its weights.
	static bool HasOfflineModelCache(FAutomationTestBase& Test)
	{
		return Test.TestTrue(TEXT("Real generation requires an offline model cache launch environment"),
			FPlatformMisc::GetEnvironmentVariable(TEXT("HF_HUB_OFFLINE")) == TEXT("1") &&
			FPlatformMisc::GetEnvironmentVariable(TEXT("TRANSFORMERS_OFFLINE")) == TEXT("1"));
	}

	// Declares the single parameter of an opt-in slow test. Without its command line flag nothing is
	// declared, so the test is never enumerated and can never report a false pass.
	static void DeclareOptInTest(const TCHAR* CommandLineFlag, const TCHAR* TestName,
		TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands)
	{
		if (!FParse::Param(FCommandLine::Get(), CommandLineFlag))
		{
			return;
		}
		OutBeautifiedNames.Add(TestName);
		OutTestCommands.Add(TestName);
	}
}

// 1. Initialize an assembled Kimodo character, which first round trips its favorite through a temporary package and verifies the recreated Body and Face, then verify its actor, generator section, and persistent preparation settings.
// 2. Resolve the Body and Face mesh components and verify the prepared Face follows the created Body.
// 3. Cleanup: the favorite file is deleted on scope exit, and the fixture closes its sequence, resets the undo history, clears the Blueprint flags and restores Live Updates.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoAssembledCharacterPreparationTest, "Animation.AnimGenOffline.Kimodo.Integration.AssembledCharacterPreparation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoAssembledCharacterPreparationTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests;
	FGenerationCharacter Character(TEXT("LS_KimodoAssembledCharacterPreparation"));
	if (!Character.Initialize(*this, true))
	{
		return false;
	}
	AActor* Actor = Character.Creation.MainActor.Get();
	UAnimGenOfflineGeneratorSection* Section = Character.Creation.GeneratorSection.Get();
	if (!Actor || !Section)
	{
		AddError(TEXT("The assembled character requires a live actor and generator section."));
		return false;
	}
	const FAnimGenOfflineCharacterSettings* Settings = Section->CharacterSettings.GetPtr<FAnimGenOfflineCharacterSettings>();
	if (!Settings)
	{
		AddError(TEXT("The assembled character requires persistent preparation settings."));
		return false;
	}
	TInlineComponentArray<USkeletalMeshComponent*> Components(Actor);
	USkeletalMeshComponent* Body = nullptr;
	USkeletalMeshComponent* Face = nullptr;
	for (USkeletalMeshComponent* Component : Components)
	{
		if (!Component)
		{
			continue;
		}
		if (Component->GetFName() == "Body")
		{
			Body = Component;
		}
		else if (Component->GetFName() == "Face")
		{
			Face = Component;
		}
	}
	if (!Body || !Face)
	{
		AddError(TEXT("The assembled character requires Body and Face components."));
		return false;
	}
	TestTrue(TEXT("The prepared Face follows the created Body"), Face->LeaderPoseComponent.Get() == Body);
	return true;
}

// 1. Trim a section with a fractional display rate and prior, empty, interior, and exclusive end prompt keys.
// 2. Gather prompts and verify the last nonempty prior prompt and interior prompt each contribute 15 model frames.
// 3. Verify empty and exclusive end keys are ignored and the total remains 30 frames.
// 4. Gather with only a before trim prompt and with a description override, verifying each takes the expected precedence.
// 5. Cleanup: the fixture closes the test sequence, resets the undo history and restores Live Updates.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoPromptBoundaryTest, "Animation.AnimGenOffline.Kimodo.Integration.TrimmedPromptBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoPromptBoundaryTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests;
	FGenerationCharacter Character(TEXT("LS_KimodoPromptBoundaries"));
	if (!Character.Initialize(*this))
	{
		return false;
	}
	UMovieScene* MovieScene = Character.Sequence.GetMovieScene();
	UAnimGenOfflineGeneratorSection* SectionPtr = Character.Creation.GeneratorSection.Get();
	if (!TestNotNull(TEXT("Test sequence has a movie scene"), MovieScene) || !MovieScene ||
		!TestNotNull(TEXT("Generator section is alive"), SectionPtr) || !SectionPtr)
	{
		return false;
	}
	MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
	MovieScene->SetDisplayRate(FFrameRate(24000, 1001));
	UAnimGenOfflineGeneratorSection& Section = *SectionPtr;
	Section.SetRange(TRange<FFrameNumber>(24000, 48000));
	UKimodoPoseGenerator* Generator = Character.Editor->GetKimodoPoseGenerator();
	if (!TestNotNull(TEXT("The character has the Kimodo generator"), Generator) || !Generator)
	{
		return false;
	}
	FMovieSceneStringChannel* ChannelPtr = Generator->GetAnimDescriptionKeys();
	if (!TestNotNull(TEXT("The generator has anim description keys"), ChannelPtr) || !ChannelPtr)
	{
		return false;
	}
	FMovieSceneStringChannel& Channel = *ChannelPtr;
	Channel.Reset();
	Channel.GetData().AddKey(0, FString(TEXT("Walk")));
	Channel.GetData().AddKey(12000, FString(TEXT("Run")));
	Channel.GetData().AddKey(20000, FString());
	Channel.GetData().AddKey(36000, FString(TEXT("Jump")));
	Channel.GetData().AddKey(48000, FString(TEXT("Outside")));
	const TSharedPtr<ISequencer> Sequencer = Character.Sequence.GetSequencer();
	if (!TestNotNull(TEXT("Sequencer is available"), Sequencer.Get()) || !Sequencer)
	{
		return false;
	}
	FAnimGenOfflineInferenceInput Input;
	if (!TestTrue(TEXT("Trimmed section gathers"), Character.Editor->GatherInputs(Section, Character.Mesh->GetRefSkeleton(), *Sequencer, Input, false)))
	{
		return false;
	}
	const TArray<FString>* Descriptions = Input.StringArrayParams.Find(TEXT("segment_descriptions"));
	const TArray<int32>* Counts = Input.IntArrayParams.Find(TEXT("segment_num_frames"));
	if (!TestNotNull(TEXT("Descriptions are present"), Descriptions) || !Descriptions || !TestNotNull(TEXT("Counts are present"), Counts) || !Counts)
	{
		return false;
	}
	TestTrue(TEXT("Prior prompt survives trimming and empty keys"), *Descriptions == TArray<FString>{ TEXT("Run"), TEXT("Jump") });
	TestTrue(TEXT("Rational model grid partitions the section"), *Counts == TArray<int32>{ 15, 15 });
	TestEqual(TEXT("The display rate does not alter the model frame count"), Input.NumFramesToGenerate, 30);

	Channel.Reset();
	Channel.GetData().AddKey(0, FString(TEXT("BeforeTrim")));
	FAnimGenOfflineInferenceInput SingleInput;
	TestTrue(TEXT("Single prior key gathers"), Character.Editor->GatherInputs(Section, Character.Mesh->GetRefSkeleton(), *Sequencer, SingleInput, true));
	TestEqual(TEXT("Single prior prompt does not become fallback text"), SingleInput.StringParams.FindRef(TEXT("description")), FString(TEXT("BeforeTrim")));
	Generator->SetAnimDescription(TEXT("Override"));
	FAnimGenOfflineInferenceInput OverrideInput;
	TestTrue(TEXT("Override gathers"), Character.Editor->GatherInputs(Section, Character.Mesh->GetRefSkeleton(), *Sequencer, OverrideInput, true));
	TestEqual(TEXT("Explicit override wins"), OverrideInput.StringParams.FindRef(TEXT("description")), FString(TEXT("Override")));
	return true;
}

// 1. Create a section starting at tick 600 with a key at 1000, then repeat with an aligned section and key at 800.
// 2. At a subframe playhead, verify target lookup snaps to relative model frame one while preserving authored and merged key identity.
// 3. Gather inputs and verify the target pose frame index is one, the Stand and Walk prompts split into one and 29 model frames, and one second gives 30 frames.
// 4. Add an effector key at another tick that snaps to the same frame and verify its own identity while the merged identity stays with Target Pose.
// 5. Cleanup: each case's fixture closes its sequence, resets the undo history and restores Live Updates.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoSectionRelativeFrameTest, "Animation.AnimGenOffline.Kimodo.Integration.SectionRelativeFrameMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoSectionRelativeFrameTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::Kimodo::Tests;
	const int32 StartTicks[] = { 600, 0 };
	const int32 KeyTicks[] = { 1000, 800 };
	for (int32 CaseIndex = 0; CaseIndex < UE_ARRAY_COUNT(StartTicks); ++CaseIndex)
	{
		FGenerationCharacter Character(FString::Printf(TEXT("LS_KimodoFrameOrigin_%d"), CaseIndex));
		if (!Character.Initialize(*this))
		{
			return false;
		}
		UMovieScene* MovieScene = Character.Sequence.GetMovieScene();
		UAnimGenOfflineGeneratorSection* SectionPtr = Character.Creation.GeneratorSection.Get();
		if (!TestNotNull(TEXT("Test sequence has a movie scene"), MovieScene) || !MovieScene ||
			!TestNotNull(TEXT("Generator section is alive"), SectionPtr) || !SectionPtr)
		{
			return false;
		}
		MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
		UAnimGenOfflineGeneratorSection& Section = *SectionPtr;
		Section.SetRange(TRange<FFrameNumber>(FFrameNumber(StartTicks[CaseIndex]), FFrameNumber(StartTicks[CaseIndex] + 24000)));
		UKimodoPoseGenerator* Generator = Character.Editor->GetKimodoPoseGenerator();
		if (!TestNotNull(TEXT("The character has the Kimodo generator"), Generator) || !Generator)
		{
			return false;
		}
		FMovieSceneStringChannel* PromptsPtr = Generator->GetAnimDescriptionKeys();
		if (!TestNotNull(TEXT("The generator has anim description keys"), PromptsPtr) || !PromptsPtr)
		{
			return false;
		}
		FMovieSceneStringChannel& Prompts = *PromptsPtr;
		Prompts.Reset();
		Prompts.GetData().AddKey(FFrameNumber(StartTicks[CaseIndex]), FString(TEXT("Stand")));
		Prompts.GetData().AddKey(FFrameNumber(KeyTicks[CaseIndex]), FString(TEXT("Walk")));
		FMovieSceneAudioTriggerChannel* PoseChannel = Generator->GetTargetPoseChannel();
		if (!TestNotNull(TEXT("Target pose channel exists"), PoseChannel) || !PoseChannel)
		{
			return false;
		}
		PoseChannel->GetData().AddKey(FFrameNumber(KeyTicks[CaseIndex]), true);
		const TSharedPtr<ISequencer> Sequencer = Character.Sequence.GetSequencer();
		if (!TestNotNull(TEXT("Sequencer is available"), Sequencer.Get()) || !Sequencer)
		{
			return false;
		}
		Sequencer->SetGlobalTime(FFrameTime(FFrameNumber(KeyTicks[CaseIndex]), 0.25f), true);
		FFrameNumber GridTick;
		TOptional<FFrameNumber> ExistingKey;
		TOptional<FFrameNumber> MergedKey;
		if (!TestTrue(TEXT("Playhead resolves against its section grid"), FindTargetPoseKeyAtPlayhead(*Sequencer, Section,
			*PoseChannel, GridTick, ExistingKey, MergedKey)))
		{
			return false;
		}
		TestEqual(TEXT("Playhead maps to model frame one"), GridTick.Value, StartTicks[CaseIndex] + 800);
		TestTrue(TEXT("Snapping keeps the authored channel key identity"), ExistingKey.IsSet() && ExistingKey.GetValue().Value == KeyTicks[CaseIndex]);
		TestTrue(TEXT("A lone channel key is its own merged identity"),
			MergedKey.IsSet() && MergedKey.GetValue().Value == KeyTicks[CaseIndex]);
		FAnimGenOfflineInferenceInput Input;
		if (!TestTrue(TEXT("Section relative inputs gather"), Character.Editor->GatherInputs(Section, Character.Mesh->GetRefSkeleton(), *Sequencer, Input, false)))
		{
			return false;
		}
		TestTrue(TEXT("Target input uses section relative model frame one"),
			Input.IntArrayParams.FindRef(TEXT("target_pose_frame_indices")) == TArray<int32>{1});
		TestTrue(TEXT("Prompt input splits at the same model frame one"),
			Input.IntArrayParams.FindRef(TEXT("segment_num_frames")) == TArray<int32>{1, 29});
		TestTrue(TEXT("Both authored prompts survive snapping"),
			Input.StringArrayParams.FindRef(TEXT("segment_descriptions")) == TArray<FString>{TEXT("Stand"), TEXT("Walk")});
		TestEqual(TEXT("One second still yields thirty model frames"), Input.NumFramesToGenerate, 30);

		// A second channel keyed at another tick on the same grid frame merges into the pose channel's
		// keyframe, so the queried channel's own key and the merged identity have to come apart here.
		FMovieSceneAudioTriggerChannel* EffectorChannel = Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand);
		if (!TestNotNull(TEXT("Left hand effector channel exists"), EffectorChannel) || !EffectorChannel)
		{
			return false;
		}
		const FFrameNumber EffectorKeyTick(KeyTicks[CaseIndex] + 100);
		EffectorChannel->GetData().AddKey(EffectorKeyTick, true);
		FFrameNumber EffectorGridTick;
		TOptional<FFrameNumber> EffectorExistingKey;
		TOptional<FFrameNumber> EffectorMergedKey;
		if (!TestTrue(TEXT("The effector query resolves against the same grid"), FindTargetPoseKeyAtPlayhead(*Sequencer, Section,
			*EffectorChannel, EffectorGridTick, EffectorExistingKey, EffectorMergedKey)))
		{
			return false;
		}
		TestEqual(TEXT("The effector key snaps onto the shared model frame one"), EffectorGridTick.Value, StartTicks[CaseIndex] + 800);
		TestTrue(TEXT("The effector query reports its own channel key"),
			EffectorExistingKey.IsSet() && EffectorExistingKey.GetValue() == EffectorKeyTick);
		TestTrue(TEXT("The merged identity stays with the target pose channel key"),
			EffectorMergedKey.IsSet() && EffectorMergedKey.GetValue().Value == KeyTicks[CaseIndex]);
	}
	return true;
}
// 1. Load the SOMA generation mesh and the case's mesh (Manny, Quinn, UEFN or UE4) and get the retarget pair from the module cache, verifying it is valid with forward and reverse retargeters.
// 2. Author three SOMA poses with a left hand effector: the reference pose at frame 0, and the pose with the upper arm turned 60 degrees at frame 15 under a translated and rotated actor transform and at frame 30 at the origin.
// 3. Forward retarget without inference and verify three frames with the character bone count, that the placed frame equals the origin frame moved by the actor transform, finite normalized rotations, and that the turned arm moves a bone beyond the root.
// 4. Reverse retarget and verify SOMA bone names, the frame index, actor transform and effector of frame 15, a round trip error of at most 10 cm per bone, and a mean error of at most 2 cm over all bones of the three poses.
// 5. Cleanup: nothing to restore, the meshes are released by TStrongObjectPtr and the pair stays in the module cache.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoSomaRetargetTest, "Animation.AnimGenOffline.Kimodo.Integration.SomaRetarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoSomaRetargetTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames.Append({ TEXT("Manny"), TEXT("Quinn"), TEXT("UEFN"), TEXT("UE4") });
	OutTestCommands.Append({
		TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Meshes/SKM_Manny.SKM_Manny"),
		TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Meshes/SKM_Quinn.SKM_Quinn"),
		TEXT("/AnimGenOffline/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin"),
		TEXT("/AnimGenOffline/Characters/UE4_Mannequin/Meshes/SKM_UE4_Mannequin.SKM_UE4_Mannequin") });
}

bool FKimodoSomaRetargetTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const UKimodoPoseGenerator* Generator = GetDefault<UKimodoPoseGenerator>();
	TStrongObjectPtr<USkeletalMesh> GenerationMesh(Cast<USkeletalMesh>(Generator->GetGenerationSkeletalMeshPath().TryLoad()));
	TStrongObjectPtr<USkeletalMesh> CharacterMesh(LoadObject<USkeletalMesh>(nullptr, *Parameters));
	if (!TestTrue(TEXT("Plugin meshes load"), GenerationMesh.IsValid() && CharacterMesh.IsValid()))
	{
		return false;
	}
	FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
	if (!TestNotNull(TEXT("Retarget cache is available"), Cache) || !Cache)
	{
		return false;
	}
	const FAnimGenOfflineRetargetPair* Pair = Cache->GetOrBuild(GenerationMesh.Get(), CharacterMesh.Get(), Generator->GetRetargetChainPatches());
	if (!TestNotNull(TEXT("SOMA retarget pair is available"), Pair) || !Pair ||
		!TestTrue(TEXT("SOMA retarget pair is characterized"), Pair->bIsValid && Pair->ForwardRetargeter && Pair->ReverseRetargeter))
	{
		return false;
	}
	const FReferenceSkeleton& RefSkeleton = GenerationMesh->GetRefSkeleton();
	FAnimGenOfflineTargetPoseData Source;
	TArray<FTransform> ComponentPose = RefSkeleton.GetRefBonePose();
	Source.BoneNames.Reserve(RefSkeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
	{
		Source.BoneNames.Add(RefSkeleton.GetBoneName(BoneIndex));
		const int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);
		if (ParentIndex != INDEX_NONE)
		{
			ComponentPose[BoneIndex] = ComponentPose[BoneIndex] * ComponentPose[ParentIndex];
		}
	}
	const int32 LeftArmIndex = RefSkeleton.FindBoneIndex(FName("LeftArm"));
	if (!TestTrue(TEXT("SOMA has the authored upper arm bone"), LeftArmIndex != INDEX_NONE))
	{
		return false;
	}
	TArray<FTransform> PosedComponentTransforms = RefSkeleton.GetRefBonePose();
	PosedComponentTransforms[LeftArmIndex].SetRotation((PosedComponentTransforms[LeftArmIndex].GetRotation() *
		FQuat(FVector::UpVector, PI / 3.0)).GetNormalized());
	for (int32 BoneIndex = 0; BoneIndex < PosedComponentTransforms.Num(); ++BoneIndex)
	{
		const int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);
		if (ParentIndex != INDEX_NONE)
		{
			PosedComponentTransforms[BoneIndex] = PosedComponentTransforms[BoneIndex] * PosedComponentTransforms[ParentIndex];
		}
	}

	// Frame 0 is the reference pose at the origin. Frames 1 and 2 share the rotated arm pose and differ only
	// in placement, so the placed solve can be checked against a real, different solve rather than against itself.
	constexpr int32 NumSourceKeyframes = 3;
	const int32 FrameIndices[NumSourceKeyframes] = { 0, 15, 30 };
	const FTransform Offset(FRotator(0.0, 37.0, 0.0), FVector(120.0, 50.0, 25.0));
	Source.PoseKeyframes.SetNum(NumSourceKeyframes);
	for (int32 KeyIndex = 0; KeyIndex < NumSourceKeyframes; ++KeyIndex)
	{
		const TArray<FTransform>& SourcePose = KeyIndex == 0 ? ComponentPose : PosedComponentTransforms;
		FAnimGenOfflineTargetPoseKeyframe& Key = Source.PoseKeyframes[KeyIndex];
		Key.FrameIndex = FrameIndices[KeyIndex];
		Key.KeyTick = FFrameNumber(FrameIndices[KeyIndex] * 800);
		Key.ActorTransform = KeyIndex == 1 ? Offset : FTransform::Identity;
		Key.bHasActorTransform = true;
		Key.Effectors = EAnimGenOfflineEffector::LeftHand;
		Key.BonePositions.Reserve(SourcePose.Num());
		Key.BoneRotations.Reserve(SourcePose.Num());
		for (const FTransform& BoneTransform : SourcePose)
		{
			const FTransform WorldTransform = BoneTransform * Key.ActorTransform;
			Key.BonePositions.Add(FVector3f(WorldTransform.GetLocation()));
			Key.BoneRotations.Add(FQuat4f(WorldTransform.GetRotation()));
		}
	}
	FAnimGenOfflineTargetPoseData Forward;
	if (!TestTrue(TEXT("Forward retarget runs"), RetargetTargetPoseData(*Pair->ForwardRetargeter, Source, Forward)) ||
		!TestEqual(TEXT("All authored frames survive"), Forward.PoseKeyframes.Num(), 3))
	{
		return false;
	}
	TestEqual(TEXT("Output uses the character skeleton"), Forward.BoneNames.Num(), CharacterMesh->GetRefSkeleton().GetNum());
	for (int32 BoneIndex = 0; BoneIndex < Forward.BoneNames.Num(); ++BoneIndex)
	{
		const FTransform AtOrigin(FQuat(Forward.PoseKeyframes[2].BoneRotations[BoneIndex]), FVector(Forward.PoseKeyframes[2].BonePositions[BoneIndex]));
		const FTransform Placed(FQuat(Forward.PoseKeyframes[1].BoneRotations[BoneIndex]), FVector(Forward.PoseKeyframes[1].BonePositions[BoneIndex]));
		TestTrue(TEXT("Retargeted world positions respect the actor transform"), Placed.GetLocation().Equals((AtOrigin * Offset).GetLocation(), 0.05));
		TestTrue(TEXT("Retargeted rotation is finite and normalized"), !Placed.ContainsNaN() && Placed.GetRotation().IsNormalized());
	}
	bool bTargetPoseChanged = false;
	for (int32 BoneIndex = 1; BoneIndex < Forward.BoneNames.Num(); ++BoneIndex)
	{
		bTargetPoseChanged |= !Forward.PoseKeyframes[2].BonePositions[BoneIndex].Equals(
			Forward.PoseKeyframes[0].BonePositions[BoneIndex], 1.0f);
	}
	TestTrue(TEXT("Authored upper arm motion changes the target pose beyond its root"), bTargetPoseChanged);
	FAnimGenOfflineTargetPoseData Reverse;
	if (TestTrue(TEXT("Reverse retarget runs"), RetargetTargetPoseData(*Pair->ReverseRetargeter, Forward, Reverse)))
	{
		TestTrue(TEXT("Reverse constraints return to SOMA bone names"), Reverse.BoneNames == Source.BoneNames);
		if (TestEqual(TEXT("Reverse retains all constraint frames"), Reverse.PoseKeyframes.Num(), 3))
		{
			TestEqual(TEXT("Reverse retains the authored frame index"), Reverse.PoseKeyframes[1].FrameIndex, 15);
			TestTrue(TEXT("Reverse retains the actor placement"), Reverse.PoseKeyframes[1].ActorTransform.Equals(Offset));
			TestTrue(TEXT("Reverse retains effector semantics"), Reverse.PoseKeyframes[1].Effectors == EAnimGenOfflineEffector::LeftHand);

			// A retarget round trip is lossy, so the per-bone cap absorbs the limb IK while the mean stays
			// tight enough that a dropped rotation or a lost placement cannot pass as retarget noise.
			constexpr float MaxRoundTripErrorCentimeters = 10.0f;
			constexpr float MeanRoundTripErrorCentimeters = 2.0f;
			float WorstError = 0.0f;
			float TotalError = 0.0f;
			int32 NumComparedBones = 0;
			FName WorstBoneName;
			for (int32 KeyIndex = 0; KeyIndex < Reverse.PoseKeyframes.Num(); ++KeyIndex)
			{
				const FAnimGenOfflineTargetPoseKeyframe& RoundTripKey = Reverse.PoseKeyframes[KeyIndex];
				const FAnimGenOfflineTargetPoseKeyframe& SourceKey = Source.PoseKeyframes[KeyIndex];
				if (!TestEqual(TEXT("Round trip keeps the authored bone count"), RoundTripKey.BonePositions.Num(), SourceKey.BonePositions.Num()))
				{
					break;
				}
				for (int32 BoneIndex = 0; BoneIndex < RoundTripKey.BonePositions.Num(); ++BoneIndex)
				{
					const float Error = FVector3f::Distance(RoundTripKey.BonePositions[BoneIndex], SourceKey.BonePositions[BoneIndex]);
					TotalError += Error;
					++NumComparedBones;
					if (Error > WorstError)
					{
						WorstError = Error;
						WorstBoneName = Source.BoneNames.IsValidIndex(BoneIndex) ? Source.BoneNames[BoneIndex] : NAME_None;
					}
				}
			}
			if (TestTrue(TEXT("Round trip compared the authored bones"), NumComparedBones > 0))
			{
				if (WorstError > MaxRoundTripErrorCentimeters)
				{
					AddError(FString::Printf(TEXT("Reverse retarget moved bone '%s' %.3f cm off its authored SOMA position."),
						*WorstBoneName.ToString(), WorstError));
				}
				TestTrue(TEXT("Reverse retargeted positions stay near the authored SOMA pose on average"),
					TotalError / NumComparedBones <= MeanRoundTripErrorCentimeters);
			}
		}
	}
	return true;
}

// 1. Author both hand, both foot, and hips targets at distinct frames of a translated and rotated SOMA character.
// 2. Add a full pose at the left foot frame and gather generation inputs without inference.
// 3. Verify seed, effector names, frame indices, and that only the explicit full pose is marked full body.
// 4. Compare every captured bone against origin relative packed inputs, checking frame identity, array dimensions, and bone order.
// 5. Verify centimeter to meter and Z up to Y up conversion, quaternion basis, and quaternion component ordering.
// 6. Cleanup: the fixture closes the test sequence, resets the undo history and restores Live Updates.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoEffectorInputTest, "Animation.AnimGenOffline.Kimodo.Integration.EffectorConstraintValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoEffectorInputTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::Kimodo::Tests;
	FGenerationCharacter Character(TEXT("LS_KimodoEffectorInputs"));
	if (!Character.Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* SectionPtr = Character.Creation.GeneratorSection.Get();
	AActor* PlacedActor = Character.Creation.MainActor.Get();
	if (!TestNotNull(TEXT("Generator section is alive"), SectionPtr) || !SectionPtr ||
		!TestNotNull(TEXT("Character actor is alive"), PlacedActor) || !PlacedActor)
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection& Section = *SectionPtr;
	Section.SetDurationInSeconds(1.0);
	UKimodoPoseGenerator* Generator = Character.Editor->GetKimodoPoseGenerator();
	if (!TestNotNull(TEXT("The character has the Kimodo generator"), Generator) || !Generator)
	{
		return false;
	}
	Generator->SetRandomSeed(2468);
	const TSharedPtr<ISequencer> Sequencer = Character.Sequence.GetSequencer();
	if (!TestNotNull(TEXT("Sequencer is available"), Sequencer.Get()) || !Sequencer)
	{
		return false;
	}
	TArray<FFrameNumber> GridTicks;
	if (!TestTrue(TEXT("Effector sampling grid exists"), FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(*Sequencer, Section, GridTicks)) ||
		!TestEqual(TEXT("Effector grid has thirty frames"), GridTicks.Num(), 30))
	{
		return false;
	}
	const FTransform ActorPlacement(FRotator(0.0, 37.0, 0.0), FVector(120.0, 50.0, 25.0));
	PlacedActor->SetActorTransform(ActorPlacement);
	struct FEffectorCase
	{
		EAnimGenOfflineEffector Effector;
		const TCHAR* Name;
	};
	const FEffectorCase Cases[] =
	{
		{ EAnimGenOfflineEffector::LeftHand, TEXT("LeftHand") },
		{ EAnimGenOfflineEffector::RightHand, TEXT("RightHand") },
		{ EAnimGenOfflineEffector::LeftFoot, TEXT("LeftFoot") },
		{ EAnimGenOfflineEffector::RightFoot, TEXT("RightFoot") },
		{ EAnimGenOfflineEffector::Hips, TEXT("Hips") }
	};
	for (int32 CaseIndex = 0; CaseIndex < UE_ARRAY_COUNT(Cases); ++CaseIndex)
	{
		FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, GridTicks[(CaseIndex + 1) * 3]);
		TestTrue(TEXT("Effector key authors through the editor path"), AddEffectorTargetKeyAtPlayhead(*Sequencer, Section, Cases[CaseIndex].Effector));
	}
	FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, GridTicks[9]);
	TestTrue(TEXT("Full pose can share an effector frame"), AddTargetPoseKeyAtPlayhead(*Sequencer, Section));
	FAnimGenOfflineInferenceInput Input;
	if (!TestTrue(TEXT("Effector inputs gather"), Character.Editor->GatherInputs(Section, Character.Mesh->GetRefSkeleton(), *Sequencer, Input, false)))
	{
		return false;
	}
	TestEqual(TEXT("Authored random seed crosses the gather boundary"), Input.IntParams.FindRef(TEXT("random_seed")), 2468);
	const TArray<FString>& EffectorNames = Input.StringArrayParams.FindChecked(TEXT("target_effector_names"));
	const TArray<int32>& EffectorFrames = Input.IntArrayParams.FindChecked(TEXT("target_effector_frame_indices"));
	const TArray<int32>& PoseFrames = Input.IntArrayParams.FindChecked(TEXT("target_pose_frame_indices"));
	const TArray<int32>& FullBodyFlags = Input.IntArrayParams.FindChecked(TEXT("target_pose_fullbody_flags"));
	const TArray<FString>& BoneNames = Input.StringArrayParams.FindChecked(TEXT("target_pose_bone_names"));
	const TArray<float>& Positions = Input.FloatArrayParams.FindChecked(TEXT("target_pose_positions"));
	const TArray<float>& Rotations = Input.FloatArrayParams.FindChecked(TEXT("target_pose_rotations"));
	if (!TestEqual(TEXT("All five effectors are marshaled"), EffectorNames.Num(), 5) ||
		!TestEqual(TEXT("Effector frames are parallel"), EffectorFrames.Num(), EffectorNames.Num()) ||
		!TestEqual(TEXT("Shared full pose does not duplicate its frame"), PoseFrames.Num(), 5) ||
		!TestEqual(TEXT("Pose flags are parallel"), FullBodyFlags.Num(), PoseFrames.Num()))
	{
		return false;
	}
	for (int32 CaseIndex = 0; CaseIndex < UE_ARRAY_COUNT(Cases); ++CaseIndex)
	{
		const int32 NameIndex = EffectorNames.IndexOfByPredicate(
			[CaseName = Cases[CaseIndex].Name](const FString& EffectorName) { return EffectorName == CaseName; });
		if (TestTrue(TEXT("Expected effector name exists"), NameIndex != INDEX_NONE))
		{
			TestEqual(TEXT("Effector maps to its authored model frame"), EffectorFrames[NameIndex], (CaseIndex + 1) * 3);
		}
		TestEqual(TEXT("Only the explicit whole pose is marked full body"), FullBodyFlags[CaseIndex], CaseIndex == 2 ? 1 : 0);
	}
	const FAnimGenOfflineTargetPoseData& Captured = Section.GetTargetPoseData();
	if (!TestEqual(TEXT("Captured poses match the marshaled grid"), Captured.PoseKeyframes.Num(), PoseFrames.Num()) ||
		!TestEqual(TEXT("Positions have dense key and bone dimensions"), Positions.Num(), PoseFrames.Num() * BoneNames.Num() * 3) ||
		!TestEqual(TEXT("Rotations have dense key and bone dimensions"), Rotations.Num(), PoseFrames.Num() * BoneNames.Num() * 4) ||
		!TestEqual(TEXT("Captured bone names match the model names"), Captured.BoneNames.Num(), BoneNames.Num()))
	{
		return false;
	}
	for (int32 PoseIndex = 0; PoseIndex < PoseFrames.Num(); ++PoseIndex)
	{
		const FAnimGenOfflineTargetPoseKeyframe& Pose = Captured.PoseKeyframes[PoseIndex];
		TestEqual(TEXT("Captured frame identity is preserved"), PoseFrames[PoseIndex], Pose.FrameIndex);
		if (!TestEqual(TEXT("Captured position count is complete"), Pose.BonePositions.Num(), BoneNames.Num()) ||
			!TestEqual(TEXT("Captured rotation count is complete"), Pose.BoneRotations.Num(), BoneNames.Num()))
		{
			return false;
		}
		for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
		{
			const FVector3f& WorldPosition = Pose.BonePositions[BoneIndex];
			const FQuat4f& WorldRotation = Pose.BoneRotations[BoneIndex];
			const int32 PositionOffset = (PoseIndex * BoneNames.Num() + BoneIndex) * 3;
			const int32 RotationOffset = (PoseIndex * BoneNames.Num() + BoneIndex) * 4;
			const FVector3f ModelPosition(Positions[PositionOffset], Positions[PositionOffset + 1], Positions[PositionOffset + 2]);
			const FQuat4f ModelRotation(Rotations[RotationOffset + 1], Rotations[RotationOffset + 2], Rotations[RotationOffset + 3], Rotations[RotationOffset]);
			const FVector RelativePosition = FVector(WorldPosition) - Input.InitialTransform.GetTranslation();
			const FVector3f ExpectedPosition(RelativePosition.X / 100.0, RelativePosition.Z / 100.0, RelativePosition.Y / 100.0);
			const FQuat4f ExpectedRotation(-WorldRotation.X, -WorldRotation.Z, -WorldRotation.Y, WorldRotation.W);
			TestEqual(TEXT("Bone order is preserved"), BoneNames[BoneIndex], Captured.BoneNames[BoneIndex].ToString());
			TestTrue(TEXT("Captured position reaches Kimodo relative to the section origin in meters and Y up"), ModelPosition.Equals(ExpectedPosition, 1.e-5f));
			TestTrue(TEXT("Captured rotation reaches Kimodo with the correct basis and component order"), ModelRotation.Equals(ExpectedRotation, 1.e-4f));
		}
	}
	return true;
}
// 1. Require KimodoGenerationSmoke, a cached model, and Hugging Face and Transformers offline modes.
// 2. Request one second of SOMA motion with seed 12345, one variation, 20 diffusion steps, native correction, and a frame 15 target.
// 3. Verify the gathered seed and pose constraint, then run real generation and baking.
// 4. Verify 30 frames, finite normalized transforms, all generated bones, a one second animation, and a held endpoint matching the final sample.
// 5. Cleanup: the fixture closes the test sequence, resets the undo history and restores Live Updates.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoGenerationSmokeTest, "Animation.AnimGenOffline.Kimodo.Slow.GenerationSmoke",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoGenerationSmokeTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	UE::Kimodo::Tests::DeclareOptInTest(TEXT("KimodoGenerationSmoke"), TEXT("CachedModel"), OutBeautifiedNames, OutTestCommands);
}

bool FKimodoGenerationSmokeTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests;
	if (!HasOfflineModelCache(*this))
	{
		return false;
	}
	FGenerationCharacter Character(TEXT("LS_KimodoGenerationSmoke"));
	if (!Character.Initialize(*this))
	{
		return false;
	}
	Character.ConfigureRealGeneration();
	UAnimGenOfflineGeneratorSection* SectionPtr = Character.Creation.GeneratorSection.Get();
	if (!TestNotNull(TEXT("Generator section is alive"), SectionPtr) || !SectionPtr)
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection& Section = *SectionPtr;
	Section.SetDurationInSeconds(1.0);
	const TSharedPtr<ISequencer> Sequencer = Character.Sequence.GetSequencer();
	if (!TestNotNull(TEXT("Sequencer is available"), Sequencer.Get()) || !Sequencer)
	{
		return false;
	}
	TArray<FFrameNumber> GridTicks;
	if (!TestTrue(TEXT("Smoke constraint grid exists"), UE::AnimGenOffline::Tests::FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(*Sequencer, Section, GridTicks)) ||
		!TestEqual(TEXT("Smoke constraint grid has thirty frames"), GridTicks.Num(), 30))
	{
		return false;
	}
	UE::AnimGenOffline::Tests::FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, GridTicks[15]);
	if (!TestTrue(TEXT("Smoke authors a real target pose"), UE::AnimGenOffline::AddTargetPoseKeyAtPlayhead(*Sequencer, Section)))
	{
		return false;
	}
	FAnimGenOfflineInferenceInput Input;
	if (!TestTrue(TEXT("Smoke inputs gather"), Character.Editor->GatherInputs(Section, Character.Mesh->GetRefSkeleton(), *Sequencer, Input, false)))
	{
		return false;
	}
	TestEqual(TEXT("Smoke request retains its seed"), Input.IntParams.FindRef(TEXT("random_seed")), 12345);
	TestEqual(TEXT("Smoke requests one variation"), Input.NumVariations, 1);
	TestTrue(TEXT("Smoke sends the authored constraint frame"), Input.IntArrayParams.FindRef(TEXT("target_pose_frame_indices")) == TArray<int32>{15});
	TestEqual(TEXT("Smoke constraint has a complete skeleton position array"), Input.FloatArrayParams.FindRef(TEXT("target_pose_positions")).Num(),
		Input.StringArrayParams.FindRef(TEXT("target_pose_bone_names")).Num() * 3);
	if (!TestTrue(TEXT("Real worker generation and native correction succeed"), Character.Editor->Generate(*Sequencer)))
	{
		return false;
	}
	const FAnimGenOfflineFrameData& Data = Section.GetFrameData();
	TestEqual(TEXT("Generated sample count"), Data.GetNumFrames(), 30);
	TestTrue(TEXT("Generation bakes an animation sequence"), Section.GetAnimSequence() != nullptr);
	for (int32 FrameIndex = 0; FrameIndex < Data.GetNumFrames(); ++FrameIndex)
	{
		for (const FTransform& Transform : Data.GetTransformsForFrame(FrameIndex))
		{
			TestTrue(TEXT("Generated bone transform is finite and normalized"), !Transform.ContainsNaN() && Transform.GetRotation().IsNormalized());
		}
	}
	UAnimSequence* BakedSequence = Section.GetAnimSequence();
	if (!TestNotNull(TEXT("Smoke bake produced an animation sequence"), BakedSequence) || !BakedSequence)
	{
		return false;
	}
	BakedSequence->WaitOnExistingCompression();
	TestTrue(TEXT("Thirty model intervals retain a one second play length"), FMath::IsNearlyEqual(BakedSequence->GetPlayLength(), 1.0, 1.e-6));
	FAnimGenOfflineFrameData Reimported;
	Reimported.InitFromAnimSequence(BakedSequence, FFrameRate(30, 1));
	if (!TestTrue(TEXT("Baked animation can be sampled back"), Reimported.IsValid()) ||
		!TestEqual(TEXT("Reimport includes the held endpoint"), Reimported.GetNumFrames(), Data.GetNumFrames() + 1))
	{
		return false;
	}
	for (int32 BoneIndex = 0; BoneIndex < Data.GetNumBones(); ++BoneIndex)
	{
		const int32 ImportedBoneIndex = Reimported.GetBoneNames().IndexOfByKey(Data.GetBoneName(BoneIndex));
		if (!TestTrue(TEXT("Every generated bone survives baking"), ImportedBoneIndex != INDEX_NONE))
		{
			continue;
		}
		TestTrue(TEXT("The final model sample is held at the inclusive endpoint"),
			Reimported.GetTransformForBone(Reimported.GetNumFrames() - 1, ImportedBoneIndex).Equals(
				Data.GetTransformForBone(Data.GetNumFrames() - 1, BoneIndex), 0.01));
	}
	return true;
}

namespace UE::Kimodo::Tests
{
	struct FKellanComponentRelationship
	{
		FName Name;
		FName Parent;
		FName Socket;
		FName Leader;
		FSoftClassPath ComponentClass;
		FSoftObjectPath Mesh;
		FSoftObjectPath AnimationClass;
		FSoftObjectPath PostProcessOverride;
		FTransform RelativeTransform;
		EAnimationMode::Type AnimationMode = EAnimationMode::AnimationBlueprint;
		bool bMainMesh = false;
		bool bRoot = false;
	};

	static FSoftObjectPath ReadComponentAssetProperty(const USceneComponent& Component, FName PropertyName)
	{
		const FObjectPropertyBase* Property = FindFProperty<FObjectPropertyBase>(Component.GetClass(), PropertyName);
		return Property ? FSoftObjectPath(Property->GetObjectPropertyValue_InContainer(&Component)) : FSoftObjectPath();
	}

	static void CaptureKellanRelationships(AActor& Actor, USkeletalMeshComponent& MainMesh, TArray<FKellanComponentRelationship>& OutRelationships)
	{
		TInlineComponentArray<USceneComponent*> Components(&Actor);
		OutRelationships.Reset(Components.Num());
		for (USceneComponent* Component : Components)
		{
			if (!Component)
			{
				continue;
			}
			FKellanComponentRelationship& Relationship = OutRelationships.AddDefaulted_GetRef();
			Relationship.Name = Component->GetFName();
			const USceneComponent* Parent = Component->GetAttachParent();
			Relationship.Parent = Parent ? Parent->GetFName() : NAME_None;
			Relationship.Socket = Component->GetAttachSocketName();
			Relationship.ComponentClass = FSoftClassPath(Component->GetClass());
			Relationship.RelativeTransform = Component->GetRelativeTransform();
			Relationship.bMainMesh = Component == &MainMesh;
			Relationship.bRoot = Component == Actor.GetRootComponent();
			if (USkeletalMeshComponent* SkeletalComponent = Cast<USkeletalMeshComponent>(Component))
			{
				Relationship.Mesh = FSoftObjectPath(SkeletalComponent->GetSkeletalMeshAsset());
				Relationship.AnimationClass = FSoftObjectPath(SkeletalComponent->GetAnimClass());
				Relationship.AnimationMode = SkeletalComponent->GetAnimationMode();
				Relationship.PostProcessOverride = ReadComponentAssetProperty(*SkeletalComponent, "OverridePostProcessAnimBP");
				const USkinnedMeshComponent* Leader = SkeletalComponent->LeaderPoseComponent.Get();
				Relationship.Leader = Leader ? Leader->GetFName() : NAME_None;
			}
			else if (const UStaticMeshComponent* StaticComponent = Cast<UStaticMeshComponent>(Component))
			{
				Relationship.Mesh = FSoftObjectPath(StaticComponent->GetStaticMesh());
			}
		}
	}

	static bool ValidateKellanRelationships(FAutomationTestBase& Test, AActor& Actor, USkeletalMeshComponent& MainMesh,
		const TArray<FKellanComponentRelationship>& Expected, const TCHAR* Stage)
	{
		TArray<FKellanComponentRelationship> Actual;
		CaptureKellanRelationships(Actor, MainMesh, Actual);
		bool bValid = Test.TestEqual(FString::Printf(TEXT("%s retains all character components"), Stage), Actual.Num(), Expected.Num());
		for (const FKellanComponentRelationship& Saved : Expected)
		{
			const FKellanComponentRelationship* Current = Actual.FindByPredicate([&Saved](const FKellanComponentRelationship& Candidate)
			{
				return Candidate.Name == Saved.Name;
			});
			if (!Current)
			{
				Test.AddError(FString::Printf(TEXT("%s lost component %s."), Stage, *Saved.Name.ToString()));
				bValid = false;
				continue;
			}
			const bool bMatches = Current->Parent == Saved.Parent && Current->Socket == Saved.Socket && Current->Leader == Saved.Leader &&
				Current->ComponentClass == Saved.ComponentClass && Current->Mesh == Saved.Mesh &&
				Current->bMainMesh == Saved.bMainMesh && Current->bRoot == Saved.bRoot &&
				(Saved.bRoot || Current->RelativeTransform.Equals(Saved.RelativeTransform, 0.001f)) &&
				(Saved.bMainMesh || (Current->AnimationClass == Saved.AnimationClass && Current->AnimationMode == Saved.AnimationMode &&
					Current->PostProcessOverride == Saved.PostProcessOverride));
			bValid &= Test.TestTrue(FString::Printf(TEXT("%s preserves %s hierarchy and animation setup"), Stage, *Saved.Name.ToString()), bMatches);
			if (!bMatches)
			{
				const auto ReportDifference = [&Test, &Saved, Stage](const TCHAR* Field, bool bFieldMatches,
					const FString& ExpectedValue, const FString& ActualValue)
				{
					if (!bFieldMatches)
					{
						Test.AddError(FString::Printf(TEXT("%s component %s differs in %s. Expected '%s', actual '%s'."),
							Stage, *Saved.Name.ToString(), Field, *ExpectedValue.Left(320), *ActualValue.Left(320)));
					}
				};
				ReportDifference(TEXT("Parent"), Current->Parent == Saved.Parent, Saved.Parent.ToString(), Current->Parent.ToString());
				ReportDifference(TEXT("Socket"), Current->Socket == Saved.Socket, Saved.Socket.ToString(), Current->Socket.ToString());
				ReportDifference(TEXT("Leader"), Current->Leader == Saved.Leader, Saved.Leader.ToString(), Current->Leader.ToString());
				ReportDifference(TEXT("ComponentClass"), Current->ComponentClass == Saved.ComponentClass, Saved.ComponentClass.ToString(), Current->ComponentClass.ToString());
				ReportDifference(TEXT("Mesh"), Current->Mesh == Saved.Mesh, Saved.Mesh.ToString(), Current->Mesh.ToString());
				ReportDifference(TEXT("MainMesh"), Current->bMainMesh == Saved.bMainMesh, Saved.bMainMesh ? TEXT("true") : TEXT("false"), Current->bMainMesh ? TEXT("true") : TEXT("false"));
				ReportDifference(TEXT("Root"), Current->bRoot == Saved.bRoot, Saved.bRoot ? TEXT("true") : TEXT("false"), Current->bRoot ? TEXT("true") : TEXT("false"));
				if (!Saved.bRoot)
				{
					ReportDifference(TEXT("RelativeTransform"), Current->RelativeTransform.Equals(Saved.RelativeTransform, 0.001f),
						Saved.RelativeTransform.ToString(), Current->RelativeTransform.ToString());
				}
				if (!Saved.bMainMesh)
				{
					ReportDifference(TEXT("AnimationClass"), Current->AnimationClass == Saved.AnimationClass, Saved.AnimationClass.ToString(), Current->AnimationClass.ToString());
					ReportDifference(TEXT("AnimationMode"), Current->AnimationMode == Saved.AnimationMode,
						FString::FromInt(static_cast<int32>(Saved.AnimationMode)), FString::FromInt(static_cast<int32>(Current->AnimationMode)));
					ReportDifference(TEXT("PostProcessOverride"), Current->PostProcessOverride == Saved.PostProcessOverride,
						Saved.PostProcessOverride.ToString(), Current->PostProcessOverride.ToString());
				}
			}
		}
		TInlineComponentArray<USceneComponent*> Attachments(&Actor);
		USceneComponent* const* AttachmentPointer = Attachments.FindByPredicate([](const USceneComponent* Component)
		{
			return Component && Component->GetFName() == "KimodoAttachmentProbe";
		});
		USceneComponent* Attachment = AttachmentPointer ? *AttachmentPointer : nullptr;
		if (!Attachment)
		{
			Test.AddError(FString::Printf(TEXT("%s lost the socket attachment probe."), Stage));
			return false;
		}
		const FTransform ExpectedAttachment = Attachment->GetRelativeTransform() * MainMesh.GetSocketTransform("hand_r", RTS_World);
		const bool bAttachmentMatches = Attachment->GetAttachParent() == &MainMesh && Attachment->GetAttachSocketName() == "hand_r" &&
			Attachment->GetComponentTransform().Equals(ExpectedAttachment, 0.01f);
		if (!Test.TestTrue(FString::Printf(TEXT("%s updates the hand attachment from the body pose"), Stage), bAttachmentMatches))
		{
			Test.AddError(FString::Printf(TEXT("Attachment world transform %s differs from socket result %s, parent %s, socket %s."),
				*Attachment->GetComponentTransform().ToString(), *ExpectedAttachment.ToString(),
				*GetNameSafe(Attachment->GetAttachParent()), *Attachment->GetAttachSocketName().ToString()));
			bValid = false;
		}
		return bValid;
	}
}

// 1. Opt in with KimodoGenerationSmoke and require both offline variables, then build a Blueprint with a Manny Body that gets a dynamic material, a hidden Quinn Face that follows the Body and a probe on its hand_r socket, round trip its favorite through a temporary package and create the character.
// 2. After one editor tick, capture the component hierarchy and verify the secondary meshes, the Face mesh and every relationship, then key a target pose at model frame 15 of a one second section.
// 3. Generate with seeds 12345 and 12346 and verify each body animation uses the selected skeleton and keeps every relationship.
// 4. Store both results as variations, select the second and rebake it, set up the Control Rig, key the generated poses, leave rig editing and verify the fixed body frame and relationships. With KimodoKellanRender, also save frames 0, 15 and 29 as PNG files under Saved/Automation/Kellan.
// 5. Export the selected body to a /Temp package and verify its skeleton, then save the sequence to a temporary file, reload it as a distinct package, reopen it and verify the section resolves with two variations and an animation, and the reopened actor keeps every relationship.
// 6. Cleanup: release the export and the reopened sequence, delete the temporary file, close both sequences, reset the undo history, clear the Blueprint flags and restore Live Updates. Rendered PNG files are kept for inspection.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoKellanGenerationSmokeTest, "Animation.AnimGenOffline.Kimodo.Slow.AssembledCharacter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoKellanGenerationSmokeTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	UE::Kimodo::Tests::DeclareOptInTest(TEXT("KimodoGenerationSmoke"), TEXT("Kellan"), OutBeautifiedNames, OutTestCommands);
}

bool FKimodoKellanGenerationSmokeTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::Kimodo::Tests;
	if (!HasOfflineModelCache(*this))
	{
		return false;
	}
	const TSharedRef<FGenerationCharacter> Character = MakeShared<FGenerationCharacter>(TEXT("LS_KimodoKellan"));
	if (!Character->Initialize(*this, true))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Character, bWaitedForEditorTick = false]() mutable
	{
		if (!bWaitedForEditorTick)
		{
			bWaitedForEditorTick = true;
			return false;
		}
		const auto RunAcceptance = [this, &Character]()
		{
			const auto ReportProgress = [this](const FString& Message)
			{
				AddInfo(Message);
				UE_LOGF(LogAnimGenOffline, Display, "%ls", *Message);
			};
			Character->ConfigureRealGeneration();
			const TSharedPtr<ISequencer> Sequencer = Character->Sequence.GetSequencer();
			UAnimGenOfflineGeneratorSection* Section = Character->Creation.GeneratorSection.Get();
			AActor* Actor = Character->Creation.MainActor.Get();
			if (!Sequencer || !Section || !Actor)
			{
				AddError(TEXT("Kellan creation requires a live actor and generator section."));
				return false;
			}
			FAnimGenOfflineCharacterContext Context;
			FText Error;
			if (!FAnimGenOfflineCharacterContext::Resolve(*Section, *Sequencer, Context, Error))
			{
				AddError(Error.ToString());
				return false;
			}
			USkeletalMeshComponent* Body = Context.MainMesh.Get();
			USkeletalMesh* BodyMesh = Context.Mesh.Get();
			if (!Body || !BodyMesh)
			{
				AddError(TEXT("Kellan requires a live body mesh."));
				return false;
			}
			TInlineComponentArray<USkeletalMeshComponent*> Components(Actor);
			TestTrue(TEXT("Kellan retains secondary skeletal components"), Components.Num() > 1);
			TArray<FKellanComponentRelationship> Relationships;
			CaptureKellanRelationships(*Actor, *Body, Relationships);
			const bool bHasFace = Relationships.ContainsByPredicate([](const FKellanComponentRelationship& Component)
			{
				return Component.Name == "Face" && !Component.Mesh.IsNull();
			});
			if (!TestTrue(TEXT("Kellan coverage includes a face mesh"), bHasFace) ||
				!ValidateKellanRelationships(*this, *Actor, *Body, Relationships, TEXT("Created Kellan")))
			{
				return false;
			}
			const FTransform MeshFrame = Context.ComponentToActor;
			Section->SetDurationInSeconds(1.0);
			TArray<FFrameNumber> GridTicks;
			if (!FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(*Sequencer, *Section, GridTicks) || GridTicks.Num() != 30)
			{
				AddError(TEXT("Kellan smoke requires thirty generation frames."));
				return false;
			}
			FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, GridTicks[15]);
			if (!TestTrue(TEXT("Kellan body constraint captures and reverse retargets"), AddTargetPoseKeyAtPlayhead(*Sequencer, *Section)))
			{
				return false;
			}
			TArray<FAnimGenOfflineGeneratedVariation> Variations;
			Variations.Reserve(2);
			UKimodoPoseGenerator* Generator = Character->Editor->GetKimodoPoseGenerator();
			if (!Generator)
			{
				AddError(TEXT("Kellan requires the Kimodo generator."));
				return false;
			}
			for (int32 VariationIndex = 0; VariationIndex < 2; ++VariationIndex)
			{
				ReportProgress(FString::Printf(TEXT("Kellan generation %d of 2 started."), VariationIndex + 1));
				Generator->SetRandomSeed(12345 + VariationIndex);
				if (!TestTrue(TEXT("Kellan generation and body retarget complete"), Character->Editor->Generate(*Sequencer)))
				{
					return false;
				}
				UAnimSequence* Animation = Section->GetAnimSequence();
				if (!Animation)
				{
					AddError(TEXT("Kellan generation must publish body animation."));
					return false;
				}
				TestTrue(TEXT("Generated body uses the selected skeleton"), Animation->GetSkeleton() == BodyMesh->GetSkeleton());
				if (!ValidateKellanRelationships(*this, *Actor, *Body, Relationships, TEXT("Generated Kellan")))
				{
					return false;
				}
				FAnimGenOfflineGeneratedVariation& Variation = Variations.AddDefaulted_GetRef();
				Variation.FrameData = Section->GetFrameData();
				Variation.BatchSeed = 12345 + VariationIndex;
				Variation.VariationIndex = 0;
				ReportProgress(FString::Printf(TEXT("Kellan generation %d of 2 and body retarget completed."), VariationIndex + 1));
			}
			ReportProgress(TEXT("Kellan variation rebake started."));
			Section->SetGeneratedVariations(MoveTemp(Variations), 0);
			if (!TestTrue(TEXT("Kellan variation selection succeeds"), Section->SetActiveVariationIndex(1)) ||
				!TestTrue(TEXT("Kellan variation rebakes on the selected body"), Character->Editor->ApplyFrameDataToAnimSequence(*Section, Character->Mesh.Get(), *Sequencer)))
			{
				return false;
			}
			TestEqual(TEXT("Kellan retains both generated variations"), Section->GetNumGeneratedVariations(), 2);
			ReportProgress(TEXT("Kellan variation rebake completed. Control Rig bake started."));
			if (!FAnimGenOfflineControlRigAuthoring::Setup(*Sequencer, Section->GetBindingGuid(), FSoftObjectPath(), Error) ||
				!FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(*Sequencer, *Section, GridTicks, true, Error))
			{
				AddError(Error.ToString());
				return false;
			}
			if (!FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Section->GetBindingGuid(), false))
			{
				AddError(TEXT("Kellan must return to generated animation after rig baking."));
				return false;
			}
			FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, GridTicks[15]);
			TestTrue(TEXT("Kellan preserves its fixed body frame"), Body->GetComponentTransform().GetRelativeTransform(Actor->GetActorTransform()).Equals(MeshFrame, 0.001f));
			if (!ValidateKellanRelationships(*this, *Actor, *Body, Relationships, TEXT("Baked Kellan")))
			{
				return false;
			}
			ReportProgress(TEXT("Kellan Control Rig bake and assembled relationships validated."));
			if (FParse::Param(FCommandLine::Get(), TEXT("KimodoKellanRender")))
			{
				FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
				FViewport* Viewport = ViewportClient ? ViewportClient->Viewport : nullptr;
				if (!ViewportClient || !Viewport)
				{
					AddError(TEXT("Kellan rendering requires an active level viewport."));
					return false;
				}
				const FVector OriginalLocation = ViewportClient->GetViewLocation();
				const FRotator OriginalRotation = ViewportClient->GetViewRotation();
				const EViewModeIndex OriginalViewMode = ViewportClient->GetViewMode();
				ON_SCOPE_EXIT
				{
					ViewportClient->SetViewLocation(OriginalLocation);
					ViewportClient->SetViewRotation(OriginalRotation);
					ViewportClient->SetViewMode(OriginalViewMode);
				};
				ViewportClient->SetViewMode(VMI_Lit);
				const FVector LookAt = Actor->GetActorLocation() + FVector(0.0, 0.0, 95.0);
				const FVector CameraLocation = LookAt + FVector(260.0, 180.0, 20.0);
				ViewportClient->SetViewLocation(CameraLocation);
				ViewportClient->SetViewRotation((LookAt - CameraLocation).Rotation());
				const FString RenderDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Saved/Automation/Kellan"));
				IFileManager::Get().MakeDirectory(*RenderDirectory, true);
				ReportProgress(FString::Printf(TEXT("Kellan rendering started. Output directory: %s"), *FPaths::ConvertRelativePathToFull(RenderDirectory)));
				TArray<FColor> Pixels;
				TArray64<uint8> Png;
				for (int32 SampleIndex = 0; SampleIndex < 3; ++SampleIndex)
				{
					const int32 FrameIndex = SampleIndex == 2 ? 29 : SampleIndex * 15;
					FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, GridTicks[FrameIndex]);
					if (!ValidateKellanRelationships(*this, *Actor, *Body, Relationships, TEXT("Rendered Kellan")))
					{
						return false;
					}
					Viewport->Draw();
					Pixels.Reset();
					if (!Viewport->ReadPixels(Pixels))
					{
						AddError(TEXT("Kellan rendering could not read viewport pixels."));
						return false;
					}
					const FIntPoint Size = Viewport->GetSizeXY();
					Png.Reset();
					FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, Png);
					const FString ScreenshotPath = RenderDirectory / FString::Printf(TEXT("Kellan_Frame%02d.png"), FrameIndex);
					if (!TestTrue(TEXT("Kellan rendered sample is saved"), FFileHelper::SaveArrayToFile(Png, *ScreenshotPath)))
					{
						return false;
					}
					ReportProgress(FString::Printf(TEXT("Kellan rendered sample saved: %s"), *FPaths::ConvertRelativePathToFull(ScreenshotPath)));
				}
			}
			const FString ExportPackage = TEXT("/Temp/AnimGenOfflineKellanExport_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			const FSoftObjectPath ExportPath(ExportPackage + TEXT(".BodyAnimation"));
			Section->SetExportOutputAssetPath(ExportPath);
			ReportProgress(TEXT("Kellan selected-body export started."));
			if (!TestTrue(TEXT("Kellan exports its selected body"), FAnimGenOfflineEditorHelpers::ExportAnimationSequence(*Section)))
			{
				return false;
			}
			UAnimSequence* ExportedAnimation = Cast<UAnimSequence>(ExportPath.ResolveObject());
			if (!ExportedAnimation)
			{
				AddError(TEXT("The Kellan exported animation could not be resolved."));
				return false;
			}
			TestTrue(TEXT("Kellan export uses its body skeleton"), ExportedAnimation->GetSkeleton() == BodyMesh->GetSkeleton());
			FAssetRegistryModule::AssetDeleted(ExportedAnimation);
			ExportedAnimation->ClearFlags(RF_Public | RF_Standalone);
			ExportedAnimation->GetPackage()->SetDirtyFlag(false);
			ReportProgress(TEXT("Kellan selected-body export completed."));

			ULevelSequence* Sequence = Character->Sequence.GetLevelSequence();
			if (!Sequence)
			{
				AddError(TEXT("The Kellan sequence must exist before save."));
				return false;
			}
			TStrongObjectPtr<UPackage> ReopenedPackage;
			const FString SaveFilename = FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("KellanCharacter_"), TEXT(".uasset"));
			ON_SCOPE_EXIT
			{
				if (UPackage* LoadedPackage = ReopenedPackage.Get())
				{
					ResetLoaders(LoadedPackage);
				}
				ReopenedPackage.Reset();
				IFileManager::Get().Delete(*SaveFilename);
			};
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			SaveArgs.SaveFlags = SAVE_NoError;
			UPackage* SequencePackage = Sequence->GetPackage();
			if (!SequencePackage)
			{
				AddError(TEXT("The Kellan sequence requires a package for persistence validation."));
				return false;
			}
			ReportProgress(TEXT("Kellan assembled sequence save started."));
			bool bSavedSequence = false;
			{
				const bool bPackageWasTransient = SequencePackage->HasAnyFlags(RF_Transient);
				const bool bPackageWasDirty = SequencePackage->IsDirty();
				ON_SCOPE_EXIT
				{
					if (bPackageWasTransient)
					{
						SequencePackage->SetFlags(RF_Transient);
					}
					SequencePackage->SetDirtyFlag(bPackageWasDirty);
				};
				SequencePackage->ClearFlags(RF_Transient);
				bSavedSequence = UPackage::SavePackage(SequencePackage, Sequence, *SaveFilename, SaveArgs);
			}
			if (!TestTrue(TEXT("Kellan assembled sequence saves"), bSavedSequence))
			{
				return false;
			}
			ReportProgress(TEXT("Kellan assembled sequence saved. Reopening a distinct package."));
			ReopenedPackage.Reset(CreatePackage(*(TEXT("/Temp/KellanReopened_") + FGuid::NewGuid().ToString(EGuidFormats::Digits))));
			UPackage* LoadedPackage = ReopenedPackage.Get();
			if (!LoadedPackage || !LoadPackage(LoadedPackage, *SaveFilename, LOAD_ForDiff))
			{
				AddError(TEXT("The saved Kellan sequence could not be reloaded."));
				return false;
			}
			ULevelSequence* ReopenedSequence = FindObject<ULevelSequence>(LoadedPackage, *Sequence->GetName());
			if (!ReopenedSequence || ReopenedSequence == Sequence)
			{
				AddError(TEXT("Kellan save/reopen must deserialize a distinct sequence."));
				return false;
			}
			TStrongObjectPtr<ULevelSequence> ReopenedGuard(ReopenedSequence);
			Character->Sequence.Close();
			FAnimGenOfflineTestLevelSequence ReopenedEditor(TEXT("LS_KellanReopened"), ReopenedSequence);
			const TSharedPtr<ISequencer> ReopenedSequencer = ReopenedEditor.GetSequencer();
			UMovieScene* ReopenedMovieScene = ReopenedEditor.GetMovieScene();
			if (!ReopenedSequencer || !ReopenedMovieScene)
			{
				AddError(TEXT("The saved Kellan sequence must reopen in Sequencer."));
				return false;
			}
			bool bFoundCharacter = false;
			for (const FMovieSceneBinding& Binding : AsConst(*ReopenedMovieScene).GetBindings())
			{
				for (UMovieSceneTrack* Track : Binding.GetTracks())
				{
					UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
					if (!GeneratorTrack)
					{
						continue;
					}
					for (UMovieSceneSection* TrackSection : GeneratorTrack->GetAllSections())
					{
						UAnimGenOfflineGeneratorSection* ReopenedSection = Cast<UAnimGenOfflineGeneratorSection>(TrackSection);
						if (!ReopenedSection)
						{
							continue;
						}
						FAnimGenOfflineCharacterContext ReopenedContext;
						bFoundCharacter = FAnimGenOfflineCharacterContext::Resolve(*ReopenedSection, *ReopenedSequencer, ReopenedContext, Error);
						TestTrue(TEXT("Saved Kellan main target resolves"), bFoundCharacter);
						TestEqual(TEXT("Saved Kellan retains variations"), ReopenedSection->GetNumGeneratedVariations(), 2);
						TestTrue(TEXT("Saved Kellan retains body animation"), ReopenedSection->GetAnimSequence() != nullptr);
						AActor* ReopenedActor = ReopenedContext.Actor.Get();
						USkeletalMeshComponent* ReopenedBody = ReopenedContext.MainMesh.Get();
						if (!ReopenedActor || !ReopenedBody)
						{
							AddError(TEXT("Saved Kellan must recreate its assembled actor and body."));
							return false;
						}
						if (!ValidateKellanRelationships(*this, *ReopenedActor, *ReopenedBody, Relationships, TEXT("Reopened Kellan")))
						{
							return false;
						}
					}
				}
			}
			TestTrue(TEXT("Saved Kellan retains its assembled character binding"), bFoundCharacter);
			ReopenedSequence->ClearFlags(RF_Public | RF_Standalone);
			ReportProgress(TEXT("Kellan distinct sequence reopen and assembled relationship checks completed."));
			return true;
		};
		RunAcceptance();
		return true;
	}));
	return true;
}

// 1. Require KimodoShortSections, a cached model, and both offline modes, then start each tested section one second into the sequence.
// 2. For one model frame, verify a blocking warning and rejection by gathering and direct generation before inference.
// 3. For two, three, and 30 frames, run real inference with seed 12345, one variation, 20 diffusion steps, and native correction.
// 4. Verify exact requested and generated frame counts, all SOMA bones, model frame rate, and finite normalized transforms.
// 5. Bake and verify animation duration equals the requested number of model frame intervals.
// 6. Cleanup: the fixture closes the test sequence, resets the undo history and restores Live Updates.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoShortSectionGenerationTest, "Animation.AnimGenOffline.Kimodo.Slow.ShortSections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoShortSectionGenerationTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("KimodoShortSections")))
	{
		return;
	}

	constexpr int32 FrameCounts[] = {1, 2, 3, 30};
	OutBeautifiedNames.Reserve(OutBeautifiedNames.Num() + UE_ARRAY_COUNT(FrameCounts));
	OutTestCommands.Reserve(OutTestCommands.Num() + UE_ARRAY_COUNT(FrameCounts));
	for (int32 NumFrames : FrameCounts)
	{
		OutBeautifiedNames.Add(FString::Printf(TEXT("Frames%02d"), NumFrames));
		OutTestCommands.Add(FString::FromInt(NumFrames));
	}
}

bool FKimodoShortSectionGenerationTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests;
	int32 NumFrames = 0;
	if (!TestTrue(TEXT("Frame count is in the one to thirty frame probe range"),
		LexTryParseString(NumFrames, *Parameters) && NumFrames >= 1 && NumFrames <= 30))
	{
		return false;
	}
	if (!HasOfflineModelCache(*this))
	{
		return false;
	}

	FGenerationCharacter Character(FString::Printf(TEXT("LS_KimodoShortSection_%02d"), NumFrames));
	if (!Character.Initialize(*this))
	{
		return false;
	}
	Character.ConfigureRealGeneration();
	UMovieScene* MovieScene = Character.Sequence.GetMovieScene();
	if (!TestNotNull(TEXT("Test sequence has a movie scene"), MovieScene) || !MovieScene)
	{
		return false;
	}
	const UKimodoPoseGenerator* RateGenerator = Character.Editor->GetKimodoPoseGenerator();
	if (!TestNotNull(TEXT("The character has the Kimodo generator"), RateGenerator) || !RateGenerator)
	{
		return false;
	}
	const FFrameRate ModelFrameRate = RateGenerator->GetModelFrameRate();
	MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
	MovieScene->SetDisplayRate(ModelFrameRate);
	const FFrameNumber StartTick(24000);
	const FFrameNumber DurationTicks = FFrameRate::TransformTime(FFrameTime(NumFrames), ModelFrameRate,
		MovieScene->GetTickResolution()).RoundToFrame();
	UAnimGenOfflineGeneratorSection* SectionPtr = Character.Creation.GeneratorSection.Get();
	if (!TestNotNull(TEXT("Generator section is alive"), SectionPtr) || !SectionPtr)
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection& Section = *SectionPtr;
	Section.SetRange(TRange<FFrameNumber>(StartTick, StartTick + DurationTicks));
	const TSharedPtr<ISequencer> Sequencer = Character.Sequence.GetSequencer();
	if (!TestNotNull(TEXT("Sequencer is available"), Sequencer.Get()) || !Sequencer)
	{
		return false;
	}
	Section.SetNeedsRegenerate(true);
	if (NumFrames == 1)
	{
		TestFalse(TEXT("One model frame disables generation"), Section.CanGenerateAnimation());
		TestEqual(TEXT("One model frame registers one warning"), Section.GetGenerationWarnings().Num(), 1);
		FAnimGenOfflineInferenceInput RejectedInput;
		TestFalse(TEXT("One model frame is rejected before gathering"), Character.Editor->GatherInputs(Section,
			Character.Mesh->GetRefSkeleton(), *Sequencer, RejectedInput, false));
		return TestFalse(TEXT("One model frame is rejected before model inference"), Character.Editor->Generate(*Sequencer));
	}
	FAnimGenOfflineInferenceInput Input;
	if (!TestTrue(TEXT("Short section inputs gather"), Character.Editor->GatherInputs(Section,
		Character.Mesh->GetRefSkeleton(), *Sequencer, Input, false)) ||
		!TestEqual(TEXT("Request preserves the exact short section frame count"), Input.NumFramesToGenerate, NumFrames) ||
		!TestEqual(TEXT("Request contains one variation"), Input.NumVariations, 1) ||
		!TestTrue(TEXT("Request enables native post-processing"), Input.BoolParams.FindRef(TEXT("post_processing"))))
	{
		return false;
	}

	AddInfo(FString::Printf(TEXT("Short section probe: %d model frames at %.3f fps, seed 12345, 20 diffusion steps, post-processing enabled."),
		NumFrames, ModelFrameRate.AsDecimal()));
	const double StartTime = FPlatformTime::Seconds();
	const bool bGenerated = Character.Editor->Generate(*Sequencer);
	AddInfo(FString::Printf(TEXT("Short section generation: %d frames, returned %s after %.2f seconds."),
		NumFrames, bGenerated ? TEXT("success") : TEXT("failure"), FPlatformTime::Seconds() - StartTime));
	if (!TestTrue(TEXT("Real worker generation, native correction and baking succeed"), bGenerated))
	{
		return false;
	}

	const FAnimGenOfflineFrameData& Data = Section.GetFrameData();
	if (!TestTrue(TEXT("Generated short section frame data is valid"), Data.IsValid()) ||
		!TestEqual(TEXT("Generated sample count matches the requested frame count"), Data.GetNumFrames(), NumFrames) ||
		!TestEqual(TEXT("Every SOMA mesh bone is generated"), Data.GetNumBones(), Character.Mesh->GetRefSkeleton().GetNum()) ||
		!TestEqual(TEXT("Generated samples retain the model frame rate"), Data.GetFrameRate(), ModelFrameRate))
	{
		return false;
	}
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		for (int32 BoneIndex = 0; BoneIndex < Data.GetNumBones(); ++BoneIndex)
		{
			const FTransform& Transform = Data.GetTransformForBone(FrameIndex, BoneIndex);
			if (Transform.ContainsNaN() || !Transform.GetRotation().IsNormalized())
			{
				AddError(FString::Printf(TEXT("Invalid generated transform at frame %d, bone %d (%s)."),
					FrameIndex, BoneIndex, *Data.GetBoneName(BoneIndex).ToString()));
				return false;
			}
		}
	}

	UAnimSequence* BakedSequence = Section.GetAnimSequence();
	if (!TestNotNull(TEXT("Short section produces a baked animation sequence"), BakedSequence) || !BakedSequence)
	{
		return false;
	}
	BakedSequence->WaitOnExistingCompression();
	const double ExpectedDuration = ModelFrameRate.AsSeconds(FFrameTime(NumFrames));
	return TestTrue(TEXT("Baked animation preserves the short section duration"),
		FMath::IsNearlyEqual(BakedSequence->GetPlayLength(), ExpectedDuration, 1.e-6));
}


// 1. Create a transient movie scene at 24000 ticks and 24 display fps with a Kimodo section, then set up the case: one, two, 300 or 301 frames without keys, Trimmed with keys at 0 and 10 s on a section from 5 to 20 s, or keys at 0 and 300 model frames (301 or 299 for the long part cases) over 600 frames with a repeated text, an empty text, an override or a key that snaps onto the split, or keys at 0 and 301 over 602 frames.
// 2. Verify only OneFrame warns, with the blocking Kimodo.SectionTooShort code and a message, and that every other case can generate.
// 3. Verify GetAnimDescriptionSegments gives the expected segments: parts over 300 model frames split into 151 and 150, and repeated, empty, overridden and snapped keys give 300 and 300.
// 4. Clear the keys and the text, shrink the section to two frames and verify the warnings clear and generation is allowed.
// 5. Cleanup: the transient objects are released with the movie scene.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoGenerationWarningTest, "Animation.AnimGenOffline.Kimodo.Validation.Warnings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoGenerationWarningTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	const TArray<FString> CaseNames = {TEXT("OneFrame"), TEXT("TwoFrames"), TEXT("TenSeconds"), TEXT("OverTenSeconds"),
		TEXT("SplitTenSeconds"), TEXT("LongFirstPart"), TEXT("LongLastPart"), TEXT("BothPartsLong"),
		TEXT("DuplicateDescriptions"), TEXT("Override"), TEXT("Trimmed"), TEXT("EmptyKeys"), TEXT("SnappedDuplicateKeys")};
	Names.Append(CaseNames);
	Commands.Append(CaseNames);
}

bool FKimodoGenerationWarningTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UMovieScene> MovieScene(NewObject<UMovieScene>());
	MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
	MovieScene->SetDisplayRate(FFrameRate(24, 1));
	UAnimGenOfflineGeneratorSection* Section = NewObject<UAnimGenOfflineGeneratorSection>(MovieScene.Get());
	UKimodoPoseGenerator* Generator = NewObject<UKimodoPoseGenerator>(Section);
	Section->SetPoseGenerator(Generator, false);
	FMovieSceneStringChannel* ChannelPtr = Generator->GetAnimDescriptionKeys();
	if (!TestNotNull(TEXT("The generator has anim description keys"), ChannelPtr) || !ChannelPtr)
	{
		return false;
	}
	FMovieSceneStringChannel& Channel = *ChannelPtr;
	Channel.Reset();
	int32 NumFrames = 600;
	int32 ExpectedWarnings = 1;
	TArray<int32> ExpectedSegments = {600};
	if (Parameters == TEXT("OneFrame") || Parameters == TEXT("TwoFrames") || Parameters == TEXT("TenSeconds") || Parameters == TEXT("OverTenSeconds"))
	{
		NumFrames = Parameters == TEXT("OneFrame") ? 1 : Parameters == TEXT("TwoFrames") ? 2 : Parameters == TEXT("TenSeconds") ? 300 : 301;
		ExpectedWarnings = NumFrames == 1 ? 1 : 0;
		ExpectedSegments = NumFrames > 300 ? TArray<int32>{151, 150} : TArray<int32>{NumFrames};
	}
	else if (Parameters == TEXT("Trimmed"))
	{
		Channel.GetData().AddKey(0, FString(TEXT("Walk")));
		Channel.GetData().AddKey(240000, FString(TEXT("Run")));
		ExpectedWarnings = 0;
		ExpectedSegments = {150, 300};
	}
	else
	{
		const int32 SplitFrame = Parameters == TEXT("LongFirstPart") ? 301 : Parameters == TEXT("LongLastPart") ? 299 : 300;
		Channel.GetData().AddKey(0, FString(TEXT("Walk")));
		Channel.GetData().AddKey(SplitFrame * 800,
			Parameters == TEXT("DuplicateDescriptions") ? FString(TEXT("Walk")) : Parameters == TEXT("EmptyKeys") ? FString() : FString(TEXT("Run")));
		ExpectedWarnings = 0;
		ExpectedSegments = {300, 300};
		if (Parameters == TEXT("BothPartsLong"))
		{
			NumFrames = 602;
			Channel.Reset();
			Channel.GetData().AddKey(0, FString(TEXT("Walk")));
			Channel.GetData().AddKey(301 * 800, FString(TEXT("Run")));
			ExpectedSegments = {151, 150, 151, 150};
		}
		else if (Parameters == TEXT("Override"))
		{
			Generator->SetAnimDescription(TEXT("Stand"));
		}
		else if (Parameters == TEXT("SnappedDuplicateKeys"))
		{
			Channel.GetData().AddKey(300 * 800 + 1, FString(TEXT("Walk")));
		}
		else if (Parameters == TEXT("LongFirstPart"))
		{
			ExpectedSegments = {151, 150, 299};
		}
		else if (Parameters == TEXT("LongLastPart"))
		{
			ExpectedSegments = {299, 151, 150};
		}
	}
	Section->SetRange(TRange<FFrameNumber>(Parameters == TEXT("Trimmed") ? 120000 : 0, NumFrames * 800));
	Section->SetNeedsRegenerate(true);
	TestEqual(TEXT("Warnings use effective model segments, not the display rate or full section length"), Section->GetGenerationWarnings().Num(), ExpectedWarnings);
	TestEqual(TEXT("Only the one-frame section blocks generation"), Section->CanGenerateAnimation(), Parameters != TEXT("OneFrame"));
	for (const FAnimGenOfflineGenerationWarning& Warning : Section->GetGenerationWarnings())
	{
		TestEqual(TEXT("The one frame warning carries its stable diagnostic code"), Warning.Code, FName("Kimodo.SectionTooShort"));
		TestTrue(TEXT("The one frame warning blocks generation"), Warning.bBlocksGeneration);
		TestFalse(TEXT("Warnings explain the problem"), Warning.Message.IsEmpty());
	}
	TArray<FString> Descriptions;
	TArray<int32> SegmentFrames;
	Generator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentFrames);
	TestTrue(TEXT("Warning segmentation matches the inference segments"), SegmentFrames == ExpectedSegments);
	Channel.Reset();
	Generator->SetAnimDescription(FString());
	Section->SetRange(TRange<FFrameNumber>(0, 1600));
	Section->SetNeedsRegenerate(true);
	TestTrue(TEXT("Editing an already-dirty section clears obsolete warnings"), Section->GetGenerationWarnings().IsEmpty());
	TestTrue(TEXT("Two frames enable generation"), Section->CanGenerateAnimation());
	return true;
}

// 1. Create a Kimodo character and, in a latent command, wait up to 30 seconds until the editor can transact, then set 24000 ticks and a two model frame section.
// 2. Shorten the section to one model frame inside a transaction and verify it cannot generate, direct generation fails, and neither the section Generate action nor Generate All queues a request.
// 3. Undo and verify the two frame range returns with no warnings and generation allowed.
// 4. Set eight variations on a 600 model frame section and verify exactly one advisory warning, that the section can still generate, and that the Generate action queues a request.
// 5. Clear the section and verify the queued request is canceled before inference.
// 6. Cleanup: the shared fixture closes the sequence, resets the undo history and restores Live Updates when the latent command releases it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoGenerationWarningIntegrationTest, "Animation.AnimGenOffline.Kimodo.Integration.WarningGenerationGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoGenerationWarningIntegrationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::Kimodo::Tests;
	const TSharedRef<FGenerationCharacter> Character = MakeShared<FGenerationCharacter>(TEXT("LS_KimodoWarningGuards"));
	if (!Character->Initialize(*this))
	{
		return false;
	}
	const double StartTime = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Character, StartTime]()
		{
			if (FPlatformTime::Seconds() - StartTime > 30.0)
			{
				AddError(TEXT("The editor did not become ready for the warning undo test."));
				return true;
			}
			if (!GEditor || !GEditor->CanTransact())
			{
				return false;
			}
			// Re-resolved after the wait loop above, which can run for 30 seconds before this body runs.
			const TSharedPtr<ISequencer> Sequencer = Character->Sequence.GetSequencer();
			UAnimGenOfflineGeneratorSection* SectionPtr = Character->Creation.GeneratorSection.Get();
			UMovieScene* MovieScene = Character->Sequence.GetMovieScene();
			if (!TestNotNull(TEXT("Sequencer survives the readiness wait"), Sequencer.Get()) || !Sequencer ||
				!TestNotNull(TEXT("Generator section survives the readiness wait"), SectionPtr) || !SectionPtr ||
				!TestNotNull(TEXT("Movie scene survives the readiness wait"), MovieScene) || !MovieScene)
			{
				return true;
			}
			UAnimGenOfflineGeneratorSection& Section = *SectionPtr;
			MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
			Section.SetRange(TRange<FFrameNumber>(0, 1600));
			Section.SetNeedsRegenerate(true);
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Shorten Kimodo section")));
				TestTrue(TEXT("The resize is recorded in the transaction buffer"), Section.Modify());
				Section.SetRange(TRange<FFrameNumber>(0, 800));
				Section.SetNeedsRegenerate(true);
			}
			TestFalse(TEXT("One model frame disables the section's Generate action"), Section.CanGenerateAnimation());
			TestFalse(TEXT("Direct generation refuses one frame before inference"), Character->Editor->Generate(*Sequencer));
			FAnimGenOfflineEditorHelpers::GenerateAnimation(*Sequencer, Section);
			TestFalse(TEXT("The section action cannot enqueue blocked input"), FAnimGenOfflineModule::GetGenerationProgress(&Section).IsSet());
			FAnimGenOfflineEditorHelpers::GenerateAllAnimations(*Sequencer);
			TestFalse(TEXT("Generate All skips a blocked section"), FAnimGenOfflineModule::GetGenerationProgress(&Section).IsSet());
			TestTrue(TEXT("Undo restores the previous section duration"), UE::AnimGenOffline::Tests::FAnimGenOfflineTargetPoseKeyingDriver::Undo());
			TestTrue(TEXT("Undo restores the two-frame range"), Section.GetRange() == TRange<FFrameNumber>(0, 1600));
			TestTrue(TEXT("Undo restores generation eligibility"), Section.CanGenerateAnimation());
			TestTrue(TEXT("Undo clears the blocking warning"), Section.GetGenerationWarnings().IsEmpty());
			UKimodoPoseGenerator* KimodoGenerator = Cast<UKimodoPoseGenerator>(Section.GetPoseGenerator());
			if (!TestNotNull(TEXT("The section has a Kimodo generator"), KimodoGenerator) || !KimodoGenerator)
			{
				return true;
			}
			KimodoGenerator->SetNumVariations(8);
			Section.SetRange(TRange<FFrameNumber>(0, 600 * 800));
			Section.SetNeedsRegenerate(true);
			TestTrue(TEXT("More variations than the frame budget holds only warn"), Section.CanGenerateAnimation());
			TestEqual(TEXT("More variations than the frame budget holds register one advisory"), Section.GetGenerationWarnings().Num(), 1);
			FAnimGenOfflineEditorHelpers::GenerateAnimation(*Sequencer, Section);
			TestTrue(TEXT("Advisory warnings allow requests to queue"), FAnimGenOfflineModule::GetGenerationProgress(&Section).IsSet());
			FAnimGenOfflineEditorHelpers::ClearAnimation(Section);
			TestFalse(TEXT("Clearing the section cancels the queued request before any inference starts"),
				FAnimGenOfflineModule::GetGenerationProgress(&Section).IsSet());
			return true;
		}));
	return true;
}

// 1. Create a transient movie scene and a Kimodo section with an inclusive range from tick 0 to tick 0, which has no duration.
// 2. With and without a description override, seed the output arrays with old values, request the segments and verify both arrays are cleared.
// 3. Set a range from tick 0 to tick 1 and, with and without the override, verify one segment of one model frame with the override text or the Neutral Locomotion default.
// 4. Cleanup: the transient objects are released with the movie scene.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoZeroFrameSegmentsClearPreviousResultsTest, "Animation.AnimGenOffline.Kimodo.Validation.ZeroFrameSegmentsClearPreviousResults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoZeroFrameSegmentsClearPreviousResultsTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UMovieScene> MovieScene(NewObject<UMovieScene>());
	MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
	UAnimGenOfflineGeneratorSection* Section = NewObject<UAnimGenOfflineGeneratorSection>(MovieScene.Get());
	UKimodoPoseGenerator* Generator = NewObject<UKimodoPoseGenerator>(Section);
	Section->SetPoseGenerator(Generator, false);
	Section->SetRange(TRange<FFrameNumber>::Inclusive(FFrameNumber(0), FFrameNumber(0)));
	for (const bool bOverride : {false, true})
	{
		Generator->SetAnimDescription(bOverride ? TEXT("Walk") : TEXT(""));
		TArray<FString> Descriptions = {TEXT("Old description")};
		TArray<int32> SegmentFrames = {10};
		Generator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentFrames);
		TestTrue(TEXT("Zero duration clears descriptions"), Descriptions.IsEmpty());
		TestTrue(TEXT("Zero duration clears segment lengths"), SegmentFrames.IsEmpty());
	}
	Section->SetRange(TRange<FFrameNumber>(0, 1));
	for (const bool bOverride : {false, true})
	{
		Generator->SetAnimDescription(bOverride ? TEXT("Walk") : TEXT(""));
		TArray<FString> Descriptions;
		TArray<int32> SegmentFrames;
		Generator->GetAnimDescriptionSegments(*Section, Descriptions, SegmentFrames);
		if (TestEqual(TEXT("Positive duration retains its prompt"), Descriptions.Num(), 1))
		{
			TestEqual(TEXT("Positive duration resolves the override or the neutral fallback"), Descriptions[0],
				bOverride ? FString(TEXT("Walk")) : FString(TEXT("Neutral Locomotion")));
		}
		if (TestEqual(TEXT("Positive duration retains one segment"), SegmentFrames.Num(), 1))
		{
			TestEqual(TEXT("Positive duration rounds up to one model frame"), SegmentFrames[0], 1);
		}
	}
	return true;
}

namespace UE::Kimodo::Tests
{
	struct FGenerationOriginOutput
	{
		FReferenceSkeleton RefSkeleton;
		FAnimGenOfflineInferenceOutput Output;

		FGenerationOriginOutput()
		{
			FReferenceSkeletonModifier Modifier(RefSkeleton, nullptr);
			Modifier.Add(FMeshBoneInfo("root", TEXT("root"), INDEX_NONE), FTransform::Identity);
			Modifier.Add(FMeshBoneInfo("RightLeg", TEXT("RightLeg"), 0), FTransform(FVector(0.0, 10.0, 0.0)));
			Modifier.Add(FMeshBoneInfo("LeftLeg", TEXT("LeftLeg"), 0), FTransform(FVector(0.0, -10.0, 0.0)));
			Output.NumFrames = 30;
			Output.FrameRate = 30;
			Output.BoneNames = { TEXT("root"), TEXT("RightLeg"), TEXT("LeftLeg") };
			Output.PositionValues.Init(0.0f, Output.NumFrames * 9);
			Output.RotationValues.Init(0.0f, Output.NumFrames * 12);
			Output.ContactPointNames = { TEXT("RightLeg"), TEXT("LeftLeg") };
			Output.ContactFlags.Init(1, Output.NumFrames * 2);
			for (int32 FrameIndex = 0; FrameIndex < Output.NumFrames; ++FrameIndex)
			{
				Output.PositionValues[FrameIndex * 3] = FrameIndex * 0.1f;
				Output.PositionValues[(Output.NumFrames + FrameIndex) * 3 + 2] = 0.1f;
				Output.PositionValues[(Output.NumFrames * 2 + FrameIndex) * 3 + 2] = -0.1f;
				for (int32 BoneIndex = 0; BoneIndex < Output.BoneNames.Num(); ++BoneIndex)
				{
					Output.RotationValues[(BoneIndex * Output.NumFrames + FrameIndex) * 4 + 3] = 1.0f;
				}
			}
		}
	};
}

// 1. Build synthetic Kimodo output of 30 frames with a root moving 10 cm per frame, two legs and contact flags on both feet.
// 2. For both actor movement modes and two request origins rotated by 37 degrees, finalize the output with a transient editor and section.
// 3. Verify the world root is the origin plus the root travel without rotation, the child keeps its local offset, and the foot contact is kept and restored to world space.
// 4. Cleanup: the transient objects are released by TStrongObjectPtr.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoGenerationOriginFinalizeTest, "Animation.AnimGenOffline.Kimodo.Numerical.GenerationOriginFinalize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoGenerationOriginFinalizeTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests;
	const FGenerationOriginOutput Fixture;
	TStrongObjectPtr<UKimodoPoseGeneratorEditor> Editor(NewObject<UKimodoPoseGeneratorEditor>());
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>());
	const FVector Offsets[] = { FVector(400.0, 0.0, 0.0), FVector(0.0, -400.0, 250.0) };
	for (const bool bMoveActor : { false, true })
	{
		for (const FVector& Offset : Offsets)
		{
			FAnimGenOfflineInferenceInput Input;
			Input.bMoveActorWithAnimation = bMoveActor;
			Input.InitialTransform = FTransform(FRotator(0.0, 37.0, 0.0), Offset);
			Input.RootTrajectoryTransforms.Init(Input.InitialTransform, Fixture.Output.NumFrames);
			FAnimGenOfflineFrameData Data;
			if (!TestEqual(TEXT("Finalization succeeds"), Editor->FinalizeFrameData(*Section, Fixture.RefSkeleton, Input, Fixture.Output, Data), 0))
			{
				return false;
			}
			for (int32 FrameIndex = 0; FrameIndex < Data.GetNumFrames(); ++FrameIndex)
			{
				const FTransform WorldRoot = Data.GetTransformForBone(FrameIndex, 0) * Data.GetTrajectoryTransforms()[FrameIndex];
				const FVector ExpectedRoot = Offset + FVector(FrameIndex * 10.0, 0.0, 0.0);
				TestTrue(TEXT("Root restores the request origin exactly once without rotating the output"), WorldRoot.GetLocation().Equals(ExpectedRoot, 0.001));
				TestTrue(TEXT("Child local position is not translated"), Data.GetTransformForBone(FrameIndex, 1).GetLocation().Equals(FVector(0.0, 10.0, 0.0), 0.001));
				FVector ContactPosition;
				TestTrue(TEXT("Foot contact is retained"), Section->GetFootContactDebugData().TryGetContactPosition(0, FrameIndex, ContactPosition));
				TestTrue(TEXT("Foot contact is restored to world space"), ContactPosition.Equals(ExpectedRoot + FVector(0.0, 10.0, 0.0), 0.001));
			}
		}
	}

	return true;
}

// 1. Finalize scaled Main Mesh output with both actor movement modes, then verify root, child, trajectory, and contact transforms.
// 2. Reject nonuniform scale and verify no valid output remains.
// 3. Cleanup: the transient editor and section are released by TStrongObjectPtr.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoMainMeshScaleFinalizeTest, "Animation.AnimGenOffline.Kimodo.Numerical.MainMeshScaleFinalize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoMainMeshScaleFinalizeTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests;
	const FGenerationOriginOutput Fixture;
	TStrongObjectPtr<UKimodoPoseGeneratorEditor> EditorStorage(NewObject<UKimodoPoseGeneratorEditor>());
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> SectionStorage(NewObject<UAnimGenOfflineGeneratorSection>());
	UKimodoPoseGeneratorEditor* Editor = EditorStorage.Get();
	UAnimGenOfflineGeneratorSection* Section = SectionStorage.Get();
	if (!Editor || !Section)
	{
		AddError(TEXT("The scale test objects could not be created."));
		return false;
	}
	const FTransform MainMeshToActor(FRotator(0.0, -90.0, 0.0), FVector(40.0, -25.0, 75.0));
	const FTransform ActorWorld(FRotator(0.0, 37.0, 0.0), FVector(300.0, -200.0, 50.0), FVector(2.0));
	const FTransform InitialFrame = MainMeshToActor * ActorWorld;
	for (bool bMoveActor : {false, true})
	{
		FAnimGenOfflineInferenceInput Input;
		Input.bMoveActorWithAnimation = bMoveActor;
		Input.BoolParams.Add(TEXT("use_main_mesh_frame"), true);
		Input.InitialTransform = InitialFrame;
		Input.RootTrajectoryTransforms.Init(InitialFrame, Fixture.Output.NumFrames);
		FAnimGenOfflineFrameData Data;
		if (!TestEqual(TEXT("Scaled Main Mesh output finalizes"), Editor->FinalizeFrameData(*Section, Fixture.RefSkeleton, Input, Fixture.Output, Data), 0))
		{
			return false;
		}
		const TArray<FTransform>& Trajectory = Data.GetTrajectoryTransforms();
		if (Trajectory.Num() != Fixture.Output.NumFrames)
		{
			AddError(TEXT("Scaled finalization must preserve every trajectory frame."));
			return false;
		}
		TestEqual(TEXT("Generated movement retains its actor-driving mode"), Data.ShouldTrajectoryDriveActor(), bMoveActor);
		for (int32 FrameIndex = 0; FrameIndex < Fixture.Output.NumFrames; ++FrameIndex)
		{
			const FTransform& LocalRoot = Data.GetTransformForBone(FrameIndex, 0);
			const FTransform WorldRoot = LocalRoot * Trajectory[FrameIndex];
			const FVector ExpectedRoot = InitialFrame.GetTranslation() + FVector(FrameIndex * 20.0, 0.0, 0.0);
			TestTrue(TEXT("Model root travel restores scale and offset exactly once"), WorldRoot.GetTranslation().Equals(ExpectedRoot, 0.001));
			TestTrue(TEXT("The component trajectory retains uniform world scale"), Trajectory[FrameIndex].GetScale3D().Equals(FVector(2.0), 0.001));
			TestTrue(TEXT("The rebased root retains unit local scale"), LocalRoot.GetScale3D().Equals(FVector::OneVector, 0.001));
			TestTrue(TEXT("Nonroot local translations remain unscaled"), Data.GetTransformForBone(FrameIndex, 1).GetTranslation().Equals(FVector(0.0, 10.0, 0.0), 0.001));
			TestTrue(TEXT("Reconstructed root rotation does not contain scale"), WorldRoot.GetRotation().Equals(FQuat::Identity, 0.001));
			FVector ContactPosition;
			if (!Section->GetFootContactDebugData().TryGetContactPosition(0, FrameIndex, ContactPosition))
			{
				AddError(TEXT("The scaled foot contact sample is missing."));
				return false;
			}
			TestTrue(TEXT("FK contact offsets include uniform world scale"), ContactPosition.Equals(ExpectedRoot + FVector(0.0, 20.0, 0.0), 0.001));
		}
	}
	FAnimGenOfflineInferenceInput InvalidInput;
	InvalidInput.bMoveActorWithAnimation = true;
	InvalidInput.BoolParams.Add(TEXT("use_main_mesh_frame"), true);
	InvalidInput.InitialTransform = FTransform(FQuat::Identity, FVector::ZeroVector, FVector(2.0, 1.0, 2.0));
	FAnimGenOfflineFrameData InvalidData;
	AddExpectedError(TEXT("The initial Main Mesh transform must have positive uniform scale"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("Nonuniform request scale is rejected before publication"), Editor->FinalizeFrameData(*Section, Fixture.RefSkeleton, InvalidInput, Fixture.Output, InvalidData), -1);
	TestFalse(TEXT("Rejected scale leaves no valid output"), InvalidData.IsValid());
	return true;
}

// 1. Create a transient Kimodo editor at an origin of 100 cm on X with a valid one bone pose at frame 3 for the left hand and a pose without positions at frame 7 for the left foot.
// 2. Set the pose and effector constraints and verify the expected skip error, that only frame 3 is packed with its effector, one bone of positions and rotations, one full body flag, and a position relative to the origin in meters.
// 3. Add a transform key at frame 5 and verify the implicit frame 0 anchor, both key buffer sizes and an origin relative position.
// 4. With an origin scaled by 2, verify the pose position removes the scale before the meter conversion and swaps UE Y and Z into model Z and Y.
// 5. With a Main Mesh offset under a scaled actor, verify the initial anchor is zero, the key positions follow the actor rotation before scale normalization, and the packed heading includes the mesh to actor rotation.
// 6. Cleanup: the editor is released by TStrongObjectPtr.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoInvalidPoseConstraintTest, "Animation.AnimGenOffline.Kimodo.Numerical.InvalidPoseConstraints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoInvalidPoseConstraintTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UKimodoPoseGeneratorEditor> EditorStorage(NewObject<UKimodoPoseGeneratorEditor>());
	UKimodoPoseGeneratorEditor* Editor = EditorStorage.Get();
	if (!Editor)
	{
		AddError(TEXT("The constraint test editor could not be created."));
		return false;
	}
	Editor->InitialTransform = FTransform(FVector(100.0, 0.0, 0.0));
	FAnimGenOfflineTargetPoseData Data;
	Data.BoneNames.Add(FName("root"));
	FAnimGenOfflineTargetPoseKeyframe& ValidKey = Data.PoseKeyframes.AddDefaulted_GetRef();
	ValidKey.FrameIndex = 3;
	ValidKey.BonePositions.Add(FVector3f(200.0f, 0.0f, 0.0f));
	ValidKey.BoneRotations.Add(FQuat4f::Identity);
	ValidKey.Effectors = EAnimGenOfflineEffector::LeftHand;
	FAnimGenOfflineTargetPoseKeyframe InvalidKey = ValidKey;
	InvalidKey.FrameIndex = 7;
	InvalidKey.BonePositions.Reset();
	InvalidKey.Effectors = EAnimGenOfflineEffector::LeftFoot;
	Data.PoseKeyframes.Add(MoveTemp(InvalidKey));
	AddExpectedError(TEXT("Skipping target pose at frame 7"), EAutomationExpectedErrorFlags::Contains, 1);
	Editor->SetTargetPoseConstraints(Data);
	Editor->SetEffectorTargetConstraints(Data);
	TestTrue(TEXT("Only the valid pose frame is packed"), Editor->TargetPoseFrameIndices == TArray<int32>({3}));
	TestTrue(TEXT("Only the valid effector references a packed frame"), Editor->TargetEffectorFrameIndices == TArray<int32>({3}));
	TestEqual(TEXT("Packed positions match one bone"), Editor->TargetPosePositions.Num(), 3);
	TestEqual(TEXT("Packed rotations match one bone"), Editor->TargetPoseRotations.Num(), 4);
	TestEqual(TEXT("Full body flags match packed frames"), Editor->TargetPoseFullBodyFlags.Num(), 1);
	if (Editor->TargetPosePositions.Num() == 3)
	{
		TestTrue(TEXT("Packed pose is relative to the origin"), FMath::IsNearlyEqual(Editor->TargetPosePositions[0], 1.0f));
	}

	FAnimGenOfflineTargetTransformKeyframe& TransformKey = Data.TransformKeyframes.AddDefaulted_GetRef();
	TransformKey.FrameIndex = 5;
	TransformKey.Transform = FTransform(FVector(200.0, 0.0, 0.0));
	Editor->SetTargetTransformConstraints(Data, Editor->InitialTransform);
	TestTrue(TEXT("Transform keys include the initial anchor"), Editor->TargetTransformFrameIndices == TArray<int32>({0, 5}));
	TestEqual(TEXT("Transform positions match both keys"), Editor->TargetTransformPositions.Num(), 6);
	TestEqual(TEXT("Transform rotations match both keys"), Editor->TargetTransformOrientations.Num(), 8);
	if (Editor->TargetTransformPositions.Num() == 6)
	{
		TestTrue(TEXT("Packed transform is relative to the origin"), FMath::IsNearlyEqual(Editor->TargetTransformPositions[3], 1.0f));
	}

	Data.PoseKeyframes.SetNum(1);
	Editor->InitialTransform = FTransform(FQuat::Identity, FVector(100.0, 200.0, 300.0), FVector(2.0));
	Data.PoseKeyframes[0].BonePositions[0] = FVector3f(300.0f, 600.0f, 900.0f);
	Editor->SetTargetPoseConstraints(Data, 2.0);
	if (Editor->TargetPosePositions.Num() != 3)
	{
		AddError(TEXT("The scaled pose must contain one packed bone."));
		return false;
	}
	TestTrue(TEXT("Pose X removes component scale before converting centimeters to meters"), FMath::IsNearlyEqual(Editor->TargetPosePositions[0], 1.0f));
	TestTrue(TEXT("Pose model Y receives normalized UE Z"), FMath::IsNearlyEqual(Editor->TargetPosePositions[1], 3.0f));
	TestTrue(TEXT("Pose model Z receives normalized UE Y"), FMath::IsNearlyEqual(Editor->TargetPosePositions[2], 2.0f));

	const FTransform MainMeshToActor(FRotator(0.0, 90.0, 0.0), FVector(25.0, 0.0, 50.0));
	const FTransform InitialActor(FQuat::Identity, FVector(100.0, 200.0, 300.0), FVector(2.0));
	Editor->InitialTransform = MainMeshToActor * InitialActor;
	Data.TransformKeyframes[0].Transform = MainMeshToActor * FTransform(FRotator(0.0, 90.0, 0.0), FVector(300.0, 200.0, 300.0), FVector(2.0));
	Editor->SetTargetTransformConstraints(Data, Editor->InitialTransform, 2.0);
	if (Editor->TargetTransformPositions.Num() != 6 || Editor->TargetTransformOrientations.Num() != 8)
	{
		AddError(TEXT("The scaled transform must retain the initial anchor and authored key."));
		return false;
	}
	TestTrue(TEXT("The initial Main Mesh anchor is not converted from actor space twice"), FMath::IsNearlyZero(Editor->TargetTransformPositions[0]) &&
		FMath::IsNearlyZero(Editor->TargetTransformPositions[1]) && FMath::IsNearlyZero(Editor->TargetTransformPositions[2]));
	TestTrue(TEXT("Actor rotation moves the offset mesh before scale normalization"), FMath::IsNearlyEqual(Editor->TargetTransformPositions[3], 0.75f));
	TestTrue(TEXT("The fixed vertical offset cancels between component frames"), FMath::IsNearlyZero(Editor->TargetTransformPositions[4]));
	TestTrue(TEXT("The rotated horizontal offset reaches the model Z coordinate"), FMath::IsNearlyEqual(Editor->TargetTransformPositions[5], 0.25f));
	const FQuat PackedRotation(Editor->TargetTransformOrientations[5], Editor->TargetTransformOrientations[6],
		Editor->TargetTransformOrientations[7], Editor->TargetTransformOrientations[4]);
	TestTrue(TEXT("Sparse heading includes the mesh-to-actor rotation"), FMath::IsNearlyEqual(FMath::Abs(PackedRotation.Y), 1.0, 0.001) &&
		FMath::IsNearlyZero(PackedRotation.X, 0.001) && FMath::IsNearlyZero(PackedRotation.Z, 0.001) && FMath::IsNearlyZero(PackedRotation.W, 0.001));
	return true;
}

// 1. For the FreeX, FreeYZRotated, Trajectory (Sequencer movement) or AuthoredTargets case, create a Kimodo character at the origin and another at the case offset, both facing 37 degrees except for FreeX. AuthoredTargets adds a target pose, a target transform and a left hand effector key.
// 2. Gather each placement and verify the world origin in the request, that the initial transform matches dense sampling, that gathering and sampling keep the playhead, and that only Trajectory keeps one trajectory transform per frame.
// 3. Move the actor and verify a reusable gather hits the cache with unchanged samples, then shorten the section and verify the miss resamples the moved actor.
// 4. Verify trajectory, target transform and target pose positions match between placements where the case fills them and are empty otherwise, and that the heading is unchanged. AuthoredTargets also checks pose positions exist and two transform frames.
// 5. Cleanup: each placement's fixture closes its sequence, resets the undo history and restores Live Updates.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoGenerationOriginInputsTest, "Animation.AnimGenOffline.Kimodo.Integration.GenerationOriginInputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoGenerationOriginInputsTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	const TArray<FString> CaseNames = { TEXT("FreeX"), TEXT("FreeYZRotated"), TEXT("Trajectory"), TEXT("AuthoredTargets") };
	OutBeautifiedNames.Append(CaseNames);
	OutTestCommands.Append(CaseNames);
}

bool FKimodoGenerationOriginInputsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests;
	const FVector Offset = Parameters == TEXT("FreeX") ? FVector(400.0, 0.0, 0.0) : FVector(-400.0, 250.0, 125.0);
	const FRotator Facing(0.0, Parameters == TEXT("FreeX") ? 0.0 : 37.0, 0.0);
	FAnimGenOfflineInferenceInput Inputs[2];
	for (int32 PlacementIndex = 0; PlacementIndex < 2; ++PlacementIndex)
	{
		FGenerationCharacter Character(FString::Printf(TEXT("LS_KimodoOrigin_%s_%d"), *Parameters, PlacementIndex));
		if (!Character.Initialize(*this))
		{
			return false;
		}
		UAnimGenOfflineGeneratorSection* SectionPtr = Character.Creation.GeneratorSection.Get();
		AActor* PlacedActor = Character.Creation.MainActor.Get();
		if (!SectionPtr || !PlacedActor || !Character.Editor.Get() || !Character.Mesh.Get())
		{
			AddError(TEXT("The generation character is incomplete"));
			return false;
		}
		UAnimGenOfflineGeneratorSection& Section = *SectionPtr;
		Section.SetDurationInSeconds(1.0);
		UKimodoPoseGenerator* Generator = Character.Editor->GetKimodoPoseGenerator();
		if (!Generator)
		{
			AddError(TEXT("Kimodo generator is unavailable"));
			return false;
		}
		Generator->SetMovementSource(Parameters == TEXT("Trajectory")
			? EAnimGenOfflineMovementSource::Sequencer : EAnimGenOfflineMovementSource::GeneratedAnimation);
		PlacedActor->SetActorTransform(FTransform(Facing, PlacementIndex == 0 ? FVector::ZeroVector : Offset));
		const TSharedPtr<ISequencer> Sequencer = Character.Sequence.GetSequencer();
		if (!Sequencer.IsValid())
		{
			AddError(TEXT("Sequencer is unavailable"));
			return false;
		}
		if (Parameters == TEXT("AuthoredTargets"))
		{
			FMovieSceneAudioTriggerChannel* PoseChannel = Generator->GetTargetPoseChannel();
			FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel();
			if (!PoseChannel || !TransformChannel)
			{
				AddError(TEXT("Target channels are unavailable"));
				return false;
			}
			PoseChannel->GetData().AddKey(8000, true);
			TransformChannel->GetData().AddKey(16000, true);
			Sequencer->SetGlobalTime(FFrameTime(12000), true);
			if (!TestTrue(TEXT("Effector target authors"), UE::AnimGenOffline::AddEffectorTargetKeyAtPlayhead(*Sequencer, Section, EAnimGenOfflineEffector::LeftHand)))
			{
				return false;
			}
		}
		const FQualifiedFrameTime OriginalTime = Sequencer->GetGlobalTime();
		const FFrameTime OriginalLocalTime = Sequencer->GetLocalTime().Time;
		if (!TestTrue(TEXT("Placed character gathers"), Character.Editor->GatherInputs(Section, Character.Mesh->GetRefSkeleton(), *Sequencer, Inputs[PlacementIndex], false)))
		{
			return false;
		}
		const FAnimGenOfflineInferenceInput& Input = Inputs[PlacementIndex];
		TestTrue(TEXT("World origin remains in the request snapshot"), Input.InitialTransform.GetLocation().Equals(PlacementIndex == 0 ? FVector::ZeroVector : Offset, 0.001));
		TestEqual(TEXT("Gathering preserves the global playhead"), Sequencer->GetGlobalTime().Time, OriginalTime.Time);
		TestEqual(TEXT("Gathering preserves the local playhead"), Sequencer->GetLocalTime().Time, OriginalLocalTime);
		TArray<FTransform> ReferenceTrajectory;
		if (!UE::AnimGenOffline::FAnimGenOfflineEditorHelpers::SampleTrajectory(
			*Sequencer, Section, ReferenceTrajectory, Generator->GetModelFrameRate()) || ReferenceTrajectory.IsEmpty())
		{
			AddError(TEXT("Reference trajectory sampling failed"));
			return false;
		}
		TestTrue(TEXT("Initial transform matches dense trajectory sampling"), Input.InitialTransform.Equals(ReferenceTrajectory[0], 0.001));
		TestEqual(TEXT("Sampling preserves the playhead"), Sequencer->GetGlobalTime().Time, OriginalTime.Time);
		TestEqual(TEXT("Generated movement only retains the initial transform"), Input.RootTrajectoryTransforms.Num(),
			Parameters == TEXT("Trajectory") ? Input.NumFramesToGenerate : 1);

		// Moving the actor without touching the cache key must not reach the reused buffers, so a hit is
		// observable as an unchanged origin while the following miss has to resample the moved actor.
		const FVector ProbeLocation = PlacedActor->GetActorLocation() + FVector(0.0, 0.0, 300.0);
		PlacedActor->SetActorLocation(ProbeLocation);
		FAnimGenOfflineInferenceInput CachedInput;
		TestTrue(TEXT("Cached trajectory gathers"), Character.Editor->GatherInputs(Section, Character.Mesh->GetRefSkeleton(), *Sequencer, CachedInput, true));
		TestTrue(TEXT("Cached trajectory is not rebased twice"), CachedInput.TrajectoryPositions == Input.TrajectoryPositions);
		TestTrue(TEXT("The reusable gather hits the trajectory cache instead of resampling"),
			CachedInput.InitialTransform.GetLocation().Equals(Input.InitialTransform.GetLocation(), 0.001));

		// The section range is part of the cache key, so shortening it forces the miss branch.
		Section.SetDurationInSeconds(0.5);
		FAnimGenOfflineInferenceInput ResampledInput;
		TestTrue(TEXT("Invalidated trajectory gathers"), Character.Editor->GatherInputs(Section, Character.Mesh->GetRefSkeleton(), *Sequencer, ResampledInput, true));
		TestTrue(TEXT("A changed section range misses the trajectory cache and resamples the moved actor"),
			ResampledInput.InitialTransform.GetLocation().Equals(ProbeLocation, 0.001));
	}

	// GatherInputs only fills a buffer for the cases that drive it, so each comparison declares whether
	// it expects values. An empty buffer where data belongs fails instead of comparing nothing.
	const bool bExpectsTrajectoryBuffers = Parameters == TEXT("Trajectory");
	const bool bExpectsTransformTargets = !bExpectsTrajectoryBuffers;
	const bool bExpectsPoseTargets = Parameters == TEXT("AuthoredTargets");
	const auto ComparePositions = [this](const TCHAR* BufferName, const TArray<float>& Baseline,
		const TArray<float>& Translated, bool bExpectsValues)
	{
		if (!bExpectsValues)
		{
			TestTrue(FString::Printf(TEXT("%s stays empty for this case"), BufferName), Baseline.IsEmpty() && Translated.IsEmpty());
			return;
		}
		if (!TestFalse(FString::Printf(TEXT("%s carries values to compare"), BufferName), Baseline.IsEmpty()))
		{
			return;
		}
		if (!TestEqual(TEXT("Position buffer sizes match"), Translated.Num(), Baseline.Num()))
		{
			return;
		}
		for (int32 ValueIndex = 0; ValueIndex < Baseline.Num(); ++ValueIndex)
		{
			if (!FMath::IsNearlyEqual(Baseline[ValueIndex], Translated[ValueIndex], 0.00001f))
			{
				AddError(FString::Printf(TEXT("Placement changed %s value %d from %.6f to %.6f"), BufferName,
					ValueIndex, Baseline[ValueIndex], Translated[ValueIndex]));
				return;
			}
		}
	};
	ComparePositions(TEXT("Trajectory positions"), Inputs[0].TrajectoryPositions, Inputs[1].TrajectoryPositions, bExpectsTrajectoryBuffers);
	ComparePositions(TEXT("Target transform positions"), Inputs[0].FloatArrayParams.FindChecked(TEXT("target_transform_positions")),
		Inputs[1].FloatArrayParams.FindChecked(TEXT("target_transform_positions")), bExpectsTransformTargets);
	ComparePositions(TEXT("Target pose positions"), Inputs[0].FloatArrayParams.FindChecked(TEXT("target_pose_positions")),
		Inputs[1].FloatArrayParams.FindChecked(TEXT("target_pose_positions")), bExpectsPoseTargets);
	TestTrue(TEXT("Placement does not change the heading"), Inputs[0].TrajectoryOrientations == Inputs[1].TrajectoryOrientations);
	if (bExpectsTrajectoryBuffers)
	{
		TestFalse(TEXT("A followed trajectory ships orientations to compare"), Inputs[0].TrajectoryOrientations.IsEmpty());
	}
	else
	{
		TestTrue(TEXT("An unfollowed trajectory ships no orientations"), Inputs[0].TrajectoryOrientations.IsEmpty());
	}
	if (Parameters == TEXT("AuthoredTargets"))
	{
		TestFalse(TEXT("Full body and effector positions are exercised"), Inputs[0].FloatArrayParams.FindChecked(TEXT("target_pose_positions")).IsEmpty());
		TestEqual(TEXT("Authored transform and initial anchor are present"), Inputs[0].IntArrayParams.FindChecked(TEXT("target_transform_frame_indices")).Num(), 2);
	}
	return true;
}

namespace UE::Kimodo::Tests
{
	static AActor* SpawnMainMeshCharacter(UWorld& World, USkeletalMesh& Mesh, const FTransform& ActorTransform, const FTransform& MainMeshToActor)
	{
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags = RF_Transient;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Actor = World.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Parameters);
		if (!Actor)
		{
			return nullptr;
		}
		USceneComponent* Root = NewObject<USceneComponent>(Actor, "CharacterRoot");
		if (!Root)
		{
			World.DestroyActor(Actor);
			return nullptr;
		}
		Actor->AddInstanceComponent(Root);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		for (FName ComponentName : {FName("SecondaryMesh"), FName("MainBody")})
		{
			USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>(Actor, ComponentName);
			if (!Component)
			{
				World.DestroyActor(Actor);
				return nullptr;
			}
			Actor->AddInstanceComponent(Component);
			Component->SetupAttachment(Root);
			Component->SetSkeletalMeshAsset(&Mesh);
			if (ComponentName == FName("MainBody"))
			{
				Component->SetRelativeTransform(MainMeshToActor);
				Component->SetVisibility(false);
			}
			Component->RegisterComponent();
		}
		Actor->SetActorTransform(ActorTransform);
		return Actor;
	}
}

// 1. Open a test sequence and spawn a transient actor scaled by 2, translated and rotated, with a secondary mesh and a hidden offset MainBody mesh, then adopt it as a Kimodo character with MainBody as the explicit Main Mesh.
// 2. SequencerTrajectory: add a transform track that moves the actor 600 cm in one second, gather, and verify the Main Mesh frame flag, the initial frame, the restored playhead, and 30 trajectory frames with world scale 2 and 0.1 m model travel per frame without vertical or lateral travel.
// 3. CacheAndRespawn: key a target transform, gather, verify the same frame checks and that the stationary target packs at the anchor, then verify a moved actor hits the cache, a scale of 3 misses it, an equivalent replacement actor keeps the identity and the samples, and a changed Main Mesh offset changes the identity and resamples.
// 4. Cleanup: close the sequence, deselect and destroy both spawned actors, then the fixture resets the undo history and restores Live Updates.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoMainMeshInputsTest, "Animation.AnimGenOffline.Kimodo.Integration.MainMeshInputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoMainMeshInputsTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	const TArray<FString> CaseNames = {TEXT("CacheAndRespawn"), TEXT("SequencerTrajectory")};
	OutBeautifiedNames.Append(CaseNames);
	OutTestCommands.Append(CaseNames);
}

bool FKimodoMainMeshInputsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::Kimodo::Tests;
	FGenerationCharacter Character(FString::Printf(TEXT("LS_KimodoMainMesh_%s"), *Parameters));
	const TSharedPtr<ISequencer> Sequencer = Character.Sequence.GetSequencer();
	UMovieScene* MovieScene = Character.Sequence.GetMovieScene();
	UWorld* World = Sequencer ? FAnimGenOfflineEditorHelpers::GetSequencerWorld(*Sequencer) : nullptr;
	const UKimodoPoseGenerator* Defaults = GetDefault<UKimodoPoseGenerator>();
	if (!Sequencer || !MovieScene || !World || !Defaults)
	{
		AddError(TEXT("The Main Mesh test could not open its sequence and editor world."));
		return false;
	}
	Character.Mesh.Reset(Cast<USkeletalMesh>(Defaults->GetGenerationSkeletalMeshPath().TryLoad()));
	USkeletalMesh* Mesh = Character.Mesh.Get();
	if (!Mesh)
	{
		AddError(TEXT("The SOMA generation mesh must be available for the Main Mesh test."));
		return false;
	}
	MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
	const FTransform MainMeshToActor(FRotator(0.0, -90.0, 0.0), FVector(40.0, -25.0, 75.0));
	const FTransform ActorTransform(FRotator(0.0, 37.0, 0.0), FVector(300.0, -200.0, 50.0), FVector(2.0));
	AActor* Actor = SpawnMainMeshCharacter(*World, *Mesh, ActorTransform, MainMeshToActor);
	AActor* ReplacementActor = nullptr;
	ON_SCOPE_EXIT
	{
		Character.Sequence.Close();
		if (GEditor)
		{
			AActor* const CleanupActors[] = {Actor, ReplacementActor};
			TInlineComponentArray<UActorComponent*> CleanupComponents;
			for (AActor* CleanupActor : CleanupActors)
			{
				if (!CleanupActor || !IsValid(CleanupActor))
				{
					continue;
				}
				CleanupComponents.Reset();
				CleanupActor->GetComponents(CleanupComponents);
				for (UActorComponent* Component : CleanupComponents)
				{
					if (Component)
					{
						GEditor->SelectComponent(Component, false, true, true);
					}
				}
				GEditor->SelectActor(CleanupActor, false, true, true);
			}
		}
		if (World && IsValid(Actor))
		{
			World->DestroyActor(Actor);
		}
		if (World && IsValid(ReplacementActor))
		{
			World->DestroyActor(ReplacementActor);
		}
	};
	if (!Actor)
	{
		AddError(TEXT("The Main Mesh test actor could not be spawned."));
		return false;
	}
	TStrongObjectPtr<UKimodoPoseGenerator> GeneratorStorage(NewObject<UKimodoPoseGenerator>());
	UKimodoPoseGenerator* Generator = GeneratorStorage.Get();
	if (!Generator)
	{
		AddError(TEXT("The Main Mesh test generator could not be created."));
		return false;
	}
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput CreationInput;
	CreationInput.ExistingActor = Actor;
	CreationInput.MainMesh.ComponentPath.Add("MainBody");
	CreationInput.PoseGenerator = Generator;
	CreationInput.bCreateSpline = false;
	CreationInput.bAddTransformTrack = false;
	CreationInput.bSetupLayeredControlRig = false;
	CreationInput.bCreateDefaultPoseGenerator = false;
	if (!FAnimGenOfflineEditorHelpers::CreateCharacter(CreationInput, Character.Creation))
	{
		AddError(FString::Printf(TEXT("Could not adopt the Main Mesh test actor: %s"), *CreationInput.Error.ToString()));
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = Character.Creation.GeneratorSection.Get();
	Character.Editor.Reset(UKimodoPoseGeneratorEditor::MakeInstance(GetTransientPackage()));
	UKimodoPoseGeneratorEditor* Editor = Character.Editor.Get();
	USkeletalMeshComponent* MainMesh = CreationInput.MainMesh.ResolveComponent(*Actor);
	if (!Section || !Editor || !MainMesh)
	{
		AddError(TEXT("The adopted Main Mesh test character is incomplete."));
		return false;
	}
	Editor->SetPoseGenerator(Generator);
	Editor->Init();
	Section->SetDurationInSeconds(1.0);
	const bool bSequencerTrajectory = Parameters == TEXT("SequencerTrajectory");
	Generator->SetMovementSource(bSequencerTrajectory ? EAnimGenOfflineMovementSource::Sequencer : EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestTrue(TEXT("The test uses explicit component targeting"), Section->HasExplicitMainMesh());
	TestFalse(TEXT("The selected target is a hidden driver"), MainMesh->IsVisible());
	TestTrue(TEXT("The selected target is independent of the actor root"), MainMesh != Actor->GetRootComponent());
	const FTransform ExpectedInitialFrame = MainMeshToActor * ActorTransform;

	if (bSequencerTrajectory)
	{
		UMovieScene3DTransformTrack* TransformTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(Character.Creation.MainActorBinding);
		UMovieScene3DTransformSection* TransformSection = TransformTrack ? Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection()) : nullptr;
		if (!TransformTrack || !TransformSection)
		{
			AddError(TEXT("The trajectory test could not create actor transform channels."));
			return false;
		}
		TransformSection->SetRange(TRange<FFrameNumber>::All());
		TransformTrack->UMovieSceneTrack::AddSection(*TransformSection);
		const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		if (Channels.Num() != 9)
		{
			AddError(TEXT("Actor transform sampling requires nine transform channels."));
			return false;
		}
		const FRotator Rotation = ActorTransform.Rotator();
		const double DefaultsByChannel[] = {300.0, -200.0, 50.0, Rotation.Roll, Rotation.Pitch, Rotation.Yaw, 2.0, 2.0, 2.0};
		for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
		{
			FMovieSceneDoubleChannel* Channel = Channels[ChannelIndex];
			if (!Channel)
			{
				AddError(TEXT("An actor transform channel is unavailable."));
				return false;
			}
			Channel->SetDefault(DefaultsByChannel[ChannelIndex]);
		}
		FMovieSceneDoubleChannel* TranslationChannel = Channels[0];
		if (!TranslationChannel)
		{
			return false;
		}
		TranslationChannel->AddLinearKey(0, 300.0);
		TranslationChannel->AddLinearKey(24000, 900.0);
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
	}
	else
	{
		FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel();
		if (!TransformChannel)
		{
			AddError(TEXT("The Main Mesh test has no target transform channel."));
			return false;
		}
		TransformChannel->GetData().AddKey(16000, true);
	}

	Sequencer->SetLocalTimeDirectly(FFrameTime(8000));
	Sequencer->ForceEvaluate();
	const FFrameTime OriginalTime = Sequencer->GetLocalTime().Time;
	FAnimGenOfflineInferenceInput Input;
	if (!TestTrue(TEXT("The scaled assembled character gathers without model inference"), Editor->GatherInputs(*Section, Mesh->GetRefSkeleton(), *Sequencer, Input, false)))
	{
		return false;
	}
	TestTrue(TEXT("The request snapshots Main Mesh frame semantics"), Input.BoolParams.FindRef(TEXT("use_main_mesh_frame")));
	TestTrue(TEXT("Initial sampling preserves mesh translation, rotation, and world scale"), Input.InitialTransform.Equals(ExpectedInitialFrame, 0.001));
	TestEqual(TEXT("Gathering restores the Sequencer playhead"), Sequencer->GetLocalTime().Time, OriginalTime);
	if (bSequencerTrajectory)
	{
		if (Input.RootTrajectoryTransforms.Num() != 30 || Input.TrajectoryPositions.Num() != 90)
		{
			AddError(TEXT("A one-second Main Mesh trajectory must contain 30 frames."));
			return false;
		}
		for (int32 FrameIndex = 0; FrameIndex < 30; ++FrameIndex)
		{
			TestTrue(TEXT("Dense world trajectory retains component world scale"), Input.RootTrajectoryTransforms[FrameIndex].GetScale3D().Equals(FVector(2.0), 0.001));
			TestTrue(TEXT("Dense model travel removes scale around the component origin"), FMath::IsNearlyEqual(Input.TrajectoryPositions[FrameIndex * 3], FrameIndex * 0.1f, 0.00001f));
			TestTrue(TEXT("Fixed mesh offsets do not introduce model vertical travel"), FMath::IsNearlyZero(Input.TrajectoryPositions[FrameIndex * 3 + 1], 0.00001f));
			TestTrue(TEXT("Fixed mesh offsets do not introduce model lateral travel"), FMath::IsNearlyZero(Input.TrajectoryPositions[FrameIndex * 3 + 2], 0.00001f));
		}
		return true;
	}

	const TArray<float>* TargetPositions = Input.FloatArrayParams.Find(TEXT("target_transform_positions"));
	if (!TargetPositions || TargetPositions->Num() != 6)
	{
		AddError(TEXT("The Main Mesh request must contain its initial anchor and authored transform target."));
		return false;
	}
	for (float Position : *TargetPositions)
	{
		TestTrue(TEXT("A stationary actor target agrees with the offset Main Mesh anchor"), FMath::IsNearlyZero(Position, 0.00001f));
	}

	Actor->AddActorWorldOffset(FVector(0.0, 0.0, 256.0));
	FAnimGenOfflineInferenceInput CachedInput;
	if (!Editor->GatherInputs(*Section, Mesh->GetRefSkeleton(), *Sequencer, CachedInput, true))
	{
		AddError(TEXT("The equivalent character could not reuse its cached trajectory."));
		return false;
	}
	TestTrue(TEXT("A reusable gather hits the semantic trajectory cache"), CachedInput.InitialTransform.Equals(Input.InitialTransform, 0.001));

	Actor->SetActorScale3D(FVector(3.0));
	const FTransform RescaledFrame = MainMesh->GetComponentTransform();
	FAnimGenOfflineInferenceInput RescaledInput;
	if (!Editor->GatherInputs(*Section, Mesh->GetRefSkeleton(), *Sequencer, RescaledInput, true))
	{
		AddError(TEXT("The changed uniform scale could not be resampled."));
		return false;
	}
	TestTrue(TEXT("A changed component world scale invalidates the cache"), RescaledInput.InitialTransform.Equals(RescaledFrame, 0.001));
	FString IdentityBeforeRespawn;
	FText IdentityError;
	if (!FAnimGenOfflineCharacterContext::GetIdentity(*Section, *Sequencer, IdentityBeforeRespawn, IdentityError))
	{
		AddError(IdentityError.ToString());
		return false;
	}
	ReplacementActor = SpawnMainMeshCharacter(*World, *Mesh, Actor->GetActorTransform(), MainMeshToActor);
	UMovieSceneSequence* SequenceAsset = Sequencer->GetFocusedMovieSceneSequence();
	if (!ReplacementActor || !SequenceAsset)
	{
		AddError(TEXT("The replacement actor could not be created for the cache test."));
		return false;
	}
	SequenceAsset->UnbindPossessableObjects(Character.Creation.MainActorBinding);
	SequenceAsset->BindPossessableObject(Character.Creation.MainActorBinding, *ReplacementActor, World);
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	Sequencer->ForceEvaluate();
	TestTrue(TEXT("An equivalent replacement actor retains its semantic identity"),
		FAnimGenOfflineCharacterContext::MatchesIdentity(*Section, *Sequencer, IdentityBeforeRespawn));
	ReplacementActor->AddActorWorldOffset(FVector(0.0, 0.0, 256.0));
	FAnimGenOfflineInferenceInput RespawnedInput;
	if (!Editor->GatherInputs(*Section, Mesh->GetRefSkeleton(), *Sequencer, RespawnedInput, true))
	{
		AddError(TEXT("The replacement actor could not gather through its existing component binding."));
		return false;
	}
	TestTrue(TEXT("Equivalent actor replacement preserves reusable trajectory samples"), RespawnedInput.InitialTransform.Equals(RescaledInput.InitialTransform, 0.001));
	USkeletalMeshComponent* ReplacementMesh = CreationInput.MainMesh.ResolveComponent(*ReplacementActor);
	if (!ReplacementMesh)
	{
		AddError(TEXT("The replacement Main Mesh is unavailable."));
		return false;
	}
	ReplacementMesh->SetRelativeLocation(ReplacementMesh->GetRelativeLocation() + FVector(10.0, 0.0, 0.0));
	const FTransform RevisedFrame = ReplacementMesh->GetComponentTransform();
	Section->ConfigureMainMesh(Section->GetMainMeshBinding().GetGuid(), CreationInput.MainMesh,
		RevisedFrame.GetRelativeTransform(ReplacementActor->GetActorTransform()));
	TestFalse(TEXT("Changing the Main Mesh offset changes the character identity"),
		FAnimGenOfflineCharacterContext::MatchesIdentity(*Section, *Sequencer, IdentityBeforeRespawn));
	FAnimGenOfflineInferenceInput RevisedInput;
	if (!Editor->GatherInputs(*Section, Mesh->GetRefSkeleton(), *Sequencer, RevisedInput, true))
	{
		AddError(TEXT("The revised character configuration could not be resampled."));
		return false;
	}
	TestTrue(TEXT("Main Mesh offset changes invalidate equivalent actor samples"), RevisedInput.InitialTransform.Equals(RevisedFrame, 0.001));
	return true;
}

// 1. With offline model caches and the opt-in generation flag, generate the same seeded walk at the origin and 400 centimeters away.
// 2. Compare all frames to verify translated world trajectories with identical headings and local animation.
// 3. Verify that the baked actor starts at the translated trajectory.
// 4. Cleanup: each placement's fixture closes its sequence, resets the undo history and restores Live Updates.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoGenerationOriginSmokeTest, "Animation.AnimGenOffline.Kimodo.Slow.GenerationOrigin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoGenerationOriginSmokeTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	UE::Kimodo::Tests::DeclareOptInTest(TEXT("KimodoGenerationOrigin"), TEXT("TranslatedWalk"), OutBeautifiedNames, OutTestCommands);
}

bool FKimodoGenerationOriginSmokeTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Tests;
	if (!HasOfflineModelCache(*this))
	{
		return false;
	}
	FAnimGenOfflineFrameData Baseline;
	const FVector Offset(400.0, 0.0, 0.0);
	for (int32 PlacementIndex = 0; PlacementIndex < 2; ++PlacementIndex)
	{
		FGenerationCharacter Character(FString::Printf(TEXT("LS_KimodoOriginWalk_%d"), PlacementIndex));
		if (!Character.Initialize(*this))
		{
			return false;
		}
		Character.ConfigureRealGeneration();
		UKimodoPoseGenerator* WalkGenerator = Character.Editor->GetKimodoPoseGenerator();
		if (!TestNotNull(TEXT("The character has the Kimodo generator"), WalkGenerator) || !WalkGenerator)
		{
			return false;
		}
		WalkGenerator->SetAnimDescription(TEXT("A person walks forward."));
		UAnimGenOfflineGeneratorSection* SectionPtr = Character.Creation.GeneratorSection.Get();
		AActor* PlacedActor = Character.Creation.MainActor.Get();
		if (!TestNotNull(TEXT("Generator section is alive"), SectionPtr) || !SectionPtr ||
			!TestNotNull(TEXT("Character actor is alive"), PlacedActor) || !PlacedActor)
		{
			return false;
		}
		UAnimGenOfflineGeneratorSection& Section = *SectionPtr;
		Section.SetDurationInSeconds(3.0);
		PlacedActor->SetActorLocation(PlacementIndex == 0 ? FVector::ZeroVector : Offset);
		const TSharedPtr<ISequencer> Sequencer = Character.Sequence.GetSequencer();
		if (!TestNotNull(TEXT("Sequencer is available"), Sequencer.Get()) || !Sequencer)
		{
			return false;
		}
		const double StartTime = FPlatformTime::Seconds();
		if (!TestTrue(TEXT("Real generation and baking succeed"), Character.Editor->Generate(*Sequencer)))
		{
			return false;
		}
		AddInfo(FString::Printf(TEXT("Placement %d generated in %.3f seconds."), PlacementIndex, FPlatformTime::Seconds() - StartTime));
		const FAnimGenOfflineFrameData& Data = Section.GetFrameData();
		if (!TestEqual(TEXT("Walk contains ninety frames"), Data.GetNumFrames(), 90) ||
			!TestNotNull(TEXT("Walk is baked"), Section.GetAnimSequence()))
		{
			return false;
		}
		if (PlacementIndex == 0)
		{
			Baseline = Data;
			continue;
		}
		for (int32 FrameIndex = 0; FrameIndex < Data.GetNumFrames(); ++FrameIndex)
		{
			const FTransform& BaselineTrajectory = Baseline.GetTrajectoryTransforms()[FrameIndex];
			const FTransform& TranslatedTrajectory = Data.GetTrajectoryTransforms()[FrameIndex];
			TestTrue(TEXT("World trajectory is the same walk translated by 400 centimeters"),
				TranslatedTrajectory.GetLocation().Equals(BaselineTrajectory.GetLocation() + Offset, 0.02));
			TestTrue(TEXT("World heading is unchanged"), TranslatedTrajectory.GetRotation().Equals(BaselineTrajectory.GetRotation(), 0.0001));
			for (int32 BoneIndex = 0; BoneIndex < Data.GetNumBones(); ++BoneIndex)
			{
				TestTrue(TEXT("Translated walk retains the same local animation"),
					Data.GetTransformForBone(FrameIndex, BoneIndex).Equals(Baseline.GetTransformForBone(FrameIndex, BoneIndex), 0.02));
			}
		}
		Sequencer->SetGlobalTime(FFrameTime(0), true);
		Sequencer->ForceEvaluate();

		// The character is a spawnable, so the evaluate above can respawn it and retire the captured pointer.
		AActor* EvaluatedActor = UE::AnimGenOffline::FAnimGenOfflineEditorHelpers::FindActorForSection(Section, *Sequencer);
		if (!TestNotNull(TEXT("Character actor survives the evaluate"), EvaluatedActor) || !EvaluatedActor)
		{
			return false;
		}
		TestTrue(TEXT("Baked actor starts at the translated trajectory"),
			EvaluatedActor->GetActorLocation().Equals(Data.GetTrajectoryTransforms()[0].GetLocation(), 0.02));
	}
	return true;
}

#endif
