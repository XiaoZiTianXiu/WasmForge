// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "Dom/JsonValue.h"
#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPunchViewExtensions,
	"UnrealCanvas.HolePunch.ViewExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasPunchViewExtensions::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UUnrealCanvasHolePunchBinding> Binding(NewObject<UUnrealCanvasHolePunchBinding>());
	TArray<TSharedPtr<FJsonValue>> Values;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Binding->GetViewExtensions());
	if (!TestTrue(TEXT("The answer is a JSON array"), FJsonSerializer::Deserialize(Reader, Values)))
	{
		return false;
	}

	TArray<FString> Entries;
	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		Entries.Add(Value->AsString());
	}
	TestTrue(TEXT("Meshes convert from GLB"), Entries.Contains(TEXT("mesh.glb")));
	TestTrue(TEXT("Meshes convert from FBX"), Entries.Contains(TEXT("mesh.fbx")));

	// The page punches exactly what the cache would import, so each entry names a kind and one of its extensions.
	for (const FString& Entry : Entries)
	{
		FString Kind;
		FString Extension;
		const FUnrealCanvasConversionKindDesc* Desc = Entry.Split(TEXT("."), &Kind, &Extension)
			? UUnrealCanvasAssetConversionCache::FindConversionKind(Kind)
			: nullptr;
		TestTrue(FString::Printf(TEXT("%s names a conversion kind's extension"), *Entry),
			Desc != nullptr && Desc->Extensions.Contains(Extension));
	}
	return true;
}

#endif // WITH_AUTOMATION_TESTS
