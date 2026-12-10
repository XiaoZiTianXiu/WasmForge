// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Metasound.h"
#include "MetasoundAssetBase.h"
#include "MetasoundBuilderBase.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundDocumentBuilderRegistry.h"
#include "MetasoundDocumentInterface.h"
#include "MetasoundEditorGraphMemberDefaults.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendLiteral.h"
#include "MetasoundFrontendNodeClassRegistry.h"
#include "MetasoundUObjectRegistry.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/StrongObjectPtr.h"

BEGIN_DEFINE_SPEC(
	FMetaSoundEditorGraphMemberDefaultFloatSpec,
	TEXT("Audio.Editor.MetaSoundEditor.GraphMemberDefaultFloat"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	const FName InputName = "Gain";
	TStrongObjectPtr<UPackage> Package;
	TStrongObjectPtr<UObject> MetaSound;
	TStrongObjectPtr<UMetasoundEditorGraphMemberDefaultFloat> Literal;

	// A saved patch that has never been opened, so it has no editor graph.
	void CreateSavedPatch()
	{
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		UMetaSoundBuilderBase* SourceBuilder = UMetaSoundBuilderSubsystem::GetChecked().CreatePatchBuilder("MemberDefaultFloatTestSource", Result);
		if (!SourceBuilder)
		{
			AddError(TEXT("No source builder"));
			return;
		}

		FMetasoundFrontendLiteral Default;
		Default.Set(0.9f);
		SourceBuilder->AddGraphInputNode(InputName, "Float", Default, Result);
		TestTrue(TEXT("Added the input"), Result == EMetaSoundBuilderResult::Succeeded);

		const FName AssetName(FString::Printf(TEXT("MemberDefaultFloat_%s"), *FGuid::NewGuid().ToString()));
		Package.Reset(CreatePackage(*FString::Printf(TEXT("/Temp/MetaSoundEditorGraphMemberDefaultFloatTest/%s"), *AssetName.ToString())));
		MetaSound.Reset(NewObject<UMetaSoundPatch>(Package.Get(), AssetName, RF_Public | RF_Standalone | RF_Transactional));

		FMetaSoundBuilderOptions Options;
		Options.Name = AssetName;
		Options.ExistingMetaSound = MetaSound.Get();
		Options.bForceUniqueClassName = true;
		Options.bAddToRegistry = true;
		SourceBuilder->Build(Options);
		TestTrue(TEXT("MetaSound is an asset"), MetaSound->IsAsset());
	}

	void DestroySavedPatch()
	{
		using namespace Metasound::Frontend;

		Literal.Reset();
		if (MetaSound)
		{
			TScriptInterface<IMetaSoundDocumentInterface> DocInterface(MetaSound.Get());
			IDocumentBuilderRegistry::GetChecked().FinishBuilding(DocInterface->GetConstDocument().RootGraph.Metadata.GetClassName());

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
	}

	// Matches Python's set_editor_property, which emits PostEditChangeChainProperty.
	template <typename ValueType>
	void SetAsScript(FName PropertyName, const ValueType& Value)
	{
		const FProperty* Property = FindFProperty<FProperty>(Literal->GetClass(), PropertyName);
		if (!TestNotNull(*FString::Printf(TEXT("Property '%s'"), *PropertyName.ToString()), Property))
		{
			return;
		}
		const EPropertyAccessResultFlags Result = PropertyAccessUtil::SetPropertyValue_Object(
			Property, Literal.Get(), Property, &Value, 0, PropertyAccessUtil::EditorReadOnlyFlags, EPropertyAccessChangeNotifyMode::Always);
		TestTrue(*FString::Printf(TEXT("Set '%s'"), *PropertyName.ToString()), Result == EPropertyAccessResultFlags::Success);
	}

END_DEFINE_SPEC(FMetaSoundEditorGraphMemberDefaultFloatSpec)

void FMetaSoundEditorGraphMemberDefaultFloatSpec::Define()
{
	BeforeEach([this]()
	{
		UMetaSoundEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMetaSoundEditorSubsystem>() : nullptr;
		if (!Subsystem)
		{
			AddError(TEXT("No MetaSound editor subsystem"));
			return;
		}

		CreateSavedPatch();
		if (!MetaSound)
		{
			return;
		}

		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		UMetaSoundBuilderBase* Builder = Subsystem->FindOrBeginBuilding(MetaSound.Get(), Result);
		if (!TestNotNull(TEXT("Builder"), Builder))
		{
			return;
		}

		Literal.Reset(Cast<UMetasoundEditorGraphMemberDefaultFloat>(Subsystem->FindOrCreateGraphInputMetadata(Builder, InputName, Result)));
		TestNotNull(TEXT("Float input metadata"), Literal.Get());
	});

	AfterEach([this]()
	{
		DestroySavedPatch();
	});

	It("sets widget, range and clamp without an editor graph", [this]()
	{
		if (!Literal)
		{
			return;
		}

		SetAsScript(GET_MEMBER_NAME_CHECKED(UMetasoundEditorGraphMemberDefaultFloat, WidgetType), EMetasoundMemberDefaultWidget::Slider);
		SetAsScript(GET_MEMBER_NAME_CHECKED(UMetasoundEditorGraphMemberDefaultFloat, Range), FVector2D(0.0, 2.0));
		SetAsScript(GET_MEMBER_NAME_CHECKED(UMetasoundEditorGraphMemberDefaultFloat, ClampDefault), true);

		TestTrue(TEXT("Widget"), Literal->WidgetType == EMetasoundMemberDefaultWidget::Slider);
		TestEqual(TEXT("Range"), Literal->Range, FVector2D(0.0, 2.0));
		TestTrue(TEXT("Clamp"), Literal->ClampDefault);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
