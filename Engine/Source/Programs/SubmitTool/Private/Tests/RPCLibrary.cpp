// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/RPCLibrary.h"
#include "Misc/Build.h"

#if !UE_BUILD_SHIPPING


DEFINE_LOG_CATEGORY_STATIC(LogSubmitToolRPCLibrary, Log, All);

USubmitToolRPCLibrary::USubmitToolRPCLibrary()
{
}

void USubmitToolRPCLibrary::RegisterLibraryRPCs()
{
#if WITH_RPC_REGISTRY
	StartListening();
	Initialize();
	RegisterRPC(
		TEXT("RunValidator"),
		FHttpPath(TEXT("/submittool/runvalidator")),
		EHttpServerRequestVerbs::VERB_POST,
		FHttpRequestHandler::CreateUObject(this, &USubmitToolRPCLibrary::HandleRunValidatorRoute));
	RegisterRPC(
		TEXT("GetValidatorState"),
		FHttpPath(TEXT("/submittool/getvalidatorstate")),
		EHttpServerRequestVerbs::VERB_POST, // GET doesn't work because of .NET not allowing payload for this verb
		FHttpRequestHandler::CreateUObject(this, &USubmitToolRPCLibrary::HandleGetValidatorStateRoute));
	RegisterRPC(
		TEXT("SetChangelistDescription"),
		FHttpPath(TEXT("/submittool/setchangelistdescription")),
		EHttpServerRequestVerbs::VERB_POST,
		FHttpRequestHandler::CreateUObject(this, &USubmitToolRPCLibrary::HandleSetChangelistDescriptionRoute));
	RegisterRPC(
		TEXT("CloseApplication"),
		FHttpPath(TEXT("/submittool/closeapplication")),
		EHttpServerRequestVerbs::VERB_POST,
		FHttpRequestHandler::CreateUObject(this, &USubmitToolRPCLibrary::HandleCloseApplicationRoute));
	RegisterRPC(
		TEXT("GetSuggestedTemplate"),
		FHttpPath(TEXT("/submittool/getsuggestedtemplate")),
		EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateUObject(this, &USubmitToolRPCLibrary::HandleGetSuggestedTemplateRoute));
	RegistrationFinished = true;
#endif //WITH_RPC_REGISTRY
}

#if WITH_RPC_REGISTRY
bool USubmitToolRPCLibrary::HandleRunValidatorRoute(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	check(FCmdLineParameters::Get().Contains(FSubmitToolCmdLine::TestMode));

	FString ResponseStr;
	TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(&ResponseStr);
	JsonWriter->WriteObjectStart();

	TSharedPtr<FJsonObject> RootObject;
	FUTF8ToTCHAR RequestBodyByteBuffer(reinterpret_cast<const ANSICHAR*>(Request.Body.GetData()), Request.Body.Num());
	const FString RequestBody = FString::ConstructFromPtrSize(RequestBodyByteBuffer.Get(), RequestBodyByteBuffer.Length());
	TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(RequestBody);

	bool status = DeserializeRequest(RootObject, JsonReader, JsonWriter);

	if (status)
	{
		FString ValidatorName;
		status = GetStringField(RootObject, TEXT("ValidatorName"), ValidatorName, JsonWriter);
		if (status)
		{
			UE_LOGF(LogSubmitToolRPCLibrary, Log, "Running validator: %ls", *ValidatorName);

			if (!OnSingleValidatorFinishedHandle.IsValid())
			{
				OnSingleValidatorFinishedHandle = ModelInterface->AddSingleValidatorFinishedCallback(FOnSingleTaskFinished::FDelegate::CreateLambda([this](const FValidatorBase& InValidator) { OnSingleValidatorFinished(InValidator); }));
			}
			ModelInterface->ValidateSingle(FName(ValidatorName), true);
			ValidatorStates.Add(ValidatorName, EValidationStates::Not_Applicable);

			JsonWriter->WriteValue(TEXT("IsStarted"), true);
			JsonWriter->WriteObjectEnd();
			JsonWriter->Close();
			status = true;
		}
	}

	auto Response = CreateSimpleResponse(true, ResponseStr, false);
	OnComplete(MoveTemp(Response));
	return status;
}

void USubmitToolRPCLibrary::OnSingleValidatorFinished(const FValidatorBase& InValidator)
{
	UE_LOGF(LogSubmitToolRPCLibrary, Display, "Validator %ls finished.", *InValidator.GetValidatorNameId().ToString());
	ValidatorStates.Emplace(InValidator.GetValidatorNameId().ToString(), InValidator.GetState());
}

bool USubmitToolRPCLibrary::HandleGetValidatorStateRoute(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	FString ResponseStr;
	TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(&ResponseStr);
	JsonWriter->WriteObjectStart();

	TSharedPtr<FJsonObject> RootObject;
	FUTF8ToTCHAR RequestBodyByteBuffer(reinterpret_cast<const ANSICHAR*>(Request.Body.GetData()), Request.Body.Num());
	const FString RequestBody = FString::ConstructFromPtrSize(RequestBodyByteBuffer.Get(), RequestBodyByteBuffer.Length());
	TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(RequestBody);

	bool status = DeserializeRequest(RootObject, JsonReader, JsonWriter);

	if (status)
	{
		FString ValidatorName;
		status = GetStringField(RootObject, TEXT("ValidatorName"), ValidatorName, JsonWriter);
		if (status)
		{
			UE_LOGF(LogSubmitToolRPCLibrary, Log, "Running validator: %ls", *ValidatorName);
			TArray<TWeakPtr<const FValidatorBase>> ValidatorsArray = ModelInterface->GetValidators();

			EValidationStates ValidatorState = EValidationStates::Not_Applicable;

			for (const TWeakPtr<const FValidatorBase>& Validator : ValidatorsArray)
			{
				if (Validator.Pin()->GetValidatorNameId().ToString() == ValidatorName)
				{
					ValidatorState = Validator.Pin()->GetState();
					break;
				}
			}

			if (ValidatorState == EValidationStates::Not_Applicable && ValidatorStates.Contains(ValidatorName))
			{
				ValidatorState = *ValidatorStates.Find(ValidatorName);
			}

			JsonWriter->WriteValue(TEXT("ValidatorState"), *(StaticEnum<EValidationStates>()->GetNameStringByValue((int64)ValidatorState)));
			JsonWriter->WriteObjectEnd();
			JsonWriter->Close();
			status = true;
		}
	}

	auto Response = CreateSimpleResponse(true, ResponseStr, false);
	OnComplete(MoveTemp(Response));

	return status;
}

bool USubmitToolRPCLibrary::HandleSetChangelistDescriptionRoute(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	FString ResponseStr;
	TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(&ResponseStr);
	JsonWriter->WriteObjectStart();

	TSharedPtr<FJsonObject> RootObject;
	FUTF8ToTCHAR RequestBodyByteBuffer(reinterpret_cast<const ANSICHAR*>(Request.Body.GetData()), Request.Body.Num());
	const FString RequestBody = FString::ConstructFromPtrSize(RequestBodyByteBuffer.Get(), RequestBodyByteBuffer.Length());
	TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(RequestBody);

	bool status = DeserializeRequest(RootObject, JsonReader, JsonWriter);

	if (status)
	{
		FString Description;
		status = GetStringField(RootObject, TEXT("Description"), Description, JsonWriter);
		if (status)
		{
			UE_LOGF(LogSubmitToolRPCLibrary, Log, "Setting CL description to: %ls", *Description);
			ModelInterface->SetCLDescription(FText::FromString(Description));
		}
	}

	auto Response = CreateSimpleResponse(true, ResponseStr, false);
	OnComplete(MoveTemp(Response));

	return true;
}

bool USubmitToolRPCLibrary::HandleCloseApplicationRoute(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	FString ResponseStr;

	auto Response = CreateSimpleResponse(true, ResponseStr, false);
	OnComplete(MoveTemp(Response));

	FPlatformMisc::RequestExitWithStatus(true, 0);

	return true;
}

bool USubmitToolRPCLibrary::HandleGetSuggestedTemplateRoute(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	check(FCmdLineParameters::Get().Contains(FSubmitToolCmdLine::TestMode));

	FString ResponseStr;
	TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(&ResponseStr);
	JsonWriter->WriteObjectStart();

	TSharedPtr<FPreflightService> PreflightService = ModelInterface->GetPreflightService().Pin();
	if (PreflightService.IsValid())
	{
		FPreflightTemplateDefinition SelectedTemplate;
		bool bFoundMatch = PreflightService->SelectPreflightTemplate(SelectedTemplate, true);

		JsonWriter->WriteValue(TEXT("FoundMatch"), bFoundMatch);
		if (bFoundMatch)
		{
			JsonWriter->WriteValue(TEXT("Template"), SelectedTemplate.Template);
			JsonWriter->WriteValue(TEXT("RegexPath"), SelectedTemplate.RegexPath);

			// Include AdditionalTasks if present
			if (SelectedTemplate.AdditionalTasks.Num() > 0)
			{
				JsonWriter->WriteArrayStart(TEXT("AdditionalTasks"));
				for (const FPreflightAdditionalTask& Task : SelectedTemplate.AdditionalTasks)
				{
					JsonWriter->WriteObjectStart();
					JsonWriter->WriteValue(TEXT("RegexPath"), Task.RegexPath);
					JsonWriter->WriteValue(TEXT("TaskId"), Task.TaskId);
					JsonWriter->WriteObjectEnd();
				}
				JsonWriter->WriteArrayEnd();
			}

			// Include QueryParams if present
			if (SelectedTemplate.QueryParams.Num() > 0)
			{
				JsonWriter->WriteArrayStart(TEXT("QueryParams"));
				for (const FPreflightQueryParam& QueryParam : SelectedTemplate.QueryParams)
				{
					JsonWriter->WriteObjectStart();
					JsonWriter->WriteValue(TEXT("RegexPath"), QueryParam.RegexPath);
					JsonWriter->WriteValue(TEXT("Key"), QueryParam.Key);
					JsonWriter->WriteValue(TEXT("Value"), QueryParam.Value);
					JsonWriter->WriteObjectEnd();
				}
				JsonWriter->WriteArrayEnd();
			}
		}
		else
		{
			// Return the default template when no match
			JsonWriter->WriteValue(TEXT("Template"), PreflightService->GetDefaultPreflightTemplate());
			JsonWriter->WriteValue(TEXT("RegexPath"), TEXT(""));
		}

		// Also return the list of files in the changelist for debugging
		TSharedPtr<IChangelistService> ChangelistService = ModelInterface->GetServiceProvider()->GetService<IChangelistService>();
		if (ChangelistService.IsValid())
		{
			const TArray<FSCFileRef>& FilesInCL = ChangelistService->GetFilesInCL();
			const TArray<FSCFileRef>& ShelvedFiles = ChangelistService->GetShelvedFilesInCL();

			JsonWriter->WriteArrayStart(TEXT("FilesInCL"));
			for (const FSCFileRef& File : FilesInCL)
			{
				JsonWriter->WriteValue(File->GetDepotPath());
			}
			JsonWriter->WriteArrayEnd();

			JsonWriter->WriteArrayStart(TEXT("ShelvedFiles"));
			for (const FSCFileRef& File : ShelvedFiles)
			{
				JsonWriter->WriteValue(File->GetDepotPath());
			}
			JsonWriter->WriteArrayEnd();
		}
	}
	else
	{
		JsonWriter->WriteValue(TEXT("Error"), TEXT("PreflightService not available"));
	}

	JsonWriter->WriteObjectEnd();
	JsonWriter->Close();

	auto Response = CreateSimpleResponse(true, ResponseStr, false);
	OnComplete(MoveTemp(Response));

	return true;
}

#endif // WITH_RPC_REGISTRY
#endif // !UE_BUILD_SHIPPING