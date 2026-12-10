// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CQTest.h"
#include "HAL/IConsoleManager.h"
#include "MetaSoundAuthoringToolset.h"
#include "MetaSoundToolsetTypes.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundExecutableOperator.h"
#include "MetasoundFacade.h"
#include "MetasoundNodeInterface.h"
#include "MetasoundNodeRegistrationMacro.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Metasound::ToolsetGatedClassTestPrivate
{
	const Frontend::FModuleInfo ModuleInfo{ TEXT("Metasound"), TEXT("MetaSoundToolset") };
	const FName TestNamespace("ToolsetTest");

	template<ENodeClassAccessFlags Flag>
	class TFlaggedOperator : public FNoOpOperator
	{
	public:
		static FName GetName()
		{
			return Flag == ENodeClassAccessFlags::Experimental ? FName("ExperimentalFlagged") : FName("HiddenFlagged");
		}

		static FNodeClassMetadata CreateNodeClassMetadata()
		{
			FNodeClassMetadata Metadata
			{
				FNodeClassName{ TestNamespace, GetName(), "" },
				1, // Major Version
				0, // Minor Version
				INVTEXT("Flagged Test Node"),
				INVTEXT("Gated by au.MetaSound.Editor.ShowExperimentalNodes."),
				{}, // Author
				{}, // Prompt if missing
				{} // Default interface
			};
			EnumAddFlags(Metadata.AccessFlags, Flag);
			return Metadata;
		}

		static const FNodeClassMetadata& GetNodeInfo()
		{
			static const FNodeClassMetadata Info = CreateNodeClassMetadata();
			return Info;
		}

		static TUniquePtr<IOperator> CreateOperator(const FBuildOperatorParams& InParams, FBuildResults& OutResults)
		{
			return MakeUnique<TFlaggedOperator>();
		}

		virtual void BindInputs(FInputVertexInterfaceData& InOutVertexData) override {}
		virtual void BindOutputs(FOutputVertexInterfaceData& InOutVertexData) override {}
	};

	// One class name registered at two major versions with different flags.
	template<const TCHAR* Name, int32 MajorVersion, ENodeClassAccessFlags Flag>
	class TVersionedOperator : public FNoOpOperator
	{
	public:
		static FNodeClassMetadata CreateNodeClassMetadata()
		{
			FNodeClassMetadata Metadata
			{
				FNodeClassName{ TestNamespace, FName(Name), "" },
				MajorVersion,
				0, // Minor Version
				INVTEXT("Versioned Test Node"),
				INVTEXT("Only one major version is gated."),
				{}, // Author
				{}, // Prompt if missing
				{} // Default interface
			};
			EnumAddFlags(Metadata.AccessFlags, Flag);
			return Metadata;
		}

		static const FNodeClassMetadata& GetNodeInfo()
		{
			static const FNodeClassMetadata Info = CreateNodeClassMetadata();
			return Info;
		}

		static TUniquePtr<IOperator> CreateOperator(const FBuildOperatorParams& InParams, FBuildResults& OutResults)
		{
			return MakeUnique<TVersionedOperator>();
		}

		virtual void BindInputs(FInputVertexInterfaceData& InOutVertexData) override {}
		virtual void BindOutputs(FOutputVertexInterfaceData& InOutVertexData) override {}
	};

	inline constexpr TCHAR NewerHidden[] = TEXT("NewerHidden");
	inline constexpr TCHAR OlderHidden[] = TEXT("OlderHidden");
	using FNewerHiddenV1Node = TNodeFacade<TVersionedOperator<NewerHidden, 1, ENodeClassAccessFlags::None>>;
	using FNewerHiddenV2Node = TNodeFacade<TVersionedOperator<NewerHidden, 2, ENodeClassAccessFlags::Hidden>>;
	using FOlderHiddenV1Node = TNodeFacade<TVersionedOperator<OlderHidden, 1, ENodeClassAccessFlags::Hidden>>;
	using FOlderHiddenV2Node = TNodeFacade<TVersionedOperator<OlderHidden, 2, ENodeClassAccessFlags::None>>;

	using FExperimentalOperator = TFlaggedOperator<ENodeClassAccessFlags::Experimental>;
	using FHiddenOperator = TFlaggedOperator<ENodeClassAccessFlags::Hidden>;
	using FExperimentalNode = TNodeFacade<FExperimentalOperator>;
	using FHiddenNode = TNodeFacade<FHiddenOperator>;
} // namespace Metasound::ToolsetGatedClassTestPrivate

namespace UE::MetaSoundToolset::Test
{
	using namespace Metasound::ToolsetGatedClassTestPrivate;

	TEST_CLASS_WITH_FLAGS(MetaSoundToolsetGatedClassTest, "Audio.MetaSoundToolset.GatedClasses",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	{
		IConsoleVariable* CVar = nullptr;
		FString OriginalValue;
		const FString BuilderName = TEXT("MetaSoundToolsetGatedClassTest");

		BEFORE_EACH()
		{
			CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("au.MetaSound.Editor.ShowExperimentalNodes"));
			ASSERT_THAT(IsNotNull(CVar));
			OriginalValue = CVar->GetString();

			// Registered only for this test so nothing else ever sees them.
			ASSERT_THAT(IsTrue(Metasound::Frontend::RegisterNode<FExperimentalNode>(ModuleInfo)));
			ASSERT_THAT(IsTrue(Metasound::Frontend::RegisterNode<FHiddenNode>(ModuleInfo)));
			ASSERT_THAT(IsTrue(Metasound::Frontend::RegisterNode<FNewerHiddenV1Node>(ModuleInfo)));
			ASSERT_THAT(IsTrue(Metasound::Frontend::RegisterNode<FNewerHiddenV2Node>(ModuleInfo)));
			ASSERT_THAT(IsTrue(Metasound::Frontend::RegisterNode<FOlderHiddenV1Node>(ModuleInfo)));
			ASSERT_THAT(IsTrue(Metasound::Frontend::RegisterNode<FOlderHiddenV2Node>(ModuleInfo)));
			UMetaSoundAuthoringToolset::CreatePatchBuilder(BuilderName);
		}

		AFTER_EACH()
		{
			if (UMetaSoundBuilderSubsystem* Subsystem = UMetaSoundBuilderSubsystem::Get())
			{
				Subsystem->UnregisterPatchBuilder(FName(*BuilderName));
			}
			Metasound::Frontend::UnregisterNode<FExperimentalNode>(ModuleInfo);
			Metasound::Frontend::UnregisterNode<FHiddenNode>(ModuleInfo);
			Metasound::Frontend::UnregisterNode<FNewerHiddenV1Node>(ModuleInfo);
			Metasound::Frontend::UnregisterNode<FNewerHiddenV2Node>(ModuleInfo);
			Metasound::Frontend::UnregisterNode<FOlderHiddenV1Node>(ModuleInfo);
			Metasound::Frontend::UnregisterNode<FOlderHiddenV2Node>(ModuleInfo);
			if (CVar)
			{
				CVar->Set(*OriginalValue, ECVF_SetByCode);
			}
		}

		FMetaSoundToolsetBatchReport Add(FName InName) const
		{
			FMetaSoundToolsetNodeSpec Spec;
			Spec.ClassName = FMetasoundFrontendClassName(TestNamespace, InName);
			return UMetaSoundAuthoringToolset::AddNodes(BuilderName, { Spec });
		}

		void ExpectRefused(FName InName)
		{
			const FMetaSoundToolsetBatchReport Report = Add(InName);
			ASSERT_THAT(IsFalse(Report.bOk));
			ASSERT_THAT(AreEqual(0, Report.Applied));
			ASSERT_THAT(AreEqual(1, Report.Errors.Num()));
			ASSERT_THAT(IsTrue(Report.Errors[0].Contains(TEXT("no class registered"))));
		}

		TEST_METHOD(AddNodesTreatsGatedClassesAsUnregistered)
		{
			CVar->Set(TEXT("0"), ECVF_SetByCode);
			ExpectRefused(FExperimentalOperator::GetName());
			ExpectRefused(FHiddenOperator::GetName());

			CVar->Set(TEXT("1"), ECVF_SetByCode);
			const FMetaSoundToolsetBatchReport Report = Add(FExperimentalOperator::GetName());
			ASSERT_THAT(IsTrue(Report.bOk));
			ASSERT_THAT(AreEqual(1, Report.Applied));
			ExpectRefused(FHiddenOperator::GetName());
		}

		// AddNodes adds the highest version, so a gated highest refuses the whole batch even when an older one is offered.
		TEST_METHOD(AddNodesJudgesTheVersionItWouldAdd)
		{
			ExpectRefused(FName(NewerHidden));

			const FMetaSoundToolsetBatchReport Report = Add(FName(OlderHidden));
			ASSERT_THAT(IsTrue(Report.bOk));
			ASSERT_THAT(AreEqual(1, Report.Applied));
		}
	};
} // namespace UE::MetaSoundToolset::Test

#endif // WITH_DEV_AUTOMATION_TESTS
