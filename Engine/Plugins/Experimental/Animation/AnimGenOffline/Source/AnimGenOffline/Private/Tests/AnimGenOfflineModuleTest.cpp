// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineFavoriteThumbnailLoader.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Animation/SkeletalMeshActor.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "MovieScene.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "AnimGenOfflineEditorSettings.h"
#include "Containers/Array.h"
#include "CoreTypes.h"
#include "AnimGenOfflineAnimationCacheManager.h"
#include "AnimGenOfflineBatchImportSettings.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineWorkerProcess.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Templates/UnrealTemplate.h"
#include "Templates/Casts.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::AnimGenOffline
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineDrawingMenuAccessTest,
		"Animation.AnimGenOffline.Core.Module.DrawingMenuOutsideControlRig",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineDrawingMenuAccessTest::RunTest(const FString& Parameters)
	{
		Tests::FAnimGenOfflineTestLevelSequence Sequence(TEXT("DrawingMenuAccess"));
		UMovieScene* MovieScene = Sequence.GetMovieScene();
		UToolMenus* ToolMenus = UToolMenus::Get();
		if (!Sequence.IsOpen() || !MovieScene || !ToolMenus)
		{
			AddError(TEXT("Drawing menu access requires a current sequence and tool menus"));
			return false;
		}
		const bool bWasControlRigActive = GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName);
		GLevelEditorModeTools().DeactivateMode(FControlRigEditMode::ModeName);
		ON_SCOPE_EXIT
		{
			if (bWasControlRigActive)
			{
				GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
			}
		};
		UToolMenu* EmptyMenu = ToolMenus->GenerateMenu("LevelEditor.ViewportToolbar.Show", FToolMenuContext());
		if (!EmptyMenu)
		{
			AddError(TEXT("The viewport Show menu must generate"));
			return false;
		}
		const FToolMenuSection* EmptySection = EmptyMenu->FindSection("AnimGenOffline");
		TestNull(TEXT("An empty sequence has no drawing submenu"), EmptySection ? EmptySection->FindEntry("AnimGenOffline") : nullptr);
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Drawing character"), ASkeletalMeshActor::StaticClass());
		UAnimGenOfflineGeneratorTrack* Track = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(Binding);
		if (!Track)
		{
			AddError(TEXT("The drawing menu requires a generator track"));
			return false;
		}
		UMovieSceneSection* Section = Track->CreateNewSection();
		if (!Section)
		{
			AddError(TEXT("The drawing menu requires a generator section"));
			return false;
		}
		Track->AddSection(*Section);
		UToolMenu* ShowMenu = ToolMenus->GenerateMenu("LevelEditor.ViewportToolbar.Show", FToolMenuContext());
		if (!ShowMenu)
		{
			AddError(TEXT("The viewport Show menu must generate with a character"));
			return false;
		}
		TestFalse(TEXT("The fallback is exercised outside Control Rig mode"),
			GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName));
		const FToolMenuSection* DrawingSection = ShowMenu->FindSection("AnimGenOffline");
		if (!DrawingSection)
		{
			AddError(TEXT("The generated Show menu requires the drawing section"));
			return false;
		}
		TestNotNull(TEXT("Drawing controls remain reachable outside Control Rig mode"), DrawingSection->FindEntry("AnimGenOffline"));
		return true;
	}

	// Register pose generator menus out of order and verify the registry and the Pose Generators submenu list them by name.
	// Verify a duplicate ID keeps the first registration, a submenu runs its own populate function, and unregistering removes it.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePoseGeneratorMenuTest,
		"Animation.AnimGenOffline.Core.Module.PoseGeneratorMenus",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflinePoseGeneratorMenuTest::RunTest(const FString& Parameters)
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		if (!Module)
		{
			AddError(TEXT("The pose generator menu test requires the AnimGenOffline module"));
			return false;
		}

		// Names no real generator uses, so the menus the loaded plugins registered are left alone.
		static const FName ZebraMenuId("AnimGenOfflineTest.ZebraMenu");
		static const FName AlphaMenuId("AnimGenOfflineTest.AlphaMenu");
		FAnimGenOfflineRegistry& Registry = Module->GetRegistry();
		ON_SCOPE_EXIT
		{
			Registry.UnregisterPoseGeneratorMenu(ZebraMenuId);
			Registry.UnregisterPoseGeneratorMenu(AlphaMenuId);
		};

		const int32 NumMenusBefore = Registry.GetPoseGeneratorMenus().Num();
		const TSharedRef<int32> NumAlphaPopulated = MakeShared<int32>(0);
		Registry.RegisterPoseGeneratorMenu(ZebraMenuId, FText::FromString(TEXT("zzz Test Generator")), FText(),
			[](UToolMenu* Menu)
			{
			});
		Registry.RegisterPoseGeneratorMenu(AlphaMenuId, FText::FromString(TEXT("AAA Test Generator")), FText(),
			[NumAlphaPopulated](UToolMenu* Menu)
			{
				++(*NumAlphaPopulated);
			});
		AddExpectedError(TEXT("is already registered, keeping the first registration"), EAutomationExpectedErrorFlags::Contains, 1);
		Registry.RegisterPoseGeneratorMenu(AlphaMenuId, FText::FromString(TEXT("zzzz Duplicate")), FText(),
			[](UToolMenu* Menu)
			{
			});

		const auto FindMenuIndex = [&Registry](FName MenuId)
			{
				return Registry.GetPoseGeneratorMenus().IndexOfByPredicate(
					[MenuId](const FAnimGenOfflinePoseGeneratorMenu& Menu)
					{
						return Menu.MenuId == MenuId;
					});
			};
		TestEqual(TEXT("Both menus register and the duplicate is refused"), Registry.GetPoseGeneratorMenus().Num(), NumMenusBefore + 2);
		const int32 AlphaIndex = FindMenuIndex(AlphaMenuId);
		const int32 ZebraIndex = FindMenuIndex(ZebraMenuId);
		if (!TestTrue(TEXT("Both menus are listed"), AlphaIndex != INDEX_NONE && ZebraIndex != INDEX_NONE))
		{
			return false;
		}
		TestTrue(TEXT("Menus are sorted by display name, ignoring case and registration order"), AlphaIndex < ZebraIndex);
		TestEqual(TEXT("The duplicate keeps the first display name"),
			Registry.GetPoseGeneratorMenus()[AlphaIndex].DisplayName.ToString(), FString(TEXT("AAA Test Generator")));

		UToolMenu* PoseGeneratorsMenu = NewObject<UToolMenu>();
		FAnimGenOfflineModule::PopulatePoseGeneratorsMenu(PoseGeneratorsMenu);
		const FToolMenuSection* Section = PoseGeneratorsMenu->FindSection("PoseGenerators");
		if (!TestNotNull(TEXT("The Pose Generators submenu has its section"), Section))
		{
			return false;
		}
		if (!TestEqual(TEXT("The submenu has one entry per registered menu"), Section->Blocks.Num(), Registry.GetPoseGeneratorMenus().Num()))
		{
			return false;
		}
		for (int32 MenuIndex = 0; MenuIndex < Section->Blocks.Num(); ++MenuIndex)
		{
			const FToolMenuEntry& Entry = Section->Blocks[MenuIndex];
			TestEqual(FString::Printf(TEXT("Entry %d follows the registry order"), MenuIndex),
				Entry.Name, Registry.GetPoseGeneratorMenus()[MenuIndex].MenuId);
			TestTrue(FString::Printf(TEXT("Entry %d is a submenu"), MenuIndex), Entry.IsSubMenu());
		}

		UToolMenu* AlphaMenu = NewObject<UToolMenu>();
		Section->Blocks[AlphaIndex].SubMenuData.ConstructMenu.NewToolMenu.ExecuteIfBound(AlphaMenu);
		TestEqual(TEXT("Opening a generator submenu runs its own populate function"), *NumAlphaPopulated, 1);

		Registry.UnregisterPoseGeneratorMenu(AlphaMenuId);
		TestEqual(TEXT("Unregistering removes only that menu"), Registry.GetPoseGeneratorMenus().Num(), NumMenusBefore + 1);
		TestEqual(TEXT("The unregistered menu is gone"), FindMenuIndex(AlphaMenuId), static_cast<int32>(INDEX_NONE));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTransactionListenerTest,
		"Animation.AnimGenOffline.Core.Module.TransactionListenerPreExit",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineTransactionListenerTest::RunTest(const FString& Parameters)
	{
		if (GEditor == nullptr)
		{
			AddError(TEXT("The transaction listener requires an editor."));
			return false;
		}
		UTransBuffer* Transactor = Cast<UTransBuffer>(GEditor->Trans);
		if (Transactor == nullptr)
		{
			AddError(TEXT("The editor requires a transaction buffer."));
			return false;
		}

		FAnimGenOfflineModule Module;
		ON_SCOPE_EXIT
		{
			Module.UnregisterTransactionListener();
			RestartFavoriteThumbnailLoader();
		};

		Module.RegisterTransactionListener();
		TestTrue(TEXT("Listener is registered on the editor transaction buffer"),
			Transactor->OnBeforeRedoUndo().IsBoundToObject(&Module));

		Module.HandleEnginePreExit();
		TestFalse(TEXT("Pre-exit stops new favorite thumbnail loads"), CanStartFavoriteThumbnailLoad());
		TestFalse(TEXT("Pre-exit removes the listener before the buffer is destroyed"),
			Transactor->OnBeforeRedoUndo().IsBoundToObject(&Module));
		TestFalse(TEXT("Pre-exit clears the delegate handle"), Module.BeforeRedoUndoHandle.IsValid());
		TestTrue(TEXT("Pre-exit clears the weak buffer reference"), Module.TransactionBuffer.IsExplicitlyNull());

		Module.HandleEnginePreExit();
		Module.UnregisterTransactionListener();
		TestFalse(TEXT("Repeated cleanup leaves the listener removed"),
			Transactor->OnBeforeRedoUndo().IsBoundToObject(&Module));

		Module.RegisterTransactionListener();
		TestTrue(TEXT("Listener can be registered for module unloading"),
			Transactor->OnBeforeRedoUndo().IsBoundToObject(&Module));
		Module.UnregisterTransactionListener();
		TestFalse(TEXT("Module cleanup removes the listener without pre-exit"),
			Transactor->OnBeforeRedoUndo().IsBoundToObject(&Module));

		RestartFavoriteThumbnailLoader();
		TestTrue(TEXT("The favorite thumbnail loader accepts loads again after a restart"), CanStartFavoriteThumbnailLoad());
		return true;
	}
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineMasterDrawingSwitchTest,
		"Animation.AnimGenOffline.Core.Module.MasterDrawingSwitch",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineMasterDrawingSwitchTest::RunTest(const FString& Parameters)
	{
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		if (UserState == nullptr)
		{
			AddError(TEXT("The drawing switch requires editor user state."));
			return false;
		}

		if (GConfig == nullptr)
		{
			AddError(TEXT("The drawing switch requires a config cache"));
			return false;
		}
		const FString ConfigFilename = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("DrawingSwitch"), TEXT(".ini"));
		FConfigCacheIni TestConfig(EConfigCacheType::DiskBacked);
		FConfigFile TestConfigFile;
		TestConfigFile.Name = UserState->GetClass()->ClassConfigName;
		TestConfigFile.bCanSaveAllSections = true;
		TestConfig.Add(ConfigFilename, TestConfigFile);
		TGuardValue<FConfigCacheIni*> ConfigGuard(GConfig, &TestConfig);
		TArray<uint8> SavedState;
		FObjectWriter Snapshot(UserState, SavedState, false, false, false);
		ON_SCOPE_EXIT
		{
			FObjectReader Restore(UserState, SavedState);
			TestConfig.Remove(ConfigFilename);
			IFileManager::Get().Delete(*ConfigFilename);
		};

		const FName DrawPropertyNames[] =
		{
			UAnimGenOfflineEditorUserState::GetDrawFootContactsPropertyName(),
			UAnimGenOfflineEditorUserState::GetDrawTargetPosesPropertyName(),
			UAnimGenOfflineEditorUserState::GetDrawTargetTransformsPropertyName(),
			UAnimGenOfflineEditorUserState::GetDrawGeneratedTrajectoryPropertyName(),
			UAnimGenOfflineEditorUserState::GetDrawAllSectionsPropertyName()
		};
		FBoolProperty* DrawProperties[UE_ARRAY_COUNT(DrawPropertyNames)] = {};
		for (int32 PropertyIndex = 0; PropertyIndex < UE_ARRAY_COUNT(DrawPropertyNames); ++PropertyIndex)
		{
			FBoolProperty* Property = FindFProperty<FBoolProperty>(UserState->GetClass(), DrawPropertyNames[PropertyIndex]);
			if (Property == nullptr)
			{
				AddError(TEXT("The drawing checkbox property was not found."));
				return false;
			}
			DrawProperties[PropertyIndex] = Property;
			Property->SetPropertyValue_InContainer(UserState, true);
		}

		UserState->SetDrawingEnabled(false);
		TestFalse(TEXT("The master switch is off"), UserState->IsDrawingEnabled());
		TestFalse(TEXT("Footsteps are hidden with their checkbox enabled"), UserState->ShouldDrawFootContacts());
		TestFalse(TEXT("Target poses are hidden with their checkbox enabled"), UserState->ShouldDrawTargetPoses());
		TestFalse(TEXT("Transform markers are hidden with their checkbox enabled"), UserState->ShouldDrawTargetTransforms());
		TestFalse(TEXT("Generated trajectories are hidden with their checkbox enabled"), UserState->ShouldDrawGeneratedTrajectory());
		for (const FBoolProperty* Property : DrawProperties)
		{
			if (Property == nullptr)
			{
				AddError(TEXT("The drawing checkbox property is required."));
				return false;
			}
			TestTrue(TEXT("Disabling the master switch preserves checked child settings"),
				Property->GetPropertyValue_InContainer(UserState));
		}

		FBoolProperty* FootContactsProperty = DrawProperties[0];
		if (FootContactsProperty == nullptr)
		{
			AddError(TEXT("The footsteps checkbox property is required."));
			return false;
		}
		FootContactsProperty->SetPropertyValue_InContainer(UserState, false);
		UserState->SetDrawingEnabled(true);
		TestFalse(TEXT("An individually disabled checkbox stays off"), UserState->ShouldDrawFootContacts());
		TestTrue(TEXT("Target poses resume drawing"), UserState->ShouldDrawTargetPoses());
		TestTrue(TEXT("Transform markers resume drawing"), UserState->ShouldDrawTargetTransforms());
		TestTrue(TEXT("Generated trajectories resume drawing"), UserState->ShouldDrawGeneratedTrajectory());
		TestTrue(TEXT("Draw All Sections remains enabled"), UserState->ShouldDrawAllSections());

		UserState->SetDrawingEnabled(false);
		const TStrongObjectPtr<UAnimGenOfflineEditorUserState> ReloadedState(NewObject<UAnimGenOfflineEditorUserState>());
		UAnimGenOfflineEditorUserState* ReloadedUserState = ReloadedState.Get();
		if (ReloadedUserState == nullptr)
		{
			AddError(TEXT("The saved editor user state could not be reloaded."));
			return false;
		}
		FBoolProperty* DrawingEnabledProperty = FindFProperty<FBoolProperty>(UserState->GetClass(), FName("bDrawingEnabled"));
		if (DrawingEnabledProperty == nullptr)
		{
			AddError(TEXT("The master drawing property is required."));
			return false;
		}
		TestTrue(TEXT("The master drawing setting is persisted"), DrawingEnabledProperty->HasAnyPropertyFlags(CPF_Config));
		DrawingEnabledProperty->SetPropertyValue_InContainer(ReloadedUserState, true);
		FootContactsProperty->SetPropertyValue_InContainer(ReloadedUserState, true);
		for (int32 PropertyIndex = 1; PropertyIndex < UE_ARRAY_COUNT(DrawProperties); ++PropertyIndex)
		{
			const FBoolProperty* Property = DrawProperties[PropertyIndex];
			if (Property == nullptr)
			{
				AddError(TEXT("The drawing checkbox property is required."));
				return false;
			}
			Property->SetPropertyValue_InContainer(ReloadedUserState, false);
		}
		TestConfig.UnloadFile(ConfigFilename);
		TestConfig.LoadFile(ConfigFilename);
		ReloadedUserState->ReloadConfig(nullptr, *ConfigFilename);
		TestFalse(TEXT("The saved master switch remains off after reload"), ReloadedUserState->IsDrawingEnabled());
		TestFalse(TEXT("The disabled child setting survives reload"),
			FootContactsProperty->GetPropertyValue_InContainer(ReloadedUserState));
		for (int32 PropertyIndex = 1; PropertyIndex < UE_ARRAY_COUNT(DrawProperties); ++PropertyIndex)
		{
			const FBoolProperty* Property = DrawProperties[PropertyIndex];
			if (Property == nullptr)
			{
				AddError(TEXT("The drawing checkbox property is required."));
				return false;
			}
			TestTrue(TEXT("Checked child settings survive reload while the master switch is off"),
				Property->GetPropertyValue_InContainer(ReloadedUserState));
		}
		return true;
	}

}

#endif
