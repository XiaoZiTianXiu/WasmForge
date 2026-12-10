// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Metasound.h"
#include "MetasoundAssetBase.h"
#include "MetasoundAssetSubsystem.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundDocumentBuilderRegistry.h"
#include "MetasoundDocumentInterface.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendNodeClassRegistry.h"
#include "MetasoundUObjectRegistry.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FMetaSoundAssetSubsystemReassignClassNameSpec,
	TEXT("Audio.Editor.MetaSoundAssetSubsystem.ReassignClassName"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TStrongObjectPtr<UPackage> Package;
	TStrongObjectPtr<UMetaSoundPatch> MetaSound;
	FMetasoundFrontendClassName OriginalClassName;

	const FMetasoundFrontendClassName& GetClassName() const
	{
		const TScriptInterface<const IMetaSoundDocumentInterface> DocInterface(MetaSound.Get());
		return DocInterface->GetConstDocument().RootGraph.Metadata.GetClassName();
	}

END_DEFINE_SPEC(FMetaSoundAssetSubsystemReassignClassNameSpec)

void FMetaSoundAssetSubsystemReassignClassNameSpec::Define()
{
	BeforeEach([this]()
	{
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		UMetaSoundPatchBuilder* Builder = UMetaSoundBuilderSubsystem::GetChecked().CreatePatchBuilder("ReassignClassNameTestSource", Result);
		if (!TestNotNull(TEXT("Builder"), Builder))
		{
			return;
		}

		const FName AssetName(FString::Printf(TEXT("ReassignClassName_%s"), *FGuid::NewGuid().ToString()));
		Package.Reset(CreatePackage(*FString::Printf(TEXT("/Temp/MetaSoundReassignClassNameTest/%s"), *AssetName.ToString())));
		MetaSound.Reset(NewObject<UMetaSoundPatch>(Package.Get(), AssetName, RF_Public | RF_Standalone | RF_Transactional));

		FMetaSoundBuilderOptions Options;
		Options.Name = AssetName;
		Options.ExistingMetaSound = MetaSound.Get();
		Options.bForceUniqueClassName = true;
		Options.bAddToRegistry = true;
		Builder->Build(Options);

		OriginalClassName = GetClassName();
		Package->SetDirtyFlag(false);
	});

	AfterEach([this]()
	{
		using namespace Metasound::Frontend;

		if (MetaSound)
		{
			IDocumentBuilderRegistry& BuilderRegistry = IDocumentBuilderRegistry::GetChecked();
			BuilderRegistry.FinishBuilding(OriginalClassName);
			BuilderRegistry.FinishBuilding(GetClassName());

			if (FMetasoundAssetBase* AssetBase = Metasound::IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(MetaSound.Get()))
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
	});

	It(TEXT("assigns a new class name and dirties the package"), [this]()
	{
		UMetaSoundAssetSubsystem* Subsystem = GEngine ? GEngine->GetEngineSubsystem<UMetaSoundAssetSubsystem>() : nullptr;
		if (!TestNotNull(TEXT("Asset subsystem"), Subsystem) || !TestNotNull(TEXT("MetaSound"), MetaSound.Get()))
		{
			return;
		}

		TestTrue(TEXT("Reassigned"), Subsystem->ReassignClassName(MetaSound.Get()));
		TestFalse(TEXT("Class name changed"), GetClassName() == OriginalClassName);
		TestTrue(TEXT("Package dirty"), Package->IsDirty());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
