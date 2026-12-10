// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundEditorSubsystem.h"

#include "AudioEditorScriptingUtils.h"
#include "EdGraph/EdGraph.h"
#include "Interfaces/MetasoundFrontendInterfaceRegistry.h"
#include "MetasoundAssetBase.h"
#include "MetasoundBuilderBase.h"
#include "MetasoundDocumentBuilderRegistry.h"
#include "MetasoundDocumentInterface.h"
#include "MetasoundEditorGraphLayout.h"
#include "MetasoundEditorGraphTypes.h"
#include "MetasoundEditorLiteralValue.h"
#include "MetasoundEditorModule.h"
#include "MetasoundEditorSettings.h"
#include "MetasoundFrontendDataTypeRegistry.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendDocumentBuilder.h"
#include "MetasoundSettings.h"
#include "MetasoundUObjectRegistry.h"
#include "Modules/ModuleManager.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetasoundEditorGraphTypes)

#define LOCTEXT_NAMESPACE "MetaSoundEditorSubsystemAsset"

namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private
{
	using namespace UE::Audio::EditorScripting;

	enum class EAssetAccess : uint8
	{
		Read,
		Write,
	};

	// Raises and returns null unless MetaSound is a MetaSound asset the current user may access, and for Write, not a preset
	// and not in restricted mode.
	UMetaSoundBuilderBase* FindAssetBuilder(const TCHAR* FunctionName, UObject* MetaSound, EAssetAccess Access)
	{
		if (!MetaSound)
		{
			RaiseError(FunctionName, TEXT("MetaSound must not be None"));
			return nullptr;
		}
		if (!MetaSound->GetClass()->ImplementsInterface(UMetaSoundDocumentInterface::StaticClass()))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is a %s, not a MetaSound"), *ToDisplayPath(MetaSound), *MetaSound->GetClass()->GetName()));
			return nullptr;
		}
		// Asset builders are found by asset; a transient MetaSound's builder is owned by whoever created it.
		if (!MetaSound->IsAsset())
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is not an asset"), *MetaSound->GetPathName()));
			return nullptr;
		}
		if (Access == EAssetAccess::Write
			&& FModuleManager::GetModuleChecked<Metasound::Editor::IMetasoundEditorModule>(Metasound::Editor::IMetasoundEditorModule::ModuleName).IsRestrictedMode())
		{
			RaiseError(FunctionName, TEXT("MetaSound graphs can't be edited in restricted (preset-only) mode"));
			return nullptr;
		}
		const bool bCanAccess = Access == EAssetAccess::Read
			? CheckCanReadAsset(FunctionName, MetaSound)
			: CheckCanWriteAsset(FunctionName, MetaSound);
		if (!bCanAccess)
		{
			return nullptr;
		}
		UMetaSoundBuilderBase& Builder = Metasound::Engine::FDocumentBuilderRegistry::GetChecked().FindOrBeginBuilding(*MetaSound);
		if (Access == EAssetAccess::Write && Builder.GetConstBuilder().IsPreset())
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is a preset; its graph is rebuilt from its parent, so it can't be edited"), *ToDisplayPath(MetaSound)));
			return nullptr;
		}
		return &Builder;
	}

	// Raises and returns null unless PageName is declared in the project settings.
	const FMetaSoundPageSettings* FindPageSettings(const TCHAR* FunctionName, FName PageName)
	{
		const UMetaSoundSettings* Settings = GetDefault<UMetaSoundSettings>();
		check(Settings);
		const FMetaSoundPageSettings* PageSettings = Settings->FindPageSettings(PageName);
		if (!PageSettings)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is not a page declared in the MetaSound project settings. Pages: %s"),
				*PageName.ToString(), *FString::JoinBy(UMetaSoundSettings::GetPageNames(), TEXT(", "), [](FName Name) { return Name.ToString(); })));
		}
		return PageSettings;
	}

	// Raises and returns null unless PageName is declared in the project settings and the MetaSound has a graph for it.
	const FMetaSoundPageSettings* FindGraphPageSettings(const TCHAR* FunctionName, const FMetaSoundFrontendDocumentBuilder& Builder, FName PageName)
	{
		const FMetaSoundPageSettings* PageSettings = FindPageSettings(FunctionName, PageName);
		if (PageSettings && Builder.FindGraphPageIndex(PageSettings->UniqueId) == INDEX_NONE)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no graph for page '%s'"),
				*ToDisplayPath(&Builder.CastDocumentObjectChecked<UObject>()), *PageName.ToString()));
			return nullptr;
		}
		return PageSettings;
	}

	// Raises and returns null if the MetaSound has no graph input InputName.
	const FMetasoundFrontendClassInput* FindGraphInput(const TCHAR* FunctionName, const FMetaSoundFrontendDocumentBuilder& Builder, FName InputName)
	{
		const FMetasoundFrontendClassInput* Input = Builder.FindGraphInput(InputName);
		if (!Input)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no graph input '%s'"),
				*ToDisplayPath(&Builder.CastDocumentObjectChecked<UObject>()), *InputName.ToString()));
		}
		return Input;
	}

	// As the editor's Members panel decides it: a declared interface has a member of the same name and type.
	FName FindOwningInterface(const FMetasoundFrontendDocument& Document, const FMetasoundFrontendVertex& Vertex, EMetasoundFrontendClassType MemberType)
	{
		const Metasound::Frontend::IInterfaceRegistry& Registry = Metasound::Frontend::IInterfaceRegistry::Get();
		auto IsMember = [&Vertex](const FMetasoundFrontendVertex& InterfaceMember) { return FMetasoundFrontendVertex::IsFunctionalEquivalent(Vertex, InterfaceMember); };
		for (const FMetasoundFrontendVersion& Version : Document.Interfaces)
		{
			FMetasoundFrontendInterface Interface;
			if (!Registry.FindInterface(Version, Interface))
			{
				continue;
			}
			const bool bFound = MemberType == EMetasoundFrontendClassType::Input
				? Interface.Inputs.ContainsByPredicate(IsMember)
				: Interface.Outputs.ContainsByPredicate(IsMember);
			if (bFound)
			{
				return Version.Name;
			}
		}
		return NAME_None;
	}

	FMetaSoundGraphMember MakeMember(const FMetasoundFrontendDocument& Document, const FMetasoundFrontendClassVertex& Vertex, EMetasoundFrontendClassType MemberType)
	{
		FMetaSoundGraphMember Member;
		Member.Name = Vertex.Name;
		Member.DataType = Vertex.TypeName;
		Member.bIsConstructor = Vertex.AccessType == EMetasoundFrontendVertexAccessType::Value;
		Member.InterfaceName = FindOwningInterface(Document, Vertex, MemberType);
		return Member;
	}

	FMetaSoundGraphInputPageDefault MakePageDefault(const FMetasoundFrontendClassInput& Input, const FMetasoundFrontendLiteral& Value, FName PageName)
	{
		FMetaSoundGraphInputPageDefault Default;
		Default.InputName = Input.Name;
		Default.DataType = Input.TypeName;
		Default.Value = Metasound::Editor::FormatLiteralValue(Value);
		Default.PageName = PageName;
		return Default;
	}

	// Tells an open asset editor to resync the input's member, as its details panel does after an edit.
	void MarkGraphInputModified(UObject& MetaSound, const FMetasoundFrontendClassInput& Input)
	{
		if (FMetasoundAssetBase* AssetBase = Metasound::IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(&MetaSound))
		{
			AssetBase->GetModifyContext().AddMemberIDsModified({ Input.NodeID });
		}
	}

	void LayOutPage(const TCHAR* FunctionName, UObject* MetaSound, FName PageName, Metasound::Editor::EGraphLayoutMode Mode, const FText& TransactionName)
	{
		UMetaSoundBuilderBase* Builder = FindAssetBuilder(FunctionName, MetaSound, EAssetAccess::Write);
		if (!Builder)
		{
			return;
		}
		FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetBuilder();
		const FMetaSoundPageSettings* PageSettings = FindGraphPageSettings(FunctionName, DocBuilder, PageName);
		if (!PageSettings)
		{
			return;
		}

		// Modify without dirtying, so a call that places nothing cancels cleanly: no undo entry, no unsaved change.
		FScopedTransaction Transaction(TransactionName);
		constexpr bool bAlwaysMarkDirty = false;
		MetaSound->Modify(bAlwaysMarkDirty);
		// The editor graph exists only once the asset editor has opened the MetaSound.
		if (UEdGraph* EditorGraph = DocBuilder.GetMetasoundAsset().GetGraph())
		{
			EditorGraph->Modify(bAlwaysMarkDirty);
		}

		const TOptional<TArray<FGuid>> PositionedNodeIDs = Metasound::Editor::LayoutPage(DocBuilder, PageSettings->UniqueId, Mode);
		if (!PositionedNodeIDs.IsSet() || PositionedNodeIDs->IsEmpty())
		{
			Transaction.Cancel();
			return;
		}

		MetaSound->MarkPackageDirty();
		// Location edits don't flag the document, so an open asset editor would otherwise not redraw.
		if (FMetasoundAssetBase* AssetBase = Metasound::IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(MetaSound))
		{
			AssetBase->GetModifyContext().AddNodeIDsModified(TSet<FGuid>(*PositionedNodeIDs));
		}
	}
}

TArray<FMetaSoundGraphMember> UMetaSoundEditorSubsystem::GetGraphInputs(UObject* MetaSound)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	TArray<FMetaSoundGraphMember> Members;
	if (const UMetaSoundBuilderBase* Builder = FindAssetBuilder(TEXT("GetGraphInputs"), MetaSound, EAssetAccess::Read))
	{
		const FMetasoundFrontendDocument& Document = Builder->GetConstBuilder().GetConstDocumentChecked();
		for (const FMetasoundFrontendClassInput& Input : Document.RootGraph.GetDefaultInterface().Inputs)
		{
			Members.Add(MakeMember(Document, Input, EMetasoundFrontendClassType::Input));
		}
	}
	return Members;
}

TArray<FMetaSoundGraphMember> UMetaSoundEditorSubsystem::GetGraphOutputs(UObject* MetaSound)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	TArray<FMetaSoundGraphMember> Members;
	if (const UMetaSoundBuilderBase* Builder = FindAssetBuilder(TEXT("GetGraphOutputs"), MetaSound, EAssetAccess::Read))
	{
		const FMetasoundFrontendDocument& Document = Builder->GetConstBuilder().GetConstDocumentChecked();
		for (const FMetasoundFrontendClassOutput& Output : Document.RootGraph.GetDefaultInterface().Outputs)
		{
			Members.Add(MakeMember(Document, Output, EMetasoundFrontendClassType::Output));
		}
	}
	return Members;
}

TArray<FMetaSoundGraphMember> UMetaSoundEditorSubsystem::GetGraphVariables(UObject* MetaSound, FName PageName)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	const TCHAR* FunctionName = TEXT("GetGraphVariables");
	TArray<FMetaSoundGraphMember> Members;
	const UMetaSoundBuilderBase* Builder = FindAssetBuilder(FunctionName, MetaSound, EAssetAccess::Read);
	if (!Builder)
	{
		return Members;
	}
	const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
	const FMetaSoundPageSettings* PageSettings = FindGraphPageSettings(FunctionName, DocBuilder, PageName);
	if (!PageSettings)
	{
		return Members;
	}

	for (const FMetasoundFrontendVariable& Variable : DocBuilder.GetConstDocumentChecked().RootGraph.FindConstGraphChecked(PageSettings->UniqueId).Variables)
	{
		FMetaSoundGraphMember& Member = Members.AddDefaulted_GetRef();
		Member.Name = Variable.Name;
		Member.DataType = Variable.TypeName;
	}
	return Members;
}

TArray<FName> UMetaSoundEditorSubsystem::GetGraphPageNames(UObject* MetaSound)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	TArray<FName> PageNames;
	if (const UMetaSoundBuilderBase* Builder = FindAssetBuilder(TEXT("GetGraphPageNames"), MetaSound, EAssetAccess::Read))
	{
		const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
		GetDefault<UMetaSoundSettings>()->IteratePageSettings([&DocBuilder, &PageNames](const FMetaSoundPageSettings& PageSettings)
		{
			if (DocBuilder.FindGraphPageIndex(PageSettings.UniqueId) != INDEX_NONE)
			{
				PageNames.Add(PageSettings.Name);
			}
		});
	}
	return PageNames;
}

TArray<FMetaSoundGraphInputPageDefault> UMetaSoundEditorSubsystem::GetGraphInputPageDefaults(UObject* MetaSound, FName InputName)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	const TCHAR* FunctionName = TEXT("GetGraphInputPageDefaults");
	TArray<FMetaSoundGraphInputPageDefault> Defaults;
	const UMetaSoundBuilderBase* Builder = FindAssetBuilder(FunctionName, MetaSound, EAssetAccess::Read);
	if (!Builder)
	{
		return Defaults;
	}
	const FMetasoundFrontendClassInput* Input = FindGraphInput(FunctionName, Builder->GetConstBuilder(), InputName);
	if (!Input)
	{
		return Defaults;
	}

	GetDefault<UMetaSoundSettings>()->IteratePageSettings([Input, &Defaults](const FMetaSoundPageSettings& PageSettings)
	{
		if (const FMetasoundFrontendLiteral* Value = Input->FindConstDefault(PageSettings.UniqueId))
		{
			Defaults.Add(MakePageDefault(*Input, *Value, PageSettings.Name));
		}
	});
	return Defaults;
}

void UMetaSoundEditorSubsystem::SetGraphInputPageDefault(UObject* MetaSound, FName InputName, FName PageName, const FString& Value)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	const TCHAR* FunctionName = TEXT("SetGraphInputPageDefault");
	UMetaSoundBuilderBase* Builder = FindAssetBuilder(FunctionName, MetaSound, EAssetAccess::Write);
	if (!Builder)
	{
		return;
	}
	FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetBuilder();
	const FMetasoundFrontendClassInput* Input = FindGraphInput(FunctionName, DocBuilder, InputName);
	const FMetaSoundPageSettings* PageSettings = Input ? FindPageSettings(FunctionName, PageName) : nullptr;
	if (!PageSettings)
	{
		return;
	}
	FMetasoundFrontendLiteral Literal;
	FString ParseError;
	if (!Metasound::Editor::TryParseLiteralValue(Value, Input->TypeName, Literal, ParseError))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' can't be the default of '%s', a %s input: %s"),
			*Value, *InputName.ToString(), *Input->TypeName.ToString(), *ParseError));
		return;
	}
	if (!Metasound::Frontend::IDataTypeRegistry::Get().IsLiteralTypeSupported(Input->TypeName, Literal.GetType()))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' can't be the default of '%s': a %s input can't store an empty default"),
			*Value, *InputName.ToString(), *Input->TypeName.ToString()));
		return;
	}

	const FScopedTransaction Transaction(FText::Format(LOCTEXT("SetGraphInputPageDefault", "Set '{0}' Page '{1}' Default Value"),
		FText::FromName(InputName), FText::FromName(PageName)));
	MetaSound->Modify();
	DocBuilder.SetGraphInputDefault(InputName, Literal, &PageSettings->UniqueId);
	MarkGraphInputModified(*MetaSound, *Input);
}

void UMetaSoundEditorSubsystem::RemoveGraphInputPageDefault(UObject* MetaSound, FName InputName, FName PageName)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	const TCHAR* FunctionName = TEXT("RemoveGraphInputPageDefault");
	UMetaSoundBuilderBase* Builder = FindAssetBuilder(FunctionName, MetaSound, EAssetAccess::Write);
	if (!Builder)
	{
		return;
	}
	FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetBuilder();
	const FMetasoundFrontendClassInput* Input = FindGraphInput(FunctionName, DocBuilder, InputName);
	const FMetaSoundPageSettings* PageSettings = Input ? FindPageSettings(FunctionName, PageName) : nullptr;
	if (!PageSettings)
	{
		return;
	}
	if (PageSettings->UniqueId == Metasound::Frontend::DefaultPageID)
	{
		RaiseError(FunctionName, TEXT("The Default page's value is what other pages fall back to, so it can't be removed. Set it instead"));
		return;
	}
	if (!Input->FindConstDefault(PageSettings->UniqueId))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' stores no default on page '%s'"), *InputName.ToString(), *PageName.ToString()));
		return;
	}

	const FScopedTransaction Transaction(FText::Format(LOCTEXT("RemoveGraphInputPageDefault", "Remove '{0}' Page '{1}' Default Value"),
		FText::FromName(InputName), FText::FromName(PageName)));
	MetaSound->Modify();
	DocBuilder.RemoveGraphInputDefault(InputName, PageSettings->UniqueId);
	MarkGraphInputModified(*MetaSound, *Input);
}

TArray<FMetaSoundGraphInputPageDefault> UMetaSoundEditorSubsystem::ResolveGraphInputDefaults(UObject* MetaSound, FName TargetPage, FName Platform)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	const TCHAR* FunctionName = TEXT("ResolveGraphInputDefaults");
	TArray<FMetaSoundGraphInputPageDefault> Defaults;
	const UMetaSoundBuilderBase* Builder = FindAssetBuilder(FunctionName, MetaSound, EAssetAccess::Read);
	if (!Builder)
	{
		return Defaults;
	}
	const FMetaSoundPageSettings* TargetPageSettings = FindPageSettings(FunctionName, TargetPage);
	if (!TargetPageSettings)
	{
		return Defaults;
	}
	const TArray<FName> PlatformNames = UMetasoundEditorSettings::GetAuditionPlatformNames();
	if (!PlatformNames.Contains(Platform))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' is not a platform the MetaSound page settings know. Platforms: %s"),
			*Platform.ToString(), *FString::JoinBy(PlatformNames, TEXT(", "), [](FName Name) { return Name.ToString(); })));
		return Defaults;
	}

	// The resolver behind the editor's input details, so a script reads what the details panel shows.
	const UMetasoundEditorSettings* EditorSettings = GetDefault<UMetasoundEditorSettings>();
	check(EditorSettings);
	for (const FMetasoundFrontendClassInput& Input : Builder->GetConstBuilder().GetConstDocumentChecked().RootGraph.GetDefaultInterface().Inputs)
	{
		const FGuid ResolvedPageID = EditorSettings->ResolveAuditionPage(Input, TargetPageSettings->UniqueId, Platform);
		if (const FMetasoundFrontendLiteral* Value = Input.FindConstDefault(ResolvedPageID))
		{
			Defaults.Add(MakePageDefault(Input, *Value, UMetaSoundSettings::GetPageName(ResolvedPageID)));
		}
	}
	return Defaults;
}

void UMetaSoundEditorSubsystem::AddGraphPage(UObject* MetaSound, FName PageName)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	const TCHAR* FunctionName = TEXT("AddGraphPage");
	UMetaSoundBuilderBase* Builder = FindAssetBuilder(FunctionName, MetaSound, EAssetAccess::Write);
	const FMetaSoundPageSettings* PageSettings = Builder ? FindPageSettings(FunctionName, PageName) : nullptr;
	if (!PageSettings)
	{
		return;
	}
	FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetBuilder();
	if (DocBuilder.FindGraphPageIndex(PageSettings->UniqueId) != INDEX_NONE)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' already has a graph for page '%s'"), *ToDisplayPath(MetaSound), *PageName.ToString()));
		return;
	}

	const FScopedTransaction Transaction(FText::Format(LOCTEXT("AddGraphPage", "Add MetaSound Page Graph '{0}'"), FText::FromName(PageName)));
	MetaSound->Modify();
	constexpr bool bDuplicateLastGraph = true;
	// Which page the editor builds is editor-session state, not the asset's.
	constexpr bool bSetAsBuildGraph = false;
	DocBuilder.AddGraphPage(PageSettings->UniqueId, bDuplicateLastGraph, bSetAsBuildGraph);
}

void UMetaSoundEditorSubsystem::RemoveGraphPage(UObject* MetaSound, FName PageName)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	const TCHAR* FunctionName = TEXT("RemoveGraphPage");
	UMetaSoundBuilderBase* Builder = FindAssetBuilder(FunctionName, MetaSound, EAssetAccess::Write);
	const FMetaSoundPageSettings* PageSettings = Builder ? FindPageSettings(FunctionName, PageName) : nullptr;
	if (!PageSettings)
	{
		return;
	}
	if (PageSettings->UniqueId == Metasound::Frontend::DefaultPageID)
	{
		RaiseError(FunctionName, TEXT("The Default page's graph can't be removed"));
		return;
	}
	FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetBuilder();
	if (DocBuilder.FindGraphPageIndex(PageSettings->UniqueId) == INDEX_NONE)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no graph for page '%s'"), *ToDisplayPath(MetaSound), *PageName.ToString()));
		return;
	}

	const FScopedTransaction Transaction(FText::Format(LOCTEXT("RemoveGraphPage", "Remove MetaSound Page Graph '{0}'"), FText::FromName(PageName)));
	MetaSound->Modify();
	// Removing the build page moves the build page, which is transacted on the builder.
	Builder->Modify();
	DocBuilder.RemoveGraphPage(PageSettings->UniqueId);
}

void UMetaSoundEditorSubsystem::PlaceUnplacedNodes(UObject* MetaSound, FName PageName)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	LayOutPage(TEXT("PlaceUnplacedNodes"), MetaSound, PageName, Metasound::Editor::EGraphLayoutMode::Unpositioned,
		LOCTEXT("PlaceUnplacedNodes", "Place MetaSound Nodes"));
}

void UMetaSoundEditorSubsystem::ArrangeMetaSound(UObject* MetaSound, FName PageName)
{
	using namespace UE::Audio::MetaSoundEditorSubsystemAsset::Private;

	LayOutPage(TEXT("ArrangeMetaSound"), MetaSound, PageName, Metasound::Editor::EGraphLayoutMode::ArrangeAll,
		LOCTEXT("ArrangeMetaSound", "Arrange MetaSound Graph"));
}

#undef LOCTEXT_NAMESPACE
