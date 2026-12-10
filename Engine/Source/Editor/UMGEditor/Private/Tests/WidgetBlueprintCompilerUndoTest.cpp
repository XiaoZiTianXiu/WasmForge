// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/WidgetAnimation.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Editor.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "WidgetBlueprint.h"

#define LOCTEXT_NAMESPACE "WidgetBlueprintCompilerUndoTest"

// The generated class is not transacted, so a compile that runs inside a transaction must not record the
// animation copies it creates: undoing would mark them as garbage while the class still references them,
// and saving would then write null entries that crash the next compile-on-load in PurgeClass.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWidgetBlueprintCompilerUndoTest,
		"Editor.UMG.WidgetBlueprintCompiler.GeneratedAnimationsSurviveUndo",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWidgetBlueprintCompilerUndoTest::RunTest(const FString& Parameters)
{
	UTEST_NOT_NULL(TEXT("GEditor"), GEditor);

	// A unique name avoids colliding with the Blueprint of a previous run, which may not have been collected yet.
	const FName BlueprintName = MakeUniqueObjectName(GetTransientPackage(), UWidgetBlueprint::StaticClass(), TEXT("WidgetBlueprintCompilerUndoTest"));
	UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UUserWidget::StaticClass(),
		GetTransientPackage(),
		BlueprintName,
		BPTYPE_Normal,
		UWidgetBlueprint::StaticClass(),
		UWidgetBlueprintGeneratedClass::StaticClass()));
	UTEST_NOT_NULL(TEXT("Widget Blueprint created"), WidgetBlueprint);
	WidgetBlueprint->ClearFlags(RF_Standalone);

	// Same flags as an animation created in the Designer, so the compiled copy has the flags it would inherit in production.
	UWidgetAnimation* Animation = NewObject<UWidgetAnimation>(WidgetBlueprint, TEXT("TestAnim"), RF_Transactional);
	Animation->MovieScene = NewObject<UMovieScene>(Animation, TEXT("TestAnim"), RF_Transactional);
	WidgetBlueprint->Animations.Add(Animation);
	WidgetBlueprint->OnVariableAdded(Animation->GetFName());

	FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);

	UWidgetBlueprintGeneratedClass* GeneratedClass = Cast<UWidgetBlueprintGeneratedClass>(WidgetBlueprint->GeneratedClass);
	UTEST_NOT_NULL(TEXT("Generated class exists"), GeneratedClass);
	UTEST_EQUAL(TEXT("Generated class has one animation"), GeneratedClass->Animations.Num(), 1);

	{
		FScopedTransaction Transaction(LOCTEXT("CompileInsideTransaction", "Compile Inside Transaction"));
		WidgetBlueprint->Modify();
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
	}

	UTEST_EQUAL(TEXT("Generated class has one animation after the transacted compile"), GeneratedClass->Animations.Num(), 1);
	UWidgetAnimation* CompiledAnimation = GeneratedClass->Animations[0];
	UTEST_TRUE(TEXT("Compiled animation is valid before undo"), IsValid(CompiledAnimation));

	UTEST_TRUE(TEXT("Undo succeeded"), GEditor->UndoTransaction(false));

	UTEST_TRUE(TEXT("Compiled animation is still valid after undo"), IsValid(CompiledAnimation));
	UTEST_TRUE(TEXT("Compiled movie scene is still valid after undo"), IsValid(CompiledAnimation->GetMovieScene()));
	UTEST_FALSE(TEXT("Compiled animation is not transactional"), CompiledAnimation->HasAnyFlags(RF_Transactional));

	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_DEV_AUTOMATION_TESTS
