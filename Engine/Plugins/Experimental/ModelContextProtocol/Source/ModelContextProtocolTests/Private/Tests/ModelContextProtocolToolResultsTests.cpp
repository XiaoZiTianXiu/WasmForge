// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolToolResults.h"
#include "ModelContextProtocolResources.h"
#include "ModelContextProtocolSession.h"
#include "ModelContextProtocolSettings.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolToolResultsTests, "AIAssistant.ModelContextProtocol.ToolResults", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolToolResultsTests)

void FModelContextProtocolToolResultsTests::Define()
{
	using namespace UE::ModelContextProtocol;

	Describe("MakeTextResult", [this]()
	{
		It("should produce content array with text object", [this]()
		{
			FModelContextProtocolToolResult Result = MakeTextResult(TEXT("hello"));
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content array", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestEqual("Content should have 1 element", ContentArray->Num(), 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			FString Type;
			TestTrue("Should have type field", (*ContentObject)->TryGetStringField(TEXT("type"), Type));
			TestEqual("Type should be text", Type, TEXT("text"));
			FString Text;
			TestTrue("Should have text field", (*ContentObject)->TryGetStringField(TEXT("text"), Text));
			TestEqual("Text should match", Text, TEXT("hello"));
		});

		It("should handle empty strings", [this]()
		{
			FModelContextProtocolToolResult Result = MakeTextResult(TEXT(""));
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content array", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestTrue("Should have at least 1 element", ContentArray->Num() >= 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			FString Text;
			TestTrue("Should have text field", (*ContentObject)->TryGetStringField(TEXT("text"), Text));
			TestEqual("Text should be empty", Text, TEXT(""));
		});

		It("should handle FString input", [this]()
		{
			FString Input = TEXT("fstring test");
			FModelContextProtocolToolResult Result = MakeTextResult(Input);
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content array", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestTrue("Should have at least 1 element", ContentArray->Num() >= 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			FString Text;
			TestTrue("Should have text field", (*ContentObject)->TryGetStringField(TEXT("text"), Text));
			TestEqual("Text should match FString input", Text, TEXT("fstring test"));
		});
	});

	Describe("MakeErrorResult", [this]()
	{
		It("should set isError to true", [this]()
		{
			FModelContextProtocolToolResult Result = MakeErrorResult(TEXT("something went wrong"));
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			bool bIsError = false;
			TestTrue("Should have isError field", Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError));
			TestTrue("isError should be true", bIsError);
		});

		It("should include error message in content text", [this]()
		{
			FModelContextProtocolToolResult Result = MakeErrorResult(TEXT("test error"));
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestTrue("Should have at least 1 element", ContentArray->Num() >= 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			FString Text;
			TestTrue("Should have text field", (*ContentObject)->TryGetStringField(TEXT("text"), Text));
			TestEqual("Should contain error message", Text, TEXT("test error"));
		});
	});

	Describe("MakeImageResult (base64 overloads)", [this]()
	{
		It("should base64-encode raw data with correct type", [this]()
		{
			TArray<uint8> Data = { 0xFF, 0xD8, 0xFF, 0xE0 };
			FModelContextProtocolToolResult Result = MakeImageResult(TEXT("image/jpeg"), TArrayView<uint8>(Data));
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestTrue("Should have at least 1 element", ContentArray->Num() >= 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			FString Type;
			TestTrue("Should have type", (*ContentObject)->TryGetStringField(TEXT("type"), Type));
			TestEqual("Type should be image", Type, TEXT("image"));
			FString MimeType;
			TestTrue("Should have mimeType", (*ContentObject)->TryGetStringField(TEXT("mimeType"), MimeType));
			TestEqual("MimeType should match", MimeType, TEXT("image/jpeg"));
			FString EncodedData;
			TestTrue("Should have data field", (*ContentObject)->TryGetStringField(TEXT("data"), EncodedData));
			TestFalse("Data should not be empty", EncodedData.IsEmpty());
		});

		It("should pass through pre-encoded base64 data", [this]()
		{
			FString PreEncoded = TEXT("AQIDBA==");
			FModelContextProtocolToolResult Result = MakeImageResult(TEXT("image/png"), FString(PreEncoded));
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestTrue("Should have at least 1 element", ContentArray->Num() >= 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			FString Data;
			TestTrue("Should have data", (*ContentObject)->TryGetStringField(TEXT("data"), Data));
			TestEqual("Should match pre-encoded data", Data, PreEncoded);
		});

		It("should include audience annotation for User", [this]()
		{
			TArray<uint8> Data = { 0x01 };
			FModelContextProtocolToolResult Result = MakeImageResult(TEXT("image/png"), TArrayView<uint8>(Data), EModelContextProtocolAudience::User);
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestTrue("Should have at least 1 element", ContentArray->Num() >= 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			const TSharedPtr<FJsonObject>* Annotations;
			if (!TestTrue("Should have annotations", (*ContentObject)->TryGetObjectField(TEXT("annotations"), Annotations))) { return; }
			const TArray<TSharedPtr<FJsonValue>>* AudienceArray;
			if (!TestTrue("Should have audience array", (*Annotations)->TryGetArrayField(TEXT("audience"), AudienceArray))) { return; }
			bool bFoundUser = false;
			for (const auto& Value : *AudienceArray)
			{
				if (Value->AsString() == TEXT("user"))
				{
					bFoundUser = true;
				}
			}
			TestTrue("Should contain user audience", bFoundUser);
		});

		It("should include both user and assistant audiences for All", [this]()
		{
			TArray<uint8> Data = { 0x01 };
			FModelContextProtocolToolResult Result = MakeImageResult(TEXT("image/png"), TArrayView<uint8>(Data), EModelContextProtocolAudience::All);
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestTrue("Should have at least 1 element", ContentArray->Num() >= 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			const TSharedPtr<FJsonObject>* Annotations;
			if (!TestTrue("Should have annotations", (*ContentObject)->TryGetObjectField(TEXT("annotations"), Annotations))) { return; }
			const TArray<TSharedPtr<FJsonValue>>* AudienceArray;
			if (!TestTrue("Should have audience array", (*Annotations)->TryGetArrayField(TEXT("audience"), AudienceArray))) { return; }
			bool bFoundUser = false;
			bool bFoundAssistant = false;
			for (const auto& Value : *AudienceArray)
			{
				if (Value->AsString() == TEXT("user")) { bFoundUser = true; }
				if (Value->AsString() == TEXT("assistant")) { bFoundAssistant = true; }
			}
			TestTrue("Should contain user audience", bFoundUser);
			TestTrue("Should contain assistant audience", bFoundAssistant);
		});
	});

	Describe("MakeAudioResult (base64 overloads)", [this]()
	{
		It("should base64-encode raw audio data with correct type and mimeType", [this]()
		{
			TArray<uint8> Data = { 0x00, 0x01, 0x02, 0x03 };
			FModelContextProtocolToolResult Result = MakeAudioResult(TEXT("audio/wav"), TArrayView<uint8>(Data));
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestTrue("Should have at least 1 element", ContentArray->Num() >= 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			FString Type;
			TestTrue("Should have type", (*ContentObject)->TryGetStringField(TEXT("type"), Type));
			TestEqual("Type should be audio", Type, TEXT("audio"));
			FString MimeType;
			TestTrue("Should have mimeType", (*ContentObject)->TryGetStringField(TEXT("mimeType"), MimeType));
			TestEqual("MimeType should match", MimeType, TEXT("audio/wav"));
		});

		It("should pass through pre-encoded audio data", [this]()
		{
			FString PreEncoded = TEXT("AQIDBA==");
			FModelContextProtocolToolResult Result = MakeAudioResult(TEXT("audio/ogg"), FString(PreEncoded));
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestTrue("Should have at least 1 element", ContentArray->Num() >= 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			FString Data;
			TestTrue("Should have data", (*ContentObject)->TryGetStringField(TEXT("data"), Data));
			TestEqual("Should match pre-encoded data", Data, PreEncoded);
		});
	});

	Describe("Media dump to disk", [this]()
	{
		It("should write the decoded image bytes to the dump directory when bDumpMediaToDisk is enabled", [this]()
		{
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bSavedDumpMediaToDisk = Settings->bDumpMediaToDisk;
			Settings->bDumpMediaToDisk = true;

			const FString DumpDirectory = FPaths::ProjectSavedDir() / TEXT("ModelContextProtocol");
			const FString SearchPattern = DumpDirectory / TEXT("image_*.png");

			TArray<FString> FilesBefore;
			IFileManager::Get().FindFiles(FilesBefore, *SearchPattern, true, false);

			TArray<uint8> Data = { 0x89, 0x50, 0x4E, 0x47 };
			MakeImageResult(TEXT("image/png"), TArrayView<uint8>(Data));

			TArray<FString> FilesAfter;
			IFileManager::Get().FindFiles(FilesAfter, *SearchPattern, true, false);
			TestEqual("Dump should add exactly one file", FilesAfter.Num(), FilesBefore.Num() + 1);

			for (const FString& FileName : FilesAfter)
			{
				if (!FilesBefore.Contains(FileName))
				{
					const FString FilePath = DumpDirectory / FileName;
					TArray<uint8> WrittenBytes;
					if (TestTrue("Dumped file should be readable", FFileHelper::LoadFileToArray(WrittenBytes, *FilePath)))
					{
						TestTrue("Dumped bytes should match the decoded input", WrittenBytes == Data);
					}
					IFileManager::Get().Delete(*FilePath);
				}
			}

			Settings->bDumpMediaToDisk = bSavedDumpMediaToDisk;
		});

		It("should write the decoded audio bytes to the dump directory when bDumpMediaToDisk is enabled", [this]()
		{
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bSavedDumpMediaToDisk = Settings->bDumpMediaToDisk;
			Settings->bDumpMediaToDisk = true;

			const FString DumpDirectory = FPaths::ProjectSavedDir() / TEXT("ModelContextProtocol");
			const FString SearchPattern = DumpDirectory / TEXT("audio_*.wav");

			TArray<FString> FilesBefore;
			IFileManager::Get().FindFiles(FilesBefore, *SearchPattern, true, false);

			TArray<uint8> Data = { 0x52, 0x49, 0x46, 0x46 };
			MakeAudioResult(TEXT("audio/wav"), TArrayView<uint8>(Data));

			TArray<FString> FilesAfter;
			IFileManager::Get().FindFiles(FilesAfter, *SearchPattern, true, false);
			TestEqual("Audio dump should add exactly one file", FilesAfter.Num(), FilesBefore.Num() + 1);

			for (const FString& FileName : FilesAfter)
			{
				if (!FilesBefore.Contains(FileName))
				{
					const FString FilePath = DumpDirectory / FileName;
					TArray<uint8> WrittenBytes;
					if (TestTrue("Dumped audio file should be readable", FFileHelper::LoadFileToArray(WrittenBytes, *FilePath)))
					{
						TestTrue("Dumped audio bytes should match the decoded input", WrittenBytes == Data);
					}
					IFileManager::Get().Delete(*FilePath);
				}
			}

			Settings->bDumpMediaToDisk = bSavedDumpMediaToDisk;
		});

		It("should sanitize a tool-controlled mime type so the file stays inside the dump directory", [this]()
		{
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bSavedDumpMediaToDisk = Settings->bDumpMediaToDisk;
			Settings->bDumpMediaToDisk = true;

			const FString DumpDirectory = FPaths::ProjectSavedDir() / TEXT("ModelContextProtocol");
			const FString SearchPattern = DumpDirectory / TEXT("image_*.bin");

			TArray<FString> FilesBefore;
			IFileManager::Get().FindFiles(FilesBefore, *SearchPattern, true, false);

			TArray<uint8> Data = { 0x00, 0x01, 0x02, 0x03 };
			MakeImageResult(TEXT("image/../../evil"), TArrayView<uint8>(Data));

			TArray<FString> FilesAfter;
			IFileManager::Get().FindFiles(FilesAfter, *SearchPattern, true, false);
			TestEqual("Traversal subtype should fall back to a .bin file inside the dump directory", FilesAfter.Num(), FilesBefore.Num() + 1);

			for (const FString& FileName : FilesAfter)
			{
				if (!FilesBefore.Contains(FileName))
				{
					IFileManager::Get().Delete(*(DumpDirectory / FileName));
				}
			}

			Settings->bDumpMediaToDisk = bSavedDumpMediaToDisk;
		});

		It("should not write a file when bDumpMediaToDisk is disabled", [this]()
		{
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bSavedDumpMediaToDisk = Settings->bDumpMediaToDisk;
			Settings->bDumpMediaToDisk = false;

			const FString DumpDirectory = FPaths::ProjectSavedDir() / TEXT("ModelContextProtocol");
			const FString SearchPattern = DumpDirectory / TEXT("image_*.png");

			TArray<FString> FilesBefore;
			IFileManager::Get().FindFiles(FilesBefore, *SearchPattern, true, false);

			TArray<uint8> Data = { 0x89, 0x50, 0x4E, 0x47 };
			MakeImageResult(TEXT("image/png"), TArrayView<uint8>(Data));

			TArray<FString> FilesAfter;
			IFileManager::Get().FindFiles(FilesAfter, *SearchPattern, true, false);

			TestEqual("Disabled dump should add no files", FilesAfter.Num(), FilesBefore.Num());

			Settings->bDumpMediaToDisk = bSavedDumpMediaToDisk;
		});
	});

	Describe("MakeResourceLinkResult / MakeResourceLinksResult", [this]()
	{
		It("should produce resource link content with URI and metadata", [this]()
		{
			FModelContextProtocolResourceDescriptor Descriptor(
				TEXT("file:///test_settings.json"),
				TOptional<FString>(TEXT("test_settings")),
				TOptional<FString>(TEXT("Test Settings")),
				TOptional<FString>(TEXT("A test settings file for resource link validation")),
				TOptional<FString>(TEXT("application/json")));
			FModelContextProtocolToolResult Result = MakeResourceLinkResult(Descriptor);
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			if (!TestEqual("Should have 1 element", ContentArray->Num(), 1)) { return; }
			const TSharedPtr<FJsonObject>* ContentObject;
			if (!TestTrue("Element should be object", (*ContentArray)[0]->TryGetObject(ContentObject))) { return; }
			FString Type;
			TestTrue("Should have type", (*ContentObject)->TryGetStringField(TEXT("type"), Type));
			TestEqual("Type should be resource_link", Type, TEXT("resource_link"));
		});

		It("should produce multiple resource links with varied descriptors", [this]()
		{
			TArray<FModelContextProtocolResourceDescriptor> Descriptors;
			Descriptors.Emplace(TEXT("file:///test_changelog.md"), TOptional<FString>(TEXT("test_changelog")), TOptional<FString>(TEXT("Test Changelog")), TOptional<FString>(TEXT("A test changelog for resource link validation")), TOptional<FString>(TEXT("text/markdown")));
			Descriptors.Emplace(TEXT("file:///test_metrics.csv"), TOptional<FString>(TEXT("test_metrics")), TOptional<FString>(TEXT("Test Metrics Export")), TOptional<FString>(TEXT("A test metrics dataset for resource link validation")), TOptional<FString>(TEXT("text/csv")));
			Descriptors.Emplace(TEXT("file:///test_icon.png"));
			FModelContextProtocolToolResult Result = MakeResourceLinksResult(Descriptors);
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			TestEqual("Should have 3 elements", ContentArray->Num(), 3);
		});

		It("should handle empty descriptor array", [this]()
		{
			TArray<FModelContextProtocolResourceDescriptor> Descriptors;
			FModelContextProtocolToolResult Result = MakeResourceLinksResult(Descriptors);
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			TestEqual("Should have 0 elements", ContentArray->Num(), 0);
		});
	});

	Describe("ResourceLinkAnnotations", [this]()
	{
		struct FAudienceCase
		{
			const TCHAR* Name;
			EModelContextProtocolAudience Value;
		};
		const FAudienceCase Audiences[] = {
			{TEXT("none"), EModelContextProtocolAudience::None},
			{TEXT("user"), EModelContextProtocolAudience::User},
			{TEXT("assistant"), EModelContextProtocolAudience::Assistant},
			{TEXT("all"), EModelContextProtocolAudience::All},
		};
		for (const bool bMultiple : {false, true})
		{
			for (const bool bExistingAnnotations : {false, true})
			{
				for (const FAudienceCase& Audience : Audiences)
				{
					It(FString::Printf(TEXT("%s %s existing annotations with %s audience"), bMultiple ? TEXT("multiple links") : TEXT("single link"), bExistingAnnotations ? TEXT("with") : TEXT("without"), Audience.Name), [this, bMultiple, bExistingAnnotations, Audience]()
					{
						TArray<FModelContextProtocolResourceDescriptor> Descriptors;
						TArray<TSharedPtr<FJsonObject>> OriginalAnnotations;
						for (int32 Index = 0; Index < (bMultiple ? 2 : 1); ++Index)
						{
							Descriptors.Emplace(FString::Printf(TEXT("test://annotated-resource/%d"), Index), FString::Printf(TEXT("resource-%d"), Index));
							if (bExistingAnnotations)
							{
								const TSharedRef<FJsonObject> Annotations = MakeShared<FJsonObject>();
								Annotations->SetNumberField(TEXT("priority"), Index == 0 ? 0.25 : 0.75);
								Annotations->SetStringField(TEXT("lastModified"), TEXT("2026-09-28T00:00:00Z"));
								Annotations->SetArrayField(TEXT("audience"), {MakeShared<FJsonValueString>(TEXT("user"))});
								const TSharedRef<FJsonObject> Custom = MakeShared<FJsonObject>();
								Custom->SetStringField(TEXT("value"), FString::Printf(TEXT("custom-%d"), Index));
								Annotations->SetObjectField(TEXT("com.example/custom"), Custom);
								Descriptors.Last().GetJsonObject()->SetObjectField(TEXT("annotations"), Annotations);
								OriginalAnnotations.Add(Annotations);
							}
						}
						const FModelContextProtocolToolResult Result = bMultiple ? MakeResourceLinksResult(Descriptors, Audience.Value) : MakeResourceLinkResult(Descriptors[0], Audience.Value);
						if (!TestTrue("The annotated result exists", Result.JsonObject.IsValid())) { return; }
						const TArray<TSharedPtr<FJsonValue>>* Contents = nullptr;
						if (!TestTrue("The annotated result has content", Result.JsonObject->TryGetArrayField(TEXT("content"), Contents))) { return; }
						if (Contents == nullptr) { return; }
						if (!TestEqual("Each descriptor produces one link", Contents->Num(), Descriptors.Num())) { return; }
						for (int32 Index = 0; Index < Contents->Num(); ++Index)
						{
							const TSharedPtr<FJsonObject> Link = (*Contents)[Index]->AsObject();
							if (!TestTrue("The generated link is an object", Link.IsValid())) { return; }
							TestEqual("The generated content is a resource link", Link->GetStringField(TEXT("type")), FString(TEXT("resource_link")));
							TestEqual("The link retains its URI", Link->GetStringField(TEXT("uri")), Descriptors[Index].GetUri());
							TestEqual("The link retains its name", Link->GetStringField(TEXT("name")), FString::Printf(TEXT("resource-%d"), Index));
							TestFalse("The helper does not add type to the descriptor", Descriptors[Index].GetJsonObject()->HasField(TEXT("type")));
							const bool bExpectedAnnotations = bExistingAnnotations || Audience.Value != EModelContextProtocolAudience::None;
							TestEqual("Annotations remain absent when not supplied or requested", Link->HasField(TEXT("annotations")), bExpectedAnnotations);
							if (!bExpectedAnnotations) { continue; }
							const TSharedPtr<FJsonObject>* Annotations = nullptr;
							if (!TestTrue("The generated annotations are an object", Link->TryGetObjectField(TEXT("annotations"), Annotations))) { return; }
							if (Annotations == nullptr || !Annotations->IsValid()) { return; }
							TArray<FString> ExpectedAudiences;
							if (EnumHasAnyFlags(Audience.Value, EModelContextProtocolAudience::User) || (bExistingAnnotations && Audience.Value == EModelContextProtocolAudience::None))
							{
								ExpectedAudiences.Add(TEXT("user"));
							}
							if (EnumHasAnyFlags(Audience.Value, EModelContextProtocolAudience::Assistant))
							{
								ExpectedAudiences.Add(TEXT("assistant"));
							}
							TArray<FString> ActualAudiences;
							TestTrue("The generated audience is a string array", (*Annotations)->TryGetStringArrayField(TEXT("audience"), ActualAudiences));
							TestTrue("The requested audience replaces only audience values", ActualAudiences == ExpectedAudiences);
							if (bExistingAnnotations)
							{
								double Priority = 0.0;
								TestTrue("Existing priority survives audience assignment", (*Annotations)->TryGetNumberField(TEXT("priority"), Priority));
								TestEqual("The link retains its priority", Priority, Index == 0 ? 0.25 : 0.75);
								FString LastModified;
								TestTrue("Existing lastModified survives audience assignment", (*Annotations)->TryGetStringField(TEXT("lastModified"), LastModified));
								TestEqual("The link retains lastModified", LastModified, FString(TEXT("2026-09-28T00:00:00Z")));
								const TSharedPtr<FJsonObject>* Custom = nullptr;
								if (!TestTrue("Existing custom annotations survive audience assignment", (*Annotations)->TryGetObjectField(TEXT("com.example/custom"), Custom))) { return; }
								if (Custom == nullptr || !Custom->IsValid()) { return; }
								TestEqual("The link retains nested annotation data", (*Custom)->GetStringField(TEXT("value")), FString::Printf(TEXT("custom-%d"), Index));
								TestTrue("Output annotations do not share the producer object", *Annotations != OriginalAnnotations[Index]);
								(*Annotations)->SetNumberField(TEXT("priority"), 1.0);
								(*Custom)->SetStringField(TEXT("value"), TEXT("changed-output"));
								TestEqual("Output changes do not change producer priority", OriginalAnnotations[Index]->GetNumberField(TEXT("priority")), Index == 0 ? 0.25 : 0.75);
								TestEqual("Output changes do not change nested producer data", OriginalAnnotations[Index]->GetObjectField(TEXT("com.example/custom"))->GetStringField(TEXT("value")), FString::Printf(TEXT("custom-%d"), Index));
								TArray<FString> ProducerAudiences;
								TestTrue("The producer retains its audience array", OriginalAnnotations[Index]->TryGetStringArrayField(TEXT("audience"), ProducerAudiences));
								TestTrue("The producer audience remains unchanged", ProducerAudiences == TArray<FString>({TEXT("user")}));
								TestEqual("The producer retains every annotation", OriginalAnnotations[Index]->Values.Num(), 4);
							}
							else
							{
								TestFalse("Audience generation does not annotate the producer", Descriptors[Index].GetJsonObject()->HasField(TEXT("annotations")));
								TestEqual("New annotations contain only audience", (*Annotations)->Values.Num(), 1);
							}
						}
					});
				}
			}
		}
	});


	Describe("MakeStructuredContentResult", [this]()
	{
		It("should produce structuredContent from TSharedPtr<FJsonValue> passthrough", [this]()
		{
			TSharedPtr<FJsonObject> InnerObject = MakeShared<FJsonObject>();
			InnerObject->SetStringField(TEXT("key"), TEXT("value"));
			TSharedPtr<FJsonValue> JsonValue = MakeShared<FJsonValueObject>(InnerObject);
			FModelContextProtocolToolResult Result = MakeStructuredContentResult(JsonValue);
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			TestTrue("Should have structuredContent field", Result.JsonObject->HasField(TEXT("structuredContent")));
		});

		It("should include text fallback in content array", [this]()
		{
			TSharedPtr<FJsonObject> InnerObject = MakeShared<FJsonObject>();
			InnerObject->SetStringField(TEXT("key"), TEXT("value"));
			TSharedPtr<FJsonValue> JsonValue = MakeShared<FJsonValueObject>(InnerObject);
			FModelContextProtocolToolResult Result = MakeStructuredContentResult(JsonValue);
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (!TestTrue("Should have content array", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray))) { return; }
			TestTrue("Content should not be empty", ContentArray->Num() > 0);
		});

		It("should produce structuredContent from UStruct pointer", [this]()
		{
			FModelContextProtocolClientInfo ClientInfo;
			ClientInfo.Name = TEXT("TestClient");
			ClientInfo.Title = TEXT("Test Client Application");
			ClientInfo.Version = TEXT("1.0.0");

			FModelContextProtocolToolResult Result = MakeStructuredContentResult(
				FModelContextProtocolClientInfo::StaticStruct(), &ClientInfo);
			if (!TestTrue("Result should have JSON", Result.JsonObject.IsValid())) { return; }
			TestTrue("Should have structuredContent field", Result.JsonObject->HasField(TEXT("structuredContent")));

			const TSharedPtr<FJsonObject>* StructuredContent;
			if (TestTrue("structuredContent should be object", Result.JsonObject->TryGetObjectField(TEXT("structuredContent"), StructuredContent)))
			{
				FString Name;
				bool bHasName = (*StructuredContent)->TryGetStringField(TEXT("Name"), Name) || (*StructuredContent)->TryGetStringField(TEXT("name"), Name);
				if (bHasName)
				{
					TestEqual("Struct Name should match", Name, TEXT("TestClient"));
				}
			}

			const TArray<TSharedPtr<FJsonValue>>* ContentArray;
			if (TestTrue("Should have content array", Result.JsonObject->TryGetArrayField(TEXT("content"), ContentArray)))
			{
				TestTrue("Content should not be empty", ContentArray->Num() > 0);
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
