// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "ObjectTools.h"
#include "SoundCueContainer.h"
#include "SoundCueDistanceCrossfade.h"
#include "SoundCueTemplate.h"
#include "SoundCueTemplateEditorSubsystem.h"

BEGIN_DEFINE_SPEC(
	FSoundCueTemplateEditorSubsystemSpec,
	TEXT("Audio.Editor.SoundCueTemplateEditorSubsystem"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	const TCHAR* TestFolder = TEXT("/Game/SoundCueTemplateEditorSubsystemSpec");
	const FName PermissionOwner = TEXT("SoundCueTemplateEditorSubsystemSpec");

	USoundCueTemplateEditorSubsystem* Subsystem = nullptr;
	TArray<TWeakObjectPtr<USoundCueTemplate>> Created;

	static IAssetTools& GetAssetTools()
	{
		return FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	}

	static FString MakeAssetName()
	{
		return FString::Printf(TEXT("SCT_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
	}

	USoundCueTemplate* NewContainer(const FString& AssetName)
	{
		USoundCueTemplate* Template = Subsystem->CreateSoundCueTemplate(TestFolder, AssetName, USoundCueContainer::StaticClass());
		Created.Add(Template);
		return Template;
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		const FString Raised = Capture.GetCapturedMessage();
		TestTrue(FString::Printf(TEXT("'%s' contains '%s'"), *Raised, *Expected), Raised.Contains(Expected));
	}

END_DEFINE_SPEC(FSoundCueTemplateEditorSubsystemSpec)

void FSoundCueTemplateEditorSubsystemSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<USoundCueTemplateEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		GetAssetTools().GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
		GetAssetTools().GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset)->UnregisterOwner(PermissionOwner);

		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundCueTemplate>& Template : Created)
		{
			if (Template.IsValid())
			{
				ToDelete.Add(Template.Get());
			}
		}
		ObjectTools::DeleteObjectsUnchecked(ToDelete);
		Created.Reset();
	});

	Describe(TEXT("GetSoundCueTemplateClasses"), [this]()
	{
		It(TEXT("lists creatable template classes only"), [this]()
		{
			const TArray<UClass*> TemplateClasses = Subsystem->GetSoundCueTemplateClasses();
			TestTrue(TEXT("Container"), TemplateClasses.Contains(USoundCueContainer::StaticClass()));
			TestTrue(TEXT("Distance Crossfade"), TemplateClasses.Contains(USoundCueDistanceCrossfade::StaticClass()));
			TestFalse(TEXT("Abstract base class"), TemplateClasses.Contains(USoundCueTemplate::StaticClass()));
		});
	});

	Describe(TEXT("CreateSoundCueTemplate"), [this]()
	{
		It(TEXT("creates a template of the requested class"), [this]()
		{
			TestNotNull(TEXT("Container"), Cast<USoundCueContainer>(NewContainer(MakeAssetName())));
		});

		It(TEXT("rejects an existing asset"), [this]()
		{
			const FString AssetName = MakeAssetName();
			NewContainer(AssetName);
			ExpectRaise(TEXT("already exists"), [this, AssetName]() { Subsystem->CreateSoundCueTemplate(TestFolder, AssetName, USoundCueContainer::StaticClass()); });
		});

		It(TEXT("rejects an abstract or null class"), [this]()
		{
			AddExpectedMessagePlain(TEXT("not a creatable Sound Cue Template class"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			for (UClass* TemplateClass : { USoundCueTemplate::StaticClass(), static_cast<UClass*>(nullptr) })
			{
				FScopedScriptExceptionCapture Capture;
				FScopedScriptExceptionCapture::CallWithinScriptContext([this, TemplateClass]() { Subsystem->CreateSoundCueTemplate(TestFolder, MakeAssetName(), TemplateClass); });
				TestTrue(*GetNameSafe(TemplateClass), Capture.GetCapturedMessage().Contains(TEXT("not a creatable Sound Cue Template class")));
			}
		});

		It(TEXT("rejects an invalid path or empty name"), [this]()
		{
			ExpectRaise(TEXT("not a valid asset path"), [this]() { Subsystem->CreateSoundCueTemplate(TEXT("NotAPath"), MakeAssetName(), USoundCueContainer::StaticClass()); });
			ExpectRaise(TEXT("must not be empty"), [this]() { Subsystem->CreateSoundCueTemplate(TestFolder, FString(), USoundCueContainer::StaticClass()); });
		});

		It(TEXT("rejects a template type the project does not allow, and does not list it"), [this]()
		{
			GetAssetTools().GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset)->AddDenyListItem(PermissionOwner, USoundCueContainer::StaticClass()->GetClassPathName().ToString());
			TestFalse(TEXT("Disallowed class listed"), Subsystem->GetSoundCueTemplateClasses().Contains(USoundCueContainer::StaticClass()));
			TestTrue(TEXT("Allowed class listed"), Subsystem->GetSoundCueTemplateClasses().Contains(USoundCueDistanceCrossfade::StaticClass()));

			USoundCueTemplate* Template = nullptr;
			ExpectRaise(TEXT("does not allow creating SoundCueContainer assets"), [this, &Template]() { Template = Subsystem->CreateSoundCueTemplate(TestFolder, MakeAssetName(), USoundCueContainer::StaticClass()); });
			TestNull(TEXT("Created template"), Template);
		});

		It(TEXT("rejects a folder that is not writable"), [this]()
		{
			GetAssetTools().GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, TestFolder);
			USoundCueTemplate* Template = nullptr;
			ExpectRaise(TEXT("cannot create assets in"), [this, &Template]() { Template = Subsystem->CreateSoundCueTemplate(TestFolder, MakeAssetName(), USoundCueContainer::StaticClass()); });
			TestNull(TEXT("Created template"), Template);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
