// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include "AsyncFunctionResultEditor/TransactionBufferOverride.h"

#include "AIAssistantAgentUndoManager.h"
#include "AIAssistantAgentUndoStagingBackend.h"
#include "Tests/AIAssistantAgentUndoTestObjects.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	// Inner backend that records its lifecycle calls; scopes report into the
	// backend so counts survive scope destruction.
	class FRecordingInnerBackend final : public IAgentStagingBackend
	{
	public:
		class FRecordingScope final : public IToolCallScope
		{
		public:
			explicit FRecordingScope(FRecordingInnerBackend& InBackend)
				: Backend(InBackend)
			{
			}

			virtual void Complete() override
			{
				++Backend.CompleteCount;
			}

			virtual void Abort() override
			{
				++Backend.AbortCount;
			}

		private:
			FRecordingInnerBackend& Backend;
		};

		virtual FName GetBackendName() const override
		{
			return FName(TEXT("RecordingInner"));
		}

		virtual TValueOrError<TUniquePtr<IToolCallScope>, FString> BeginToolCall(
			const FString& ToolCallName,
			const TOptional<FString>& ToolCallId,
			const FString& ConversationId) override
		{
			++BeginCount;
			if (bFailBegin)
			{
				return MakeError(FString(TEXT("inner backend rejected the call")));
			}
			return MakeValue(TUniquePtr<IToolCallScope>(MakeUnique<FRecordingScope>(*this)));
		}

		virtual void OnPendingFileDecision(const FOnPendingFileDecisionOptions& Options) override
		{
			++PendingFileDecisionCount;
		}

		virtual void SetOnUpdatePendingFileList(
			FOnUpdatePendingFileList InOnUpdatePendingFileList) override
		{
			OnUpdatePendingFileList = MoveTemp(InOnUpdatePendingFileList);
		}

		virtual TArray<FPendingFileMetadata> GetPendingFiles(
			const FString& ConversationId) const override
		{
			return PendingFiles;
		}

		virtual void Reset() override
		{
			++ResetCount;
		}

		// Emit an update for a conversation, as a live backend would on a
		// staging event.
		void EmitUpdate(const FString& ConversationId)
		{
			if (OnUpdatePendingFileList)
			{
				FUpdatePendingFileListOptions Options;
				Options.ConversationId.Emplace(MakeConversationId(ConversationId));
				Options.Files = PendingFiles;
				OnUpdatePendingFileList(MoveTemp(Options));
			}
		}

		bool bFailBegin = false;
		int32 BeginCount = 0;
		int32 CompleteCount = 0;
		int32 AbortCount = 0;
		int32 PendingFileDecisionCount = 0;
		int32 ResetCount = 0;
		TArray<FPendingFileMetadata> PendingFiles;
		FOnUpdatePendingFileList OnUpdatePendingFileList;
	};

	class FAgentUndoStagingBackendTestAccessor
	{
	public:
		static void RecordPackageCreated(
			FAgentUndoStagingBackend& Backend, UPackage& Package)
		{
			Backend.RecordPackageCreatedByAgent(Package);
		}

		// Drives the pre-save hook directly; saving for real would write to disk,
		// and the hook only reads the package and the context.
		static void PackagePreSave(FAgentUndoStagingBackend& Backend, UPackage& Package)
		{
			FObjectSaveContextData SaveData;
			Backend.HandlePackagePreSave(&Package, FObjectPreSaveContext(SaveData));
		}

		static bool IsPackageMarkedCreated(
			const FAgentUndoStagingBackend& Backend, const FString& LongPackageName)
		{
			return Backend.WasPackageCreatedByAgent(LongPackageName);
		}
	};

	BEGIN_DEFINE_SPEC(
		FAIAssistantAgentUndoStagingBackendSpec,
		"AIAssistant.Assistant.AgentUndoStagingBackend",
		AIAssistantTest::Flags)
		TSharedPtr<FRecordingInnerBackend> Inner;
		TSharedPtr<FAgentUndoStagingBackend> Backend;
		TStrongObjectPtr<UAIAssistantAgentUndoTestObject> Object;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<UAIAssistantAgentUndoTestObject> PackagedObject;
		TArray<FUpdatePendingFileListOptions> ReceivedUpdates;

		static constexpr const TCHAR* ConversationId = TEXT("conv-1");
		static constexpr const TCHAR* PackageName = TEXT("/Temp/AgentUndoBackendSpec");

		// Begin a tool call, asserting success.
		TUniquePtr<IToolCallScope> BeginToolCall(const FString& ToolCallId = TEXT("call-1"))
		{
			TValueOrError<TUniquePtr<IToolCallScope>, FString> Result =
				Backend->BeginToolCall(
					TEXT("test-tool"), TOptional<FString>(ToolCallId), ConversationId);
			if (!TestTrue(TEXT("BeginToolCallSucceeded"), Result.HasValue()))
			{
				return nullptr;
			}
			return Result.StealValue();
		}

		// Install a call's buffer for the length of one edit, as the code running
		// a tool call's span does. The scope names the buffer; it does not
		// install it.
		void EditInSpan(const IToolCallScope& Scope, TFunctionRef<void()> Edit)
		{
			const UE::AsyncFunctionResult::FTransactionBufferOverride Span(
				Scope.GetCaptureBuffer().Get());
			Edit();
		}

		// Route the backend's pending-file-list updates into ReceivedUpdates.
		void CaptureUpdates()
		{
			ReceivedUpdates.Reset();
			Backend->SetOnUpdatePendingFileList(
				[this](FUpdatePendingFileListOptions Options)
				{
					ReceivedUpdates.Add(MoveTemp(Options));
				});
		}

		// Begin a tool call that modifies the packaged object, then commit it.
		bool CommitPackagedObjectMutation()
		{
			TUniquePtr<IToolCallScope> Scope = BeginToolCall();
			if (!Scope)
			{
				return false;
			}
			EditInSpan(*Scope, [this]
			{
				PackagedObject->Modify();
				PackagedObject->IntValue = 42;
			});
			Scope->Complete();
			return true;
		}

		// Whether any reported file's display name refers to the test package.
		static bool ContainsPackageFile(const TArray<FPendingFileMetadata>& Files)
		{
			return Files.ContainsByPredicate([](const FPendingFileMetadata& File)
				{
					return File.DisplayName.Contains(TEXT("AgentUndoBackendSpec"));
				});
		}
	// The editor's own transaction buffer, so a spec can tell whether a capture
	// window's redirect is installed and whether it was put back.
	UTransactor* OriginalTransBuffer = nullptr;
	END_DEFINE_SPEC(FAIAssistantAgentUndoStagingBackendSpec)

	void FAIAssistantAgentUndoStagingBackendSpec::Define()
	{
		BeforeEach([this]
		{
			OriginalTransBuffer = GEditor ? GEditor->Trans.Get() : nullptr;
			Inner = MakeShared<FRecordingInnerBackend>();
			Backend = MakeShared<FAgentUndoStagingBackend>(Inner);
			Object.Reset(NewObject<UAIAssistantAgentUndoTestObject>(GetTransientPackage()));
			Object->SetFlags(RF_Transactional);
			Object->IntValue = 1;
			Package.Reset(CreatePackage(PackageName));
			PackagedObject.Reset(NewObject<UAIAssistantAgentUndoTestObject>(
				Package.Get(), NAME_None, RF_Transactional));
			PackagedObject->IntValue = 1;
		});

		AfterEach([this]
		{
			ReceivedUpdates.Reset();
			Backend.Reset();
			Inner.Reset();
			Object.Reset();
			PackagedObject.Reset();
			Package.Reset();
			(void)TestTrue(
				TEXT("NoOverrideLeaked"), GEditor && GEditor->Trans == OriginalTransBuffer);
		});

		It(TEXT("commits the window and completes the inner scope on Complete"), [this]
		{
			TUniquePtr<IToolCallScope> Scope = BeginToolCall();
			if (!Scope) return;
			EditInSpan(*Scope, [this]
			{
				Object->Modify();
				Object->IntValue = 42;
			});

			Scope->Complete();

			(void)TestEqual(TEXT("InnerComplete"), Inner->CompleteCount, 1);
			(void)TestEqual(TEXT("InnerAbort"), Inner->AbortCount, 0);
			(void)TestEqual(TEXT("ChangeKept"), Object->IntValue, 42);
			(void)TestEqual(
				TEXT("EntryQueued"),
				Backend->GetUndoManager().GetEntryCount(ConversationId), 1);
		});

		It(TEXT("rolls back and aborts the inner scope on Abort"), [this]
		{
			TUniquePtr<IToolCallScope> Scope = BeginToolCall();
			if (!Scope) return;
			EditInSpan(*Scope, [this]
			{
				Object->Modify();
				Object->IntValue = 42;
			});

			Scope->Abort();

			(void)TestEqual(TEXT("InnerAbort"), Inner->AbortCount, 1);
			(void)TestEqual(TEXT("InnerComplete"), Inner->CompleteCount, 0);
			(void)TestEqual(TEXT("ChangeRolledBack"), Object->IntValue, 1);
			(void)TestEqual(
				TEXT("NothingQueued"),
				Backend->GetUndoManager().GetEntryCount(ConversationId), 0);
		});

		It(TEXT("discards the window without rollback when the scope is destroyed"), [this]
		{
			TUniquePtr<IToolCallScope> Scope = BeginToolCall();
			if (!Scope) return;
			EditInSpan(*Scope, [this]
			{
				Object->Modify();
				Object->IntValue = 42;
			});

			Scope.Reset();

			(void)TestEqual(TEXT("ChangeKept"), Object->IntValue, 42);
			(void)TestEqual(
				TEXT("NothingQueued"),
				Backend->GetUndoManager().GetEntryCount(ConversationId), 0);
			(void)TestFalse(
				TEXT("WindowClosed"), Backend->GetUndoManager().IsToolCallOpen(TEXT("call-1")));
		});

		It(TEXT("propagates inner Begin errors and discards the capture"), [this]
		{
			Inner->bFailBegin = true;

			TValueOrError<TUniquePtr<IToolCallScope>, FString> Result =
				Backend->BeginToolCall(
					TEXT("test-tool"), TOptional<FString>(TEXT("call-1")), ConversationId);

			(void)TestTrue(TEXT("BeginFailed"), Result.HasError());
			(void)TestFalse(
				TEXT("CaptureClosed"), Backend->GetUndoManager().IsToolCallOpen(TEXT("call-1")));
			(void)TestTrue(
				TEXT("EditorBufferUntouched"), GEditor && GEditor->Trans == OriginalTransBuffer);
		});

		It(TEXT("gives a tool call that overlaps another its own capture"), [this]
		{
			TUniquePtr<IToolCallScope> FirstScope = BeginToolCall(TEXT("call-1"));
			if (!FirstScope) return;
			TUniquePtr<IToolCallScope> SecondScope = BeginToolCall(TEXT("call-2"));
			if (!SecondScope) return;

			(void)TestTrue(
				TEXT("FirstCapturing"),
				Backend->GetUndoManager().IsToolCallOpen(TEXT("call-1")));
			(void)TestTrue(
				TEXT("SecondCapturing"),
				Backend->GetUndoManager().IsToolCallOpen(TEXT("call-2")));
			(void)TestNotEqual(
				TEXT("SeparateBuffers"),
				FirstScope->GetCaptureBuffer().Get(),
				SecondScope->GetCaptureBuffer().Get());

			SecondScope->Abort();

			(void)TestEqual(TEXT("InnerAbort"), Inner->AbortCount, 1);
			(void)TestTrue(
				TEXT("FirstStillCapturing"),
				Backend->GetUndoManager().IsToolCallOpen(TEXT("call-1")));
			(void)TestFalse(
				TEXT("SecondClosed"),
				Backend->GetUndoManager().IsToolCallOpen(TEXT("call-2")));
		});

		It(TEXT("does not emit pending-file updates while being destroyed"), [this]
		{
			CaptureUpdates();
			if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;
			ReceivedUpdates.Reset();

			Backend.Reset();

			(void)TestTrue(TEXT("NoUpdateDuringDestruction"), ReceivedUpdates.IsEmpty());
		});

		It(TEXT("works without an inner backend"), [this]
		{
			Backend = MakeShared<FAgentUndoStagingBackend>(nullptr);

			TUniquePtr<IToolCallScope> Scope = BeginToolCall();
			if (!Scope) return;
			EditInSpan(*Scope, [this]
			{
				Object->Modify();
				Object->IntValue = 42;
			});

			Scope->Abort();

			(void)TestEqual(TEXT("ChangeRolledBack"), Object->IntValue, 1);
		});

		It(TEXT("drops queues and forwards Reset"), [this]
		{
			TUniquePtr<IToolCallScope> Scope = BeginToolCall();
			if (!Scope) return;
			EditInSpan(*Scope, [this]
			{
				Object->Modify();
				Object->IntValue = 42;
			});
			Scope->Complete();

			Backend->Reset();

			(void)TestEqual(TEXT("InnerReset"), Inner->ResetCount, 1);
			(void)TestEqual(
				TEXT("QueueDropped"),
				Backend->GetUndoManager().GetEntryCount(ConversationId), 0);
		});

		It(TEXT("forwards pending file decisions to the inner backend"), [this]
		{
			FOnPendingFileDecisionOptions Options;
			Backend->OnPendingFileDecision(Options);
			(void)TestEqual(TEXT("InnerDecision"), Inner->PendingFileDecisionCount, 1);
		});

		Describe(TEXT("GetCaptureBuffer"), [this]
		{
			It(TEXT("names the buffer the call's edits are captured into"), [this]
			{
				// A tool call that resumes on a later tick reinstalls the
				// redirect for each step, and this is where it gets the buffer
				// to reinstall. Without it the steps run uncaptured.
				TUniquePtr<IToolCallScope> Scope = BeginToolCall();
				if (!TestTrue(TEXT("ScopeCreated"), Scope.IsValid()))
				{
					return;
				}

				TestTrue(TEXT("BufferNamed"), Scope->GetCaptureBuffer().IsValid());
				TestEqual(
					TEXT("IsTheManagersBuffer"),
					Scope->GetCaptureBuffer().Get(),
					Backend->GetUndoManager().GetCaptureBuffer(TEXT("call-1")).Get());

				Scope->Complete();
			});

			It(TEXT("never names a later call's buffer in place of its own"), [this]
			{
				// The scope can outlive its window, so it must answer for the
				// call it belongs to rather than for whichever window is open.
				TUniquePtr<IToolCallScope> FirstScope = BeginToolCall();
				if (!TestTrue(TEXT("FirstScope"), FirstScope.IsValid()))
				{
					return;
				}
				FirstScope->Complete();

				TUniquePtr<IToolCallScope> SecondScope = BeginToolCall();
				if (!TestTrue(TEXT("SecondScope"), SecondScope.IsValid()))
				{
					return;
				}

				TestFalse(
					TEXT("FirstBufferDead"), FirstScope->GetCaptureBuffer().IsValid());
				TestTrue(
					TEXT("SecondBufferLive"), SecondScope->GetCaptureBuffer().IsValid());

				SecondScope->Complete();
			});

			It(TEXT("names nothing once the call has completed"), [this]
			{
				TUniquePtr<IToolCallScope> Scope = BeginToolCall();
				if (!TestTrue(TEXT("ScopeCreated"), Scope.IsValid()))
				{
					return;
				}
				Scope->Complete();

				TestFalse(TEXT("NoBuffer"), Scope->GetCaptureBuffer().IsValid());
			});
		});

		Describe(TEXT("pending file list"), [this]
		{
			It(TEXT("emits the touched packages when a tool call commits"), [this]
			{
				CaptureUpdates();
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;

				if (!TestTrue(TEXT("UpdateEmitted"), !ReceivedUpdates.IsEmpty())) return;
				const FUpdatePendingFileListOptions& Update = ReceivedUpdates.Last();
				(void)TestTrue(
					TEXT("ConversationIdSet"), Update.ConversationId.IsSet());
				if (Update.ConversationId.IsSet())
				{
					(void)TestEqual(
						TEXT("ConversationId"),
						Update.ConversationId->Id, FString(ConversationId));
				}
				(void)TestTrue(TEXT("PackageListed"), ContainsPackageFile(Update.Files));
			});

			It(TEXT("reports touched packages through GetPendingFiles"), [this]
			{
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;

				TArray<FPendingFileMetadata> Files =
					Backend->GetPendingFiles(ConversationId);

				(void)TestTrue(TEXT("PackageListed"), ContainsPackageFile(Files));
			});

			It(TEXT("merges inner backend files into GetPendingFiles"), [this]
			{
				FPendingFileMetadata& InnerFile = Inner->PendingFiles.AddDefaulted_GetRef();
				InnerFile.DisplayName = TEXT("InnerFile.uasset");
				InnerFile.FullPath = TEXT("C:/Fake/InnerFile.uasset");
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;

				TArray<FPendingFileMetadata> Files =
					Backend->GetPendingFiles(ConversationId);

				(void)TestTrue(
					TEXT("InnerFileListed"),
					Files.ContainsByPredicate([](const FPendingFileMetadata& File)
						{
							return File.DisplayName == TEXT("InnerFile.uasset");
						}));
				(void)TestTrue(TEXT("OwnPackageListed"), ContainsPackageFile(Files));
			});

			It(TEXT("merges its own files into inner backend emissions"), [this]
			{
				CaptureUpdates();
				FPendingFileMetadata& InnerFile = Inner->PendingFiles.AddDefaulted_GetRef();
				InnerFile.DisplayName = TEXT("InnerFile.uasset");
				InnerFile.FullPath = TEXT("C:/Fake/InnerFile.uasset");
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;
				ReceivedUpdates.Reset();

				Inner->EmitUpdate(ConversationId);

				if (!TestTrue(TEXT("UpdateForwarded"), !ReceivedUpdates.IsEmpty())) return;
				const FUpdatePendingFileListOptions& Update = ReceivedUpdates.Last();
				(void)TestTrue(
					TEXT("InnerFileListed"),
					Update.Files.ContainsByPredicate([](const FPendingFileMetadata& File)
						{
							return File.DisplayName == TEXT("InnerFile.uasset");
						}));
				(void)TestTrue(TEXT("OwnPackageListed"), ContainsPackageFile(Update.Files));
			});

			It(TEXT("reports a package the agent created as added, not modified"), [this]
			{
				FAgentUndoStagingBackendTestAccessor::RecordPackageCreated(
					*Backend, *Package.Get());
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation()))
				{
					return;
				}

				const TArray<FPendingFileMetadata> Files =
					Backend->GetPendingFiles(ConversationId);

				const FPendingFileMetadata* Created =
					Files.FindByPredicate([](const FPendingFileMetadata& File)
						{
							return File.DisplayName.Contains(TEXT("AgentUndoBackendSpec"));
						});
				if (!TestNotNull(TEXT("PackageListed"), Created))
				{
					return;
				}
				TestEqual(TEXT("Status"), Created->Status, EPendingFileStatus::Added);
			});

			It(TEXT("records a package the agent saved while a call is capturing"), [this]
			{
				// The hook itself, not the bare record call underneath it, so the
				// capturing and newly-created early-outs are covered too. Saved
				// outside any span, as the save before a call completes is.
				TUniquePtr<IToolCallScope> Scope = BeginToolCall();
				if (!Scope)
				{
					return;
				}
				// Only a package with no file behind it yet can be one the agent
				// created, and that is the state the hook filters on.
				Package->MarkAsNewlyCreated();

				FAgentUndoStagingBackendTestAccessor::PackagePreSave(
					*Backend, *Package.Get());

				TestTrue(
					TEXT("MarkedCreated"),
					FAgentUndoStagingBackendTestAccessor::IsPackageMarkedCreated(
						*Backend, PackageName));

				Scope->Abort();
				// Left as it was found: BeforeEach resolves the same package name
				// every spec, so the flag would otherwise carry into the next one.
				Package->ClearPackageFlags(PKG_NewlyCreated);
			});

			It(TEXT("ignores a save raised with no call capturing"), [this]
			{
				Package->MarkAsNewlyCreated();

				FAgentUndoStagingBackendTestAccessor::PackagePreSave(
					*Backend, *Package.Get());

				TestFalse(
					TEXT("MarkedCreated"),
					FAgentUndoStagingBackendTestAccessor::IsPackageMarkedCreated(
						*Backend, PackageName));

				Package->ClearPackageFlags(PKG_NewlyCreated);
			});

			It(TEXT("forgets a created package once its conversation is decided"), [this]
			{
				FAgentUndoStagingBackendTestAccessor::RecordPackageCreated(
					*Backend, *Package.Get());
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation()))
				{
					return;
				}

				FOnPendingFileDecisionOptions Options;
				Options.ConversationId = MakeConversationId(ConversationId);
				Options.bAccepted = true;
				Backend->OnPendingFileDecision(Options);

				TestFalse(
					TEXT("StillMarkedCreated"),
					FAgentUndoStagingBackendTestAccessor::IsPackageMarkedCreated(
						*Backend, PackageName));
			});

			It(TEXT("stops listing a package once the byte budget evicts its only entry"), [this]
			{
				if (!TestNotNull(TEXT("GConfig"), GConfig) || !GConfig)
				{
					return;
				}
				// Every committed entry busts a zero budget, so it is warned
				// about on commit and evicted by the commit after it.
				AddExpectedMessage(
					TEXT("alone exceeds the"), ELogVerbosity::Warning,
					EAutomationExpectedMessageFlags::Contains, 0);

				int32 SavedMaxMb = 0;
				const bool bHadConfiguredBudget = GConfig->GetInt(
					TEXT("AIAssistant"), TEXT("AgentUndoQueueMaxMB"),
					SavedMaxMb, GEditorPerProjectIni);
				GConfig->SetInt(
					TEXT("AIAssistant"), TEXT("AgentUndoQueueMaxMB"), 0, GEditorPerProjectIni);
				// The budget is read at construction; rebuild the backend under
				// the zero budget, then restore the configured value.
				Backend = MakeShared<FAgentUndoStagingBackend>(Inner);
				if (bHadConfiguredBudget)
				{
					GConfig->SetInt(
						TEXT("AIAssistant"), TEXT("AgentUndoQueueMaxMB"),
						SavedMaxMb, GEditorPerProjectIni);
				}
				else
				{
					GConfig->RemoveKey(
						TEXT("AIAssistant"), TEXT("AgentUndoQueueMaxMB"), GEditorPerProjectIni);
				}
				CaptureUpdates();

				// The first commit touches the test package; the second (on the
				// transient object) busts the budget and evicts the first.
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;
				TUniquePtr<IToolCallScope> Scope = BeginToolCall();
				if (!Scope) return;
				EditInSpan(*Scope, [this]
				{
					Object->Modify();
					Object->IntValue = 42;
				});
				Scope->Complete();

				(void)TestEqual(
					TEXT("OnlyNewestQueued"),
					Backend->GetUndoManager().GetEntryCount(ConversationId), 1);
				(void)TestEqual(
					TEXT("EvictedChangeStaysApplied"), PackagedObject->IntValue, 42);
				if (!TestTrue(TEXT("UpdateEmitted"), !ReceivedUpdates.IsEmpty())) return;
				(void)TestFalse(
					TEXT("EvictedPackageNoLongerListed"),
					ContainsPackageFile(ReceivedUpdates.Last().Files));
			});
		});

		Describe(TEXT("pending file decisions"), [this]
		{
			It(TEXT("ignores a decision while the conversation has a call running"), [this]
			{
				AddExpectedMessage(
					TEXT("one of its tool calls is still running"),
					ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains);
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;
				TUniquePtr<IToolCallScope> Running = BeginToolCall(TEXT("call-2"));
				if (!Running) return;

				FOnPendingFileDecisionOptions Options;
				Options.ConversationId = MakeConversationId(ConversationId);
				Options.bAccepted = true;
				Backend->OnPendingFileDecision(Options);

				(void)TestEqual(
					TEXT("EntryKept"),
					Backend->GetUndoManager().GetEntryCount(ConversationId), 1);
				(void)TestEqual(
					TEXT("InnerNotTold"), Inner->PendingFileDecisionCount, 0);

				Running->Complete();
			});

			It(TEXT("decides when only another conversation has a call running"), [this]
			{
				// A background tool in one conversation must not freeze another
				// conversation's accept or reject.
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;
				TValueOrError<TUniquePtr<IToolCallScope>, FString> Other =
					Backend->BeginToolCall(
						TEXT("other-tool"), TOptional<FString>(TEXT("call-2")),
						TEXT("conv-other"));
				if (!TestTrue(TEXT("OtherBegan"), Other.HasValue())) return;
				TUniquePtr<IToolCallScope> OtherScope = Other.StealValue();

				FOnPendingFileDecisionOptions Options;
				Options.ConversationId = MakeConversationId(ConversationId);
				Options.bAccepted = true;
				Backend->OnPendingFileDecision(Options);

				(void)TestEqual(
					TEXT("EntryDropped"),
					Backend->GetUndoManager().GetEntryCount(ConversationId), 0);
				(void)TestEqual(
					TEXT("InnerTold"), Inner->PendingFileDecisionCount, 1);

				OtherScope->Complete();
			});

			It(TEXT("reject with no inner backend undoes the conversation's entries"), [this]
			{
				Backend = MakeShared<FAgentUndoStagingBackend>(nullptr);
				CaptureUpdates();
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;
				ReceivedUpdates.Reset();

				FOnPendingFileDecisionOptions Options;
				Options.ConversationId = MakeConversationId(ConversationId);
				Options.bAccepted = false;
				Backend->OnPendingFileDecision(Options);

				(void)TestEqual(TEXT("ChangeRolledBack"), PackagedObject->IntValue, 1);
				(void)TestEqual(
					TEXT("EntriesDropped"),
					Backend->GetUndoManager().GetEntryCount(ConversationId), 0);
				if (TestTrue(TEXT("ClearedListEmitted"), !ReceivedUpdates.IsEmpty()))
				{
					(void)TestTrue(
						TEXT("ListEmpty"), ReceivedUpdates.Last().Files.IsEmpty());
				}
			});

			It(TEXT("reject with an inner backend leaves rollback to it"), [this]
			{
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;

				FOnPendingFileDecisionOptions Options;
				Options.ConversationId = MakeConversationId(ConversationId);
				Options.bAccepted = false;
				Backend->OnPendingFileDecision(Options);

				(void)TestEqual(TEXT("ChangeKept"), PackagedObject->IntValue, 42);
				(void)TestEqual(
					TEXT("EntriesDropped"),
					Backend->GetUndoManager().GetEntryCount(ConversationId), 0);
				(void)TestEqual(
					TEXT("InnerDecision"), Inner->PendingFileDecisionCount, 1);
			});

			It(TEXT("accept drops entries and keeps the changes"), [this]
			{
				if (!TestTrue(TEXT("Committed"), CommitPackagedObjectMutation())) return;

				FOnPendingFileDecisionOptions Options;
				Options.ConversationId = MakeConversationId(ConversationId);
				Options.bAccepted = true;
				Backend->OnPendingFileDecision(Options);

				(void)TestEqual(TEXT("ChangeKept"), PackagedObject->IntValue, 42);
				(void)TestEqual(
					TEXT("EntriesDropped"),
					Backend->GetUndoManager().GetEntryCount(ConversationId), 0);
				(void)TestEqual(
					TEXT("InnerDecision"), Inner->PendingFileDecisionCount, 1);
			});
		});
	}
}

#endif
