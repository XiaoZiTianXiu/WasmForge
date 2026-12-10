// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "DocumentTemplates/MetasoundRandomizerTemplate.h"
#include "Editor.h"
#include "Metasound.h"
#include "MetasoundAssetBase.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundDocumentBuilderRegistry.h"
#include "MetasoundDocumentInterface.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendDocumentBuilder.h"
#include "MetasoundFrontendLiteral.h"
#include "MetasoundFrontendNodeClassRegistry.h"
#include "MetasoundSource.h"
#include "MetasoundUObjectRegistry.h"
#include "Misc/Guid.h"
#include "Sound/SoundWave.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FMetaSoundBuilderSavedAssetSpec,
	TEXT("Audio.Editor.MetaSoundBuilder.SavedAsset"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TStrongObjectPtr<UPackage> Package;
	TStrongObjectPtr<UObject> MetaSound;

	template <typename TMetaSoundClass>
	void CreateSavedMetaSound(UMetaSoundBuilderBase* SourceBuilder)
	{
		if (!TestNotNull(TEXT("Source builder"), SourceBuilder))
		{
			return;
		}

		// Builders are named after their asset and can outlive the previous test.
		const FName AssetName(FString::Printf(TEXT("SavedMetaSound_%s"), *FGuid::NewGuid().ToString()));
		Package.Reset(CreatePackage(*FString::Printf(TEXT("/Temp/MetaSoundBuilderSavedAssetTest/%s"), *AssetName.ToString())));
		// AssetTools' flags; RF_Transactional lets Modify() record undo.
		MetaSound.Reset(NewObject<TMetaSoundClass>(Package.Get(), AssetName, RF_Public | RF_Standalone | RF_Transactional));

		FMetaSoundBuilderOptions Options;
		Options.Name = AssetName;
		Options.ExistingMetaSound = MetaSound.Get();
		Options.bForceUniqueClassName = true;
		Options.bAddToRegistry = true;
		SourceBuilder->Build(Options);

		TestTrue(TEXT("MetaSound is an asset"), MetaSound->IsAsset());
		Package->SetDirtyFlag(false);
	}

	void CreateSavedPatch()
	{
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		CreateSavedMetaSound<UMetaSoundPatch>(UMetaSoundBuilderSubsystem::GetChecked().CreatePatchBuilder("SavedAssetTestSource", Result));
	}

	void CreateSavedSource()
	{
		FMetaSoundBuilderNodeOutputHandle OnPlayOutput;
		FMetaSoundBuilderNodeInputHandle OnFinishedInput;
		TArray<FMetaSoundBuilderNodeInputHandle> AudioOutInputs;
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		CreateSavedMetaSound<UMetaSoundSource>(UMetaSoundBuilderSubsystem::GetChecked().CreateSourceBuilder(
			"SavedAssetTestSource", OnPlayOutput, OnFinishedInput, AudioOutInputs, Result));
	}

	void DestroySavedMetaSound()
	{
		using namespace Metasound::Frontend;

		if (MetaSound)
		{
			TScriptInterface<IMetaSoundDocumentInterface> DocInterface(MetaSound.Get());
			const FMetasoundFrontendClassName& ClassName = DocInterface->GetConstDocument().RootGraph.Metadata.GetClassName();
			IDocumentBuilderRegistry::GetChecked().FinishBuilding(ClassName);

			FMetasoundAssetBase* AssetBase = Metasound::IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(MetaSound.Get());
			if (AssetBase)
			{
				INodeClassRegistry::Get()->WaitForAsyncGraphRegistration(AssetBase->GetGraphRegistryKey());
				AssetBase->UnregisterGraphWithFrontend();
			}
			MetaSound->ClearFlags(RF_Public | RF_Standalone);
			MetaSound->MarkAsGarbage();
		}
		if (Package)
		{
			Package->MarkAsGarbage();
		}
		MetaSound.Reset();
		Package.Reset();
	}

	UMetaSoundBuilderBase* FindOrBeginBuilding()
	{
		UMetaSoundEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMetaSoundEditorSubsystem>() : nullptr;
		if (!Subsystem)
		{
			AddError(TEXT("No MetaSound editor subsystem"));
			return nullptr;
		}
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		return Subsystem->FindOrBeginBuilding(MetaSound.Get(), Result);
	}

	void AddVariable(UMetaSoundBuilderBase& Builder, FName Name)
	{
		FMetasoundFrontendLiteral Default;
		Default.Set(1.0f);
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		Builder.AddGraphVariable(Name, "Float", Default, Result);
		TestEqual(TEXT("AddGraphVariable result"), Result, EMetaSoundBuilderResult::Succeeded);
	}

	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		constexpr int32 AtLeastOnce = 0;
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, AtLeastOnce);
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		const FString Raised = Capture.GetCapturedMessage();
		// Logged separately: the expected-message filter would swallow it in the test description.
		if (!TestTrue(TEXT("Raised the expected error"), Raised.Contains(Expected)))
		{
			AddInfo(FString::Printf(TEXT("Raised: '%s'"), *Raised));
		}
	}

END_DEFINE_SPEC(FMetaSoundBuilderSavedAssetSpec)

void FMetaSoundBuilderSavedAssetSpec::Define()
{
	AfterEach([this]()
	{
		DestroySavedMetaSound();
	});

	Describe(TEXT("FindOrBeginBuilding"), [this]()
	{
		BeforeEach([this]()
		{
			CreateSavedPatch();
		});

		It(TEXT("leaves the asset clean until the builder edits it"), [this]()
		{
			UMetaSoundBuilderBase* Builder = FindOrBeginBuilding();
			if (!TestNotNull(TEXT("Builder"), Builder))
			{
				return;
			}
			TestFalse(TEXT("Clean after fetching the builder"), Package->IsDirty());

			AddVariable(*Builder, "SavedAssetTestVariable");
			TestTrue(TEXT("Dirty after an edit"), Package->IsDirty());
		});

		It(TEXT("records a builder edit for undo"), [this]()
		{
			UMetaSoundBuilderBase* Builder = FindOrBeginBuilding();
			if (!TestNotNull(TEXT("Builder"), Builder) || !TestNotNull(TEXT("GEditor"), GEditor))
			{
				return;
			}

			const FName VariableName = "SavedAssetTestUndoVariable";
			GEditor->BeginTransaction(FText::FromString(TEXT("MetaSound builder saved asset test")));
			AddVariable(*Builder, VariableName);
			GEditor->EndTransaction();
			TestNotNull(TEXT("Variable added"), Builder->GetConstBuilder().FindGraphVariable(VariableName));

			// No redo: it would reapply to the asset after AfterEach destroys it.
			constexpr bool bCanRedo = false;
			TestTrue(TEXT("Undid"), GEditor->UndoTransaction(bCanRedo));
			UMetaSoundBuilderBase* Reloaded = FindOrBeginBuilding();
			if (TestNotNull(TEXT("Builder after undo"), Reloaded))
			{
				TestNull(TEXT("Variable undone"), Reloaded->GetConstBuilder().FindGraphVariable(VariableName));
			}
		});
	});

	Describe(TEXT("Template configuration"), [this]()
	{
		BeforeEach([this]()
		{
			CreateSavedSource();
		});

		It(TEXT("leaves the asset clean when reconfigured outside a script edit, as autoupdate does on load"), [this]()
		{
			UMetaSoundBuilderBase* Builder = FindOrBeginBuilding();
			if (!TestNotNull(TEXT("Builder"), Builder))
			{
				return;
			}

			// Without sounds the template only adds interfaces, bypassing the builder.
			USoundWave* Sound = NewObject<USoundWave>();
			Sound->NumChannels = 1;
			TInstancedStruct<FMetaSoundFrontendDocumentTemplate> Template = TInstancedStruct<FMetaSoundFrontendDocumentTemplate>::Make<FMetaSoundRandomizerTemplate>();
			Template.GetMutable<FMetaSoundRandomizerTemplate>().Sounds.Add(Sound);
			Builder->SetTemplate(MoveTemp(Template));
			TestTrue(TEXT("Dirty after a scripted template change"), Package->IsDirty());

			Package->SetDirtyFlag(false);
			PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
			TestTrue(TEXT("Reconfigured"), Builder->GetBuilder().ConfigureDocument());
			PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
			TestFalse(TEXT("Clean after reconfiguring"), Package->IsDirty());
		});
	});

	Describe(TEXT("BuildAndOverwriteMetaSound"), [this]()
	{
		BeforeEach([this]()
		{
			CreateSavedPatch();
		});

		It(TEXT("raises when given a saved asset and leaves it unchanged"), [this]()
		{
			EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
			UMetaSoundPatchBuilder* Overwriter = UMetaSoundBuilderSubsystem::GetChecked().CreatePatchBuilder("SavedAssetTestOverwriter", Result);
			if (!TestNotNull(TEXT("Overwriting builder"), Overwriter))
			{
				return;
			}
			AddVariable(*Overwriter, "SavedAssetTestOverwriteVariable");

			ExpectRaise(TEXT("is an asset"), [this, Overwriter]()
			{
				Overwriter->BuildAndOverwriteMetaSound(MetaSound.Get());
			});

			TScriptInterface<IMetaSoundDocumentInterface> DocInterface(MetaSound.Get());
			TestNull(TEXT("Asset unchanged"), DocInterface->GetConstDocument().RootGraph.GetConstDefaultGraph().Variables.FindByPredicate(
				[](const FMetasoundFrontendVariable& Variable) { return Variable.Name == "SavedAssetTestOverwriteVariable"; }));
		});

		It(TEXT("raises when given no MetaSound"), [this]()
		{
			EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
			UMetaSoundPatchBuilder* Overwriter = UMetaSoundBuilderSubsystem::GetChecked().CreatePatchBuilder("SavedAssetTestOverwriter", Result);
			if (!TestNotNull(TEXT("Overwriting builder"), Overwriter))
			{
				return;
			}

			ExpectRaise(TEXT("no existing MetaSound supplied"), [Overwriter]()
			{
				Overwriter->BuildAndOverwriteMetaSound(nullptr);
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
