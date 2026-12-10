// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Online/PresenceEOS.h"

#include "EOSShared.h"
#include "IEOSSDKManager.h"
#include "Online/AuthEOS.h"
#include "Online/EpicAccountIdResolver.h"
#include "Online/OnlineErrorEpicCommon.h"
#include "Online/OnlineIdEOS.h"
#include "Online/OnlineServicesEOS.h"
#include "Stats/Stats.h"
#include "Templates/ValueOrError.h"

#include "eos_presence.h"

namespace UE::Online {

struct FPresenceEOSConfig
{
	double AsyncOpEnqueueDelay = 0.0;
	double PresenceRetryDelaySec = 5.0;
	int32 MaxPresenceRetries = 3;
};

namespace Meta {
	BEGIN_ONLINE_STRUCT_META(FPresenceEOSConfig)
		ONLINE_STRUCT_FIELD(FPresenceEOSConfig, AsyncOpEnqueueDelay),
		ONLINE_STRUCT_FIELD(FPresenceEOSConfig, PresenceRetryDelaySec),
		ONLINE_STRUCT_FIELD(FPresenceEOSConfig, MaxPresenceRetries)
	END_ONLINE_STRUCT_META()
}

static inline EUserPresenceStatus ToEPresenceState(EOS_Presence_EStatus InStatus)
{
	switch (InStatus)
	{
		case EOS_Presence_EStatus::EOS_PS_Online:
		{
			return EUserPresenceStatus::Online;
		}
		case EOS_Presence_EStatus::EOS_PS_Away:
		{
			return EUserPresenceStatus::Away;
		}
		case EOS_Presence_EStatus::EOS_PS_ExtendedAway:
		{
			return EUserPresenceStatus::ExtendedAway;
		}
		case EOS_Presence_EStatus::EOS_PS_DoNotDisturb:
		{
			return EUserPresenceStatus::DoNotDisturb;
		}
	}
	return EUserPresenceStatus::Offline;
}

static inline EOS_Presence_EStatus ToEOS_Presence_EStatus(EUserPresenceStatus InState)
{
	switch (InState)
	{
	case EUserPresenceStatus::Online:
	{
		return EOS_Presence_EStatus::EOS_PS_Online;
	}
	case EUserPresenceStatus::Away:
	{
		return EOS_Presence_EStatus::EOS_PS_Away;
	}
	case EUserPresenceStatus::ExtendedAway:
	{
		return EOS_Presence_EStatus::EOS_PS_ExtendedAway;
	}
	case EUserPresenceStatus::DoNotDisturb:
	{
		return EOS_Presence_EStatus::EOS_PS_DoNotDisturb;
	}
	}
	return EOS_Presence_EStatus::EOS_PS_Offline;
}

FPresenceEOS::FPresenceEOS(FOnlineServicesEpicCommon& InServices)
	: Super(InServices)
{
}

FPresenceEOS::~FPresenceEOS() = default;

void FPresenceEOS::Initialize()
{
	Super::Initialize();

	PresenceHandle = EOS_Platform_GetPresenceInterface(*GetServices<FOnlineServicesEpicCommon>().GetEOSPlatformHandle());
	check(PresenceHandle != nullptr);

	LoginStatusChangedHandle = Services.Get<IAuth>()->OnLoginStatusChanged().Add(this, &FPresenceEOS::HandleAuthLoginStatusChanged);

	OnPresenceChanged = EOS_RegisterComponentEventHandler(
		this,
		PresenceHandle,
		1,
		&EOS_Presence_AddNotifyOnPresenceChanged,
		&EOS_Presence_RemoveNotifyOnPresenceChanged,
		&FPresenceEOS::HandlePresenceChanged);
	UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_ADDNOTIFYONPRESENCECHANGED_API_LATEST, 1);
}

void FPresenceEOS::PreShutdown()
{
	Super::PreShutdown();

	LoginStatusChangedHandle.Unbind();

	OnPresenceChanged = nullptr;

	if (RetryTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(RetryTickerHandle);
		RetryTickerHandle.Reset();
	}
	
	PendingRetries.Empty();
}

void FPresenceEOS::UpdateConfig()
{
	Super::UpdateConfig();

	FPresenceEOSConfig Config;
	LoadConfig(Config);

	AsyncOpEnqueueDelay = Config.AsyncOpEnqueueDelay;
	PresenceRetryDelaySec = Config.PresenceRetryDelaySec;
	MaxPresenceRetries = Config.MaxPresenceRetries;
}

void FPresenceEOS::RegisterCommands()
{
	Super::RegisterCommands();
}

void FPresenceEOS::HandleAuthLoginStatusChanged(const FAuthLoginStatusChanged& EventParameters)
{
	if (EventParameters.LoginStatus == ELoginStatus::LoggedIn)
	{
		const FAccountId LocalAccountId = EventParameters.AccountInfo->AccountId;

		const EOS_EpicAccountId EpicAccountId = GetEpicAccountId(LocalAccountId);

		if (TArray<EOS_EpicAccountId>* PendingPresenceUpdateArray = PendingPresenceUpdates.Find(EpicAccountId))
		{
			for (EOS_EpicAccountId& PresenceAccountId : *PendingPresenceUpdateArray)
			{
				Services.Get<IEpicAccountIdResolver>()->ResolveAccountId(LocalAccountId, PresenceAccountId)
					.Next([WeakThis = AsWeak(), LocalAccountId](const FAccountId& PresenceAccountId)
						{
							if (TSharedPtr<FPresenceEOS> StrongThis = StaticCastSharedPtr<FPresenceEOS>(WeakThis.Pin()))
							{
								UE_LOGF(LogOnlineServices, Verbose, "OnEOSPresenceUpdate: LocalAccountId=[%ls] PresenceAccountId=[%ls]", *ToLogString(LocalAccountId), *ToLogString(PresenceAccountId));
								StrongThis->UpdateUserPresence(LocalAccountId, PresenceAccountId);
							}
						});
			}

			PendingPresenceUpdates.Remove(EpicAccountId);
		}
	}
	else if (EventParameters.LoginStatus == ELoginStatus::NotLoggedIn)
	{
		PresenceLists.Remove(EventParameters.AccountInfo->AccountId);
		ClearPresenceRetry(EventParameters.AccountInfo->AccountId);
	}
}

TOnlineAsyncOpHandle<FQueryPresence> FPresenceEOS::QueryPresence(FQueryPresence::Params&& InParams)
{
	TOnlineAsyncOpRef<FQueryPresence> Op = GetJoinableOp<FQueryPresence>(MoveTemp(InParams));
	if (!Op->IsReady())
	{
		// Initialize
		const FQueryPresence::Params& Params = Op->GetParams();
		if (!Services.Get<IAuth>()->IsLoggedIn(Params.LocalAccountId))
		{
			Op->SetError(Errors::NotLoggedIn());
			return Op->GetHandle();
		}
		EOS_EpicAccountId TargetUserEasId = GetEpicAccountId(Params.TargetAccountId);
		if (!EOS_EpicAccountId_IsValid(TargetUserEasId))
		{
			Op->SetError(Errors::NotLoggedIn());
			return Op->GetHandle();
		}

		// TODO:  If we try to query a local user's presence, is that an error, should we return the cached state, should we still ask EOS?
		const bool bIsLocalUser = Services.Get<IAuth>()->IsLoggedIn(Params.TargetAccountId);
		if (bIsLocalUser)
		{
			Op->SetError(Errors::CannotQueryLocalUsers()); 
			return Op->GetHandle();
		}

		Op->Then([this](TOnlineAsyncOp<FQueryPresence>& InAsyncOp, TPromise<const EOS_Presence_QueryPresenceCallbackInfo*>&& Promise)
			{
				const FQueryPresence::Params& Params = InAsyncOp.GetParams();
				EOS_Presence_QueryPresenceOptions QueryPresenceOptions = { };
				QueryPresenceOptions.ApiVersion = 1;
				UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_QUERYPRESENCE_API_LATEST, 1);
				QueryPresenceOptions.LocalUserId = GetEpicAccountIdChecked(Params.LocalAccountId);
				QueryPresenceOptions.TargetUserId = GetEpicAccountIdChecked(Params.TargetAccountId);

				EOS_Async(EOS_Presence_QueryPresence, PresenceHandle, QueryPresenceOptions, MoveTemp(Promise));
			})
			.Then([this](TOnlineAsyncOp<FQueryPresence>& InAsyncOp, const EOS_Presence_QueryPresenceCallbackInfo* Data) mutable
			{
				QUICK_SCOPE_CYCLE_COUNTER(STAT_EOS_Presence_QueryPresence_Callback);
				UE_LOGF(LogOnlineServices, Warning, "QueryPresenceResult: [%ls]", *LexToString(Data->ResultCode));

				if (Data->ResultCode == EOS_EResult::EOS_Success)
				{
					const FQueryPresence::Params& Params = InAsyncOp.GetParams();
					UpdateUserPresence(Params.LocalAccountId, Params.TargetAccountId);
					FQueryPresence::Result Result = { FindOrCreatePresence(Params.LocalAccountId, Params.TargetAccountId) };
					InAsyncOp.SetResult(MoveTemp(Result));
				}
				else
				{
					InAsyncOp.SetError(Errors::FromEOSResult(Data->ResultCode));
				}
			})
			.Enqueue(GetSerialQueue(), AsyncOpEnqueueDelay);
	}
	return Op->GetHandle();
}

TOnlineResult<FGetCachedPresence> FPresenceEOS::GetCachedPresence(FGetCachedPresence::Params&& Params)
{
	if (TMap<FAccountId, TSharedRef<FUserPresence>>* PresenceList = PresenceLists.Find(Params.LocalAccountId))
	{
		TSharedRef<FUserPresence>* PresencePtr = PresenceList->Find(Params.TargetAccountId);
		if (PresencePtr)
		{
			FGetCachedPresence::Result Result = { *PresencePtr };
			return TOnlineResult<FGetCachedPresence>(MoveTemp(Result));
		}
	}
	return TOnlineResult<FGetCachedPresence>(Errors::NotFound()); 
}

TValueOrError<FString, UE::Online::FOnlineError> PresenceProperty_To_EOS_Presence_String(const FPresenceProperty& PresenceAttribute)
{
	FString UpdatedPropertyValueStr;

	if (PresenceAttribute.IsType<FPresencePropertiesRef>())
	{
		FPresencePropertiesRef UpdatedPropertyValueRef = PresenceAttribute.Get<FPresencePropertiesRef>();

		UpdatedPropertyValueStr = FString::Printf(TEXT("m%s"), *NestedVariantToJson(UpdatedPropertyValueRef.ToSharedPtr()));
	}
	else if (PresenceAttribute.IsType<bool>())
	{
		UpdatedPropertyValueStr = FString::Printf(TEXT("b%s"), *ToLogString(PresenceAttribute.Get<bool>()));
	}
	else if (PresenceAttribute.IsType<int64>())
	{
		UpdatedPropertyValueStr = FString::Printf(TEXT("i%lld"), PresenceAttribute.Get<int64>());
	}
	else if (PresenceAttribute.IsType<double>())
	{
		UpdatedPropertyValueStr = FString::Printf(TEXT("d%f"), PresenceAttribute.Get<double>());
	}
	else if (PresenceAttribute.IsType<FString>())
	{
		UpdatedPropertyValueStr = FString::Printf(TEXT("s%s"), *PresenceAttribute.Get<FString>());
	}
	else
	{
		return MakeError(Errors::CantParse());
	}

	return MakeValue(MoveTemp(UpdatedPropertyValueStr));
}

TValueOrError<FPresenceProperty, UE::Online::FOnlineError> PresenceProperty_From_EOS_Presence_String(const char* EOSPresenceString, FString& OutRecordValueStr)
{
	FPresenceProperties::ValueType RecordValue;

	if(EOSPresenceString != nullptr)
	{
		if (EOSPresenceString[0] == 'm')
		{
			const char* RecordValueUtf8 = EOSPresenceString + 1;
					
			OutRecordValueStr = UTF8_TO_TCHAR(RecordValueUtf8);

			FPresencePropertiesRef MapRecordValue = FPresenceProperties::CreateVariant();
			NestedVariantFromJson(RecordValueUtf8, MapRecordValue);

			RecordValue.Set<FPresencePropertiesRef>(MapRecordValue);
		}
		else if (EOSPresenceString[0] == 'b')
		{
			const char* RecordValueUtf8 = EOSPresenceString + 1;

			OutRecordValueStr = UTF8_TO_TCHAR(RecordValueUtf8);

			RecordValue.Set<bool>(OutRecordValueStr.ToBool());
		}
		else if (EOSPresenceString[0] == 'i')
		{
			const char* RecordValueUtf8 = EOSPresenceString + 1;

			OutRecordValueStr = UTF8_TO_TCHAR(RecordValueUtf8);

			RecordValue.Set<int64>(FCStringUtf8::Atoi64((const UTF8CHAR*)RecordValueUtf8));
		}
		else if (EOSPresenceString[0] == 'd')
		{
			const char* RecordValueUtf8 = EOSPresenceString + 1;

			OutRecordValueStr = UTF8_TO_TCHAR(RecordValueUtf8);

			RecordValue.Set<double>(FCStringUtf8::Atod((const UTF8CHAR*)RecordValueUtf8));
		}
		else if (EOSPresenceString[0] == 's')
		{
			const char* RecordValueUtf8 = EOSPresenceString + 1;

			OutRecordValueStr = UTF8_TO_TCHAR(RecordValueUtf8);

			RecordValue.Set<FString>(OutRecordValueStr);
		}
		else
		{
			return MakeError(Errors::CantParse());
		}
	}
	else
	{
		return MakeError(Errors::InvalidParams());
	}

	return MakeValue(MoveTemp(RecordValue));
}

TOnlineAsyncOpHandle<FUpdatePresence> FPresenceEOS::UpdatePresence(FUpdatePresence::Params&& InParams)
{
	TOnlineAsyncOpRef<FUpdatePresence> Op = GetOp<FUpdatePresence>(MoveTemp(InParams));
	const FUpdatePresence::Params& Params = Op->GetParams();
	if (!Services.Get<IAuth>()->IsLoggedIn(Params.LocalAccountId))
	{
		Op->SetError(Errors::NotLoggedIn());
		return Op->GetHandle();
	}

	TSharedRef<FUserPresence> Presence = Params.Presence;
	ModifyPresenceUpdate(Presence);

	// Compute removed properties BEFORE applying optimistic cache update,
	// since ApplyFullPresenceToCache will overwrite the cached presence with the new one.
	// EOS needs to be specific on which fields are removed and which aren't, so grab the last presence and check which are deletions.
	TArray<FString> RemovedProperties;
	{
		TSharedRef<FUserPresence> OldPresence = FindOrCreatePresence(Params.LocalAccountId, Params.LocalAccountId);
		for (const TPair<FPresenceProperties::KeyType, FPresenceProperty>& Pair : OldPresence->Properties)
		{
			if (!Presence->Properties.Contains(Pair.Key))
			{
				RemovedProperties.Add(Pair.Key);
			}
		}
	}

	// Optimistic cache update: apply presence to local cache immediately before enqueue,
	// so that GetCachedPresence returns up-to-date data even if multiple ops are queued.
	CancelPresenceRetry(Params.LocalAccountId);
	ApplyFullPresenceToCache(Params.LocalAccountId, *Presence);

	Op->Then([this, RemovedProperties = MoveTemp(RemovedProperties)](TOnlineAsyncOp<FUpdatePresence>& InAsyncOp, TPromise<const EOS_Presence_SetPresenceCallbackInfo*>&& Promise) mutable
	{
		const FUpdatePresence::Params& Params = InAsyncOp.GetParams();
		TSharedRef<FUserPresence> Presence = Params.Presence;
		ModifyPresenceUpdate(Presence);

		EOS_HPresenceModification ChangeHandle = nullptr;
		EOS_Presence_CreatePresenceModificationOptions Options = { };
		Options.ApiVersion = 1;
		UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_CREATEPRESENCEMODIFICATION_API_LATEST, 1);
		Options.LocalUserId = GetEpicAccountIdChecked(Params.LocalAccountId);
		EOS_EResult CreatePresenceModificationResult = EOS_Presence_CreatePresenceModification(PresenceHandle, &Options, &ChangeHandle);
		if (CreatePresenceModificationResult == EOS_EResult::EOS_Success)
		{
			check(ChangeHandle != nullptr);

			// State
			EOS_PresenceModification_SetStatusOptions StatusOptions = { };
			StatusOptions.ApiVersion = 1;
			UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_SETSTATUS_API_LATEST, 1);
			StatusOptions.Status = ToEOS_Presence_EStatus(Presence->Status);
			EOS_EResult SetStatusResult = EOS_PresenceModification_SetStatus(ChangeHandle, &StatusOptions);
			if (SetStatusResult != EOS_EResult::EOS_Success)
			{
				UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: EOS_PresenceModification_SetStatus failed with result %ls", *LexToString(SetStatusResult));
				InAsyncOp.SetError(Errors::FromEOSResult(SetStatusResult));
				Promise.EmplaceValue();
				return;
			}

			// Raw rich text
			FString RichPresenceString;
			if (!Presence->RichPresenceString.IsEmpty())
			{
				RichPresenceString = Presence->RichPresenceString;
			}
			else if (!Presence->StatusString.IsEmpty()) // RichPresenceString is the intended way to set presence in UE, but we'll keep reading StatusString for backwards compatibility
			{						
				RichPresenceString = Presence->StatusString;
			}

			EOS_PresenceModification_SetRawRichTextOptions RawRichTextOptions = { };
			RawRichTextOptions.ApiVersion = 1;
			UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_SETRAWRICHTEXT_API_LATEST, 1);

			const FTCHARToUTF8 Utf8RawRichText(*RichPresenceString);
			RawRichTextOptions.RichText = Utf8RawRichText.Get();

			EOS_EResult SetRawRichTextResult = EOS_PresenceModification_SetRawRichText(ChangeHandle, &RawRichTextOptions);
			if (SetRawRichTextResult != EOS_EResult::EOS_Success)
			{
				UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: EOS_PresenceModification_SetRawRichText failed with result %ls", *LexToString(SetRawRichTextResult));
				InAsyncOp.SetError(Errors::FromEOSResult(SetRawRichTextResult));
				Promise.EmplaceValue();
				return;
			}

			if (RemovedProperties.Num() > 0)
			{
				// EOS_PresenceModification_DeleteData
				TArray<FTCHARToUTF8, TInlineAllocator<EOS_PRESENCE_DATA_MAX_KEYS>> Utf8Strings;
				TArray<EOS_PresenceModification_DataRecordId, TInlineAllocator<EOS_PRESENCE_DATA_MAX_KEYS>> RecordIds;
				int32 CurrentIndex = 0;
				for (const FString& RemovedProperty : RemovedProperties)
				{
					const FTCHARToUTF8& Utf8Key = Utf8Strings.Emplace_GetRef(*RemovedProperty);

					EOS_PresenceModification_DataRecordId& RecordId = RecordIds.Emplace_GetRef();
					RecordId.ApiVersion = 1;
					UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_DATARECORDID_API_LATEST, 1);
					RecordId.Key = Utf8Key.Get();

					UE_LOGF(LogOnlineServices, VeryVerbose, "UpdatePresence: Removing field %ls", *RemovedProperty); // Temp logging
				}

				EOS_PresenceModification_DeleteDataOptions DataOptions = { };
				DataOptions.ApiVersion = 1;
				UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_DELETEDATA_API_LATEST, 1);
				DataOptions.RecordsCount = RecordIds.Num();
				DataOptions.Records = RecordIds.GetData();
				EOS_EResult DeleteDataResult = EOS_PresenceModification_DeleteData(ChangeHandle, &DataOptions);
				if (DeleteDataResult != EOS_EResult::EOS_Success)
				{
					UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: EOS_PresenceModification_DeleteDataOptions failed with result %ls", *LexToString(DeleteDataResult));
					InAsyncOp.SetError(Errors::FromEOSResult(DeleteDataResult));
					Promise.EmplaceValue();
					return;
				}
			}

			// Added/Updated fields
			if (Presence->Properties.Num() > 0)
			{
				if (Presence->Properties.Num() > EOS_PRESENCE_DATA_MAX_KEYS)
				{
					// TODO: Move this check higher.  Needs to take into account number of present fields (not just ones updated) and removed fields.
					UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: Too many presence keys.  %u/%u", Presence->Properties.Num(), EOS_PRESENCE_DATA_MAX_KEYS);
					InAsyncOp.SetError(Errors::InvalidParams());
					Promise.EmplaceValue();
					return;
				}
				TArray<FTCHARToUTF8, TInlineAllocator<EOS_PRESENCE_DATA_MAX_KEYS * 2>> Utf8Strings;
				TArray<EOS_Presence_DataRecord, TInlineAllocator<EOS_PRESENCE_DATA_MAX_KEYS>> Records;
				int32 CurrentIndex = 0;
				for (const TPair<FPresenceProperties::KeyType, FPresenceProperty>& UpdatedProperty : Presence->Properties)
				{
					const FTCHARToUTF8& Utf8Key = Utf8Strings.Emplace_GetRef(*UpdatedProperty.Key);

					TValueOrError<FString, FOnlineError> UpdatedPropertyValueResult = PresenceProperty_To_EOS_Presence_String(UpdatedProperty.Value);
					if (UpdatedPropertyValueResult.HasValue())
					{
						const FTCHARToUTF8& Utf8Value = Utf8Strings.Emplace_GetRef(*UpdatedPropertyValueResult.GetValue());
							
						EOS_Presence_DataRecord& Record = Records.Emplace_GetRef();
						Record.ApiVersion = 1;
						UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_DATARECORD_API_LATEST, 1);
						Record.Key = Utf8Key.Get();
						Record.Value = Utf8Value.Get();
						UE_LOGF(LogOnlineServices, VeryVerbose, "PartialUpdatePresence: Set field [%ls] to [%ls]", *UpdatedProperty.Key, *UpdatedPropertyValueResult.GetValue());
					}
					else
					{
						UE_LOGF(LogOnlineServices, Warning, "PartialUpdatePresence: Unsupported data type passed for presence attribute [%ls]", *UpdatedProperty.Key);
						InAsyncOp.SetError(Errors::InvalidParams());
						Promise.EmplaceValue();
						return;
					}
				}

				EOS_PresenceModification_SetDataOptions DataOptions = { };
				DataOptions.ApiVersion = 1;
				UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_SETDATA_API_LATEST, 1);
				DataOptions.RecordsCount = Records.Num();
				DataOptions.Records = Records.GetData();
				EOS_EResult SetDataResult = EOS_PresenceModification_SetData(ChangeHandle, &DataOptions);
				if (SetDataResult != EOS_EResult::EOS_Success)
				{
					UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: EOS_PresenceModification_SetData failed with result %ls", *LexToString(SetDataResult));
					InAsyncOp.SetError(Errors::FromEOSResult(SetDataResult));
					Promise.EmplaceValue();
					return;
				}
			}

			EOS_Presence_SetPresenceOptions SetPresenceOptions = { };
			SetPresenceOptions.ApiVersion = 1;
			UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_SETPRESENCE_API_LATEST, 1);
			SetPresenceOptions.LocalUserId = GetEpicAccountIdChecked(Params.LocalAccountId);
			SetPresenceOptions.PresenceModificationHandle = ChangeHandle;

			EOS_Async(EOS_Presence_SetPresence, PresenceHandle, SetPresenceOptions, MoveTemp(Promise));
			EOS_PresenceModification_Release(ChangeHandle);
			return;
		}
		else
		{
			InAsyncOp.SetError(Errors::FromEOSResult(CreatePresenceModificationResult));
		}
		Promise.EmplaceValue();
	})
	.Then([this](TOnlineAsyncOp<FUpdatePresence>& InAsyncOp, const EOS_Presence_SetPresenceCallbackInfo* Data) mutable
	{
		QUICK_SCOPE_CYCLE_COUNTER(STAT_EOS_Presence_SetPresence_Full_Callback);
		if (Data->ResultCode == EOS_EResult::EOS_Success)
		{
			ClearPresenceRetry(InAsyncOp.GetParams().LocalAccountId);
			InAsyncOp.SetResult(FUpdatePresence::Result());
		}
		else
		{
			const FUpdatePresence::Params& Params = InAsyncOp.GetParams();

			UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: EOS_Presence_SetPresence failed with result [%ls] for user [%ls], scheduling retry", *LexToString(Data->ResultCode), *ToLogString(Params.LocalAccountId));
			
			SchedulePresenceRetry(Params.LocalAccountId);
			InAsyncOp.SetError(Errors::FromEOSResult(Data->ResultCode));
		}
	})
	.Enqueue(GetSerialQueue(), AsyncOpEnqueueDelay);

	return Op->GetHandle();
}

TOnlineAsyncOpHandle<FPartialUpdatePresence> FPresenceEOS::PartialUpdatePresence(FPartialUpdatePresence::Params&& InParams)
{
	// TODO: Validate params
	// EOS_PRESENCE_DATA_MAX_KEYS - number of total keys.  Compare proposed with existing with pending ops?  Include removed keys!
	// EOS_PRESENCE_DATA_MAX_KEY_LENGTH - length of each key.  Compare updated with this.
	// EOS_PRESENCE_DATA_MAX_VALUE_LENGTH - length of each value.  Compare updated with this.
	// EOS_PRESENCE_RICH_TEXT_MAX_VALUE_LENGTH - length of status. Compare updated with this.

	// Capture LocalAccountId and pre-modified mutations before MoveTemp consumes InParams.
	// We need IncomingMutations to apply to the local cache on every call (not only when
	// the op is newly created): if this call merges into an already-Queued op via
	// GetMergeableOp, the op's params absorb the new mutations and ship them over the wire,
	// but the previous initialization path won't run again - which previously left the local
	// cache reflecting only the first call's mutations. See FORT-1089793 for the regression
	// this fixes.
	const FAccountId LocalAccountId = InParams.LocalAccountId;
	FPartialUpdatePresence::Params::FMutations IncomingMutations = InParams.Mutations;
	ModifyPartialPresenceUpdate(IncomingMutations);

	TOnlineAsyncOpRef<FPartialUpdatePresence> Op = GetMergeableOp<FPartialUpdatePresence>(MoveTemp(InParams));

	// Reject logged-out callers before any cache side effects. This check now runs on every
	// call (not just the init path as before), which is stricter but strictly safer: we never
	// leak mutations into the local cache for an account that isn't logged in.
	if (!Services.Get<IAuth>()->IsLoggedIn(LocalAccountId))
	{
		Op->SetError(Errors::NotLoggedIn());
		return Op->GetHandle();
	}

	// Optimistic cache update + retry cancel: happens for every call, including merged calls,
	// so the local cache stays in sync with the mutations the op will send on the wire.
	CancelPresenceRetry(LocalAccountId);
	ApplyMutationsToCache(LocalAccountId, IncomingMutations);

	if (!Op->IsReady())
	{
		// Don't cache anything from Params as they could be modified by another merge in the meanwhile.
		Op->Then([this](TOnlineAsyncOp<FPartialUpdatePresence>& InAsyncOp, TPromise<const EOS_Presence_SetPresenceCallbackInfo*>&& Promise) mutable
			{
				const FPartialUpdatePresence::Params& Params = InAsyncOp.GetParams();
				FPartialUpdatePresence::Params::FMutations Mutations = Params.Mutations;
				ModifyPartialPresenceUpdate(Mutations);

				EOS_HPresenceModification ChangeHandle = nullptr;
				EOS_Presence_CreatePresenceModificationOptions Options = { };
				Options.ApiVersion = 1;
				UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_CREATEPRESENCEMODIFICATION_API_LATEST, 1);
				Options.LocalUserId = GetEpicAccountIdChecked(Params.LocalAccountId);
				EOS_EResult CreatePresenceModificationResult = EOS_Presence_CreatePresenceModification(PresenceHandle, &Options, &ChangeHandle);
				if (CreatePresenceModificationResult == EOS_EResult::EOS_Success)
				{
					check(ChangeHandle != nullptr);

					// State
					if (Mutations.Status.IsSet())
					{
						EOS_PresenceModification_SetStatusOptions StatusOptions = { };
						StatusOptions.ApiVersion = 1;
						UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_SETSTATUS_API_LATEST, 1);
						StatusOptions.Status = ToEOS_Presence_EStatus(Mutations.Status.GetValue());
						EOS_EResult SetStatusResult = EOS_PresenceModification_SetStatus(ChangeHandle, &StatusOptions);
						if (SetStatusResult != EOS_EResult::EOS_Success)
						{
							UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: EOS_PresenceModification_SetStatus failed with result %ls", *LexToString(SetStatusResult));
							InAsyncOp.SetError(Errors::FromEOSResult(SetStatusResult));
							Promise.EmplaceValue();
							return;
						}
					}

					// Raw rich text
					TOptional<FString> RichPresenceString;
					if (Mutations.RichPresenceString.IsSet())
					{
						RichPresenceString = Mutations.RichPresenceString;
					}
					else if (Mutations.StatusString.IsSet()) // RichPresenceString is the intended way to set presence in UE, but we'll keep reading StatusString for backwards compatibility
					{						
						RichPresenceString = Mutations.StatusString;
					}

					if (RichPresenceString.IsSet())
					{
						// Convert the status string as the rich text string
						EOS_PresenceModification_SetRawRichTextOptions RawRichTextOptions = { };
						RawRichTextOptions.ApiVersion = 1;
						UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_SETRAWRICHTEXT_API_LATEST, 1);

						const FTCHARToUTF8 Utf8RawRichText(*RichPresenceString.GetValue());
						RawRichTextOptions.RichText = Utf8RawRichText.Get();

						EOS_EResult SetRawRichTextResult = EOS_PresenceModification_SetRawRichText(ChangeHandle, &RawRichTextOptions);
						if (SetRawRichTextResult != EOS_EResult::EOS_Success)
						{
							UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: EOS_PresenceModification_SetRawRichText failed with result %ls", *LexToString(SetRawRichTextResult));
							InAsyncOp.SetError(Errors::FromEOSResult(SetRawRichTextResult));
							Promise.EmplaceValue();
							return;
						}
					}

					// Removed fields
					if (Mutations.RemovedProperties.Num() > 0)
					{
						// EOS_PresenceModification_DeleteData
						TArray<FTCHARToUTF8, TInlineAllocator<EOS_PRESENCE_DATA_MAX_KEYS>> Utf8Strings;
						TArray<EOS_PresenceModification_DataRecordId, TInlineAllocator<EOS_PRESENCE_DATA_MAX_KEYS>> RecordIds;
						int32 CurrentIndex = 0;
						for (const FString& RemovedProperty : Mutations.RemovedProperties)
						{
							const FTCHARToUTF8& Utf8Key = Utf8Strings.Emplace_GetRef(*RemovedProperty);

							EOS_PresenceModification_DataRecordId& RecordId = RecordIds.Emplace_GetRef();
							RecordId.ApiVersion = 1;
							UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_DATARECORDID_API_LATEST, 1);
							RecordId.Key = Utf8Key.Get();
						}

						EOS_PresenceModification_DeleteDataOptions DataOptions = { };
						DataOptions.ApiVersion = 1;
						UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_DELETEDATA_API_LATEST, 1);
						DataOptions.RecordsCount = RecordIds.Num();
						DataOptions.Records = RecordIds.GetData();
						EOS_EResult DeleteDataResult = EOS_PresenceModification_DeleteData(ChangeHandle, &DataOptions);
						if (DeleteDataResult != EOS_EResult::EOS_Success)
						{
							UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: EOS_PresenceModification_DeleteDataOptions failed with result %ls", *LexToString(DeleteDataResult));
							InAsyncOp.SetError(Errors::FromEOSResult(DeleteDataResult));
							Promise.EmplaceValue();
							return;
						}
					}

					if (Mutations.UpdatedProperties.Num() > EOS_PRESENCE_DATA_MAX_KEYS)
					{
						// TODO: Move this check higher.  Needs to take into account number of present fields (not just ones updated) and removed fields.
						UE_LOGF(LogOnlineServices, Warning, "UpdatePresence: Too many presence keys.  %u/%u", Mutations.UpdatedProperties.Num(), EOS_PRESENCE_DATA_MAX_KEYS);
						InAsyncOp.SetError(Errors::InvalidParams());
						Promise.EmplaceValue();
						return;
					}

					// Added/Updated fields
					TArray<FTCHARToUTF8, TInlineAllocator<EOS_PRESENCE_DATA_MAX_KEYS * 2>> Utf8Strings;
					TArray<EOS_Presence_DataRecord, TInlineAllocator<EOS_PRESENCE_DATA_MAX_KEYS>> Records;
					
					for (const TPair<FPresenceProperties::KeyType, FPresenceProperty>& UpdatedProperty : Mutations.UpdatedProperties)
					{
						const FTCHARToUTF8& Utf8Key = Utf8Strings.Emplace_GetRef(*UpdatedProperty.Key);

						TValueOrError<FString, FOnlineError> UpdatedPropertyValueResult = PresenceProperty_To_EOS_Presence_String(UpdatedProperty.Value);
						if (UpdatedPropertyValueResult.HasValue())
						{
							const FTCHARToUTF8& Utf8Value = Utf8Strings.Emplace_GetRef(*UpdatedPropertyValueResult.GetValue());
							
							EOS_Presence_DataRecord& Record = Records.Emplace_GetRef();
							Record.ApiVersion = 1;
							UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_DATARECORD_API_LATEST, 1);
							Record.Key = Utf8Key.Get();
							Record.Value = Utf8Value.Get();
							UE_LOGF(LogOnlineServices, VeryVerbose, "PartialUpdatePresence: Set field [%ls] to [%ls]", *UpdatedProperty.Key, *UpdatedPropertyValueResult.GetValue());
						}
						else
						{
							UE_LOGF(LogOnlineServices, Warning, "PartialUpdatePresence: Unsupported data type passed for presence attribute [%ls]", *UpdatedProperty.Key);
							InAsyncOp.SetError(Errors::InvalidParams());
							Promise.EmplaceValue();
							return;
						}
					}

					if (!Records.IsEmpty())
					{
						EOS_PresenceModification_SetDataOptions DataOptions = { };
						DataOptions.ApiVersion = 1;
						UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCEMODIFICATION_SETDATA_API_LATEST, 1);
						DataOptions.RecordsCount = Records.Num();
						DataOptions.Records = Records.GetData();
						EOS_EResult SetDataResult = EOS_PresenceModification_SetData(ChangeHandle, &DataOptions);
						if (SetDataResult != EOS_EResult::EOS_Success)
						{
							UE_LOGF(LogOnlineServices, Warning, "PartialUpdatePresence: EOS_PresenceModification_SetData failed with result %ls", *LexToString(SetDataResult));
							InAsyncOp.SetError(Errors::FromEOSResult(SetDataResult));
							Promise.EmplaceValue();
							return;
						}
					}

					GetServices<FOnlineServicesEpicCommon>().AddEOSSDKFastTick(InAsyncOp);

					EOS_Presence_SetPresenceOptions SetPresenceOptions = { };
					SetPresenceOptions.ApiVersion = 1;
					UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_SETPRESENCE_API_LATEST, 1);
					SetPresenceOptions.LocalUserId = GetEpicAccountIdChecked(Params.LocalAccountId);
					SetPresenceOptions.PresenceModificationHandle = ChangeHandle;
					EOS_Async(EOS_Presence_SetPresence, PresenceHandle, SetPresenceOptions, MoveTemp(Promise));
					EOS_PresenceModification_Release(ChangeHandle);

					return;
				}
				else
				{
					InAsyncOp.SetError(Errors::FromEOSResult(CreatePresenceModificationResult));
				}
				Promise.EmplaceValue();
			})
			.Then([this](TOnlineAsyncOp<FPartialUpdatePresence>& InAsyncOp, const EOS_Presence_SetPresenceCallbackInfo* Data) mutable
			{
				QUICK_SCOPE_CYCLE_COUNTER(STAT_EOS_Presence_SetPresence_Partial_Callback);
				GetServices<FOnlineServicesEpicCommon>().RemoveEOSSDKFastTick(InAsyncOp);

				if (Data->ResultCode == EOS_EResult::EOS_Success)
				{
					ClearPresenceRetry(InAsyncOp.GetParams().LocalAccountId);
					InAsyncOp.SetResult(FPartialUpdatePresence::Result());
				}
				else
				{
					const FPartialUpdatePresence::Params& Params = InAsyncOp.GetParams();
					
					UE_LOGF(LogOnlineServices, Warning, "PartialUpdatePresence: EOS_Presence_SetPresence failed with result [%ls] for user [%ls], scheduling retry", *LexToString(Data->ResultCode), *ToLogString(Params.LocalAccountId));
					
					SchedulePresenceRetry(Params.LocalAccountId);
					InAsyncOp.SetError(Errors::FromEOSResult(Data->ResultCode));
				}
			})
			.Enqueue(GetSerialQueue(), AsyncOpEnqueueDelay);
	}
	return Op->GetHandle();
}

/** Get a user's presence, creating entries if missing */
TSharedRef<FUserPresence> FPresenceEOS::FindOrCreatePresence(FAccountId LocalAccountId, FAccountId PresenceAccountId)
{
	TMap<FAccountId, TSharedRef<FUserPresence>>& LocalUserPresenceList = PresenceLists.FindOrAdd(LocalAccountId);
	if (const TSharedRef<FUserPresence>* const ExistingPresence = LocalUserPresenceList.Find(PresenceAccountId))
	{
		return *ExistingPresence;
	}

	TSharedRef<FUserPresence> UserPresence = MakeShared<FUserPresence>();
	UserPresence->AccountId = PresenceAccountId;
	LocalUserPresenceList.Emplace(PresenceAccountId, UserPresence);
	return UserPresence;
}

void FPresenceEOS::ApplyMutationsToCache(FAccountId LocalAccountId, const FPartialUpdatePresence::Params::FMutations& Mutations)
{
	TSharedRef<FUserPresence> LocalUserPresence = FindOrCreatePresence(LocalAccountId, LocalAccountId);
	TSharedRef<FUserPresence> Updated = ApplyPresenceMutations(*LocalUserPresence, Mutations);
	const bool bChanged = *LocalUserPresence != *Updated;

	UE_LOGF(LogOnlineServices, VeryVerbose, "ApplyMutationsToCache: LocalAccountId=[%ls] Changed=%ls UpdatedProperties=%d RemovedProperties=%d",
		*ToLogString(LocalAccountId), *::LexToString(bChanged), Mutations.UpdatedProperties.Num(), Mutations.RemovedProperties.Num());

	if (bChanged)
	{
		*LocalUserPresence = MoveTemp(*Updated);
		FPresenceUpdated PresenceUpdatedParams = { LocalAccountId, LocalUserPresence };
		OnPresenceUpdatedEvent.Broadcast(PresenceUpdatedParams);
	}
}

void FPresenceEOS::ApplyFullPresenceToCache(FAccountId LocalAccountId, const FUserPresence& NewPresence)
{
	TSharedRef<FUserPresence> LocalUserPresence = FindOrCreatePresence(LocalAccountId, LocalAccountId);

	if (*LocalUserPresence != NewPresence)
	{
		*LocalUserPresence = NewPresence;
		FPresenceUpdated PresenceUpdatedParams = { LocalAccountId, LocalUserPresence };
		OnPresenceUpdatedEvent.Broadcast(PresenceUpdatedParams);
	}
}

void FPresenceEOS::SchedulePresenceRetry(FAccountId LocalAccountId)
{
	FPendingPresenceRetry& Retry = PendingRetries.FindOrAdd(LocalAccountId);
	Retry.bPendingRetry = true;

	if (!RetryTickerHandle.IsValid())
	{
		UE_LOGF(LogOnlineServices, Log, "PresenceEOS: Scheduling presence retry for user [%ls] in %.1f seconds", *ToLogString(LocalAccountId), PresenceRetryDelaySec);

		RetryTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			TEXT("PresenceEOSRetry"),
			static_cast<float>(PresenceRetryDelaySec),
			[WeakThis = AsWeak()](float)
			{
				if (TSharedPtr<FPresenceEOS> StrongThis = StaticCastSharedPtr<FPresenceEOS>(WeakThis.Pin()))
				{
					StrongThis->RetryTickerHandle.Reset();
					StrongThis->StartPresenceRetry();
				}
				return false; // One-shot
			});
	}
}

void FPresenceEOS::StartPresenceRetry()
{
	// Snapshot the current set of users needing retries, don't remove them.
	// Entries are only cleared when an EOS update succeeds or the user logs out.
	TArray<FAccountId> UsersToRetry;
	PendingRetries.GetKeys(UsersToRetry);

	for (const FAccountId& LocalAccountId : UsersToRetry)
	{
		// Note: This pointer is invalidated if PendingRetries is structurally modified (e.g., ClearPresenceRetry on another user).
		// Safe here because we only use it before any map removals for this iteration, and re-Find for each user.
		FPendingPresenceRetry* Retry = PendingRetries.Find(LocalAccountId);
		if (!Retry || !Retry->bPendingRetry)
		{
			continue;
		}

		Retry->RetryCount++;
		if (MaxPresenceRetries >= 0 && Retry->RetryCount > MaxPresenceRetries)
		{
			UE_LOGF(LogOnlineServices, Warning, "PresenceEOS: Max retries (%d) exceeded for presence update, dropping. User=[%ls]", MaxPresenceRetries, *ToLogString(LocalAccountId));
			ClearPresenceRetry(LocalAccountId);
			continue;
		}

		UE_LOGF(LogOnlineServices, Log, "PresenceEOS: Retrying presence update for user [%ls] (attempt %d)", *ToLogString(LocalAccountId), Retry->RetryCount);

		// Read our optimistic cache directly. This is the desired product state we want EOS to match.
		// Deliberately bypasses the virtual GetCachedPresence, since a derived class may override it to return a transformed view.
		TMap<FAccountId, TSharedRef<FUserPresence>>* LocalUserPresenceList = PresenceLists.Find(LocalAccountId);
		TSharedRef<FUserPresence>* CachedPresencePtr = LocalUserPresenceList ? LocalUserPresenceList->Find(LocalAccountId) : nullptr;
		if (!CachedPresencePtr)
		{
			UE_LOGF(LogOnlineServices, Warning, "PresenceEOS: Could not get cached presence for retry, clearing. User=[%ls]", *ToLogString(LocalAccountId));
			ClearPresenceRetry(LocalAccountId);
			continue;
		}

		const TSharedRef<const FUserPresence> CachedPresence = *CachedPresencePtr;

		// Read the EOS SDK's own presence cache to determine what it currently has stored.
		// Build a partial update (FMutations) representing the delta between EOS and our cache.
		const EOS_EpicAccountId EpicAccountId = GetEpicAccountId(LocalAccountId);
		if (EpicAccountId == nullptr)
		{
			UE_LOGF(LogOnlineServices, Warning, "PresenceEOS: No EpicAccountId for retry, clearing. User=[%ls]", *ToLogString(LocalAccountId));
			ClearPresenceRetry(LocalAccountId);
			continue;
		}

		EOS_Presence_Info* PresenceInfo = nullptr;
		EOS_Presence_CopyPresenceOptions CopyOptions = { };
		CopyOptions.ApiVersion = 3;
		UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_COPYPRESENCE_API_LATEST, 3);
		CopyOptions.LocalUserId = EpicAccountId;
		CopyOptions.TargetUserId = EpicAccountId;

		EOS_EResult CopyResult = EOS_Presence_CopyPresence(PresenceHandle, &CopyOptions, &PresenceInfo);
		if (CopyResult != EOS_EResult::EOS_Success)
		{
			UE_LOGF(LogOnlineServices, Warning, "PresenceEOS: CopyPresence failed during retry (result [%ls]), clearing. User=[%ls]", *LexToString(CopyResult), *ToLogString(LocalAccountId));
			ClearPresenceRetry(LocalAccountId);
			continue;
		}

		FPartialUpdatePresence::Params Params;
		Params.LocalAccountId = LocalAccountId;
		Params.Mutations = BuildPresenceDelta(PresenceInfo, *CachedPresence);

		EOS_Presence_Info_Release(PresenceInfo);

		PartialUpdatePresence(MoveTemp(Params));
	}
}

FPartialUpdatePresence::Params::FMutations FPresenceEOS::BuildPresenceDelta(const EOS_Presence_Info* EOSPresenceInfo, const FUserPresence& DesiredPresence)
{
	FPartialUpdatePresence::Params::FMutations Mutations;

	// Status
	EUserPresenceStatus EOSStatus = ToEPresenceState(EOSPresenceInfo->Status);
	if (EOSStatus != DesiredPresence.Status)
	{
		Mutations.Status = DesiredPresence.Status;
	}

	// Rich presence string (PartialUpdatePresence uses RichPresenceString with StatusString as fallback for SetRawRichText)
	FString EOSRichText = UTF8_TO_TCHAR(EOSPresenceInfo->RichText);
	if (EOSRichText != DesiredPresence.RichPresenceString)
	{
		Mutations.RichPresenceString = DesiredPresence.RichPresenceString;
		Mutations.StatusString = DesiredPresence.StatusString;
	}

	// Properties: keys in EOS but not in desired state → removals
	if (EOSPresenceInfo->Records)
	{
		TArrayView<const EOS_Presence_DataRecord> Records(EOSPresenceInfo->Records, EOSPresenceInfo->RecordsCount);
		for (const EOS_Presence_DataRecord& Record : Records)
		{
			FString RecordKey = UTF8_TO_TCHAR(Record.Key);
			if (!DesiredPresence.Properties.Contains(RecordKey))
			{
				Mutations.RemovedProperties.Add(MoveTemp(RecordKey));
			}
		}
	}

	// Properties: send all keys from the desired state, not just the ones that differ.
	// A value-level diff would require parsing EOS record strings back into variants and
	// comparing each type, which isn't worth the complexity for a retry path that fires rarely.
	Mutations.UpdatedProperties = DesiredPresence.Properties;

	return Mutations;
}

void FPresenceEOS::CancelPresenceRetry(FAccountId LocalAccountId)
{
	// Only clear bPendingRetry, not RetryCount.
	// The retry path also calls PartialUpdatePresence, which calls this method. Resetting the count here would create an infinite retry loop.
	if (FPendingPresenceRetry* Retry = PendingRetries.Find(LocalAccountId))
	{
		Retry->bPendingRetry = false;
	}
}

void FPresenceEOS::ClearPresenceRetry(FAccountId LocalAccountId)
{
	PendingRetries.Remove(LocalAccountId);
}

EOnlinePlatformType FPresenceEOS::IntegratedPlatform_To_OnlinePlatformType(const FString& IntegratedPlatformStr)
{
	if (IntegratedPlatformStr == TEXT("EGS"))
	{
		return EOnlinePlatformType::Epic;
	}
	else if (IntegratedPlatformStr == TEXT("STEAM"))
	{
		return EOnlinePlatformType::Steam;
	}
	else if (IntegratedPlatformStr == TEXT("PSN"))
	{
		return EOnlinePlatformType::PSN;
	}
	else if (IntegratedPlatformStr == TEXT("NINTENDO"))
	{
		return EOnlinePlatformType::Nintendo;
	}
	else if (IntegratedPlatformStr == TEXT("XBL"))
	{
		return EOnlinePlatformType::XBL;
	}
	else if (IntegratedPlatformStr == TEXT("UNKNOWN"))
	{
		return EOnlinePlatformType::Unknown;
	}
	else 
	{
		checkNoEntry();
		return EOnlinePlatformType::Unknown;
	}
}

bool FPresenceEOS::ReadOnlinePlatformType(const EOS_Presence_Info* PresenceInfo, EOnlinePlatformType& OutOnlinePlatformType)
{
	// We set the PlatformType by translating the IntegratedPlatform field
	FString IntegratedPlatformStr = UTF8_TO_TCHAR(PresenceInfo->IntegratedPlatform);
	if (!IntegratedPlatformStr.IsEmpty())
	{
		EOnlinePlatformType OnlinePlatformType = IntegratedPlatform_To_OnlinePlatformType(IntegratedPlatformStr);
		if (OutOnlinePlatformType != OnlinePlatformType)
		{
			OutOnlinePlatformType = OnlinePlatformType;

			return true;
		}
	}

	return false;
}

void FPresenceEOS::UpdateUserPresence(FAccountId LocalAccountId, FAccountId PresenceAccountId)
{
	const EOS_EpicAccountId LocalUserId = GetEpicAccountId(LocalAccountId);
	if (LocalUserId == nullptr)
	{
		UE_LOGF(LogOnlineServices, Warning, "[%s] No EpicAccountId found for FAccountId [%ls]", __FUNCTION__, *ToLogString(LocalAccountId));
		return;
	}

	const EOS_EpicAccountId TargetUserId = GetEpicAccountId(PresenceAccountId);
	if (TargetUserId == nullptr)
	{
		UE_LOGF(LogOnlineServices, Warning, "[%s] No EpicAccountId found for FAccountId [%ls]", __FUNCTION__, *ToLogString(PresenceAccountId));
		return;
	}

	TSharedRef<FUserPresence> UserPresence = FindOrCreatePresence(LocalAccountId, PresenceAccountId);

	// We remove the SentTime attribute before the comparison
	UserPresence->Properties.Remove(SENT_TIME_ATTRIBUTE_KEY);

	// Snapshot the current state so we can detect changes at the end via operator==.
	const FUserPresence OldPresence = *UserPresence;
	bool bPresenceChanged = false;

	// Get presence from EOS
	EOS_Presence_Info* PresenceInfo = nullptr;
	EOS_Presence_CopyPresenceOptions Options = { };
	Options.ApiVersion = 3;
	UE_EOS_CHECK_API_MISMATCH(EOS_PRESENCE_COPYPRESENCE_API_LATEST, 3);
	Options.LocalUserId = LocalUserId;
	Options.TargetUserId = TargetUserId;
	EOS_EResult CopyPresenceResult = EOS_Presence_CopyPresence(PresenceHandle, &Options, &PresenceInfo);
	if (CopyPresenceResult == EOS_EResult::EOS_Success)
	{
		// Convert the presence data to our format
		UserPresence->Status = ToEPresenceState(PresenceInfo->Status);

		FString NewRichPresenceString = UTF8_TO_TCHAR(PresenceInfo->RichText);
		
		// RichPresenceString is the intended way to set presence in UE, but we'll keep populating StatusString for backwards compatibility
		UserPresence->StatusString = NewRichPresenceString;
		UserPresence->RichPresenceString = MoveTemp(NewRichPresenceString);

		const FString ProductIdString = UTF8_TO_TCHAR(PresenceInfo->ProductId);
		if (IEOSSDKManager* Manager = IEOSSDKManager::Get())
		{
			const FString& PlatformConfigName = StaticCast<FOnlineServicesEpicCommon*>(&Services)->GetEOSPlatformHandle()->GetConfigName();
			if (const FEOSSDKPlatformConfig* Config = Manager->GetPlatformConfig(PlatformConfigName))
			{
				const FString PlatformConfigProductIdString = Config->ProductId;
				UserPresence->GameStatus = ProductIdString == PlatformConfigProductIdString ? EUserPresenceGameStatus::PlayingThisGame : EUserPresenceGameStatus::PlayingOtherGame;
			}
		}

		if (PresenceInfo->Records)
		{
			// TODO:  Handle Properties that aren't replicated through presence (eg "ProductId")
			TArrayView<const EOS_Presence_DataRecord> Records(PresenceInfo->Records, PresenceInfo->RecordsCount);

			// Detect removals
			TArray<FString, TInlineAllocator<EOS_PRESENCE_DATA_MAX_KEYS>> RemovedKeys;
			UserPresence->Properties.GenerateKeyArray(RemovedKeys);

			for (const EOS_Presence_DataRecord& Record : Records)
			{
				FString RecordKey = UTF8_TO_TCHAR(Record.Key);

				FString RecordValueStr;
				TValueOrError<FPresenceProperty, FOnlineError> RecordValueResult = PresenceProperty_From_EOS_Presence_String(Record.Value, RecordValueStr);
				if (RecordValueResult.HasValue())
				{
					RemovedKeys.Remove(RecordKey);
					UserPresence->Properties.Add(MoveTemp(RecordKey), RecordValueResult.GetValue());
				}
				else
				{
					UE_LOGF(LogOnlineServices, Warning, "UpdateUserPresence: Unsupported data type passed for presence attribute [%ls]", *RecordKey);
				}
			}

			for (const FString& RemovedKey : RemovedKeys)
			{
				UserPresence->Properties.Remove(RemovedKey);
			}
		}
		else
		{
			UserPresence->Properties.Reset();
		}

		// We update the Platform attribute
		if (PresenceInfo->Platform)
		{
			UserPresence->Properties.AddVariant(PLATFORM_ATTRIBUTE_KEY, FString(UTF8_TO_TCHAR(PresenceInfo->Platform)));
		}
		else
		{
			UserPresence->Properties.Remove(PLATFORM_ATTRIBUTE_KEY);
		}

		ReadOnlinePlatformType(PresenceInfo, UserPresence->PlatformType);

		bPresenceChanged = *UserPresence != OldPresence;

		EOS_Presence_Info_Release(PresenceInfo);
	}
	else
	{
		UE_LOGF(LogOnlineServices, Warning, "UpdateUserPresence: CopyPresence failed with result: %ls", *LexToString(CopyPresenceResult));
	}

	// We set the SentTime attribute to the current time. Pending access to the actual sent time via EOSSDK
	// We set this after the comparison because it will always differ
	UserPresence->Properties.AddVariant<int64>(SENT_TIME_ATTRIBUTE_KEY, FDateTime::UtcNow().GetTicks());

	if (bPresenceChanged)
	{
		FPresenceUpdated PresenceUpdatedParams = { LocalAccountId, UserPresence };
		OnPresenceUpdatedEvent.Broadcast(PresenceUpdatedParams);
	}
}

void FPresenceEOS::HandlePresenceChanged(const EOS_Presence_PresenceChangedCallbackInfo* Data)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_EOS_Presence_HandlePresenceChanged);
	if (const FAccountId LocalAccountId = FindAccountId(Data->LocalUserId))
	{
		Services.Get<IEpicAccountIdResolver>()->ResolveAccountId(LocalAccountId, Data->PresenceUserId)
		.Next([WeakThis = AsWeak(), LocalAccountId, Func = __FUNCTION__](const FAccountId& PresenceAccountId)
			{
				if (TSharedPtr<FPresenceEOS> StrongThis = StaticCastSharedPtr<FPresenceEOS>(WeakThis.Pin()))
				{
					const bool bIsLocalUser = (PresenceAccountId == LocalAccountId);
					
					UE_LOGF(LogOnlineServices, Verbose, "%s LocalAccountId=[%ls] PresenceAccountId=[%ls]%s", Func, *ToLogString(LocalAccountId), *ToLogString(PresenceAccountId), bIsLocalUser ? " (skipping echo)" : "");

					// Skip processing EOS notifications for the local user's own presence.
					// The local cache is updated optimistically in PartialUpdatePresence/UpdatePresence,
					// and the EOS echo-back notification could overwrite newer optimistic state.
					if (!bIsLocalUser)
					{
						StrongThis->UpdateUserPresence(LocalAccountId, PresenceAccountId);
					}
				}
			});
	}
	else // In some cases, this delegate will fire before the login process has completed, so we won't be able to find the AccountId just yet. We'll queue that presence update call for after Login has completed
	{
		UE_LOGF(LogOnlineServices, Verbose, "%s Account id not found for Epic id [%ls]. Will retry after login completes]", __FUNCTION__, *LexToString(Data->LocalUserId));

		TArray<EOS_EpicAccountId>& PendingPresenceUpdateArray = PendingPresenceUpdates.FindOrAdd(Data->LocalUserId);
		PendingPresenceUpdateArray.Add(Data->PresenceUserId);
	}
}

FAccountId FPresenceEOS::FindAccountId(const EOS_EpicAccountId EpicAccountId)
{
	return UE::Online::FindAccountId(Services.GetServicesProvider(), EpicAccountId);
}

void FPresenceEOS::ModifyPresenceUpdate(TSharedRef<FUserPresence>& Presence)
{
	// To be implemented in derived classes
}

void FPresenceEOS::ModifyPartialPresenceUpdate(FPartialUpdatePresence::Params::FMutations& Mutations)
{
	// To be implemented in derived classes
}

/* UE::Online */ }
