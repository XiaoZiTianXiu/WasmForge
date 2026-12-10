// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

#include "AIAssistantLog.h"
#include "AIAssistantSandboxManager.h"
#include "AIAssistantMessages.h"
#include "AIAssistantStagingBackend.h"
#include "Tests/AIAssistantTestFlags.h"
#include "ToolsetRegistry/SandboxLibrary.h"

#include "Data/SandboxMetaData.h"
#include "ISandboxInstance.h"
#include "Types/Sandbox/PersistResult.h"
#include "Types/Sandbox/RevertResult.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{

using UE::ToolsetRegistry::FGlobalSandbox;

// -----------------------------------------------------------------------------
// FAgentSandboxManagerAccessor — provides test access to private manager state.
// FAgentSandboxManager declares this class as a friend in its header.
// -----------------------------------------------------------------------------

class FAgentSandboxManagerAccessor
{
public:
	explicit FAgentSandboxManagerAccessor(FAgentSandboxManager& InManager)
		: Manager(InManager)
	{}

	void SetConversationSandbox(const FString& ConvId, const FString& SandboxName)
	{
		Manager.SandboxNameByConversationId.Add(ConvId, SandboxName);
	}

	TOptional<FString> GetConversationSandbox(const FString& ConvId) const
	{
		const FString* Name = Manager.SandboxNameByConversationId.Find(ConvId);
		return Name ? TOptional<FString>(*Name) : TOptional<FString>();
	}

	FUpdatePendingFileListOptions BuildPendingFileListOptions(const FString& ConversationId) const
	{
		return Manager.BuildPendingFileListOptions(ConversationId);
	}

	void RecordSandboxForConversation(const FString& ConvId)
	{
		Manager.RecordSandboxForConversation(ConvId);
	}

	TOptional<FString> GetShuttingDownSandboxName() const
	{
		return Manager.ShuttingDownSandboxName;
	}

	void SetShuttingDownSandboxName(TOptional<FString> Name)
	{
		Manager.ShuttingDownSandboxName = MoveTemp(Name);
	}

	void HandleSandboxStarted(UE::FileSandboxCore::ISandboxInstance& Instance)
	{
		Manager.HandleSandboxStarted(Instance);
	}

	void HandlePreSandboxShutdown(UE::FileSandboxCore::ISandboxInstance& Instance)
	{
		Manager.HandlePreSandboxShutdown(Instance);
	}

	void HandlePostSandboxShutdown()
	{
		Manager.HandlePostSandboxShutdown();
	}

	void HandleSandboxFilesChanged(const FString& SandboxName)
	{
		Manager.HandleSandboxFilesChanged(SandboxName);
	}

private:
	FAgentSandboxManager& Manager;
};

// Minimal ISandboxInstance stub. Only GetInitialMetaData() and GetRootDirectory()
// are implemented; the remaining pure virtuals are unreachable stubs for these tests.
class FFakeSandboxInstance final : public UE::FileSandboxCore::ISandboxInstance
{
public:
	FFileSandboxCore_SandboxMetaData MetaData;
	// Public so tests can fire it directly to verify delegate wiring.
	FSimpleMulticastDelegate ChangedDelegate;

	const FFileSandboxCore_SandboxMetaData& GetInitialMetaData() const override
	{
		return MetaData;
	}

	const TCHAR* GetRootDirectory() const override { return TEXT(""); }

	void EnumerateFileChanges(
		TFunctionRef<UE::FileSandboxCore::FProcessFileChangeSignature> /*InProcess*/,
		UE::FileSandboxCore::EFileEnumerationFlags /*InFlags*/) const override
	{}

	TOptional<FDateTime> GetSandboxedFileTimestamp(const FString&) const override
	{
		return {};
	}

	bool DeletedPackageExistsInNonSandbox(const FString&) const override { return false; }
	FSimpleMulticastDelegate& OnSandboxedFilesChanged() override { return ChangedDelegate; }

	UE::FileSandboxCore::FPersistResult PersistSandbox(
		const UE::FileSandboxCore::FPersistArgs&) override { return {}; }

	virtual FileSandboxCore::FRevertResult RevertAll() override { return {}; }
	virtual FileSandboxCore::FRevertResult RevertSpecified(const TConstArrayView<FString>& InFiles) override { return {}; }

	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	UE::FileSandboxCore::FRevertResult RevertSandbox(
		const UE::FileSandboxCore::FRevertArgs&) override { return {}; }
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
};

// -----------------------------------------------------------------------------
// BuildPendingFileListOptions
// -----------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(
	FAIAssistantSandboxManagerTestBuildPendingFileListOptions,
	"AIAssistant.Assistant.SandboxManager.BuildPendingFileListOptions",
	AIAssistantTest::Flags)
END_DEFINE_SPEC(FAIAssistantSandboxManagerTestBuildPendingFileListOptions)

void FAIAssistantSandboxManagerTestBuildPendingFileListOptions::Define()
{
	It(TEXT("should set conversation ID and return empty files when no sandbox is active"),
		[this]
	{
		FAgentSandboxManager Manager{[](FUpdatePendingFileListOptions){}};
		FAgentSandboxManagerAccessor Accessor(Manager);

		const FString ConversationId = TEXT("test_conversation_123");
		FUpdatePendingFileListOptions Options =
			Accessor.BuildPendingFileListOptions(ConversationId);

		if (!TestTrue(TEXT("ConversationId_IsSet"), Options.ConversationId.IsSet())) return;
		(void)TestEqual(TEXT("ConversationId_Id"), Options.ConversationId->Id, ConversationId);
		(void)TestEqual(TEXT("ConversationId_Type"),
			Options.ConversationId->Type, TEXT("ConversationId"));
		(void)TestEqual(TEXT("Files_Empty"), Options.Files.Num(), 0);
	});
}

// -----------------------------------------------------------------------------
// RecordSandboxForConversation
// -----------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(
	FAIAssistantSandboxManagerTestRecordSandboxForConversation,
	"AIAssistant.Assistant.SandboxManager.RecordSandboxForConversation",
	AIAssistantTest::Flags)
END_DEFINE_SPEC(FAIAssistantSandboxManagerTestRecordSandboxForConversation)

void FAIAssistantSandboxManagerTestRecordSandboxForConversation::Define()
{
	It(TEXT("should not record when no sandbox is active"),
		[this]
	{
		// No sandbox is active so FGlobalSandbox::GetActiveName() returns empty.
		// RecordSandboxForConversation must leave state unchanged.
		FAgentSandboxManager Manager{[](FUpdatePendingFileListOptions){}};
		FAgentSandboxManagerAccessor Accessor(Manager);

		const FString ConvId = TEXT("conv-empty-name");
		Accessor.RecordSandboxForConversation(ConvId);

		TOptional<FString> Tracked = Accessor.GetConversationSandbox(ConvId);
		(void)TestFalse(TEXT("NothingRecorded"), Tracked.IsSet());
	});
}

// -----------------------------------------------------------------------------
// StateQueries
// -----------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(
	FAIAssistantSandboxManagerTestStateQueries,
	"AIAssistant.Assistant.SandboxManager.StateQueries",
	AIAssistantTest::Flags)
private:
	TUniquePtr<FAgentSandboxManager> Manager;
END_DEFINE_SPEC(FAIAssistantSandboxManagerTestStateQueries)

void FAIAssistantSandboxManagerTestStateQueries::Define()
{
	BeforeEach([this]
	{
		FGlobalSandbox::Leave();
		Manager = MakeUnique<FAgentSandboxManager>([](FUpdatePendingFileListOptions) {});
	});

	AfterEach([this]
	{
		Manager.Reset();
		FGlobalSandbox::Leave();
	});

	It(TEXT("IsSandboxActive returns false when no sandbox is active"), [this]
	{
		(void)TestFalse(TEXT("NotActive"), Manager->IsSandboxActive());
	});

	It(TEXT("IsAssistantSandboxActive returns false when no sandbox is active"), [this]
	{
		(void)TestFalse(TEXT("NotActive"), Manager->IsAssistantSandboxActive());
	});

	Describe(TEXT("when the EDA sandbox is active"), [this]
	{
		BeforeEach([this]
		{
			FGlobalSandbox::Enter(TEXT("Epic Developer Assistant"), TEXT(""));
		});

		It(TEXT("IsSandboxActive returns true"), [this]
		{
			(void)TestTrue(TEXT("Active"), Manager->IsSandboxActive());
		});

		It(TEXT("IsAssistantSandboxActive returns true"), [this]
		{
			(void)TestTrue(TEXT("Active"), Manager->IsAssistantSandboxActive());
		});
	});

	Describe(TEXT("when a different sandbox is active"), [this]
	{
		BeforeEach([this]
		{
			FGlobalSandbox::Enter(TEXT("OtherSandbox"), TEXT(""));
		});

		It(TEXT("IsSandboxActive returns true"), [this]
		{
			(void)TestTrue(TEXT("Active"), Manager->IsSandboxActive());
		});

		It(TEXT("IsAssistantSandboxActive returns false"), [this]
		{
			(void)TestFalse(TEXT("NotEDASandbox"), Manager->IsAssistantSandboxActive());
		});
	});
}

// -----------------------------------------------------------------------------
// Sandbox lifecycle event handlers
// -----------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(
	FAIAssistantSandboxManagerTestLifecycleHandlers,
	"AIAssistant.Assistant.SandboxManager.LifecycleHandlers",
	AIAssistantTest::Flags)

private:
	TUniquePtr<FAgentSandboxManager> Manager;
	TUniquePtr<FAgentSandboxManagerAccessor> Accessor;
	TArray<FUpdatePendingFileListOptions> CapturedUpdates;
	FFakeSandboxInstance FakeInstance;

END_DEFINE_SPEC(FAIAssistantSandboxManagerTestLifecycleHandlers)

void FAIAssistantSandboxManagerTestLifecycleHandlers::Define()
{
	BeforeEach([this]()
	{
		CapturedUpdates.Empty();
		FakeInstance = FFakeSandboxInstance{};
		Manager = MakeUnique<FAgentSandboxManager>(
			[this](FUpdatePendingFileListOptions Opts)
			{
				CapturedUpdates.Add(MoveTemp(Opts));
			});
		Accessor = MakeUnique<FAgentSandboxManagerAccessor>(*Manager);
	});

	AfterEach([this]()
	{
		Accessor.Reset();
		Manager.Reset();
	});

	Describe(TEXT("HandlePostSandboxShutdown"), [this]
	{
		It(TEXT("should clear the pending file list for conversations"
				" tracking the shutting-down sandbox"),
			[this]
		{
			Accessor->SetConversationSandbox(
				TEXT("conv-lifecycle"), TEXT("Epic Developer Assistant"));
			Accessor->SetShuttingDownSandboxName(FString(TEXT("Epic Developer Assistant")));

			Accessor->HandlePostSandboxShutdown();

			(void)TestEqual(TEXT("ClearSent"), CapturedUpdates.Num(), 1);
		});

		It(TEXT("should not clear pending file list for conversations tracking"
				" a different sandbox"),
			[this]
		{
			Accessor->SetConversationSandbox(TEXT("conv-other"), TEXT("OtherSandbox"));
			// Shutting down "Epic Developer Assistant" — "OtherSandbox" must be untouched.
			Accessor->SetShuttingDownSandboxName(FString(TEXT("Epic Developer Assistant")));

			Accessor->HandlePostSandboxShutdown();

			(void)TestEqual(TEXT("NoClearSent"), CapturedUpdates.Num(), 0);
		});

		It(TEXT("should reset ShuttingDownSandboxName after firing"), [this]
		{
			Accessor->SetShuttingDownSandboxName(FString(TEXT("SomeSandbox")));
			Accessor->HandlePostSandboxShutdown();

			(void)TestFalse(TEXT("ShuttingDownCleared"),
				Accessor->GetShuttingDownSandboxName().IsSet());
		});
	});

	Describe(TEXT("HandleSandboxStarted"), [this]
	{
		It(TEXT("should refresh the pending file list for conversations"
				" tracking the new sandbox"),
			[this]
		{
			Accessor->SetConversationSandbox(
				TEXT("conv-started"), TEXT("Epic Developer Assistant"));

			FakeInstance.MetaData.Name = TEXT("Epic Developer Assistant");
			Accessor->HandleSandboxStarted(FakeInstance);

			(void)TestEqual(TEXT("UpdateSent"), CapturedUpdates.Num(), 1);
		});

		It(TEXT("should not update file list for conversations tracking a different sandbox"),
			[this]
		{
			Accessor->SetConversationSandbox(TEXT("conv-other"), TEXT("OtherSandbox"));

			FakeInstance.MetaData.Name = TEXT("Epic Developer Assistant");
			Accessor->HandleSandboxStarted(FakeInstance);

			(void)TestEqual(TEXT("NoUpdateSent"), CapturedUpdates.Num(), 0);
		});

		It(TEXT("should fire OnUpdatePendingFileList when OnSandboxedFilesChanged broadcasts"
				" after startup"),
			[this]
		{
			Accessor->SetConversationSandbox(
				TEXT("conv-delegate"), TEXT("Epic Developer Assistant"));

			FakeInstance.MetaData.Name = TEXT("Epic Developer Assistant");
			Accessor->HandleSandboxStarted(FakeInstance);
			// Discard the immediate update fired by HandleSandboxStarted.
			CapturedUpdates.Empty();

			FakeInstance.ChangedDelegate.Broadcast();

			(void)TestEqual(TEXT("UpdateSentOnDelegate"), CapturedUpdates.Num(), 1);
		});
	});

	Describe(TEXT("HandlePreSandboxShutdown"), [this]
	{
		It(TEXT("should capture the sandbox name in ShuttingDownSandboxName"), [this]
		{
			FakeInstance.MetaData.Name = TEXT("Epic Developer Assistant");
			Accessor->HandlePreSandboxShutdown(FakeInstance);

			TOptional<FString> Name = Accessor->GetShuttingDownSandboxName();
			if (!TestTrue(TEXT("IsSet"), Name.IsSet())) return;
			(void)TestEqual(TEXT("Name"), *Name, TEXT("Epic Developer Assistant"));
		});
	});
}

// -----------------------------------------------------------------------------
// TryEnterSandboxForToolCall
// -----------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(
	FAIAssistantSandboxManagerTestTryEnterSandboxForToolCall,
	"AIAssistant.Assistant.SandboxManager.TryEnterSandboxForToolCall",
	AIAssistantTest::Flags)
private:
	TSharedPtr<FAgentSandboxManager> Manager;
	TUniquePtr<FAgentSandboxManagerAccessor> Accessor;
END_DEFINE_SPEC(FAIAssistantSandboxManagerTestTryEnterSandboxForToolCall)

void FAIAssistantSandboxManagerTestTryEnterSandboxForToolCall::Define()
{
	BeforeEach([this]
	{
		FGlobalSandbox::Leave();
		Manager = MakeShared<FAgentSandboxManager>([](FUpdatePendingFileListOptions) {});
		Accessor = MakeUnique<FAgentSandboxManagerAccessor>(*Manager);
	});

	AfterEach([this]
	{
		Accessor.Reset();
		Manager.Reset();
		FGlobalSandbox::Leave();
	});

	It(TEXT("enters the EDA sandbox and returns a transaction when no sandbox is active"), [this]
	{
		auto Result =
			Manager->BeginToolCall(TEXT("Tool.Call"), {}, TEXT("conv-1"));

		if (!TestTrue(TEXT("HasValue"), Result.HasValue())) return;
		(void)TestTrue(TEXT("EDASandboxNowActive"),
			FGlobalSandbox::GetActiveName() == TEXT("Epic Developer Assistant"));
		(void)TestTrue(TEXT("TransactionNonNull"), Result.GetValue() != nullptr);
	});

	It(TEXT("succeeds without re-entering when the EDA sandbox is already active"), [this]
	{
		FGlobalSandbox::Enter(TEXT("Epic Developer Assistant"), TEXT(""));

		auto Result =
			Manager->BeginToolCall(TEXT("Tool.Call"), {}, TEXT("conv-1"));

		(void)TestTrue(TEXT("HasValue"), Result.HasValue());
	});

	It(TEXT("returns an error naming the active sandbox when a different sandbox is active"),
		[this]
	{
		FGlobalSandbox::Enter(TEXT("OtherSandbox"), TEXT(""));

		auto Result =
			Manager->BeginToolCall(TEXT("Tool.Call"), {}, TEXT("conv-1"));

		if (!TestTrue(TEXT("HasError"), Result.HasError())) return;
		(void)TestTrue(TEXT("ErrorMentionsSandboxName"),
			Result.GetError().Contains(TEXT("OtherSandbox")));
	});

	Describe(TEXT("FToolCallTransaction::Complete"), [this]
	{
		It(TEXT("records the active sandbox for the conversation"), [this]
		{
			auto Entry = Manager->BeginToolCall(
				TEXT("Tool"), {}, TEXT("conv-complete"));
			if (!TestTrue(TEXT("EntrySuccess"), Entry.HasValue())) return;

			Entry.GetValue()->Complete();

			(void)TestTrue(TEXT("ConvRecorded"),
				Accessor->GetConversationSandbox(TEXT("conv-complete")).IsSet());
		});
	});
}

// -----------------------------------------------------------------------------
// OnPendingFileDecision
// -----------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(
	FAIAssistantSandboxManagerTestOnPendingFileDecision,
	"AIAssistant.Assistant.SandboxManager.OnPendingFileDecision",
	AIAssistantTest::Flags)
private:
	TSharedPtr<FAgentSandboxManager> Manager;
	TUniquePtr<FAgentSandboxManagerAccessor> Accessor;

	// Enters the EDA sandbox (if not already) and completes a tool-call transaction
	// for ConversationId, leaving attribution in the sandbox metadata.
	bool EnterAndComplete(const FString& ConversationId) const
	{
		auto Entry = Manager->BeginToolCall(TEXT("Tool"), {}, ConversationId);
		if (!Entry.HasValue()) return false;
		Entry.GetValue()->Complete();
		return true;
	}

	static FOnPendingFileDecisionOptions MakeOptions(
		const FString& ConversationId, bool bAccepted)
	{
		FOnPendingFileDecisionOptions Options;
		Options.ConversationId.Id = ConversationId;
		Options.ConversationId.Type = TEXT("ConversationId");
		Options.bAccepted = bAccepted;
		return Options;
	}
END_DEFINE_SPEC(FAIAssistantSandboxManagerTestOnPendingFileDecision)

void FAIAssistantSandboxManagerTestOnPendingFileDecision::Define()
{
	BeforeEach([this]
	{
		FGlobalSandbox::Leave();
		Manager = MakeShared<FAgentSandboxManager>([](FUpdatePendingFileListOptions) {});
		Accessor = MakeUnique<FAgentSandboxManagerAccessor>(*Manager);
	});

	AfterEach([this]
	{
		Accessor.Reset();
		Manager.Reset();
		FGlobalSandbox::Leave();
	});

	It(TEXT("removes the conversation from the map when no sandbox is active"), [this]
	{
		Accessor->SetConversationSandbox(TEXT("conv-1"), TEXT("Epic Developer Assistant"));

		Manager->OnPendingFileDecision(MakeOptions(TEXT("conv-1"), true));

		(void)TestFalse(TEXT("ConvRemoved"),
			Accessor->GetConversationSandbox(TEXT("conv-1")).IsSet());
	});

	Describe(TEXT("when the EDA sandbox is active but attribution is missing"), [this]
	{
		BeforeEach([this]
		{
			FGlobalSandbox::Enter(TEXT("Epic Developer Assistant"), TEXT(""));
			// Register the conversation without going through Complete(),
			// so no attribution entry exists in the sandbox metadata.
			Accessor->SetConversationSandbox(
				TEXT("conv-no-attr"), TEXT("Epic Developer Assistant"));
		});

		It(TEXT("retains the conversation in the map so the user can retry"), [this]
		{
			// The production code logs an Error when attribution is missing.
			// Mark it as expected so the automation framework doesn't fail the test.
			AddExpectedMessage(
				TEXT("No file attribution found for conversation conv-no-attr"),
				ELogVerbosity::Error,
				EAutomationExpectedMessageFlags::Contains);

			Manager->OnPendingFileDecision(MakeOptions(TEXT("conv-no-attr"), true));

			// Early return means the conversation stays — the user can retry.
			(void)TestTrue(TEXT("ConvRetained"),
				Accessor->GetConversationSandbox(TEXT("conv-no-attr")).IsSet());
		});
	});

	Describe(TEXT("when the EDA sandbox is active and attribution is present"), [this]
	{
		It(TEXT("accept: leaves the sandbox when it is the last conversation"), [this]
		{
			if (!TestTrue(TEXT("EntrySuccess"), EnterAndComplete(TEXT("conv-accept")))) return;

			Manager->OnPendingFileDecision(MakeOptions(TEXT("conv-accept"), true));

			(void)TestFalse(TEXT("SandboxLeft"), FGlobalSandbox::IsActive());
			(void)TestFalse(TEXT("ConvRemoved"),
				Accessor->GetConversationSandbox(TEXT("conv-accept")).IsSet());
		});

		It(TEXT("reject: leaves the sandbox when it is the last conversation"), [this]
		{
			if (!TestTrue(TEXT("EntrySuccess"), EnterAndComplete(TEXT("conv-reject")))) return;

			// Rejecting with an empty file list (no files were changed during the tool call)
			// logs an error because DiscardFiles refuses to revert all sandbox changes.
			AddExpectedMessage(
				TEXT("DiscardFiles called with empty file list"),
				ELogVerbosity::Error,
				EAutomationExpectedMessageFlags::Contains);

			Manager->OnPendingFileDecision(MakeOptions(TEXT("conv-reject"), false));

			(void)TestFalse(TEXT("SandboxLeft"), FGlobalSandbox::IsActive());
			(void)TestFalse(TEXT("ConvRemoved"),
				Accessor->GetConversationSandbox(TEXT("conv-reject")).IsSet());
		});
	});
}

// -----------------------------------------------------------------------------
// Reset
// -----------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(
	FAIAssistantSandboxManagerTestReset,
	"AIAssistant.Assistant.SandboxManager.Reset",
	AIAssistantTest::Flags)
END_DEFINE_SPEC(FAIAssistantSandboxManagerTestReset)

void FAIAssistantSandboxManagerTestReset::Define()
{
	It(TEXT("clears all conversation state and the shutting-down sandbox name"), [this]
	{
		FAgentSandboxManager Manager{[](FUpdatePendingFileListOptions) {}};
		FAgentSandboxManagerAccessor Accessor(Manager);

		Accessor.SetConversationSandbox(TEXT("conv-1"), TEXT("SomeSandbox"));
		Accessor.SetShuttingDownSandboxName(FString(TEXT("SomeSandbox")));

		Manager.Reset();

		(void)TestFalse(TEXT("ConvCleared"),
			Accessor.GetConversationSandbox(TEXT("conv-1")).IsSet());
		(void)TestFalse(TEXT("NameCleared"),
			Accessor.GetShuttingDownSandboxName().IsSet());
	});
}

} // namespace UE::AIAssistant

#endif  // WITH_DEV_AUTOMATION_TESTS
