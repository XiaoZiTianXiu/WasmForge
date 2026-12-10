// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Interfaces/MetasoundTestInterfaces.h"
#include "Metasound.h"
#include "MetasoundAssetBase.h"
#include "MetasoundBuilderBase.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundDocumentInterface.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendDocumentBuilder.h"
#include "MetasoundFrontendDocumentBuilderRegistry.h"
#include "MetasoundFrontendDocumentVersioning.h"
#include "MetasoundFrontendNodeClassRegistry.h"
#include "MetasoundSource.h"
#include "MetasoundUObjectRegistry.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace Metasound::Test::Versioning
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(
		FMetasoundVersioningLeavesAssetCleanTest,
		"Audio.Metasound.Versioning.LeavesAssetClean",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FMetasoundVersioningLeavesAssetCleanTest::RunTest(const FString&)
	{
		using namespace Metasound::Frontend;

		FMetaSoundBuilderNodeOutputHandle OnPlayOutput;
		FMetaSoundBuilderNodeInputHandle OnFinishedInput;
		TArray<FMetaSoundBuilderNodeInputHandle> AudioOutInputs;
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		UMetaSoundSourceBuilder* SourceBuilder = UMetaSoundBuilderSubsystem::GetChecked().CreateSourceBuilder(
			"VersioningTestSource", OnPlayOutput, OnFinishedInput, AudioOutInputs, Result);
		if (!TestNotNull(TEXT("Source builder"), SourceBuilder))
		{
			return false;
		}

		// Builders are named after their asset and can outlive a previous run.
		const FName AssetName(FString::Printf(TEXT("VersioningTest_%s"), *FGuid::NewGuid().ToString()));
		TStrongObjectPtr<UPackage> Package(CreatePackage(*FString::Printf(TEXT("/Temp/MetasoundVersioningTest/%s"), *AssetName.ToString())));
		TStrongObjectPtr<UMetaSoundSource> MetaSound(NewObject<UMetaSoundSource>(Package.Get(), AssetName, RF_Public | RF_Standalone | RF_Transactional));

		ON_SCOPE_EXIT
		{
			TScriptInterface<IMetaSoundDocumentInterface> DocInterface(MetaSound.Get());
			IDocumentBuilderRegistry::GetChecked().FinishBuilding(DocInterface->GetConstDocument().RootGraph.Metadata.GetClassName());
			if (FMetasoundAssetBase* AssetBase = IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(MetaSound.Get()))
			{
				INodeClassRegistry::Get()->WaitForAsyncGraphRegistration(AssetBase->GetGraphRegistryKey());
				AssetBase->UnregisterGraphWithFrontend();
			}
			MetaSound->ClearFlags(RF_Public | RF_Standalone);
			MetaSound->MarkAsGarbage();
			Package->MarkAsGarbage();
		};

		FMetaSoundBuilderOptions Options;
		Options.Name = AssetName;
		Options.ExistingMetaSound = MetaSound.Get();
		Options.bForceUniqueClassName = true;
		SourceBuilder->Build(Options);
		if (!TestTrue(TEXT("MetaSound is an asset"), MetaSound->IsAsset()))
		{
			return false;
		}

		TScriptInterface<IMetaSoundDocumentInterface> DocInterface(MetaSound.Get());
		const FMetasoundFrontendDocument& Document = DocInterface->GetConstDocument();
		const FMetasoundFrontendClassName ClassName = Document.RootGraph.Metadata.GetClassName();

		// Out of date in both the document version and an interface version, as an asset saved before both were bumped.
		{
			FMetaSoundFrontendDocumentBuilder& DocBuilder = IDocumentBuilderRegistry::GetChecked().FindOrBeginBuilding(MetaSound.Get());
			DocBuilder.SetVersionNumber({ 1, 16 });
			DocBuilder.ModifyInterfaces(FModifyInterfaceOptions(TArray<FMetasoundFrontendVersion>{ }, { UpdateTestInterface_0_1::GetVersion() }));
		}
		if (!TestTrue(TEXT("Older interface declared"), Document.Interfaces.Contains(UpdateTestInterface_0_1::GetVersion())))
		{
			return false;
		}

		// Load versions with no builder registered.
		IDocumentBuilderRegistry::GetChecked().FinishBuilding(ClassName, DocInterface->GetAssetPathChecked());
		Package->SetDirtyFlag(false);

		constexpr bool bIsDeterministic = true;
		FVersioningManager::Get().VersionAssetAsync(*MetaSound, bIsDeterministic);
		FVersioningManager::Get().WaitUntilVersioningComplete(*MetaSound);

		TestTrue(TEXT("Document migrated to the latest version"), Document.Metadata.Version.Number == FVersioningManager::GetMaxDocumentVersion());
		TestTrue(TEXT("Interface upgraded"), Document.Interfaces.Contains(UpdateTestInterface_0_2::GetVersion()));
		TestFalse(TEXT("Older interface removed"), Document.Interfaces.Contains(UpdateTestInterface_0_1::GetVersion()));
		TestTrue(TEXT("Flagged as versioned on load"), MetaSound->GetVersionedOnLoad());
		TestFalse(TEXT("Package still clean"), Package->IsDirty());

		return true;
	}
} // namespace Metasound::Test::Versioning

#endif // WITH_DEV_AUTOMATION_TESTS
