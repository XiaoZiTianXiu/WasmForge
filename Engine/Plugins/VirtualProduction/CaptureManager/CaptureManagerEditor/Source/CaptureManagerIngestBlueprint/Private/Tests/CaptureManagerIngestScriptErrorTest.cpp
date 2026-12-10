// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerIngestBlueprintLibrary.h"

#include "Blueprint/BlueprintExceptionInfo.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/Script.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::CaptureManager::IngestScriptErrorTest
{

/**
 * Calls a library function the way Python and MCP do (through reflection, so a script frame exists) and returns
 * the message of the script error it raised, or an empty string if it raised none.
 */
template<typename SetArgumentsType, typename ReadResultType>
static FString CallAndCaptureScriptError(FName InFunctionName, SetArgumentsType&& InSetArguments, ReadResultType&& InReadResult)
{
	UClass* Class = UCaptureManagerIngestBlueprintLibrary::StaticClass();
	UFunction* Function = Class->FindFunctionByName(InFunctionName);
	check(Function);

	uint8* Parameters = static_cast<uint8*>(FMemory_Alloca_Aligned(Function->ParmsSize, Function->GetMinAlignment()));
	Function->InitializeStruct(Parameters);

	FString RaisedError;
	const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
		[&RaisedError](const UObject*, const FFrame&, const FBlueprintExceptionInfo& InInfo)
		{
			RaisedError = InInfo.GetDescription().ToString();
		});

	InSetArguments(*Function, Parameters);
	Class->GetDefaultObject()->ProcessEvent(Function, Parameters);
	InReadResult(*Function, Parameters);

	FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
	Function->DestroyStruct(Parameters);
	return RaisedError;
}

static void SetString(const UFunction& InFunction, uint8* InParameters, const TCHAR* InName, const FString& InValue)
{
	CastFieldChecked<FStrProperty>(InFunction.FindPropertyByName(InName))->SetPropertyValue_InContainer(InParameters, InValue);
}

}

using namespace UE::CaptureManager::IngestScriptErrorTest;

static constexpr EAutomationTestFlags IngestScriptErrorTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerScanForTakesScriptErrorTest,
	"CaptureManager.Scripting.Ingest.ScriptErrors.ScanForTakesRejectsMissingDirectory", IngestScriptErrorTestFlags)
bool FCaptureManagerScanForTakesScriptErrorTest::RunTest(const FString& Parameters)
{
	// The script exception is also logged as a LogScript warning.
	AddExpectedMessage(TEXT("[InvalidArgument]"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1, /*IsRegex*/ false);

	auto ScanFolder = [](const FString& InFolder, int32& OutTotalFound)
	{
		return CallAndCaptureScriptError(GET_FUNCTION_NAME_CHECKED(UCaptureManagerIngestBlueprintLibrary, ScanForTakes),
			[&InFolder](const UFunction& InFunction, uint8* InParameters)
			{
				SetString(InFunction, InParameters, TEXT("SearchDirectory"), InFolder);
			},
			[&OutTotalFound](const UFunction& InFunction, uint8* InParameters)
			{
				const FCaptureManagerScanForTakesResult* Result = InFunction.GetReturnProperty()->ContainerPtrToValuePtr<FCaptureManagerScanForTakesResult>(InParameters);
				OutTotalFound = Result->TotalFound;
			});
	};

	int32 TotalFound = INDEX_NONE;

	const FString Missing = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CaptureManagerScanForTakesTest") / TEXT("DoesNotExist"));
	TestTrue(TEXT("Missing directory raises [InvalidArgument]"), ScanFolder(Missing, TotalFound).StartsWith(TEXT("[InvalidArgument] ")));
	TestTrue(TEXT("Relative directory raises [InvalidArgument]"), ScanFolder(TEXT("Footage/Shoot"), TotalFound).StartsWith(TEXT("[InvalidArgument] ")));

	const FString Empty = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CaptureManagerScanForTakesTest") / TEXT("Empty"));
	IFileManager::Get().MakeDirectory(*Empty, true);
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Empty), false, true); };

	TestTrue(TEXT("An existing folder without takes raises nothing"), ScanFolder(Empty, TotalFound).IsEmpty());
	TestEqual(TEXT("An existing folder without takes has no entries"), TotalFound, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestCalibrationFileScriptErrorTest,
	"CaptureManager.Scripting.Ingest.ScriptErrors.IngestCalibrationFileRaisesOnFailure", IngestScriptErrorTestFlags)
bool FCaptureManagerIngestCalibrationFileScriptErrorTest::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("[IngestFailed]"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1, /*IsRegex*/ false);

	FSoftObjectPath Returned(TEXT("/Game/Placeholder.Placeholder"));
	const FString Missing = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CaptureManagerIngestCalibrationTest") / TEXT("missing_calib.json"));

	const FString Raised = CallAndCaptureScriptError(GET_FUNCTION_NAME_CHECKED(UCaptureManagerIngestBlueprintLibrary, IngestCalibrationFile),
		[&Missing](const UFunction& InFunction, uint8* InParameters)
		{
			SetString(InFunction, InParameters, TEXT("CalibrationFilePath"), Missing);
			SetString(InFunction, InParameters, TEXT("CalibrationName"), TEXT("CalibrationScriptErrorTest"));
		},
		[&Returned](const UFunction& InFunction, uint8* InParameters)
		{
			Returned = *InFunction.GetReturnProperty()->ContainerPtrToValuePtr<FSoftObjectPath>(InParameters);
		});

	TestTrue(FString::Printf(TEXT("Missing file raises [IngestFailed], got '%s'"), *Raised), Raised.StartsWith(TEXT("[IngestFailed] ")));
	TestTrue(TEXT("No asset path is returned"), Returned.IsNull());
	return true;
}

#endif
