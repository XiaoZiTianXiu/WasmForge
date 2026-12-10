// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UnrealCanvasDragImports.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDragImportsUniqueSourceTest,
	"UnrealCanvas.DragImports.UniqueSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDragImportsUniqueSourceTest::RunTest(const FString& Parameters)
{
	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("UnrealCanvasDragImports"), Id));
	const FString Folder = FString::Printf(TEXT("/Temp/DragImportsTest_%s"), *Id);

	const FString File = Dir / TEXT("Cube.png");
	auto Read = [](const FString& Path)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *Path);
		return Text;
	};
	FFileHelper::SaveStringToFile(TEXT("dragged"), *File);
	FFileHelper::SaveStringToFile(TEXT("dragged credentials"), *(Dir / TEXT("Cube.c2pa")));

	TestEqual(TEXT("A name Folder does not have yet is imported as it is"), FUnrealCanvasDragImports::MakeUniqueSource(File, Folder), File);

	// Cube is taken in Folder; beside the file, the user's own Cube_2.png and a Cube_3 sidecar with no file.
	UPackage* Taken = CreatePackage(*(Folder / TEXT("Cube")));
	FFileHelper::SaveStringToFile(TEXT("the user's"), *(Dir / TEXT("Cube_2.png")));
	FFileHelper::SaveStringToFile(TEXT("stray credentials"), *(Dir / TEXT("Cube_3.c2pa")));

	const FString Copy = FUnrealCanvasDragImports::MakeUniqueSource(File, Folder);
	TestEqual(TEXT("The copy takes the first name free both in Folder and on disk"), Copy, Dir / TEXT("Cube_4.png"));
	TestEqual(TEXT("The copy holds the dragged file"), Read(Copy), FString(TEXT("dragged")));
	TestEqual(TEXT("The copy's sidecar is the dragged file's"), Read(Dir / TEXT("Cube_4.c2pa")), FString(TEXT("dragged credentials")));
	TestEqual(TEXT("The user's file beside it is left as it was"), Read(Dir / TEXT("Cube_2.png")), FString(TEXT("the user's")));
	TestEqual(TEXT("A sidecar already there is left as it was"), Read(Dir / TEXT("Cube_3.c2pa")), FString(TEXT("stray credentials")));

	Taken->MarkAsGarbage();
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
