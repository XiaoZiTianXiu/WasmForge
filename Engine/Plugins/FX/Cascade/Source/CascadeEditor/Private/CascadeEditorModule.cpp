// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CascadeEditorModule.h"

#include "CascadeEditor.h"
#include "CascadeEditorSettings.h"
#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EngineUtils.h"
#include "Features/IModularFeatures.h"
#include "HAL/Platform.h"
#include "HAL/PlatformCrt.h"
#include "ISequencerModule.h"
#include "Modules/ModuleManager.h"
#include "ParticleHelper.h"
#include "ParticleModuleDetails.h"
#include "ParticleSysParamStructCustomization.h"
#include "Particles/Emitter.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "ParticleSystemComponentBroker.h"
#include "ParticleSystemComponentDetails.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Selection.h"
#include "Sequencer/MovieSceneParticleTrackRecorder.h"
#include "Sequencer/MovieSceneParticleTrackSectionRecorder.h"
#include "Sequencer/ParticleParameterTrackEditor.h"
#include "Sequencer/ParticleTrackEditor.h"
#include "ThumbnailRendering/ParticleSystemThumbnailRenderer.h"
#include "ThumbnailRendering/ThumbnailManager.h"
#include "UObject/UObjectIterator.h"

class IToolkitHost;

const FName CascadeAppIdentifier = FName(TEXT("CascadeApp"));

/*-----------------------------------------------------------------------------
   FCascadeEditorModule
-----------------------------------------------------------------------------*/

class FCascadeEditorModule : public ICascadeModule
{
public:
	/** Constructor, set up console commands and variables **/
	FCascadeEditorModule()
	{
	}

	/** Called right after the module DLL has been loaded and the module object has been created */
	virtual void StartupModule() override
	{
		MenuExtensibilityManager = MakeShareable(new FExtensibilityManager);
		ToolBarExtensibilityManager = MakeShareable(new FExtensibilityManager);

		UParticleSystemComponent::OnSystemPreActivationChange.AddStatic(&FCascadeEditor::OnComponentActivationChange);

		ParticleSystemComponentBroker = MakeShareable(new FParticleSystemComponentBroker);
		FComponentAssetBrokerage::RegisterBroker(ParticleSystemComponentBroker, UParticleSystemComponent::StaticClass(), true, true);

		RegisterParticleModuleCustomizations();

		if (GEditor)
		{
			ExecParticleInvokedHandle = GEditor->OnExecParticleInvoked().AddRaw(this, &FCascadeEditorModule::OnExecParticleInvoked);
			SelectMatchingEmittersHandle = GEditor->OnSelectMatchingEmittersRequested().AddRaw(this, &FCascadeEditorModule::OnSelectMatchingEmittersRequested);
			GEditor->GetActorFocusBoundsExtent.BindRaw(this, &FCascadeEditorModule::GetActorFocusBoundsExtent);
		}

		UThumbnailManager::Get().RegisterCustomRenderer(UParticleSystem::StaticClass(), UParticleSystemThumbnailRenderer::StaticClass());

		// Register Sequencer track/section recorders previously hosted in TakeTrackRecorders and SequenceRecorderSections.
		IModularFeatures::Get().RegisterModularFeature(TEXT("MovieSceneTrackRecorderFactory"), &MovieSceneParticleTrackRecorderFactory);
		IModularFeatures::Get().RegisterModularFeature(TEXT("MovieSceneSectionRecorderFactory"), &MovieSceneParticleTrackSectionRecorderFactory);

		// Register Sequencer track editors previously hosted in MovieSceneTools.
		if (FModuleManager::Get().IsModuleLoaded("Sequencer"))
		{
			ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
			ParticleTrackEditorHandle = SequencerModule.RegisterTrackEditor(FOnCreateTrackEditor::CreateStatic(&FParticleTrackEditor::CreateTrackEditor));
			ParticleParameterTrackEditorHandle = SequencerModule.RegisterTrackEditor(FOnCreateTrackEditor::CreateStatic(&FParticleParameterTrackEditor::CreateTrackEditor));
		}
	}

	/** Called before the module is unloaded, right before the module object is destroyed. */
	virtual void ShutdownModule() override
	{
		if (UObjectInitialized())
		{
			if (UThumbnailManager* ThumbnailManager = UThumbnailManager::TryGet())
			{
				ThumbnailManager->UnregisterCustomRenderer(UParticleSystem::StaticClass());
			}
			FComponentAssetBrokerage::UnregisterBroker(ParticleSystemComponentBroker);
		}

		if (GEditor)
		{
			GEditor->OnExecParticleInvoked().Remove(ExecParticleInvokedHandle);
			GEditor->OnSelectMatchingEmittersRequested().Remove(SelectMatchingEmittersHandle);
			GEditor->GetActorFocusBoundsExtent.Unbind();
		}

		if (ISequencerModule* SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>("Sequencer"))
		{
			SequencerModule->UnRegisterTrackEditor(ParticleTrackEditorHandle);
			SequencerModule->UnRegisterTrackEditor(ParticleParameterTrackEditorHandle);
		}

		IModularFeatures::Get().UnregisterModularFeature(TEXT("MovieSceneSectionRecorderFactory"), &MovieSceneParticleTrackSectionRecorderFactory);
		IModularFeatures::Get().UnregisterModularFeature(TEXT("MovieSceneTrackRecorderFactory"), &MovieSceneParticleTrackRecorderFactory);

		UnregisterParticleModuleCustomizations();

		MenuExtensibilityManager.Reset();
		ToolBarExtensibilityManager.Reset();
	}

	/** Handles PARTICLE RESET [SELECTED|ALL] exec commands broadcast from UEditorEngine::Exec_Particle. */
	void OnExecParticleInvoked(const TCHAR* Str)
	{
		if (FParse::Command(&Str, TEXT("RESET")))
		{
			if (FParse::Command(&Str, TEXT("SELECTED")))
			{
				for (FSelectionIterator It(GEditor->GetSelectedActorIterator()); It; ++It)
				{
					if (AEmitter* Emitter = Cast<AEmitter>(*It))
					{
						Emitter->ResetInLevel();
					}
				}
			}
			else if (FParse::Command(&Str, TEXT("ALL")))
			{
				for (TObjectIterator<AEmitter> It; It; ++It)
				{
					It->ResetInLevel();
				}
			}
		}
	}

	/** Supplies a custom focus-bounds extent for AEmitter actors so the editor camera doesn't zoom in too close. */
	bool GetActorFocusBoundsExtent(const AActor* Actor, FVector& OutExtent) const
	{
		if (!Cast<const AEmitter>(Actor))
		{
			return false;
		}

		const UCascadeEditorSettings* Settings = GetDefault<UCascadeEditorSettings>();
		if (!Settings || !Settings->bCustomCameraAlignEmitter)
		{
			return false;
		}

		const float D = Settings->CustomCameraAlignEmitterDistance;
		OutExtent = FVector(D, D, D);
		return true;
	}

	/** Handles ACTOR SELECT MATCHINGEMITTER broadcast from UUnrealEdEngine. */
	void OnSelectMatchingEmittersRequested()
	{
		if (!GEditor)
		{
			return;
		}

		TArray<UParticleSystem*> SelectedParticleSystemTemplates;
		TArray<UWorld*> SelectedWorlds;

		for (FSelectionIterator SelectedIterator(GEditor->GetSelectedActorIterator()); SelectedIterator; ++SelectedIterator)
		{
			AEmitter* Emitter = Cast<AEmitter>(*SelectedIterator);
			if (Emitter && Emitter->GetParticleSystemComponent() && Emitter->GetParticleSystemComponent()->Template)
			{
				SelectedParticleSystemTemplates.AddUnique(Emitter->GetParticleSystemComponent()->Template);
				SelectedWorlds.AddUnique(Emitter->GetWorld());
			}
		}

		if (SelectedWorlds.Num() != 1)
		{
			return;
		}

		USelection* SelectedActors = GEditor->GetSelectedActors();
		SelectedActors->BeginBatchSelectOperation();
		SelectedActors->Modify();

		for (TActorIterator<AEmitter> ActorIterator(SelectedWorlds[0]); ActorIterator; ++ActorIterator)
		{
			AEmitter* ActorAsEmitter = *ActorIterator;
			if (!ActorAsEmitter->IsHiddenEd()
				&& ActorAsEmitter->GetParticleSystemComponent()
				&& SelectedParticleSystemTemplates.Contains(ActorAsEmitter->GetParticleSystemComponent()->Template))
			{
				GEditor->SelectActor(ActorAsEmitter, true, false);
			}
		}

		SelectedActors->EndBatchSelectOperation();
		GEditor->NoteSelectionChange();
	}

	void RegisterParticleModuleCustomizations()
	{
		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

		auto RegisterClass = [&PropertyModule, this](FName ClassName, FOnGetDetailCustomizationInstance Delegate)
		{
			PropertyModule.RegisterCustomClassLayout(ClassName, Delegate);
			RegisteredParticleModuleClassNames.Add(ClassName);
		};

		auto RegisterPropertyType = [&PropertyModule, this](FName PropertyTypeName, FOnGetPropertyTypeCustomizationInstance Delegate)
		{
			PropertyModule.RegisterCustomPropertyTypeLayout(PropertyTypeName, Delegate);
			RegisteredParticlePropertyTypeNames.Add(PropertyTypeName);
		};

		RegisterClass("ParticleModuleRequired", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleRequiredDetails::MakeInstance));
		RegisterClass("ParticleModuleSubUV", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleSubUVDetails::MakeInstance));
		RegisterClass("ParticleModuleAccelerationDrag", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleAccelerationDragDetails::MakeInstance));
		RegisterClass("ParticleModuleAcceleration", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleAccelerationDetails::MakeInstance));
		RegisterClass("ParticleModuleAccelerationDragScaleOverLife", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleAccelerationDragScaleOverLifeDetails::MakeInstance));
		RegisterClass("ParticleModuleCollisionGPU", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleCollisionGPUDetails::MakeInstance));
		RegisterClass("ParticleModuleOrbit", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleOrbitDetails::MakeInstance));
		RegisterClass("ParticleModuleSizeMultiplyLife", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleSizeMultiplyLifeDetails::MakeInstance));
		RegisterClass("ParticleModuleSizeScale", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleSizeScaleDetails::MakeInstance));
		RegisterClass("ParticleModuleVectorFieldScale", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleVectorFieldScaleDetails::MakeInstance));
		RegisterClass("ParticleModuleVectorFieldScaleOverLife", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleModuleVectorFieldScaleOverLifeDetails::MakeInstance));

		RegisterClass("ParticleSystemComponent", FOnGetDetailCustomizationInstance::CreateStatic(&FParticleSystemComponentDetails::MakeInstance));

		RegisterPropertyType("ParticleSysParam", FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FParticleSysParamStructCustomization::MakeInstance));

		PropertyModule.NotifyCustomizationModuleChanged();
	}

	void UnregisterParticleModuleCustomizations()
	{
		if (FPropertyEditorModule* PropertyModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
		{
			for (const FName& ClassName : RegisteredParticleModuleClassNames)
			{
				PropertyModule->UnregisterCustomClassLayout(ClassName);
			}
			for (const FName& PropertyTypeName : RegisteredParticlePropertyTypeNames)
			{
				PropertyModule->UnregisterCustomPropertyTypeLayout(PropertyTypeName);
			}
			PropertyModule->NotifyCustomizationModuleChanged();
		}
		RegisteredParticleModuleClassNames.Reset();
		RegisteredParticlePropertyTypeNames.Reset();
	}

	virtual TSharedRef<ICascadeEditor> CreateCascade(const EToolkitMode::Type Mode, const TSharedPtr< IToolkitHost >& InitToolkitHost, UParticleSystem* ParticleSystem) override
	{
		TSharedRef<FCascadeEditor> NewCascade(new FCascadeEditor());
		NewCascade->InitCascade(Mode, InitToolkitHost, ParticleSystem);
		CascadeToolkits.Add(&*NewCascade);
		return NewCascade;
	}

	virtual void CascadeClosed(FCascadeEditor* CascadeInstance) override
	{
		CascadeToolkits.Remove(CascadeInstance);
	}

	virtual void RefreshCascade(UParticleSystem* ParticleSystem) override
	{
		for (int32 Idx = 0; Idx < CascadeToolkits.Num(); ++Idx)
		{
			if (CascadeToolkits[Idx]->GetParticleSystem() == ParticleSystem)
			{
				CascadeToolkits[Idx]->ForceUpdate();
			}
		}
	}

	virtual void ConvertModulesToSeeded(UParticleSystem* ParticleSystem) override
	{
		//Have to reset all existing component using this system.
		FParticleResetContext ResetCtx;
		ResetCtx.AddTemplate(ParticleSystem);

		FCascadeEditor::ConvertAllModulesToSeeded( ParticleSystem );
	}

	/** Gets the extensibility managers for outside entities to extend static mesh editor's menus and toolbars */
	virtual TSharedPtr<FExtensibilityManager> GetMenuExtensibilityManager() override { return MenuExtensibilityManager; }
	virtual TSharedPtr<FExtensibilityManager> GetToolBarExtensibilityManager() override { return ToolBarExtensibilityManager; }

private:
	TSharedPtr<FExtensibilityManager> MenuExtensibilityManager;
	TSharedPtr<FExtensibilityManager> ToolBarExtensibilityManager;

	/** List of open Cascade toolkits */
	TArray<FCascadeEditor*> CascadeToolkits;

	TSharedPtr<FParticleSystemComponentBroker> ParticleSystemComponentBroker;

	TArray<FName> RegisteredParticleModuleClassNames;
	TArray<FName> RegisteredParticlePropertyTypeNames;

	FDelegateHandle ExecParticleInvokedHandle;
	FDelegateHandle SelectMatchingEmittersHandle;

	FDelegateHandle ParticleTrackEditorHandle;
	FDelegateHandle ParticleParameterTrackEditorHandle;

	FMovieSceneParticleTrackRecorderFactory MovieSceneParticleTrackRecorderFactory;
	FMovieSceneParticleTrackSectionRecorderFactory MovieSceneParticleTrackSectionRecorderFactory;
};

IMPLEMENT_MODULE(FCascadeEditorModule, CascadeEditor);
