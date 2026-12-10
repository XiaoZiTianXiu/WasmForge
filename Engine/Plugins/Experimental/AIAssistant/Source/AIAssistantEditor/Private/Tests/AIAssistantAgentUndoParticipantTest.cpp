// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResultEditor/TransactionBufferOverride.h"
#include "Containers/Array.h"
#include "Features/IModularFeatures.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Templates/UniquePtr.h"
#include "ToolsetRegistry/UndoCaptureParticipant.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include "AIAssistantAgentUndoManager.h"
#include "AIAssistantAgentUndoRecords.h"
#include "Tests/AIAssistantAgentUndoTestObjects.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	// Claims one object as derived editor state and records every rollback it hears about.
	class FAgentUndoTestParticipant final : public UE::ToolsetRegistry::IUndoCaptureParticipant
	{
	public:
		virtual bool IsDerivedEditorState(const UObject& Object) const override
		{
			return &Object == ClaimedObject;
		}

		virtual void PostRollback(TConstArrayView<UObject*> RestoredAssets) override
		{
			Rollbacks.Emplace(RestoredAssets);
		}

		const UObject* ClaimedObject = nullptr;
		TArray<TArray<UObject*>> Rollbacks;
	};

	BEGIN_DEFINE_SPEC(
		FAIAssistantAgentUndoParticipantSpec,
		"AIAssistant.Assistant.AgentUndoParticipant",
		AIAssistantTest::Flags)
		FAgentUndoTestParticipant Participant;
		TUniquePtr<FAgentUndoRecordStore> Store;
		TUniquePtr<FAgentUndoManager> Manager;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<UAIAssistantAgentUndoTestObject> Asset;

		// Run one edit under the capture step a tool call's span installs.
		void EditInSpan(const FString& CallId, TFunctionRef<void()> Edit)
		{
			const UE::AsyncFunctionResult::FTransactionBufferOverride Span(
				Manager->GetCaptureBuffer(CallId).Get());
			Edit();
		}

		// Begin a call that modifies the asset, leaving the call open.
		bool BeginCallModifyingAsset(const FString& CallId)
		{
			if (!TestTrue(
				TEXT("BeginToolCall"),
				Manager->BeginToolCall(CallId, TEXT("conv-1"), TEXT("test-tool")).HasValue()))
			{
				return false;
			}
			EditInSpan(CallId, [this]
			{
				Asset->Modify();
				Asset->IntValue = 42;
			});
			return true;
		}

		// Names of the assets, in order, for comparing what a participant was told.
		static FString DescribeAssets(TConstArrayView<UObject*> Assets)
		{
			TArray<FString> Names;
			for (const UObject* Asset : Assets)
			{
				Names.Add(GetNameSafe(Asset));
			}
			return FString::Join(Names, TEXT(", "));
		}

		// Assert the participant heard exactly one rollback, and that it named the asset.
		void ExpectOneRollbackOfAsset()
		{
			if (!TestEqual(TEXT("RollbackCount"), Participant.Rollbacks.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("RestoredAssetCount"), Participant.Rollbacks[0].Num(), 1);
			TestTrue(
				TEXT("RestoredAsset"),
				Participant.Rollbacks[0].Contains(static_cast<UObject*>(Asset.Get())));
		}
	END_DEFINE_SPEC(FAIAssistantAgentUndoParticipantSpec)

	void FAIAssistantAgentUndoParticipantSpec::Define()
	{
		BeforeEach([this]
		{
			Participant.ClaimedObject = nullptr;
			Participant.Rollbacks.Reset();
			IModularFeatures::Get().RegisterModularFeature(
				UE::ToolsetRegistry::IUndoCaptureParticipant::ModularFeatureName, &Participant);
			Store = MakeUnique<FAgentUndoRecordStore>();
			Manager = MakeUnique<FAgentUndoManager>();
			Package.Reset(CreatePackage(TEXT("/Temp/AIAssistantAgentUndoParticipantSpec")));
			Asset.Reset(NewObject<UAIAssistantAgentUndoTestObject>(
				Package.Get(), TEXT("AgentUndoParticipantSpecAsset"),
				RF_Public | RF_Standalone | RF_Transactional));
		});

		AfterEach([this]
		{
			Manager.Reset();
			Store.Reset();
			IModularFeatures::Get().UnregisterModularFeature(
				UE::ToolsetRegistry::IUndoCaptureParticipant::ModularFeatureName, &Participant);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->MarkAsGarbage();
			Asset.Reset();
			Package->MarkAsGarbage();
			Package.Reset();
		});

		Describe(TEXT("FAgentUndoRecordStore"), [this]
		{
			It(TEXT("skips capturing an object a participant claims"), [this]
			{
				Participant.ClaimedObject = Asset.Get();

				TestFalse(TEXT("Captured"), Store->CaptureObject(Asset.Get()));
				TestTrue(TEXT("StoreEmpty"), Store->IsEmpty());
			});

			It(TEXT("skips marking an object a participant claims as created"), [this]
			{
				Participant.ClaimedObject = Asset.Get();

				Store->MarkCreated(Asset.Get(), AllocateAgentCaptureSequence());

				TestTrue(TEXT("StoreEmpty"), Store->IsEmpty());
			});

			It(TEXT("captures an object no participant claims"), [this]
			{
				TestTrue(TEXT("Captured"), Store->CaptureObject(Asset.Get()));
			});
		});

		Describe(TEXT("FAgentUndoManager"), [this]
		{
			It(TEXT("tells participants which assets UndoAllEntries restored"), [this]
			{
				if (!BeginCallModifyingAsset(TEXT("call-1")))
				{
					return;
				}
				Manager->FinalizeToolCall(TEXT("call-1"));

				Manager->UndoAllEntries(TEXT("conv-1"));

				ExpectOneRollbackOfAsset();
			});

			It(TEXT("tells participants which assets UndoLastEntry restored"), [this]
			{
				if (!BeginCallModifyingAsset(TEXT("call-1")))
				{
					return;
				}
				Manager->FinalizeToolCall(TEXT("call-1"));

				Manager->UndoLastEntry(TEXT("conv-1"));

				ExpectOneRollbackOfAsset();
			});

			It(TEXT("tells participants which assets AbortToolCall restored"), [this]
			{
				if (!BeginCallModifyingAsset(TEXT("call-1")))
				{
					return;
				}

				Manager->AbortToolCall(TEXT("call-1"));

				ExpectOneRollbackOfAsset();
			});

			It(TEXT("names the edited asset when its package holds several assets"), [this]
			{
				UAIAssistantAgentUndoTestObject* SecondAsset =
					NewObject<UAIAssistantAgentUndoTestObject>(
						Package.Get(), TEXT("AgentUndoParticipantSpecSecondAsset"),
						RF_Public | RF_Standalone | RF_Transactional);
				ON_SCOPE_EXIT
				{
					SecondAsset->ClearFlags(RF_Public | RF_Standalone);
					SecondAsset->MarkAsGarbage();
				};
				if (!TestTrue(
					TEXT("BeginToolCall"),
					Manager->BeginToolCall(TEXT("call-1"), TEXT("conv-1"), TEXT("test-tool"))
						.HasValue()))
				{
					return;
				}
				EditInSpan(TEXT("call-1"), [SecondAsset]
				{
					SecondAsset->Modify();
					SecondAsset->IntValue = 42;
				});
				Manager->FinalizeToolCall(TEXT("call-1"));

				Manager->UndoAllEntries(TEXT("conv-1"));

				if (TestEqual(TEXT("RollbackCount"), Participant.Rollbacks.Num(), 1))
				{
					TestEqual(
						TEXT("RestoredAssets"), DescribeAssets(Participant.Rollbacks[0]),
						SecondAsset->GetName());
				}
			});

			It(TEXT("names the asset that owns an edited subobject"), [this]
			{
				UAIAssistantAgentUndoTestObject* Subobject =
					NewObject<UAIAssistantAgentUndoTestObject>(
						Asset.Get(), NAME_None, RF_Transactional);
				if (!TestTrue(
					TEXT("BeginToolCall"),
					Manager->BeginToolCall(TEXT("call-1"), TEXT("conv-1"), TEXT("test-tool"))
						.HasValue()))
				{
					return;
				}
				EditInSpan(TEXT("call-1"), [Subobject]
				{
					Subobject->Modify();
					Subobject->IntValue = 42;
				});
				Manager->FinalizeToolCall(TEXT("call-1"));

				Manager->UndoAllEntries(TEXT("conv-1"));

				ExpectOneRollbackOfAsset();
			});

			It(TEXT("tells participants nothing when a call is finalized"), [this]
			{
				if (!BeginCallModifyingAsset(TEXT("call-1")))
				{
					return;
				}

				Manager->FinalizeToolCall(TEXT("call-1"));

				TestEqual(TEXT("RollbackCount"), Participant.Rollbacks.Num(), 0);
			});
		});
	}
}

#endif
