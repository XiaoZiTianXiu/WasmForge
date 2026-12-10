// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "CQTest.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "EditorWorldUtils.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "LandscapeEdMode.h"
#include "LandscapeEdit.h"
#include "LandscapeEditLayer.h"
#include "LandscapeEditorDetailCustomization_NewLandscape.h"
#include "LandscapeEditorObject.h"
#include "LandscapeEditorSubsystem.h"
#include "LandscapeInfo.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeProxy.h"
#include "LandscapeSettings.h"
#include "LandscapeTiledImage.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionLandscapeLayerWeight.h"
#include "Math/Box.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ScopedTransaction.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include <limits>

// The tests call the experimental API directly.
PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS

TEST_CLASS_WITH_FLAGS(LandscapeEditorSubsystem, "Editor.Landscape.Scripting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
{
	TUniquePtr<FScopedEditorWorld> ScopedEditorWorld;
	ULandscapeEditorSubsystem* Subsystem = nullptr;
	ALandscape* Landscape = nullptr;

	/**
	 * Every function that takes a landscape, labelled with its compiler-checked name and bound to default arguments so the
	 * AllFunctions_ tests can call each one with any landscape. Each validates the landscape before reading any other
	 * argument, so the defaults only need to be well-formed.
	 */
	TArray<TPair<const TCHAR*, TFunction<void(ALandscape*)>>> GetAllLandscapeFunctionsWithDefaultParams() const
	{
		ULandscapeEditorSubsystem* S = Subsystem;
		const FName EditLayerName = TEXT("Layer");
		const FName PaintLayerName = TEXT("Grass");
		const FString FilePath = TestFilePath(TEXT("Default.png"));
		return {
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, DeleteLandscape), [S](ALandscape* L) { S->DeleteLandscape(L); } },
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, GetLandscapeResolution), [S](ALandscape* L) { S->GetLandscapeResolution(L); } },
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, ExportHeightmapToFile), [S, EditLayerName, FilePath](ALandscape* L) { S->ExportHeightmapToFile(L, EditLayerName, FilePath, true); } },
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, ExportWeightmapToFile), [S, EditLayerName, PaintLayerName, FilePath](ALandscape* L) { S->ExportWeightmapToFile(L, EditLayerName, PaintLayerName, FilePath, true); } },
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, GetHeightmapData), [S, EditLayerName](ALandscape* L) { S->GetHeightmapData(L, EditLayerName); } },
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, SetHeightmapData), [S, EditLayerName](ALandscape* L) { S->SetHeightmapData(L, EditLayerName, TArray<double>()); } },
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, GetWeightmapData), [S, EditLayerName, PaintLayerName](ALandscape* L) { S->GetWeightmapData(L, EditLayerName, PaintLayerName); } },
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, SetWeightmapData), [S, EditLayerName, PaintLayerName](ALandscape* L) { S->SetWeightmapData(L, EditLayerName, PaintLayerName, TArray<float>()); } },
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, ImportHeightmapFromFile), [S, EditLayerName, FilePath](ALandscape* L) { S->ImportHeightmapFromFile(L, EditLayerName, FilePath, false, false); } },
			{ GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, ImportWeightmapFromFile), [S, EditLayerName, PaintLayerName, FilePath](ALandscape* L) { S->ImportWeightmapFromFile(L, EditLayerName, PaintLayerName, FilePath, false, false); } },
		};
	}

	/** Every function that takes no landscape, for the reflection check. */
	static TArray<const TCHAR*> GetAllNonLandscapeFunctionNames()
	{
		return {
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, GetLandscapes),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, CreateLandscape),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, RetrieveTargetLayerNamesFromMaterial),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, CreateTargetLayerInfo),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditorSubsystem, GetTargetLayerInfoDefaultFolder),
		};
	}

	/** Names of every function in GetAllLandscapeFunctionsWithDefaultParams(), for checks that don't call them. */
	TArray<const TCHAR*> GetAllLandscapeFunctionNames() const
	{
		TArray<const TCHAR*> FunctionNames;
		for (const TPair<const TCHAR*, TFunction<void(ALandscape*)>>& Function : GetAllLandscapeFunctionsWithDefaultParams())
		{
			FunctionNames.Add(Function.Key);
		}
		return FunctionNames;
	}

	BEFORE_EACH()
	{
		FWorldInitializationValues InitializationValues;
		InitializationValues.CreateWorldPartition(false);
		InitializationValues.EnableWorldPartitionStreaming(false);
		ScopedEditorWorld = FAutomationEditorCommonUtils::CreateScopedEditorWorld(TEXT("Basic"), InitializationValues);
		ASSERT_THAT(IsNotNull(ScopedEditorWorld.Get()));
		ASSERT_THAT(IsNotNull(ScopedEditorWorld->GetWorld()));

		Subsystem = GEditor->GetEditorSubsystem<ULandscapeEditorSubsystem>();
		ASSERT_THAT(IsNotNull(Subsystem));
		ASSERT_THAT(IsTrue(GetDefault<ULandscapeSettings>()->MaxNumberOfLayers >= 5,
			TEXT("These tests need Landscape project setting MaxNumberOfLayers >= 5.")));

		Landscape = CreateLandscape();
		ASSERT_THAT(IsNotNull(Landscape, TEXT("Failed to create the test landscape.")));
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer") }), TEXT("A new landscape should have one edit layer named Layer.")));

		// Undo in these tests must never reach transactions from landscape creation or an earlier test.
		GEditor->ResetTransaction(INVTEXT("LandscapeEditorSubsystem test"));
	}

	AFTER_EACH()
	{
		ON_SCOPE_EXIT
		{
			Landscape = nullptr;
			ScopedEditorWorld.Reset();
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			IFileManager::Get().DeleteDirectory(*FPaths::GetPath(TestFilePath(TEXT("Default.png"))), /*RequireExists = */false, /*Tree = */true);
		};
		GEditor->ResetTransaction(INVTEXT("LandscapeEditorSubsystem test"));
		GLevelEditorModeTools().ActivateMode(FBuiltinEditorModes::EM_Default);
	}

	TEST_METHOD(GetLandscapes_ReturnsLandscapesInEditorWorld)
	{
		TArray<ALandscape*> Landscapes;
		ExpectNotRaised([this, &Landscapes] { Landscapes = Subsystem->GetLandscapes(); });
		ASSERT_THAT(IsTrue(Landscapes == TArray<ALandscape*>({ Landscape })));
	}

	TEST_METHOD(AllFunctions_AreReflectedForPython)
	{
		// The other tests call the C++ functions directly, so this is what notices a dropped UFUNCTION, a lost
		// PythonCallable tag or a renamed Landscape parameter (the Python keyword argument).
		const auto FindPythonCallable = [this](const TCHAR* FunctionName) -> const UFunction*
		{
			const UFunction* Function = ULandscapeEditorSubsystem::StaticClass()->FindFunctionByName(FunctionName);
			if (!Assert.IsNotNull(Function, FString::Printf(TEXT("%s is not a UFUNCTION."), FunctionName)))
			{
				return nullptr;
			}
			if (!Assert.IsTrue(Function->HasMetaData(TEXT("PythonCallable")), FString::Printf(TEXT("%s is not tagged PythonCallable."), FunctionName))
				|| !Assert.IsFalse(Function->HasAnyFunctionFlags(FUNC_BlueprintCallable),
					FString::Printf(TEXT("%s must not be BlueprintCallable."), FunctionName)))
			{
				return nullptr;
			}
			return Function;
		};

		for (const TCHAR* FunctionName : GetAllNonLandscapeFunctionNames())
		{
			FindPythonCallable(FunctionName);
		}

		for (const TCHAR* FunctionName : GetAllLandscapeFunctionNames())
		{
			if (const UFunction* Function = FindPythonCallable(FunctionName))
			{
				const FObjectProperty* LandscapeParam = CastField<FObjectProperty>(Function->FindPropertyByName(TEXT("Landscape")));
				if (LandscapeParam == nullptr || LandscapeParam->PropertyClass != ALandscape::StaticClass())
				{
					Assert.Fail(FString::Printf(TEXT("%s has no ALandscape* parameter named Landscape."), FunctionName));
				}
			}
		}
	}

	TEST_METHOD(AllFunctions_RaiseForNoneLandscape)
	{
		for (const TPair<const TCHAR*, TFunction<void(ALandscape*)>>& Function : GetAllLandscapeFunctionsWithDefaultParams())
		{
			const FString RaisedError = Capture([&Function] { Function.Value(nullptr); });
			if (!RaisedError.StartsWith(TEXT("landscape is None")))
			{
				Assert.Fail(FString::Printf(TEXT("%s: Python adds the class name, so the message itself must not carry a prefix. Got \"%s\"."),
					Function.Key, *RaisedError));
			}
		}
	}

	TEST_METHOD(AllFunctions_LogErrorWithoutScriptFrame)
	{
		// Without a script frame RaiseScriptError reports nothing, so a C++ caller gets the error in the log instead.
		const TArray<TPair<const TCHAR*, TFunction<void(ALandscape*)>>> Functions = GetAllLandscapeFunctionsWithDefaultParams();
		Assert.ExpectError(TEXT("landscape is None or has been destroyed."), Functions.Num());
		for (const TPair<const TCHAR*, TFunction<void(ALandscape*)>>& Function : Functions)
		{
			Function.Value(nullptr);
		}
	}

	TEST_METHOD(AllFunctions_RaiseForDestroyedLandscape)
	{
		ALandscape* DestroyedLandscape = Landscape;
		ASSERT_THAT(IsTrue(ScopedEditorWorld->GetWorld()->EditorDestroyActor(DestroyedLandscape, true)));
		Landscape = nullptr;

		for (const TPair<const TCHAR*, TFunction<void(ALandscape*)>>& Function : GetAllLandscapeFunctionsWithDefaultParams())
		{
			ExpectRaised([&Function, DestroyedLandscape] { Function.Value(DestroyedLandscape); },
				TEXT("landscape is None or has been destroyed"), Function.Key);
		}
	}

	TEST_METHOD(AllFunctions_RaiseForNonEditorWorld)
	{
		UWorld* PreviewWorld = UWorld::CreateWorld(EWorldType::EditorPreview, false);
		ASSERT_THAT(IsNotNull(PreviewWorld));
		ON_SCOPE_EXIT
		{
			PreviewWorld->DestroyWorld(false);
		};

		ALandscape* PreviewLandscape = PreviewWorld->SpawnActor<ALandscape>();
		ASSERT_THAT(IsNotNull(PreviewLandscape));

		for (const TPair<const TCHAR*, TFunction<void(ALandscape*)>>& Function : GetAllLandscapeFunctionsWithDefaultParams())
		{
			ExpectRaised([&Function, PreviewLandscape] { Function.Value(PreviewLandscape); }, TEXT("is not in the editor world"), Function.Key);
		}
	}

	TEST_METHOD(AllFunctions_RaiseForUninitializedLandscape)
	{
		ALandscape* EmptyLandscape = ScopedEditorWorld->GetWorld()->SpawnActor<ALandscape>();
		ASSERT_THAT(IsNotNull(EmptyLandscape));
		ASSERT_THAT(IsTrue(EmptyLandscape->GetEditLayersConst().IsEmpty()));

		for (const TPair<const TCHAR*, TFunction<void(ALandscape*)>>& Function : GetAllLandscapeFunctionsWithDefaultParams())
		{
			ExpectRaised([&Function, EmptyLandscape] { Function.Value(EmptyLandscape); }, TEXT("has no edit layers"), Function.Key);
		}
		ASSERT_THAT(IsTrue(EmptyLandscape->GetEditLayersConst().IsEmpty()));
	}

	TEST_METHOD(CreateEditLayer_AddsEditLayerOnTop)
	{
		const int32 InitialQueueLength = GEditor->Trans->GetQueueLength();
		ULandscapeEditLayerBase* Created = CreateEditLayer(TEXT("Top"), nullptr, INDEX_NONE);
		ASSERT_THAT(IsNotNull(Created));
		ASSERT_THAT(IsTrue(Created->GetLayerName() == TEXT("Top")));
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer"), TEXT("Top") })));
		ASSERT_THAT(IsTrue(Created->GetClass() == ULandscapeEditLayer::StaticClass(), TEXT("A None class should create a standard edit layer.")));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Layer"), TEXT("Creating an edit layer must keep the same edit layer active.")));
		ASSERT_THAT(AreEqual(InitialQueueLength, GEditor->Trans->GetQueueLength(), TEXT("The script functions record into the caller's transaction and open none.")));
	}

	TEST_METHOD(CreateEditLayer_IsUndoable)
	{
		{
			const FScopedTransaction Transaction(INVTEXT("Create edit layer"));
			CreateEditLayer(TEXT("Top"), nullptr, INDEX_NONE);
		}
		GEditor->UndoTransaction();
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer") }), TEXT("Undo should remove the created edit layer.")));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Layer")));
	}

	TEST_METHOD(CreateEditLayer_InsertsAtIndexKeepingActiveEditLayerWithLandscapeModeClosed)
	{
		ASSERT_THAT(IsTrue(CloseLandscapeMode()));
		CreateEditLayer(TEXT("Bottom"), nullptr, 0);
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Bottom"), TEXT("Layer") })));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Layer"),
			TEXT("Inserting below the active edit layer must keep the same edit layer active.")));
	}

	TEST_METHOD(CreateEditLayer_NoneNameGeneratesUniqueName)
	{
		ULandscapeEditLayerBase* Created = CreateEditLayer(NAME_None, nullptr, INDEX_NONE);
		ASSERT_THAT(IsNotNull(Created));
		ASSERT_THAT(IsTrue(Created->GetLayerName() == TEXT("Layer1") && GetEditLayerNames().Last() == Created->GetLayerName(),
			TEXT("NAME_None generates a name that no other edit layer has.")));

		// The generated name does not depend on the class
		Created = CreateEditLayer(NAME_None, ULandscapeEditLayerSplines::StaticClass(), INDEX_NONE);
		ASSERT_THAT(IsNotNull(Created));
		ASSERT_THAT(IsTrue(Created->GetLayerName() == TEXT("Layer2")));
		ASSERT_THAT(IsTrue(Created->GetClass() == ULandscapeEditLayerSplines::StaticClass()));
	}

	TEST_METHOD(CreateEditLayer_RaisesForDuplicateName)
	{
		ExpectRaised([this] { Landscape->CreateEditLayer_Script(TEXT("Layer"), nullptr); }, TEXT("already has an edit layer named 'Layer'"));
		ASSERT_THAT(AreEqual(1, GetEditLayerNames().Num()));
	}

	TEST_METHOD(CreateEditLayer_RaisesForAbstractClass)
	{
		ExpectRaised([this] { Landscape->CreateEditLayer_Script(TEXT("Abstract"), ULandscapeEditLayerBase::StaticClass()); }, TEXT("is abstract"));
		ASSERT_THAT(AreEqual(1, GetEditLayerNames().Num()));
	}

	TEST_METHOD(CreateEditLayer_RaisesForSecondSingleInstanceClass)
	{
		CreateEditLayer(TEXT("Splines"), ULandscapeEditLayerSplines::StaticClass(), INDEX_NONE);
		ExpectRaised([this] { Landscape->CreateEditLayer_Script(TEXT("Splines2"), ULandscapeEditLayerSplines::StaticClass()); }, TEXT("only one is allowed"));
		ASSERT_THAT(AreEqual(2, GetEditLayerNames().Num()));
	}

	TEST_METHOD(CreateEditLayer_RaisesAtMaxEditLayerCount)
	{
		const int32 MaxEditLayers = GetDefault<ULandscapeSettings>()->MaxNumberOfLayers;
		while (GetEditLayerNames().Num() < MaxEditLayers)
		{
			ASSERT_THAT(IsNotNull(CreateEditLayer(NAME_None, nullptr, INDEX_NONE), TEXT("Filling the stack failed; stopping instead of looping.")));
		}
		ExpectRaised([this] { Landscape->CreateEditLayer_Script(TEXT("OneTooMany"), nullptr); }, TEXT("maximum number of edit layers"));
		ASSERT_THAT(AreEqual(MaxEditLayers, GetEditLayerNames().Num()));
	}

	TEST_METHOD(DeleteEditLayer_DeletesKeepingActiveEditLayerAndUndoes)
	{
		CreateEditLayer(TEXT("Middle"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("Top"), nullptr, INDEX_NONE);
		SetActiveEditLayer(TEXT("Top"));

		{
			const FScopedTransaction Transaction(INVTEXT("Delete edit layer"));
			DeleteEditLayer(TEXT("Middle"));
		}
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer"), TEXT("Top") })));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Top"), TEXT("Deleting another edit layer must keep the active edit layer.")));

		GEditor->UndoTransaction();
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer"), TEXT("Middle"), TEXT("Top") }),
			TEXT("Undo should restore the deleted edit layer.")));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Top"), TEXT("Undo should keep the same edit layer active.")));
	}

	TEST_METHOD(DeleteEditLayer_DeletesKeepingActiveEditLayerWithLandscapeModeClosed)
	{
		CreateEditLayer(TEXT("Middle"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("Top"), nullptr, INDEX_NONE);
		ASSERT_THAT(IsTrue(CloseLandscapeMode()));
		SetActiveEditLayer(TEXT("Top"));

		DeleteEditLayer(TEXT("Middle"));
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer"), TEXT("Top") })));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Top"), TEXT("Deleting another edit layer must keep the active edit layer.")));
	}

	TEST_METHOD(DeleteEditLayer_AboveActiveEditLayerKeepsIt)
	{
		CreateEditLayer(TEXT("Middle"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("Top"), nullptr, INDEX_NONE);
		SetActiveEditLayer(TEXT("Middle"));

		DeleteEditLayer(TEXT("Top"));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Middle"), TEXT("Deleting an edit layer above the active one must keep the active edit layer.")));
	}

	TEST_METHOD(DeleteEditLayer_ActiveEditLayerFallsToEditLayerBelow)
	{
		CreateEditLayer(TEXT("Lower"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("Upper"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("Top"), nullptr, INDEX_NONE);

		SetActiveEditLayer(TEXT("Upper"));
		DeleteEditLayer(TEXT("Upper"));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Lower"),
			TEXT("Deleting the active edit layer should activate the one below it, not the bottom one.")));

		SetActiveEditLayer(TEXT("Layer"));
		DeleteEditLayer(TEXT("Layer"));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Lower"), TEXT("Deleting the active bottom edit layer should activate the new bottom one.")));
	}

	TEST_METHOD(DeleteEditLayer_RaisesForLastEditLayer)
	{
		ExpectRaised([this] { Landscape->DeleteEditLayer_Script(Landscape->GetEditLayer(0)); }, TEXT("is the only edit layer"));
		ASSERT_THAT(AreEqual(1, GetEditLayerNames().Num()));
	}

	TEST_METHOD(DeleteEditLayer_RaisesForEditLayerTheLandscapeDoesNotHave)
	{
		CreateEditLayer(TEXT("Other"), nullptr, INDEX_NONE);
		ExpectRaised([this] { Landscape->DeleteEditLayer_Script(nullptr); }, TEXT("(InEditLayer) Value: None is not allowed"));

		ULandscapeEditLayerBase* Orphan = NewObject<ULandscapeEditLayerBase>(GetTransientPackage(), ULandscapeEditLayer::StaticClass(), NAME_None, RF_Transient);
		ExpectRaised([this, Orphan] { Landscape->DeleteEditLayer_Script(Orphan); }, TEXT("is not an edit layer of landscape"));

		// A script can keep the object of an edit layer it deleted
		ULandscapeEditLayerBase* Deleted = Landscape->GetEditLayer(FName(TEXT("Other")));
		ExpectNotRaised([this, Deleted] { Landscape->DeleteEditLayer_Script(Deleted); });
		ExpectRaised([this, Deleted] { Landscape->DeleteEditLayer_Script(Deleted); }, TEXT("is not an edit layer of landscape"));
		ASSERT_THAT(AreEqual(1, GetEditLayerNames().Num()));
	}

	TEST_METHOD(ReorderEditLayer_ReordersKeepingActiveEditLayerAndUndoes)
	{
		CreateEditLayer(TEXT("B"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("C"), nullptr, INDEX_NONE);
		SetActiveEditLayer(TEXT("B"));

		{
			const FScopedTransaction Transaction(INVTEXT("Reorder edit layer"));
			MoveEditLayer(TEXT("C"), 0);
		}
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("C"), TEXT("Layer"), TEXT("B") })));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("B"), TEXT("Moving edit layers must keep the same edit layer active.")));

		GEditor->UndoTransaction();
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer"), TEXT("B"), TEXT("C") }),
			TEXT("Undo should restore the old order.")));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("B"), TEXT("Undo should keep the same edit layer active.")));
	}

	TEST_METHOD(ReorderEditLayer_ReordersKeepingActiveEditLayerWithLandscapeModeClosed)
	{
		CreateEditLayer(TEXT("B"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("C"), nullptr, INDEX_NONE);
		ASSERT_THAT(IsTrue(CloseLandscapeMode()));
		SetActiveEditLayer(TEXT("B"));

		MoveEditLayer(TEXT("C"), 0);
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("C"), TEXT("Layer"), TEXT("B") })));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("B"), TEXT("Moving edit layers must keep the same edit layer active.")));
	}

	TEST_METHOD(ReorderEditLayer_MovingTheActiveEditLayerKeepsItActive)
	{
		CreateEditLayer(TEXT("B"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("C"), nullptr, INDEX_NONE);
		SetActiveEditLayer(TEXT("Layer"));

		MoveEditLayer(TEXT("Layer"), 2);
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("B"), TEXT("C"), TEXT("Layer") })));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Layer"), TEXT("The active edit layer stays active when it is the one that moves.")));

		SetActiveEditLayer(TEXT("B"));
		MoveEditLayer(TEXT("Layer"), 0);
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer"), TEXT("B"), TEXT("C") })));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("B"), TEXT("Moving an edit layer below the active one must keep the active edit layer.")));
	}

	TEST_METHOD(ReorderEditLayer_MovingAnEditLayerAboveTheActiveOneKeepsItActive)
	{
		CreateEditLayer(TEXT("B"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("C"), nullptr, INDEX_NONE);
		SetActiveEditLayer(TEXT("B"));

		MoveEditLayer(TEXT("Layer"), 2);
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("B"), TEXT("C"), TEXT("Layer") })));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("B"), TEXT("Moving an edit layer from below the active one to above it must keep the active edit layer.")));
	}

	TEST_METHOD(ReorderEditLayer_NewEditLayerToBottomKeepsActiveEditLayer)
	{
		// The script API has no "create at index" : a script creates the edit layer on top and then moves it.
		ULandscapeEditLayerBase* Created = CreateEditLayer(TEXT("Bottom"), nullptr, 0);
		ASSERT_THAT(IsNotNull(Created));
		ASSERT_THAT(IsTrue(Created == Landscape->GetEditLayer(0) && Created->GetLayerName() == TEXT("Bottom")));
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Bottom"), TEXT("Layer") })));
		ASSERT_THAT(IsTrue(GetActiveEditLayer() == TEXT("Layer"), TEXT("Inserting below the active edit layer must keep the same edit layer active.")));
	}

	TEST_METHOD(ReorderEditLayer_SameIndexIsNoOp)
	{
		CreateEditLayer(TEXT("Other"), nullptr, INDEX_NONE);
		MoveEditLayer(TEXT("Other"), 1);
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer"), TEXT("Other") })));
	}

	TEST_METHOD(ReorderEditLayer_RaisesForIndexOutOfRange)
	{
		ULandscapeEditLayerBase* Other = CreateEditLayer(TEXT("Other"), nullptr, INDEX_NONE);
		ExpectRaised([this, Other] { Landscape->ReorderEditLayer_Script(Other, 2); }, TEXT("(InNewIndex) Value: 2"));
		ExpectRaised([this, Other] { Landscape->ReorderEditLayer_Script(Other, -1); }, TEXT("(InNewIndex) Value: -1"));
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer"), TEXT("Other") })));
	}

	TEST_METHOD(ReorderEditLayer_RaisesForEditLayerTheLandscapeDoesNotHave)
	{
		ExpectRaised([this] { Landscape->ReorderEditLayer_Script(nullptr, 0); }, TEXT("(InEditLayer) Value: None is not allowed"));

		ULandscapeEditLayerBase* Orphan = NewObject<ULandscapeEditLayerBase>(GetTransientPackage(), ULandscapeEditLayer::StaticClass(), NAME_None, RF_Transient);
		ExpectRaised([this, Orphan] { Landscape->ReorderEditLayer_Script(Orphan, 0); }, TEXT("is not an edit layer of landscape"));
	}

	TEST_METHOD(TargetLayerFunctions_BroadcastTargetLayersChanged)
	{
		// The landscape editor mode rebuilds its target layer list from this event.
		int32 NumBroadcasts = 0;
		const FDelegateHandle Handle = Landscape->OnTargetLayersChanged().AddLambda([&NumBroadcasts] { ++NumBroadcasts; });
		ON_SCOPE_EXIT { Landscape->OnTargetLayersChanged().Remove(Handle); };

		const FName LayerName(TEXT("BroadcastLayer"));
		ExpectNotRaised([this, LayerName] { Landscape->AddTargetLayer_Script(LayerName, nullptr); });
		ASSERT_THAT(AreEqual(1, NumBroadcasts, TEXT("Adding a target layer broadcasts once.")));

		ExpectRaised([this, LayerName] { Landscape->AddTargetLayer_Script(LayerName, nullptr); }, TEXT("already has a target layer named"));
		ASSERT_THAT(AreEqual(1, NumBroadcasts, TEXT("A call that raised changes nothing.")));

		ExpectNotRaised([this, LayerName] { Landscape->RemoveTargetLayer_Script(LayerName); });
		ASSERT_THAT(AreEqual(2, NumBroadcasts, TEXT("Removing a target layer broadcasts once.")));
	}

	TEST_METHOD(TargetLayerFunctions_BroadcastTargetLayersChangedForLayerInfo)
	{
		const FName LayerName(TEXT("BroadcastLayer"));
		AddTargetLayer(LayerName, nullptr);
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(LayerName);
		ULandscapeLayerInfoObject* OtherLayerInfo = CreateTransientLayerInfo(LayerName);

		int32 NumBroadcasts = 0;
		const FDelegateHandle Handle = Landscape->OnTargetLayersChanged().AddLambda([&NumBroadcasts] { ++NumBroadcasts; });
		ON_SCOPE_EXIT { Landscape->OnTargetLayersChanged().Remove(Handle); };

		ExpectNotRaised([this, LayerName, LayerInfo] { Landscape->SetTargetLayerInfo_Script(LayerName, LayerInfo); });
		ASSERT_THAT(AreEqual(1, NumBroadcasts, TEXT("Assigning a layer info broadcasts once.")));

		ExpectNotRaised([this, LayerName, LayerInfo] { Landscape->SetTargetLayerInfo_Script(LayerName, LayerInfo); });
		ASSERT_THAT(AreEqual(1, NumBroadcasts, TEXT("Assigning the layer info the target layer already has changes nothing.")));

		ExpectNotRaised([this, LayerName, OtherLayerInfo] { Landscape->SetTargetLayerInfo_Script(LayerName, OtherLayerInfo); });
		ASSERT_THAT(AreEqual(2, NumBroadcasts, TEXT("Replacing a layer info broadcasts once.")));

		ExpectNotRaised([this, LayerName] { Landscape->RemoveTargetLayer_Script(LayerName); });
		ASSERT_THAT(AreEqual(3, NumBroadcasts, TEXT("Removing a target layer that has a layer info broadcasts once.")));
	}

	TEST_METHOD(EditLayerStackFunctions_BroadcastEditLayersChanged)
	{
		// The landscape editor mode regenerates its edit layer rows from this event, which CreateLayer, DeleteLayer and ReorderLayer broadcast :
		//  without it the panel keeps a row for a deleted edit layer.
		int32 NumBroadcasts = 0;
		const FDelegateHandle Handle = Landscape->OnEditLayersChanged().AddLambda([&NumBroadcasts] { ++NumBroadcasts; });
		ON_SCOPE_EXIT { Landscape->OnEditLayersChanged().Remove(Handle); };

		ULandscapeEditLayerBase* Other = nullptr;
		ExpectNotRaised([this, &Other] { Other = Landscape->CreateEditLayer_Script(TEXT("Other"), nullptr); });
		ASSERT_THAT(AreEqual(1, NumBroadcasts, TEXT("Creating an edit layer broadcasts once.")));

		ExpectNotRaised([this, Other] { Landscape->ReorderEditLayer_Script(Other, 0); });
		ASSERT_THAT(AreEqual(2, NumBroadcasts, TEXT("Reordering an edit layer broadcasts once.")));

		ExpectNotRaised([this, Other] { Landscape->ReorderEditLayer_Script(Other, 0); });
		ASSERT_THAT(AreEqual(2, NumBroadcasts, TEXT("Moving an edit layer to where it already is changes nothing.")));

		ExpectRaised([this] { Landscape->CreateEditLayer_Script(TEXT("Other"), nullptr); }, TEXT("already has an edit layer named"));
		ASSERT_THAT(AreEqual(2, NumBroadcasts, TEXT("A call that raised changes nothing.")));

		ExpectNotRaised([this, Other] { Landscape->DeleteEditLayer_Script(Other); });
		ASSERT_THAT(AreEqual(3, NumBroadcasts, TEXT("Deleting an edit layer broadcasts once.")));
	}

	TEST_METHOD(EditLayerStackFunctions_RaiseForLockedEditLayer)
	{
		// The script functions refuse what the editor UI refuses on a locked edit layer.
		ULandscapeEditLayerBase* Other = CreateEditLayer(TEXT("Other"), nullptr, INDEX_NONE);
		LockEditLayer(TEXT("Other"));

		ExpectRaised([this, Other] { Landscape->ReorderEditLayer_Script(Other, 0); }, TEXT("edit layer 'Other' is locked"));
		ExpectRaised([this, Other] { Landscape->DeleteEditLayer_Script(Other); }, TEXT("edit layer 'Other' is locked"));
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer"), TEXT("Other") })));

		// Moving an edit layer to where it already is changes nothing, locked or not
		ExpectNotRaised([this, Other] { Landscape->ReorderEditLayer_Script(Other, 1); });

		ExpectNotRaised([Other] { Other->SetLocked_Script(false); });
		MoveEditLayer(TEXT("Other"), 0);
		DeleteEditLayer(TEXT("Other"));
		ASSERT_THAT(IsTrue(GetEditLayerNames() == TArray<FName>({ TEXT("Layer") })));
	}

	TEST_METHOD(EditLayerSetters_RaiseForLockedEditLayer)
	{
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		const float InitialAlpha = EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap);
		LockEditLayer(TEXT("Layer"));

		ExpectRaised([EditLayer] { EditLayer->SetLayerName_Script(TEXT("Renamed")); }, TEXT("edit layer 'Layer' is locked"));
		ExpectRaised([EditLayer] { EditLayer->SetVisible_Script(false); }, TEXT("edit layer 'Layer' is locked"));
		ExpectRaised([EditLayer] { EditLayer->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Heightmap, 0.25f); }, TEXT("edit layer 'Layer' is locked"));
		ASSERT_THAT(IsTrue(EditLayer->GetLayerName() == TEXT("Layer") && EditLayer->IsVisible(), TEXT("A rejected call must leave the edit layer unchanged.")));
		ASSERT_THAT(IsNear(InitialAlpha, EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap), 1e-4f));

		// Setting the value an edit layer already has changes nothing, locked or not
		ExpectNotRaised([EditLayer] { EditLayer->SetLayerName_Script(TEXT("Layer")); });
		ExpectNotRaised([EditLayer] { EditLayer->SetVisible_Script(true); });
		ExpectNotRaised([EditLayer, InitialAlpha] { EditLayer->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Heightmap, InitialAlpha); });

		// The lock itself has to stay settable, or a locked edit layer could never be unlocked
		ExpectNotRaised([EditLayer] { EditLayer->SetLocked_Script(false); });
		ExpectNotRaised([EditLayer] { EditLayer->SetVisible_Script(false); });
		ASSERT_THAT(IsFalse(EditLayer->IsVisible()));
	}

	TEST_METHOD(GetEditLayers_ReturnsEditLayersBottomToTop)
	{
		CreateEditLayer(TEXT("Top"), nullptr, INDEX_NONE);
		CreateEditLayer(TEXT("Bottom"), nullptr, 0);

		const TArray<ULandscapeEditLayerBase*> EditLayers = Landscape->GetEditLayers();
		ASSERT_THAT(AreEqual(3, EditLayers.Num()));
		ASSERT_THAT(IsTrue(EditLayers[0]->GetLayerName() == TEXT("Bottom")));
		ASSERT_THAT(IsTrue(EditLayers[1]->GetLayerName() == TEXT("Layer")));
		ASSERT_THAT(IsTrue(EditLayers[2]->GetLayerName() == TEXT("Top")));
	}

	TEST_METHOD(GetEditLayer_FindsEditLayerByNameIgnoringCase)
	{
		ULandscapeEditLayerBase* Top = CreateEditLayer(TEXT("Top"), nullptr, INDEX_NONE);
		ASSERT_THAT(IsTrue(GetValue<ULandscapeEditLayerBase*>([this] { return Landscape->GetEditLayer_Script(TEXT("Top")); }) == Top));
		ASSERT_THAT(IsTrue(GetValue<ULandscapeEditLayerBase*>([this] { return Landscape->GetEditLayer_Script(TEXT("TOP")); }) == Top,
			TEXT("Edit layer names are compared case-insensitively.")));
	}

	TEST_METHOD(GetEditLayer_RaisesForUnknownEditLayer)
	{
		// The C++ function returns null, which a script would only notice on its next call
		ExpectRaised([this] { Landscape->GetEditLayer_Script(TEXT("Missing")); }, TEXT("no edit layer named 'Missing'"));
	}

	TEST_METHOD(EditLayerFunctions_AreReflectedForPython)
	{
		// An edit layer's own getters and setters are the script surface for its properties.
		const UClass* EditLayerClass = ULandscapeEditLayerBase::StaticClass();
		for (const TCHAR* FunctionName : {
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, GetLayerName),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, SetLayerName_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, GetGuid),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, IsVisible), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, SetVisible_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, IsLocked), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, SetLocked_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, SupportsAlphaForTargetType),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, GetAlphaForTargetType_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, GetAlphaRangeForTargetType_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, SetAlphaForTargetType_Script) })
		{
			const UFunction* Function = EditLayerClass->FindFunctionByName(FunctionName);
			if (Function == nullptr)
			{
				Assert.Fail(FString::Printf(TEXT("ULandscapeEditLayerBase::%s is not a UFUNCTION."), FunctionName));
			}
			else if (!Function->HasMetaData(TEXT("PythonCallable")) || Function->HasAnyFunctionFlags(FUNC_BlueprintCallable))
			{
				Assert.Fail(FString::Printf(TEXT("ULandscapeEditLayerBase::%s must be PythonCallable and not BlueprintCallable."), FunctionName));
			}
		}

		// Components key their per-layer data by the Guid and nothing re-keys them, so scripts must not change it.
		ASSERT_THAT(IsNull(EditLayerClass->FindFunctionByName(TEXT("SetGuid"))));
	}

	TEST_METHOD(SupportsAlphaForTargetType_ReturnsSupportPerEditLayerType)
	{
		ULandscapeEditLayerBase* Splines = CreateEditLayer(TEXT("Splines"), ULandscapeEditLayerSplines::StaticClass(), INDEX_NONE);
		ASSERT_THAT(IsNotNull(Splines));
		const ULandscapeEditLayerBase* Standard = Landscape->GetEditLayer(0);
		for (ELandscapeToolTargetType TargetType : { ELandscapeToolTargetType::Heightmap, ELandscapeToolTargetType::Weightmap })
		{
			ASSERT_THAT(IsTrue(Standard->SupportsAlphaForTargetType(TargetType)));
			ASSERT_THAT(IsFalse(Splines->SupportsAlphaForTargetType(TargetType), TEXT("Splines edit layers have no alpha.")));
		}
		ASSERT_THAT(IsFalse(Standard->SupportsAlphaForTargetType(ELandscapeToolTargetType::Visibility)));
	}

	TEST_METHOD(EditLayerSetters_RecordUndoAndRefreshTheLandscape)
	{
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		ASSERT_THAT(IsTrue(EditLayer->SupportsAlphaForTargetType(ELandscapeToolTargetType::Heightmap)));
		Landscape->ForceUpdateLayersContent();
		ASSERT_THAT(IsTrue(Landscape->IsUpToDate(), TEXT("The landscape must be up to date to observe the update request.")));
		const float InitialHeightmapAlpha = EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap);

		{
			// The script-facing setters open no transaction of their own: they record into whatever transaction is open, as a
			// Python script run through execute_python has.
			const FScopedTransaction Transaction(INVTEXT("Set edit layer settings"));
			EditLayer->SetLayerName_Script(TEXT("Renamed"), /*bInModify = */true);
			EditLayer->SetVisible_Script(false, /*bInModify = */true);
			EditLayer->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Heightmap, 0.25f, /*bInModify = */true);
			EditLayer->SetLocked_Script(true, /*bInModify = */true);
		}
		ASSERT_THAT(IsTrue(EditLayer->GetLayerName() == TEXT("Renamed")));
		ASSERT_THAT(IsFalse(EditLayer->IsVisible()));
		ASSERT_THAT(IsNear(0.25f, EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap), 1e-4f));
		ASSERT_THAT(IsTrue(EditLayer->IsLocked()));
		ASSERT_THAT(IsFalse(Landscape->IsUpToDate(), TEXT("Changing an edit layer property requests a landscape update.")));

		GEditor->UndoTransaction();
		ASSERT_THAT(IsTrue(EditLayer->GetLayerName() == TEXT("Layer"), TEXT("Undo should restore the name.")));
		ASSERT_THAT(IsTrue(EditLayer->IsVisible(), TEXT("Undo should restore visibility.")));
		ASSERT_THAT(IsNear(InitialHeightmapAlpha, EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap), 1e-4f, TEXT("Undo should restore the alpha.")));
		ASSERT_THAT(IsFalse(EditLayer->IsLocked(), TEXT("Undo should restore the lock state.")));
	}

	TEST_METHOD(SetAlphaForTargetType_RaisesOutOfRange)
	{
		// GetAlphaRangeForTargetType gives the limits. The C++ setter clamps; the script one raises and leaves the alpha unchanged.
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		const FFloatInterval Range = GetValue<FFloatInterval>(
			[EditLayer] { return EditLayer->GetAlphaRangeForTargetType_Script(ELandscapeToolTargetType::Weightmap); });
		const float InitialAlpha = EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Weightmap);

		ExpectRaised([EditLayer, Range] { EditLayer->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Weightmap, Range.Max + 1.0f, /*bInModify = */true); },
			TEXT("valid range"));
		ExpectRaised([EditLayer, Range] { EditLayer->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Weightmap, Range.Min - 1.0f, /*bInModify = */true); },
			TEXT("valid range"));
		ASSERT_THAT(IsNear(InitialAlpha, EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Weightmap), 1e-4f));

		const float InitialHeightmapAlpha = EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap);
		ExpectRaised([EditLayer] { EditLayer->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Heightmap, 1.5f, /*bInModify = */true); },
			TEXT("valid range: [-1.0, 1.0]"));
		ExpectRaised([EditLayer] { EditLayer->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Heightmap, -1.5f, /*bInModify = */true); },
			TEXT("valid range: [-1.0, 1.0]"));
		ASSERT_THAT(IsNear(InitialHeightmapAlpha, EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap), 1e-4f));
	}

	TEST_METHOD(SetAlphaForTargetType_RaisesForUnsupportedTargetType)
	{
		// The C++ setter asserts on a target type without alpha; a script must get an error instead.
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));

		ExpectRaised([EditLayer] { EditLayer->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Visibility, 0.5f, /*bInModify = */true); },
			TEXT("alpha"));
	}

	TEST_METHOD(SetAlphaForTargetType_AcceptsBounds)
	{
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));

		for (const ELandscapeToolTargetType TargetType : { ELandscapeToolTargetType::Heightmap, ELandscapeToolTargetType::Weightmap })
		{
			const FFloatInterval Range = GetValue<FFloatInterval>(
				[EditLayer, TargetType] { return EditLayer->GetAlphaRangeForTargetType_Script(TargetType); });
			for (const float Bound : { Range.Min, Range.Max })
			{
				ExpectNotRaised([EditLayer, TargetType, Bound] { EditLayer->SetAlphaForTargetType_Script(TargetType, Bound, /*bInModify = */true); });
				ASSERT_THAT(IsNear(Bound, EditLayer->GetAlphaForTargetType_Script(TargetType), 1e-4f));
			}
		}
	}

	TEST_METHOD(SetAlphaForTargetType_RaisesForNonFinite)
	{
		// Python passes NaN and infinity through to a float parameter unchanged.
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		const float InitialAlpha = EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap);

		for (const float NonFinite : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity() })
		{
			ExpectRaised([EditLayer, NonFinite] { EditLayer->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Heightmap, NonFinite, /*bInModify = */true); },
				TEXT("is not finite"));
		}
		ASSERT_THAT(IsNear(InitialAlpha, EditLayer->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap), 1e-4f));
	}

	TEST_METHOD(SetAlphaForTargetType_RaisesForSplinesLayer)
	{
		// The splines layer's C++ setter ignores the call; a script must be told the layer has no alpha.
		ULandscapeEditLayerBase* SplinesLayer = CreateEditLayer(NAME_None, ULandscapeEditLayerSplines::StaticClass(), INDEX_NONE);
		ASSERT_THAT(IsNotNull(SplinesLayer));

		for (const ELandscapeToolTargetType TargetType : { ELandscapeToolTargetType::Heightmap, ELandscapeToolTargetType::Weightmap })
		{
			ExpectRaised([SplinesLayer, TargetType] { SplinesLayer->SetAlphaForTargetType_Script(TargetType, 0.5f, /*bInModify = */true); }, TEXT("alpha"));
		}
	}

	TEST_METHOD(GetAlphaRangeForTargetType_ReturnsRangePerTargetType)
	{
		const ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayerConst(0);
		ASSERT_THAT(IsNotNull(EditLayer));

		const FFloatInterval HeightmapRange = GetValue<FFloatInterval>(
			[EditLayer] { return EditLayer->GetAlphaRangeForTargetType_Script(ELandscapeToolTargetType::Heightmap); });
		ASSERT_THAT(IsTrue(HeightmapRange.Min == -1.0f && HeightmapRange.Max == 1.0f));
		const FFloatInterval WeightmapRange = GetValue<FFloatInterval>(
			[EditLayer] { return EditLayer->GetAlphaRangeForTargetType_Script(ELandscapeToolTargetType::Weightmap); });
		ASSERT_THAT(IsTrue(WeightmapRange.Min == 0.0f && WeightmapRange.Max == 1.0f));
	}

	TEST_METHOD(SetLayerName_AcceptsNoneName)
	{
		// "None" is a valid edit layer name, and like any other name only one layer can have it.
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));

		ExpectNotRaised([EditLayer] { EditLayer->SetLayerName_Script(NAME_None, /*bInModify = */true); });
		ASSERT_THAT(IsTrue(EditLayer->GetLayerName().IsNone()));

		ULandscapeEditLayerBase* Other = CreateEditLayer(TEXT("Other"), nullptr, INDEX_NONE);
		ASSERT_THAT(IsNotNull(Other));
		ExpectRaised([Other] { Other->SetLayerName_Script(NAME_None, /*bInModify = */true); }, TEXT("already has an edit layer named"));
		ASSERT_THAT(IsTrue(Other->GetLayerName() == TEXT("Other"), TEXT("A rejected name must leave the edit layer unchanged.")));
	}

	TEST_METHOD(SetLayerName_RaisesForDuplicateNameIgnoringCase)
	{
		// FName equality ignores case, so "other" collides with another layer's "Other".
		CreateEditLayer(TEXT("Other"), nullptr, INDEX_NONE);
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));

		ExpectRaised([EditLayer] { EditLayer->SetLayerName_Script(TEXT("other"), /*bInModify = */true); }, TEXT("already has an edit layer named"));
		ASSERT_THAT(IsTrue(EditLayer->GetLayerName() == TEXT("Layer")));
	}

	TEST_METHOD(ScriptFunctions_KeepTheirScriptNames)
	{
		// Python names a function by its ScriptName. Without it the _Script suffix would show in the script API.
		const auto ExpectScriptName = [this](const UClass* Class, const TCHAR* FunctionName, const TCHAR* ExpectedScriptName, bool bExpectModifyDefault)
		{
			const UFunction* Function = Class->FindFunctionByName(FunctionName);
			if (!Assert.IsNotNull(Function, FString::Printf(TEXT("%s::%s is not a UFUNCTION."), *Class->GetName(), FunctionName)))
			{
				return;
			}
			bool bPassed = Assert.IsTrue(Function->GetMetaData(TEXT("ScriptName")) == ExpectedScriptName,
				FString::Printf(TEXT("%s::%s must have ScriptName \"%s\"."), *Class->GetName(), FunctionName, ExpectedScriptName));
			bPassed = bPassed && Assert.IsTrue(Function->HasMetaData(TEXT("PythonCallable")) && !Function->HasAnyFunctionFlags(FUNC_BlueprintCallable),
				FString::Printf(TEXT("%s::%s must be callable from Python only."), *Class->GetName(), FunctionName));
			if (bPassed && bExpectModifyDefault)
			{
				// Python reads a parameter's C++ default from this metadata
				bPassed = Assert.IsTrue(Function->GetMetaData(TEXT("CPP_Default_bInModify")) == TEXT("true"),
					FString::Printf(TEXT("%s::%s must default bInModify to true."), *Class->GetName(), FunctionName));
			}
		};

		const UClass* EditLayerClass = ULandscapeEditLayerBase::StaticClass();
		ExpectScriptName(EditLayerClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, SetLayerName_Script), TEXT("SetLayerName"), true);
		ExpectScriptName(EditLayerClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, SetAlphaForTargetType_Script), TEXT("SetAlphaForTargetType"), true);
		ExpectScriptName(EditLayerClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, SetVisible_Script), TEXT("SetVisible"), true);
		ExpectScriptName(EditLayerClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, SetLocked_Script), TEXT("SetLocked"), true);
		ExpectScriptName(EditLayerClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, GetAlphaForTargetType_Script), TEXT("GetAlphaForTargetType"), false);
		ExpectScriptName(EditLayerClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeEditLayerBase, GetAlphaRangeForTargetType_Script),
			TEXT("GetAlphaRangeForTargetType"), false);

		const UClass* LayerInfoClass = ULandscapeLayerInfoObject::StaticClass();
		ExpectScriptName(LayerInfoClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetBlendGroup_Script), TEXT("SetBlendGroup"), true);
		ExpectScriptName(LayerInfoClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetHardness_Script), TEXT("SetHardness"), true);
		ExpectScriptName(LayerInfoClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetLayerUsageDebugColor_Script), TEXT("SetLayerUsageDebugColor"), true);
		ExpectScriptName(LayerInfoClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetMinimumCollisionRelevanceWeight_Script),
			TEXT("SetMinimumCollisionRelevanceWeight"), true);
		ExpectScriptName(LayerInfoClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetSplineFalloffModulationTiling_Script),
			TEXT("SetSplineFalloffModulationTiling"), true);
		ExpectScriptName(LayerInfoClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetSplineFalloffModulationBias_Script),
			TEXT("SetSplineFalloffModulationBias"), true);
		ExpectScriptName(LayerInfoClass, GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetSplineFalloffModulationScale_Script),
			TEXT("SetSplineFalloffModulationScale"), true);

		const UClass* LandscapeClass = ALandscape::StaticClass();
		// GetEditLayers is reflected in place, so it has no script name to keep
		const UFunction* GetEditLayersFunction = LandscapeClass->FindFunctionByName(GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, GetEditLayers));
		ASSERT_THAT(IsTrue((GetEditLayersFunction != nullptr) && GetEditLayersFunction->HasMetaData(TEXT("PythonCallable")), TEXT("ALandscape::GetEditLayers must be PythonCallable.")));
		ExpectScriptName(LandscapeClass, GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, GetEditLayer_Script), TEXT("GetEditLayer"), false);
		ExpectScriptName(LandscapeClass, GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, GetTargetLayerNames_Script), TEXT("GetTargetLayerNames"), false);
		for (const TCHAR* BlueprintOnlyFunctionName : { GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, GetEditLayersBP),
			GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, GetEditLayerByNameBP), GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, GetTargetLayerNames) })
		{
			const UFunction* Function = LandscapeClass->FindFunctionByName(BlueprintOnlyFunctionName);
			ASSERT_THAT(IsTrue((Function != nullptr) && Function->HasMetaData(TEXT("ScriptNoExport")),
				FString::Printf(TEXT("ALandscape::%s must stay a Blueprint function that scripts do not see."), BlueprintOnlyFunctionName)));
		}
		ExpectScriptName(LandscapeClass, GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, CreateEditLayer_Script), TEXT("CreateEditLayer"), false);
		ExpectScriptName(LandscapeClass, GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, DeleteEditLayer_Script), TEXT("DeleteEditLayer"), false);
		ExpectScriptName(LandscapeClass, GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, ReorderEditLayer_Script), TEXT("ReorderEditLayer"), false);
		ExpectScriptName(LandscapeClass, GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, GetTargetLayerInfo_Script), TEXT("GetTargetLayerInfo"), false);
		ExpectScriptName(LandscapeClass, GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, SetTargetLayerInfo_Script), TEXT("SetTargetLayerInfo"), false);
		ExpectScriptName(LandscapeClass, GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, AddTargetLayer_Script), TEXT("AddTargetLayer"), false);
		ExpectScriptName(LandscapeClass, GET_FUNCTION_NAME_STRING_CHECKED(ALandscape, RemoveTargetLayer_Script), TEXT("RemoveTargetLayer"), false);
	}

	TEST_METHOD(GetAlphaForTargetType_RaisesForUnsupportedTargetType)
	{
		// The C++ getter returns a default of 1 for a target type without alpha; a script must be told there is none.
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		ExpectNotRaised([EditLayer] { EditLayer->GetAlphaForTargetType_Script(ELandscapeToolTargetType::Heightmap); });
		ExpectRaised([EditLayer] { EditLayer->GetAlphaForTargetType_Script(ELandscapeToolTargetType::Visibility); }, TEXT("alpha"));

		ULandscapeEditLayerBase* SplinesLayer = CreateEditLayer(NAME_None, ULandscapeEditLayerSplines::StaticClass(), INDEX_NONE);
		ASSERT_THAT(IsNotNull(SplinesLayer));
		ExpectRaised([SplinesLayer] { SplinesLayer->GetAlphaForTargetType_Script(ELandscapeToolTargetType::Heightmap); }, TEXT("alpha"));
	}

	TEST_METHOD(GetAlphaRangeForTargetType_RaisesForUnsupportedTargetType)
	{
		// The C++ getter returns a default interval for a target type without alpha; a script must be told there is none.
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));
		ExpectNotRaised([EditLayer] { EditLayer->GetAlphaRangeForTargetType_Script(ELandscapeToolTargetType::Weightmap); });
		ExpectRaised([EditLayer] { EditLayer->GetAlphaRangeForTargetType_Script(ELandscapeToolTargetType::Visibility); }, TEXT("alpha"));

		ULandscapeEditLayerBase* SplinesLayer = CreateEditLayer(NAME_None, ULandscapeEditLayerSplines::StaticClass(), INDEX_NONE);
		ASSERT_THAT(IsNotNull(SplinesLayer));
		ExpectRaised([SplinesLayer] { SplinesLayer->GetAlphaRangeForTargetType_Script(ELandscapeToolTargetType::Heightmap); }, TEXT("alpha"));
	}

	TEST_METHOD(ScriptSetters_RaiseForDeletedEditLayer)
	{
		// Deleting a layer leaves its owning landscape set, so a script can still hold a layer the landscape no longer has.
		ULandscapeEditLayerBase* Deleted = CreateEditLayer(TEXT("Doomed"), nullptr, INDEX_NONE);
		ASSERT_THAT(IsNotNull(Deleted));
		const float InitialAlpha = Deleted->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap);
		ExpectNotRaised([this, Deleted] { Landscape->DeleteEditLayer_Script(Deleted); });

		ExpectRaised([Deleted] { Deleted->SetLayerName_Script(TEXT("Renamed")); }, TEXT("was removed from landscape"));
		ExpectRaised([Deleted] { Deleted->SetVisible_Script(false); }, TEXT("was removed from landscape"));
		ExpectRaised([Deleted] { Deleted->SetLocked_Script(true); }, TEXT("was removed from landscape"));
		ExpectRaised([Deleted] { Deleted->SetAlphaForTargetType_Script(ELandscapeToolTargetType::Heightmap, 0.25f); }, TEXT("was removed from landscape"));

		ASSERT_THAT(IsTrue(Deleted->GetLayerName() == TEXT("Doomed") && Deleted->IsVisible() && !Deleted->IsLocked(),
			TEXT("A rejected call must leave the edit layer unchanged.")));
		ASSERT_THAT(IsNear(InitialAlpha, Deleted->GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap), 1e-4f));
	}

	TEST_METHOD(ScriptSetters_WorkOnAnEditLayerOfTheLandscape)
	{
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));

		ExpectNotRaised([EditLayer] { EditLayer->SetVisible_Script(false); });
		ASSERT_THAT(IsFalse(EditLayer->IsVisible()));
		ExpectNotRaised([EditLayer] { EditLayer->SetLocked_Script(true); });
		ASSERT_THAT(IsTrue(EditLayer->IsLocked()));
	}

	TEST_METHOD(SetLayerName_RaisesForDuplicateName)
	{
		CreateEditLayer(TEXT("Other"), nullptr, INDEX_NONE);
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));

		ExpectRaised([EditLayer] { EditLayer->SetLayerName_Script(TEXT("Other"), /*bInModify = */true); }, TEXT("already has an edit layer named 'Other'"));
		ASSERT_THAT(IsTrue(EditLayer->GetLayerName() == TEXT("Layer"), TEXT("A rejected name must leave the edit layer unchanged.")));
	}

	TEST_METHOD(SetLayerName_SameNameIsNoOp)
	{
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));

		ExpectNotRaised([EditLayer] { EditLayer->SetLayerName_Script(TEXT("Layer"), /*bInModify = */true); });
		ASSERT_THAT(AreEqual(FString(TEXT("Layer")), EditLayer->GetLayerName().ToString()));
	}

	TEST_METHOD(SetLayerName_CaseOnlyChangeIsNoOp)
	{
		// FName equality ignores case, so a case-only change is the same name: no raise, and the original casing is kept.
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(0);
		ASSERT_THAT(IsNotNull(EditLayer));

		ExpectNotRaised([EditLayer] { EditLayer->SetLayerName_Script(TEXT("LAYER"), /*bInModify = */true); });
		ASSERT_THAT(AreEqual(FString(TEXT("Layer")), EditLayer->GetLayerName().ToString()));
	}

	TEST_METHOD(SetLayerName_RaisesWithoutOwningLandscape)
	{
		// An edit layer that no landscape owns can't check name uniqueness; a script must get an error rather than an assert.
		ULandscapeEditLayerBase* Orphan = NewObject<ULandscapeEditLayerBase>(GetTransientPackage(), ULandscapeEditLayer::StaticClass(), NAME_None, RF_Transient);
		ASSERT_THAT(IsNotNull(Orphan));

		ExpectRaised([Orphan] { Orphan->SetLayerName_Script(TEXT("Anything"), /*bInModify = */false); }, TEXT("does not belong to a landscape"));
	}

	TEST_METHOD(CreateLandscape_CreatesFlatLandscapeWithTargetLayersFromMaterial)
	{
		UMaterial* Material = CreateMaterialWithTargetLayers({ TEXT("Grass"), TEXT("Rock") });
		ALandscape* Created = CreateLandscapeThroughSubsystem(FVector(1000.0, 2000.0, 300.0), FVector(100.0, 100.0, 50.0), FIntPoint(2, 3), 1, 7, Material);
		ASSERT_THAT(IsNotNull(Created));

		ASSERT_THAT(IsTrue(Created->GetEditLayersConst().Num() == 1 && Created->GetEditLayersConst()[0]->GetLayerName() == TEXT("Layer"),
			TEXT("A created landscape has the default edit layer.")));
		ASSERT_THAT(IsTrue(GetTargetLayerNamesOf(Created) == TArray<FName>({ TEXT("Grass"), TEXT("Rock") })));
		ASSERT_THAT(IsNull(Created->GetTargetLayers()[TEXT("Grass")].LayerInfoObj.Get(), TEXT("Target layers are created without layer info.")));
		ASSERT_THAT(IsTrue(Created->GetLandscapeMaterial() == Material));
		ASSERT_THAT(IsTrue(Created->GetActorRelativeScale3D().Equals(FVector(100.0, 100.0, 50.0))));

		ASSERT_THAT(IsTrue(GetValue<FIntPoint>([this, Created] { return Subsystem->GetLandscapeResolution(Created); }) == FIntPoint(15, 22)));
		const FBox Bounds = Created->GetLoadedBounds();
		ASSERT_THAT(IsTrue(FVector2D(Bounds.GetCenter()).Equals(FVector2D(1000.0, 2000.0), 0.01), TEXT("Location is the centre of the landscape.")));
		ASSERT_THAT(IsTrue(FVector2D(Bounds.GetSize()).Equals(FVector2D(1400.0, 2100.0), 0.01)));
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Created->GetActorLocation().Z, 300.0)));
		ASSERT_THAT(IsTrue(GetValue<TArray<ALandscape*>>([this] { return Subsystem->GetLandscapes(); }).Contains(Created)));
	}

	TEST_METHOD(CreateLandscape_IsUndoable)
	{
		ALandscape* Created = CreateLandscapeThroughSubsystem(FVector::ZeroVector, FVector(100.0), FIntPoint(1, 1), 1, 7, nullptr);
		ASSERT_THAT(IsNotNull(Created));
		ASSERT_THAT(AreEqual(2, GetValue<TArray<ALandscape*>>([this] { return Subsystem->GetLandscapes(); }).Num()));

		GEditor->UndoTransaction();
		ASSERT_THAT(AreEqual(1, GetValue<TArray<ALandscape*>>([this] { return Subsystem->GetLandscapes(); }).Num(), TEXT("Undo removes the created landscape.")));
	}

	TEST_METHOD(CreateLandscape_RaisesForInvalidQuadsPerSection)
	{
		ExpectRaised([this] { Subsystem->CreateLandscape(FVector::ZeroVector, FRotator::ZeroRotator, FVector(100.0), FIntPoint(1, 1), 1, 10, nullptr, 2); },
			TEXT("quads per section 10 is not valid"));
		ASSERT_THAT(AreEqual(1, GetValue<TArray<ALandscape*>>([this] { return Subsystem->GetLandscapes(); }).Num()));
	}

	TEST_METHOD(CreateLandscape_RaisesForInvalidSectionsPerComponent)
	{
		ExpectRaised([this] { Subsystem->CreateLandscape(FVector::ZeroVector, FRotator::ZeroRotator, FVector(100.0), FIntPoint(1, 1), 3, 7, nullptr, 2); },
			TEXT("sections per component 3 is not valid"));
	}

	TEST_METHOD(CreateLandscape_RaisesForComponentCountOutOfRange)
	{
		ExpectRaised([this] { Subsystem->CreateLandscape(FVector::ZeroVector, FRotator::ZeroRotator, FVector(100.0), FIntPoint(0, 1), 1, 7, nullptr, 2); },
			TEXT("component count 0x1 is out of range"));
		ExpectRaised([this] { Subsystem->CreateLandscape(FVector::ZeroVector, FRotator::ZeroRotator, FVector(100.0), FIntPoint(1, 1000), 1, 7, nullptr, 2); },
			TEXT("component count 1x1000 is out of range"));
	}

	TEST_METHOD(CreateLandscape_RaisesForZeroScale)
	{
		ExpectRaised([this] { Subsystem->CreateLandscape(FVector::ZeroVector, FRotator::ZeroRotator, FVector(100.0, 100.0, 0.0), FIntPoint(1, 1), 1, 7, nullptr, 2); },
			TEXT("must be non-zero on every axis"));
	}

	TEST_METHOD(DeleteLandscape_DestroysLandscape)
	{
		ExpectNotRaised([this] { Subsystem->DeleteLandscape(Landscape); });
		ASSERT_THAT(IsFalse(IsValid(Landscape)));
		ASSERT_THAT(AreEqual(0, GetValue<TArray<ALandscape*>>([this] { return Subsystem->GetLandscapes(); }).Num()));
		Landscape = nullptr;
	}

	TEST_METHOD(DeleteLandscape_IsUndoable)
	{
		ExpectNotRaised([this] { Subsystem->DeleteLandscape(Landscape); });
		Landscape = nullptr;

		GEditor->UndoTransaction();
		const TArray<ALandscape*> Landscapes = GetValue<TArray<ALandscape*>>([this] { return Subsystem->GetLandscapes(); });
		ASSERT_THAT(AreEqual(1, Landscapes.Num(), TEXT("Undo restores the landscape.")));
		Landscape = Landscapes[0];
	}

	TEST_METHOD(GetLandscapeLayout_DescribesTestLandscape)
	{
		// The fixture landscape is 2x2 components of 1 section with 7 quads, centred on the origin at scale 100.
		const FIntPoint Resolution = GetValue<FIntPoint>([this] { return Subsystem->GetLandscapeResolution(Landscape); });
		ASSERT_THAT(IsTrue(Resolution == FIntPoint(15, 15)));
		// A script derives the component count from the resolution and the component size.
		ASSERT_THAT(IsTrue((Resolution - FIntPoint(1, 1)) / Landscape->ComponentSizeQuads == FIntPoint(2, 2)));
	}

	TEST_METHOD(LandscapeGetLoadedBounds_IsReflectedForPython)
	{
		// The subsystem has no bounds getter: scripts read the world-space bounds of the loaded components from the actor.
		const UFunction* Function = ALandscape::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(ALandscape, GetLoadedBounds));
		ASSERT_THAT(IsNotNull(Function));
		ASSERT_THAT(IsTrue(Function->HasMetaData(TEXT("PythonCallable")) && !Function->HasAnyFunctionFlags(FUNC_BlueprintCallable)));

		const FBox Bounds = Landscape->GetLoadedBounds();
		ASSERT_THAT(IsTrue(FVector2D(Bounds.Min).Equals(FVector2D(-700.0, -700.0), 0.01) && FVector2D(Bounds.Max).Equals(FVector2D(700.0, 700.0), 0.01),
			FString::Printf(TEXT("Bounds were %s"), *Bounds.ToString())));

		ASSERT_THAT(IsTrue(GetDefault<ALandscape>()->GetLoadedBounds().IsValid == 0, TEXT("A landscape without landscape info has no bounds and must not crash.")));
	}

	TEST_METHOD(LandscapeMaterialAttribute_IsUndoable)
	{
		// Python assigns landscape.landscape_material by invoking the property's BlueprintSetter through reflection, which the subsystem
		// relies on instead of wrapping. The test takes the same route, so it needs no export of the setter.
		UMaterial* Material = CreateMaterialWithTargetLayers({ TEXT("Grass") });
		UMaterialInterface* const InitialMaterial = Landscape->LandscapeMaterial;
		ASSERT_THAT(IsTrue(InitialMaterial != Material));

		{
			const FScopedTransaction Transaction(INVTEXT("Set landscape material"));
			// AActor::ProcessEvent runs nothing in a world whose actors aren't initialised unless this guard is active; the Python glue sets it around every call.
			FEditorScriptExecutionGuard ScriptGuard;
			UFunction* Setter = Landscape->FindFunctionChecked(GET_FUNCTION_NAME_CHECKED(ALandscapeProxy, EditorSetLandscapeMaterial));
			struct { UMaterialInterface* NewLandscapeMaterial; } Params{ Material };
			Landscape->ProcessEvent(Setter, &Params);
		}
		ASSERT_THAT(IsTrue(Landscape->LandscapeMaterial == Material));

		GEditor->UndoTransaction();
		ASSERT_THAT(IsTrue(Landscape->LandscapeMaterial == InitialMaterial, TEXT("The engine setter must call Modify() so the attribute write is undoable.")));
	}

	TEST_METHOD(RetrieveTargetLayerNamesFromMaterial_ReturnsLayersTheMaterialSamples)
	{
		UMaterial* Material = CreateMaterialWithTargetLayers({ TEXT("Grass"), TEXT("Rock") });
		ASSERT_THAT(IsTrue(GetValue<TArray<FName>>([this, Material] { return Subsystem->RetrieveTargetLayerNamesFromMaterial(Material); }) == TArray<FName>({ TEXT("Grass"), TEXT("Rock") })));
	}

	TEST_METHOD(RetrieveTargetLayerNamesFromMaterial_RaisesForNoneMaterial)
	{
		ExpectRaised([this] { Subsystem->RetrieveTargetLayerNamesFromMaterial(nullptr); }, TEXT("material is None"));
	}

	TEST_METHOD(AddTargetLayer_AddsTargetLayerWithoutLayerInfo)
	{
		const TArray<FName> InitialNames = GetTargetLayerNamesOf(Landscape);
		AddTargetLayer(TEXT("Grass"), nullptr);

		TArray<FName> Names;
		ExpectNotRaised([this, &Names] { Names = Landscape->GetTargetLayerNames_Script(); });
		ASSERT_THAT(AreEqual(InitialNames.Num() + 1, Names.Num()));
		ASSERT_THAT(IsTrue(Names.Contains(TEXT("Grass"))));
		ASSERT_THAT(IsNull(GetValue<ULandscapeLayerInfoObject*>([this] { return Landscape->GetTargetLayerInfo_Script(TEXT("Grass")); })));
		ASSERT_THAT(IsTrue(Landscape->GetLandscapeInfo()->GetLayerInfoIndex(FName(TEXT("Grass"))) != INDEX_NONE, TEXT("The landscape info lists the new target layer.")));
	}

	TEST_METHOD(GetTargetLayerNames_ListsTargetLayersWithAndWithoutLayerInfo)
	{
		AddTargetLayer(TEXT("Grass"), nullptr);
		AddTargetLayer(TEXT("Rock"), CreateTransientLayerInfo(TEXT("Rock")));

		const TArray<FName> Names = Landscape->GetTargetLayerNames_Script();
		ASSERT_THAT(IsTrue(Names.Contains(TEXT("Grass")), TEXT("A script has to see a target layer without a layer info to give it one.")));
		ASSERT_THAT(IsTrue(Names.Contains(TEXT("Rock"))));

		// GetTargetLayerNames, which the merge uses, only lists target layers that have a layer info
		const TArray<FName> NamesWithLayerInfo = Landscape->GetTargetLayerNames();
		ASSERT_THAT(IsFalse(NamesWithLayerInfo.Contains(TEXT("Grass"))));
		ASSERT_THAT(IsTrue(NamesWithLayerInfo.Contains(TEXT("Rock"))));
	}

	TEST_METHOD(GetTargetLayerNames_IncludesVisibilityLayerOnlyOnRequest)
	{
		ASSERT_THAT(IsNotNull(ALandscapeProxy::VisibilityLayer));
		const FName VisibilityLayerName = ALandscapeProxy::VisibilityLayer->GetLayerName();
		// A landscape gets the visibility layer as a target layer when it is loaded, which the freshly created test landscape never was
		Landscape->AddTargetLayer(VisibilityLayerName, FLandscapeTargetLayerSettings());

		ASSERT_THAT(IsFalse(Landscape->GetTargetLayerNames_Script().Contains(VisibilityLayerName)));
		ASSERT_THAT(IsTrue(Landscape->GetTargetLayerNames_Script(/*bInIncludeVisibilityLayer = */true).Contains(VisibilityLayerName)));
	}

	TEST_METHOD(AddTargetLayer_AddsTargetLayerWithLayerInfo)
	{
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(TEXT("Grass"));
		AddTargetLayer(TEXT("Grass"), LayerInfo);
		ASSERT_THAT(IsTrue(GetValue<ULandscapeLayerInfoObject*>([this] { return Landscape->GetTargetLayerInfo_Script(TEXT("Grass")); }) == LayerInfo));
		ASSERT_THAT(IsTrue(Landscape->GetLandscapeInfo()->GetLayerInfoByName(TEXT("Grass")) == LayerInfo));
	}

	TEST_METHOD(AddTargetLayer_IsUndoable)
	{
		{
			const FScopedTransaction Transaction(INVTEXT("Add target layer"));
			AddTargetLayer(TEXT("Grass"), nullptr);
		}
		GEditor->UndoTransaction();
		ASSERT_THAT(IsFalse(GetTargetLayerNamesOf(Landscape).Contains(TEXT("Grass"))));
	}

	TEST_METHOD(AddTargetLayer_RaisesForExistingName)
	{
		AddTargetLayer(TEXT("Grass"), nullptr);
		ExpectRaised([this] { Landscape->AddTargetLayer_Script(TEXT("Grass"), nullptr); }, TEXT("already has a target layer named 'Grass'"));
	}

	TEST_METHOD(AddTargetLayer_RaisesForLayerInfoOfAnotherLayer)
	{
		ULandscapeLayerInfoObject* RockLayerInfo = CreateTransientLayerInfo(TEXT("Rock"));
		ExpectRaised([this, RockLayerInfo] { Landscape->AddTargetLayer_Script(TEXT("Grass"), RockLayerInfo); }, TEXT("is for layer 'Rock', not 'Grass'"));
		ASSERT_THAT(IsFalse(GetTargetLayerNamesOf(Landscape).Contains(TEXT("Grass"))));
	}

	TEST_METHOD(RemoveTargetLayer_RemovesTargetLayerAndIsUndoable)
	{
		AddTargetLayer(TEXT("Grass"), CreateTransientLayerInfo(TEXT("Grass")));
		{
			const FScopedTransaction Transaction(INVTEXT("Remove target layer"));
			ExpectNotRaised([this] { Landscape->RemoveTargetLayer_Script(TEXT("Grass")); });
		}
		ASSERT_THAT(IsFalse(GetTargetLayerNamesOf(Landscape).Contains(TEXT("Grass"))));
		ASSERT_THAT(IsTrue(Landscape->GetLandscapeInfo()->GetLayerInfoIndex(FName(TEXT("Grass"))) == INDEX_NONE));

		GEditor->UndoTransaction();
		ASSERT_THAT(IsTrue(GetTargetLayerNamesOf(Landscape).Contains(TEXT("Grass")), TEXT("Undo restores the target layer.")));
	}

	TEST_METHOD(RemoveTargetLayer_RemovesTargetLayerWithoutLayerInfo)
	{
		AddTargetLayer(TEXT("Grass"), nullptr);
		ExpectNotRaised([this] { Landscape->RemoveTargetLayer_Script(TEXT("Grass")); });
		ASSERT_THAT(IsFalse(GetTargetLayerNamesOf(Landscape).Contains(TEXT("Grass"))));
		ASSERT_THAT(IsTrue(Landscape->GetLandscapeInfo()->GetLayerInfoIndex(FName(TEXT("Grass"))) == INDEX_NONE, TEXT("The landscape info no longer lists the target layer.")));
	}

	TEST_METHOD(RemoveTargetLayer_RaisesForUnknownTargetLayer)
	{
		ExpectRaised([this] { Landscape->RemoveTargetLayer_Script(TEXT("Missing")); }, TEXT("no target layer named 'Missing'"));
	}

	TEST_METHOD(RemoveTargetLayer_RaisesForVisibilityLayer)
	{
		ASSERT_THAT(IsNotNull(ALandscapeProxy::VisibilityLayer));
		const FName VisibilityLayerName = ALandscapeProxy::VisibilityLayer->GetLayerName();
		// A landscape gets the visibility layer as a target layer when it is loaded, which the freshly created test landscape never was
		Landscape->AddTargetLayer(VisibilityLayerName, FLandscapeTargetLayerSettings());

		ExpectRaised([this, VisibilityLayerName] { Landscape->RemoveTargetLayer_Script(VisibilityLayerName); }, TEXT("is the visibility layer"));
		ASSERT_THAT(IsTrue(Landscape->GetTargetLayers().Contains(VisibilityLayerName), TEXT("A rejected call must leave the visibility layer in place.")));
	}

	TEST_METHOD(ScriptFunctions_RaiseForLandscapeOutsideTheEditorWorld)
	{
		UWorld* GameWorld = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld = */false);
		ON_SCOPE_EXIT { GameWorld->DestroyWorld(/*bInformEngineOfWorld = */false); };
		ALandscape* GameLandscape = GameWorld->SpawnActor<ALandscape>();
		ASSERT_THAT(IsNotNull(GameLandscape));

		const TCHAR* ExpectedError = TEXT("is not in the editor world");
		ExpectRaised([GameLandscape] { GameLandscape->CreateEditLayer_Script(TEXT("Other"), nullptr); }, ExpectedError);
		ExpectRaised([GameLandscape] { GameLandscape->DeleteEditLayer_Script(nullptr); }, ExpectedError);
		ExpectRaised([GameLandscape] { GameLandscape->ReorderEditLayer_Script(nullptr, 0); }, ExpectedError);
		ExpectRaised([GameLandscape] { GameLandscape->AddTargetLayer_Script(TEXT("Grass"), nullptr); }, ExpectedError);
		ExpectRaised([GameLandscape] { GameLandscape->SetTargetLayerInfo_Script(TEXT("Grass"), nullptr); }, ExpectedError);
		ExpectRaised([GameLandscape] { GameLandscape->RemoveTargetLayer_Script(TEXT("Grass")); }, ExpectedError);
		ASSERT_THAT(IsTrue(GameLandscape->GetEditLayersConst().IsEmpty() && !GameLandscape->HasTargetLayer(TEXT("Grass")), TEXT("A rejected call must change nothing.")));
	}

	TEST_METHOD(SetTargetLayerInfo_RaisesForVisibilityLayer)
	{
		ASSERT_THAT(IsNotNull(ALandscapeProxy::VisibilityLayer));
		const FName VisibilityLayerName = ALandscapeProxy::VisibilityLayer->GetLayerName();
		Landscape->AddTargetLayer(VisibilityLayerName, FLandscapeTargetLayerSettings());

		// The landscape recognizes its hole data by ALandscapeProxy::VisibilityLayer, so another layer info of that name would not stand in for it
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(VisibilityLayerName);
		ExpectRaised([this, VisibilityLayerName, LayerInfo] { Landscape->SetTargetLayerInfo_Script(VisibilityLayerName, LayerInfo); }, TEXT("is the visibility layer"));
		ASSERT_THAT(IsNull(Landscape->GetTargetLayers()[VisibilityLayerName].LayerInfoObj.Get()));
	}

	TEST_METHOD(RemoveTargetLayer_DeletesWeightDataFromEveryEditLayer)
	{
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(TEXT("Grass"));
		AddTargetLayer(TEXT("Grass"), LayerInfo);
		ExpectNotRaised([this] { Landscape->CreateEditLayer_Script(TEXT("Second"), nullptr); });
		FillTargetLayerOnEveryEditLayer(LayerInfo);
		ASSERT_THAT(AreEqual(2, CountEditLayersUsingLayerInfo(LayerInfo), TEXT("Both edit layers hold weight data before the removal.")));

		ExpectNotRaised([this] { Landscape->RemoveTargetLayer_Script(TEXT("Grass")); });
		ASSERT_THAT(AreEqual(0, CountEditLayersUsingLayerInfo(LayerInfo), TEXT("No edit layer keeps weight data for the removed target layer.")));
	}

	TEST_METHOD(SetTargetLayerInfo_AssignsLayerInfo)
	{
		AddTargetLayer(TEXT("Grass"), nullptr);
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(TEXT("Grass"));

		ExpectNotRaised([this, LayerInfo] { Landscape->SetTargetLayerInfo_Script(TEXT("Grass"), LayerInfo); });
		ASSERT_THAT(IsTrue(GetValue<ULandscapeLayerInfoObject*>([this] { return Landscape->GetTargetLayerInfo_Script(TEXT("Grass")); }) == LayerInfo));
		ASSERT_THAT(IsTrue(Landscape->GetLandscapeInfo()->GetLayerInfoByName(TEXT("Grass")) == LayerInfo));
	}

	TEST_METHOD(SetTargetLayerInfo_RaisesForNoneLayerInfo)
	{
		// Clearing a layer info deletes the weight data painted with it, so a script has to remove the target layer to do that.
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(TEXT("Grass"));
		AddTargetLayer(TEXT("Grass"), LayerInfo);

		ExpectRaised([this] { Landscape->SetTargetLayerInfo_Script(TEXT("Grass"), nullptr); }, TEXT("(InLayerInfo) Value: None is not allowed"));
		ASSERT_THAT(IsTrue(Landscape->GetTargetLayers()[TEXT("Grass")].LayerInfoObj == LayerInfo, TEXT("A rejected call must leave the layer info assigned.")));
	}

	TEST_METHOD(SetTargetLayerInfo_ReplacesLayerInfo)
	{
		AddTargetLayer(TEXT("Grass"), CreateTransientLayerInfo(TEXT("Grass")));
		ULandscapeLayerInfoObject* OtherLayerInfo = CreateTransientLayerInfo(TEXT("Grass"));

		ExpectNotRaised([this, OtherLayerInfo] { Landscape->SetTargetLayerInfo_Script(TEXT("Grass"), OtherLayerInfo); });
		ASSERT_THAT(IsTrue(Landscape->GetTargetLayers()[TEXT("Grass")].LayerInfoObj == OtherLayerInfo));
		ASSERT_THAT(IsTrue(Landscape->GetLandscapeInfo()->GetLayerInfoByName(TEXT("Grass")) == OtherLayerInfo));
	}

	TEST_METHOD(GetTargetLayerInfo_RaisesForUnknownTargetLayer)
	{
		ExpectRaised([this] { Landscape->GetTargetLayerInfo_Script(TEXT("Missing")); }, TEXT("no target layer named 'Missing'"));
	}

	TEST_METHOD(AddTargetLayer_RaisesForNoneName)
	{
		// The C++ function generates a name for NAME_None, which no landscape material samples.
		const int32 InitialCount = GetTargetLayerNamesOf(Landscape).Num();
		ExpectRaised([this] { Landscape->AddTargetLayer_Script(NAME_None, nullptr); }, TEXT("(InName) Value: None is not allowed"));
		ASSERT_THAT(AreEqual(InitialCount, GetTargetLayerNamesOf(Landscape).Num()));
	}

	TEST_METHOD(SetTargetLayerInfo_IsUndoable)
	{
		AddTargetLayer(TEXT("Grass"), nullptr);
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(TEXT("Grass"));
		{
			const FScopedTransaction Transaction(INVTEXT("Set target layer info"));
			ExpectNotRaised([this, LayerInfo] { Landscape->SetTargetLayerInfo_Script(TEXT("Grass"), LayerInfo); });
		}

		GEditor->UndoTransaction();
		ASSERT_THAT(IsNull(Landscape->GetTargetLayers()[TEXT("Grass")].LayerInfoObj.Get()));
	}

	TEST_METHOD(SetTargetLayerInfo_RaisesForLayerInfoOfAnotherLayer)
	{
		ULandscapeLayerInfoObject* GrassLayerInfo = CreateTransientLayerInfo(TEXT("Grass"));
		AddTargetLayer(TEXT("Grass"), GrassLayerInfo);
		AddTargetLayer(TEXT("Rock"), nullptr);
		ExpectRaised([this, GrassLayerInfo] { Landscape->SetTargetLayerInfo_Script(TEXT("Rock"), GrassLayerInfo); }, TEXT("is for layer 'Grass', not 'Rock'"));
		ASSERT_THAT(IsNull(Landscape->GetTargetLayers()[TEXT("Rock")].LayerInfoObj.Get()));
		ExpectRaised([this] { Landscape->SetTargetLayerInfo_Script(TEXT("Missing"), nullptr); }, TEXT("no target layer named 'Missing'"));
	}

	TEST_METHOD(SetBlendGroup_RaisesUnlessBlendMethodUsesTheGroup)
	{
		// GetBlendGroup only returns the group for PremultipliedAlphaBlending, so setting it for another blend method would look like it did nothing.
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(TEXT("Grass"));
		LayerInfo->SetBlendMethod(ELandscapeTargetLayerBlendMethod::FinalWeightBlending, /*bInModify = */false);
		ExpectRaised([LayerInfo] { LayerInfo->SetBlendGroup_Script(TEXT("Ground")); }, TEXT("(InBlendGroup) the blend group is only used by the blend method PremultipliedAlphaBlending"));

		LayerInfo->SetBlendMethod(ELandscapeTargetLayerBlendMethod::PremultipliedAlphaBlending, /*bInModify = */false);
		ExpectNotRaised([LayerInfo] { LayerInfo->SetBlendGroup_Script(TEXT("Ground")); });
		ASSERT_THAT(IsTrue(LayerInfo->GetBlendGroup() == TEXT("Ground")));
	}

	TEST_METHOD(LayerInfoFunctions_AreReflectedForPython)
	{
		// A target layer's settings live on its layer info asset, whose own getters and setters are the script surface for them.
		const UClass* LayerInfoClass = ULandscapeLayerInfoObject::StaticClass();
		for (const TCHAR* FunctionName : {
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetLayerName),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetBlendMethod), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetBlendMethod),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetBlendGroup), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetBlendGroup_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetPhysicalMaterial), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetPhysicalMaterial),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetHardness), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetHardness_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetLayerUsageDebugColor), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetLayerUsageDebugColor_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetMinimumCollisionRelevanceWeight), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetMinimumCollisionRelevanceWeight_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetSplineFalloffModulationTexture), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetSplineFalloffModulationTexture),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetSplineFalloffModulationColorMask), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetSplineFalloffModulationColorMask),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetSplineFalloffModulationTiling), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetSplineFalloffModulationTiling_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetSplineFalloffModulationBias), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetSplineFalloffModulationBias_Script),
			GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, GetSplineFalloffModulationScale), GET_FUNCTION_NAME_STRING_CHECKED(ULandscapeLayerInfoObject, SetSplineFalloffModulationScale_Script) })
		{
			const UFunction* Function = LayerInfoClass->FindFunctionByName(FunctionName);
			if (Function == nullptr)
			{
				Assert.Fail(FString::Printf(TEXT("ULandscapeLayerInfoObject::%s is not a UFUNCTION."), FunctionName));
			}
			else if (!Function->HasMetaData(TEXT("PythonCallable")) || Function->HasAnyFunctionFlags(FUNC_BlueprintCallable))
			{
				Assert.Fail(FString::Printf(TEXT("ULandscapeLayerInfoObject::%s must be PythonCallable and not BlueprintCallable."), FunctionName));
			}
		}

		// Landscapes match the asset to a target layer by its layer name, so scripts must not rename it.
		ASSERT_THAT(IsNull(LayerInfoClass->FindFunctionByName(TEXT("SetLayerName"))));
	}

	TEST_METHOD(LayerInfoSetters_RecordUndoAndRefreshTheLandscape)
	{
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(TEXT("Grass"));
		AddTargetLayer(TEXT("Grass"), LayerInfo);
		const float InitialHardness = LayerInfo->GetHardness();
		const ELandscapeTargetLayerBlendMethod InitialBlendMethod = LayerInfo->GetBlendMethod();
		const FLinearColor InitialDebugColor = LayerInfo->GetLayerUsageDebugColor();
		const ELandscapeTargetLayerBlendMethod NewBlendMethod = InitialBlendMethod == ELandscapeTargetLayerBlendMethod::None
			? ELandscapeTargetLayerBlendMethod::PremultipliedAlphaBlending : ELandscapeTargetLayerBlendMethod::None;

		{
			// The script-facing setters record into whatever transaction is open, as a Python script run through execute_python has.
			const FScopedTransaction Transaction(INVTEXT("Set layer info settings"));
			LayerInfo->SetHardness_Script(0.75f);
			LayerInfo->SetBlendMethod(NewBlendMethod);
			LayerInfo->SetLayerUsageDebugColor_Script(FLinearColor::Red);
		}
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(LayerInfo->GetHardness(), 0.75f)));
		ASSERT_THAT(IsTrue(LayerInfo->GetBlendMethod() == NewBlendMethod));
		ASSERT_THAT(IsTrue(LayerInfo->GetLayerUsageDebugColor().Equals(FLinearColor::Red)));
		ASSERT_THAT(IsTrue(Landscape->GetLandscapeInfo()->GetLayerInfoByName(TEXT("Grass")) == LayerInfo, TEXT("The landscape still maps the target layer to the asset.")));

		GEditor->UndoTransaction();
		ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(LayerInfo->GetHardness(), InitialHardness)));
		ASSERT_THAT(IsTrue(LayerInfo->GetBlendMethod() == InitialBlendMethod));
		ASSERT_THAT(IsTrue(LayerInfo->GetLayerUsageDebugColor().Equals(InitialDebugColor)));
	}

	TEST_METHOD(CreateTargetLayerInfo_CreatesAssetInFolder)
	{
		ULandscapeLayerInfoObject* LayerInfo = nullptr;
		ExpectNotRaised([this, &LayerInfo] { LayerInfo = Subsystem->CreateTargetLayerInfo(TEXT("Grass"), TestAssetFolder); });
		ASSERT_THAT(IsNotNull(LayerInfo));
		ON_SCOPE_EXIT
		{
			DiscardCreatedLayerInfo(LayerInfo);
		};

		ASSERT_THAT(IsTrue(LayerInfo->GetLayerName() == TEXT("Grass")));
		ASSERT_THAT(IsTrue(LayerInfo->GetPackage()->GetName() == TestAssetFolder / TEXT("Grass_LayerInfo"), LayerInfo->GetPackage()->GetName()));
		ASSERT_THAT(IsTrue(LayerInfo->HasAnyFlags(RF_Public | RF_Standalone)));

		// The new asset can be assigned straight away.
		AddTargetLayer(TEXT("Grass"), LayerInfo);
		ASSERT_THAT(IsTrue(GetValue<ULandscapeLayerInfoObject*>([this] { return Landscape->GetTargetLayerInfo_Script(TEXT("Grass")); }) == LayerInfo));
	}

	TEST_METHOD(CreateTargetLayerInfo_RaisesForExistingAsset)
	{
		ULandscapeLayerInfoObject* LayerInfo = nullptr;
		ExpectNotRaised([this, &LayerInfo] { LayerInfo = Subsystem->CreateTargetLayerInfo(TEXT("Rock"), TestAssetFolder); });
		ASSERT_THAT(IsNotNull(LayerInfo));
		ON_SCOPE_EXIT
		{
			DiscardCreatedLayerInfo(LayerInfo);
		};

		ExpectRaised([this] { Subsystem->CreateTargetLayerInfo(TEXT("Rock"), TestAssetFolder); }, TEXT("already exists"));
	}

	TEST_METHOD(CreateTargetLayerInfo_RaisesForInvalidFolder)
	{
		ExpectRaised([this] { Subsystem->CreateTargetLayerInfo(TEXT("Grass"), TEXT("NotAContentFolder")); }, TEXT("is not a valid content folder"));
		ExpectRaised([this] { Subsystem->CreateTargetLayerInfo(NAME_None, TestAssetFolder); }, TEXT("must not be None"));
	}

	TEST_METHOD(GetTargetLayerInfoDefaultFolder_IsAContentFolder)
	{
		const FString Folder = GetValue<FString>([this] { return Subsystem->GetTargetLayerInfoDefaultFolder(); });
		ASSERT_THAT(IsFalse(Folder.IsEmpty()));
		ASSERT_THAT(IsFalse(Folder.EndsWith(TEXT("/"))));
		ASSERT_THAT(IsTrue(FPackageName::IsValidLongPackageName(Folder / TEXT("Grass_LayerInfo")), Folder));
	}

	TEST_METHOD(ExportHeightmapToFile_WritesEditLayerAndMergedHeights)
	{
		const FString EditLayerFile = TestFilePath(TEXT("Layer.png"));
		ExpectNotRaised([this, &EditLayerFile] { Subsystem->ExportHeightmapToFile(Landscape, TEXT("Layer"), EditLayerFile, true); });
		ASSERT_THAT(IsTrue(IFileManager::Get().FileExists(*EditLayerFile)));
		FLandscapeTiledImage ExportedImage;
		ASSERT_THAT(IsTrue(ExportedImage.Load<uint16>(*EditLayerFile).ResultCode != ELandscapeImportResult::Error));
		ASSERT_THAT(IsTrue(ExportedImage.GetResolution() == FIntPoint(15, 15)));

		const FString MergedFile = TestFilePath(TEXT("Merged.r16"));
		ExpectNotRaised([this, &MergedFile] { Subsystem->ExportHeightmapToFile(Landscape, NAME_None, MergedFile, true); });
		ASSERT_THAT(IsTrue(IFileManager::Get().FileExists(*MergedFile)));
		ASSERT_THAT(AreEqual(static_cast<int64>(15 * 15 * sizeof(uint16)), IFileManager::Get().FileSize(*MergedFile)));
	}

	TEST_METHOD(ExportHeightmapToFile_RaisesForUnknownExtension)
	{
		const FString File = TestFilePath(TEXT("Layer.txt"));
		ExpectRaised([this, &File] { Subsystem->ExportHeightmapToFile(Landscape, TEXT("Layer"), File, true); }, TEXT("has no heightmap file format for extension '.txt'"));
		ASSERT_THAT(IsFalse(IFileManager::Get().FileExists(*File)));
	}

	TEST_METHOD(ExportHeightmapToFile_RaisesForUnknownEditLayer)
	{
		ExpectRaised([this] { Subsystem->ExportHeightmapToFile(Landscape, TEXT("Missing"), TestFilePath(TEXT("Missing.png")), true); }, TEXT("no edit layer named 'Missing'"));
	}

	TEST_METHOD(ExportHeightmapToFile_RaisesForTiledExportWithoutWorldPartition)
	{
		ExpectRaised([this] { Subsystem->ExportHeightmapToFile(Landscape, TEXT("Layer"), TestFilePath(TEXT("Tiled.png")), false); }, TEXT("needs a World Partition landscape"));
	}

	TEST_METHOD(ExportHeightmapToFile_RaisesWhenTheFileCannotBeWritten)
	{
		// A folder in the file's place makes the file format's write fail; the formats report nothing themselves.
		const FString File = TestFilePath(TEXT("Blocked.png"));
		ASSERT_THAT(IsTrue(IFileManager::Get().MakeDirectory(*File, /*Tree = */true)));
		ExpectRaised([this, &File] { Subsystem->ExportHeightmapToFile(Landscape, TEXT("Layer"), File, true); }, TEXT("could not be written"));
	}

	TEST_METHOD(ImportHeightmapFromFile_RoundTripsThroughExport)
	{
		const FString File = ExportHeightRamp(TEXT("RoundTrip.png"));
		CreateEditLayer(TEXT("Detail"), nullptr, INDEX_NONE);
		ExpectNotRaised([this, &File] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Detail"), File, false, false); });
		AssertNearlyEqualArrays(GetHeightmapData(TEXT("Layer")), GetHeightmapData(TEXT("Detail")), 0.01, TEXT("Heights imported from the exported file"));
	}

	TEST_METHOD(ImportHeightmapFromFile_FlipsRowsOnRequest)
	{
		// A ramp along Y, so a vertical flip is visible: row Y becomes row 14 - Y.
		const TArray<double> Heights = MakeHeights(FIntPoint(15, 15), [](int32, int32 Y) { return Y * 100.0; });
		ExpectNotRaised([this, &Heights] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), Heights); });
		const FString File = TestFilePath(TEXT("Flip.png"));
		ExpectNotRaised([this, &File] { Subsystem->ExportHeightmapToFile(Landscape, TEXT("Layer"), File, true); });

		CreateEditLayer(TEXT("Detail"), nullptr, INDEX_NONE);
		ExpectNotRaised([this, &File] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Detail"), File, false, true); });
		const TArray<double> Flipped = MakeHeights(FIntPoint(15, 15), [](int32, int32 Y) { return (14 - Y) * 100.0; });
		AssertNearlyEqualArrays(Flipped, GetHeightmapData(TEXT("Detail")), 0.01, TEXT("Heights imported with bFlipY"));
	}

	TEST_METHOD(ImportHeightmapFromFile_ResamplesToFitWhenAsked)
	{
		const FString File = ExportHeightRamp(TEXT("Resample.png"));
		// An 8x8-vertex landscape far from the fixture, so the 15x15 file does not fit.
		ALandscape* Small = CreateLandscapeThroughSubsystem(FVector(100000.0, 0.0, 0.0), FVector(100.0), FIntPoint(1, 1), 1, 7, nullptr);
		ASSERT_THAT(IsNotNull(Small));

		ExpectRaised([this, Small, &File] { Subsystem->ImportHeightmapFromFile(Small, TEXT("Layer"), File, false, false); }, TEXT("is 15x15 but the loaded components are 8x8 vertices"));
		ExpectNotRaised([this, Small, &File] { Subsystem->ImportHeightmapFromFile(Small, TEXT("Layer"), File, true, false); });

		// 14 quads resampled to 7 put every other source vertex on a destination vertex, so the ramp rises 200 cm per vertex.
		const TArray<double> Expected = MakeHeights(FIntPoint(8, 8), [](int32 X, int32) { return X * 200.0; });
		const TArray<double> Heights = GetValue<TArray<double>>([this, Small] { return Subsystem->GetHeightmapData(Small, TEXT("Layer")); });
		AssertNearlyEqualArrays(Expected, Heights, 0.01, TEXT("Heights resampled from 15x15 to 8x8"));
	}

	TEST_METHOD(ImportHeightmapFromFile_IsUndoable)
	{
		const FString File = ExportHeightRamp(TEXT("Undo.png"));
		CreateEditLayer(TEXT("Detail"), nullptr, INDEX_NONE);
		ExpectNotRaised([this, &File] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Detail"), File, false, false); });

		GEditor->UndoTransaction();
		const TArray<double> Heights = GetHeightmapData(TEXT("Detail"));
		ASSERT_THAT(IsTrue(Algo::AllOf(Heights, [](double Height) { return FMath::IsNearlyEqual(Height, 0.0, 0.01); }), TEXT("Undo restores the flat edit layer.")));
	}

	TEST_METHOD(ImportHeightmapFromFile_RaisesForMissingFileUnknownExtensionAndLockedLayer)
	{
		ExpectRaised([this] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Layer"), TestFilePath(TEXT("Missing.png")), false, false); }, TEXT("does not exist"));
		ExpectRaised([this] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Layer"), TestFilePath(TEXT("Layer.txt")), false, false); }, TEXT("has no heightmap file format"));

		const FString File = ExportHeightRamp(TEXT("Locked.png"));
		LockEditLayer(TEXT("Layer"));
		ExpectRaised([this, &File] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Layer"), File, false, false); }, TEXT("edit layer 'Layer' is locked"));
	}

	TEST_METHOD(ImportHeightmapFromFile_ReadsTileSetFromPattern)
	{
		// One exported file named as tile 0,0 is a one-tile set, which exercises the pattern path without a World Partition landscape.
		ExportHeightRamp(TEXT("Tiles_x0_y0.png"));
		CreateEditLayer(TEXT("Detail"), nullptr, INDEX_NONE);
		ExpectNotRaised([this] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Detail"), TestFilePath(TEXT("Tiles_x<x>_y<y>.png")), false, false); });
		AssertNearlyEqualArrays(MakeHeightRamp(), GetHeightmapData(TEXT("Detail")), 0.01, TEXT("Heights imported from a tile pattern"));

		ExpectRaised([this] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Detail"), TestFilePath(TEXT("Missing_x<x>_y<y>.png")), false, false); },
			TEXT("a tile set is named with <x> and <y>"));
	}

	TEST_METHOD(ImportHeightmapFromFile_ReadsRewrittenFileWithinOneFrame)
	{
		// The editor caches decoded landscape images per path until the directory watcher ticks, so a script that reuses one file name
		// within a frame must still get the file it just wrote.
		const FString File = ExportHeightRamp(TEXT("Reused.png"));
		CreateEditLayer(TEXT("Detail"), nullptr, INDEX_NONE);
		ExpectNotRaised([this, &File] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Detail"), File, false, false); });

		TArray<double> Flat;
		Flat.Init(300.0, 15 * 15);
		ExpectNotRaised([this, &Flat] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), Flat); });
		ExpectNotRaised([this, &File] { Subsystem->ExportHeightmapToFile(Landscape, TEXT("Layer"), File, true); });
		ExpectNotRaised([this, &File] { Subsystem->ImportHeightmapFromFile(Landscape, TEXT("Detail"), File, false, false); });
		AssertNearlyEqualArrays(Flat, GetHeightmapData(TEXT("Detail")), 0.01, TEXT("Heights imported from the rewritten file"));
	}

	TEST_METHOD(ImportWeightmapFromFile_RoundTripsThroughExport)
	{
		AddUnblendedTargetLayer(TEXT("Grass"));
		const TArray<float> Weights = MakeWeightRamp();
		ExpectNotRaised([this, &Weights] { Subsystem->SetWeightmapData(Landscape, TEXT("Layer"), TEXT("Grass"), Weights); });
		const FString File = TestFilePath(TEXT("GrassRoundTrip.png"));
		ExpectNotRaised([this, &File] { Subsystem->ExportWeightmapToFile(Landscape, TEXT("Layer"), TEXT("Grass"), File, true); });

		CreateEditLayer(TEXT("Detail"), nullptr, INDEX_NONE);
		ExpectNotRaised([this, &File] { Subsystem->ImportWeightmapFromFile(Landscape, TEXT("Detail"), TEXT("Grass"), File, false, false); });
		const TArray<float> ReadBack = GetValue<TArray<float>>([this] { return Subsystem->GetWeightmapData(Landscape, TEXT("Detail"), TEXT("Grass")); });
		AssertNearlyEqualArrays(Weights, ReadBack, 0.5f / 255.0f, TEXT("Weights imported from the exported file"));
	}

	TEST_METHOD(ImportWeightmapFromFile_RaisesForTargetLayerWithoutLayerInfo)
	{
		AddTargetLayer(TEXT("Grass"), nullptr);
		const FString File = ExportHeightRamp(TEXT("AnyFile.png"));
		ExpectRaised([this, &File] { Subsystem->ImportWeightmapFromFile(Landscape, TEXT("Layer"), TEXT("Grass"), File, false, false); }, TEXT("target layer 'Grass' has no layer info"));
	}

	TEST_METHOD(ExportWeightmapToFile_WritesTargetLayerWeights)
	{
		AddTargetLayer(TEXT("Grass"), CreateTransientLayerInfo(TEXT("Grass")));
		const FString File = TestFilePath(TEXT("Grass.png"));
		ExpectNotRaised([this, &File] { Subsystem->ExportWeightmapToFile(Landscape, TEXT("Layer"), TEXT("Grass"), File, true); });
		ASSERT_THAT(IsTrue(IFileManager::Get().FileExists(*File)));
	}

	TEST_METHOD(ExportWeightmapToFile_RaisesForTargetLayerWithoutLayerInfo)
	{
		AddTargetLayer(TEXT("Grass"), nullptr);
		ExpectRaised([this] { Subsystem->ExportWeightmapToFile(Landscape, TEXT("Layer"), TEXT("Grass"), TestFilePath(TEXT("Grass.png")), true); },
			TEXT("target layer 'Grass' has no layer info"));
	}

	TEST_METHOD(GetHeightmapData_ReadsFlatNewLandscapeAtActorHeight)
	{
		const TArray<double> Heights = GetHeightmapData(TEXT("Layer"));
		ASSERT_THAT(AreEqual(15 * 15, Heights.Num()));
		ASSERT_THAT(IsTrue(Algo::AllOf(Heights, [](double Height) { return FMath::IsNearlyEqual(Height, 0.0, 0.01); }), TEXT("A new landscape is flat at the actor's Z.")));
	}

	TEST_METHOD(SetHeightmapData_RoundTripsThroughGetHeightmapData)
	{
		const TArray<double> Ramp = MakeHeightRamp();
		ExpectNotRaised([this, &Ramp] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), Ramp); });
		AssertNearlyEqualArrays(Ramp, GetHeightmapData(TEXT("Layer")), 0.01, TEXT("Heights read back from the edit layer"));
	}

	TEST_METHOD(SetHeightmapData_IsUndoable)
	{
		ExpectNotRaised([this] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), MakeHeightRamp()); });
		GEditor->UndoTransaction();
		const TArray<double> Heights = GetHeightmapData(TEXT("Layer"));
		ASSERT_THAT(IsTrue(Algo::AllOf(Heights, [](double Height) { return FMath::IsNearlyEqual(Height, 0.0, 0.01); }), TEXT("Undo restores the flat landscape.")));
	}

	TEST_METHOD(GetHeightmapData_ReadsMergedResultAfterWrites)
	{
		// A second edit layer adds 100 cm everywhere, so the merged result differs from both layers.
		ExpectNotRaised([this] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), MakeHeightRamp()); });
		CreateEditLayer(TEXT("Detail"), nullptr, INDEX_NONE);
		TArray<double> Offset;
		Offset.Init(100.0, 15 * 15);
		ExpectNotRaised([this, &Offset] { Subsystem->SetHeightmapData(Landscape, TEXT("Detail"), Offset); });

		// Nothing ticks between the writes and the read, so the read itself has to run the pending merge.
		ASSERT_THAT(IsFalse(Landscape->IsUpToDate(), TEXT("The writes should leave a merge pending.")));
		const TArray<double> Expected = MakeHeights(FIntPoint(15, 15), [](int32 X, int32) { return X * 100.0 + 100.0; });
		AssertNearlyEqualArrays(Expected, GetHeightmapData(NAME_None), 0.01, TEXT("Merged heights"));
		ASSERT_THAT(IsTrue(Landscape->IsUpToDate()));
	}

	TEST_METHOD(GetHeightmapData_ReadsMergedResultInsideTransaction)
	{
		// Scripted editors run a whole script in one transaction, and the engine defers landscape client updates (collision, navigation,
		// foliage) while one is open. The merged textures are still resolved, so the read must not wait for those.
		const FScopedTransaction Transaction(INVTEXT("Script"));
		ExpectNotRaised([this] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), MakeHeightRamp()); });
		AssertNearlyEqualArrays(MakeHeightRamp(), GetHeightmapData(NAME_None), 0.01, TEXT("Merged heights inside a transaction"));
	}

	TEST_METHOD(SetHeightmapData_RaisesForWrongSizeAndNaN)
	{
		ExpectRaised([this] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), { 1.0, 2.0, 3.0 }); }, TEXT("Heights has 3 values but the loaded components are 15x15 vertices"));

		// The clamp in the conversion would store NaN as the maximum height.
		TArray<double> Heights = MakeHeightRamp();
		Heights[7] = std::numeric_limits<double>::quiet_NaN();
		ExpectRaised([this, &Heights] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), Heights); }, TEXT("Heights has NaN at index 7"));
	}

	TEST_METHOD(SetHeightmapData_RaisesForLockedEditLayer)
	{
		LockEditLayer(TEXT("Layer"));
		ExpectRaised([this] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), MakeHeightRamp()); }, TEXT("edit layer 'Layer' is locked"));
	}

	TEST_METHOD(SetHeightmapData_RaisesForTiltedLandscapeAndZeroZScale)
	{
		Landscape->SetActorRotation(FRotator(10.0, 0.0, 0.0));
		ExpectRaised([this] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), MakeHeightRamp()); }, TEXT("is tilted"));
		ExpectRaised([this] { Subsystem->GetHeightmapData(Landscape, TEXT("Layer")); }, TEXT("is tilted"));

		Landscape->SetActorRotation(FRotator::ZeroRotator);
		Landscape->SetActorScale3D(FVector(100.0, 100.0, 0.0));
		ExpectRaised([this] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), MakeHeightRamp()); }, TEXT("has a zero Z scale"));
		ExpectRaised([this] { Subsystem->GetHeightmapData(Landscape, TEXT("Layer")); }, TEXT("has a zero Z scale"));
	}

	TEST_METHOD(SetHeightmapData_RaisesForComputedEditLayer)
	{
		// A splines layer keeps textures of its own, so it can be read, but no tool paints it: its content comes from the splines.
		CreateEditLayer(TEXT("Splines"), ULandscapeEditLayerSplines::StaticClass(), INDEX_NONE);
		ExpectRaised([this] { Subsystem->SetHeightmapData(Landscape, TEXT("Splines"), MakeHeightRamp()); }, TEXT("is computed and can't be written"));
		ExpectNotRaised([this] { Subsystem->GetHeightmapData(Landscape, TEXT("Splines")); });
	}

	TEST_METHOD(SetHeightmapData_ConvertsWorldHeightsThroughActorZAndZScale)
	{
		// At Z scale 200 the storable step is 200 / 128 = 1.5625 cm, which divides the ramp's 100 cm, so the round trip is exact.
		ALandscape* Raised = CreateLandscapeThroughSubsystem(FVector(100000.0, 0.0, 5000.0), FVector(100.0, 100.0, 200.0), FIntPoint(1, 1), 1, 7, nullptr);
		ASSERT_THAT(IsNotNull(Raised));
		const TArray<double> Flat = GetValue<TArray<double>>([this, Raised] { return Subsystem->GetHeightmapData(Raised, TEXT("Layer")); });
		ASSERT_THAT(IsTrue(Algo::AllOf(Flat, [](double Height) { return FMath::IsNearlyEqual(Height, 5000.0, 0.01); }), TEXT("A new landscape is flat at the actor's Z.")));

		const TArray<double> Heights = MakeHeights(FIntPoint(8, 8), [](int32 X, int32) { return 5000.0 + X * 100.0; });
		ExpectNotRaised([this, Raised, &Heights] { Subsystem->SetHeightmapData(Raised, TEXT("Layer"), Heights); });
		AssertNearlyEqualArrays(Heights, GetValue<TArray<double>>([this, Raised] { return Subsystem->GetHeightmapData(Raised, TEXT("Layer")); }), 0.01,
			TEXT("Heights on a raised landscape with Z scale 200"));

		// The stored value the write produced: 100 cm is 64 steps of 1.5625 cm above the mid value, so the scale went into the conversion.
		TArray<uint16> Stored;
		Stored.AddZeroed(8 * 8);
		FLandscapeEditDataInterface LandscapeEdit(Raised->GetLandscapeInfo(), Raised->GetEditLayerConst(FName(TEXT("Layer")))->GetGuid());
		LandscapeEdit.GetHeightDataFast(0, 0, 7, 7, Stored.GetData(), /*Stride = */0);
		ASSERT_THAT(AreEqual(32768, static_cast<int32>(Stored[0])));
		ASSERT_THAT(AreEqual(32768 + 64, static_cast<int32>(Stored[1])));
	}

	TEST_METHOD(SetWeightmapData_RoundTripsThroughGetWeightmapData)
	{
		// A target layer that does not weight-blend keeps its weights in the merged result, so that can be checked against the same values.
		AddUnblendedTargetLayer(TEXT("Grass"));
		const TArray<float> Weights = MakeWeightRamp();
		ExpectNotRaised([this, &Weights] { Subsystem->SetWeightmapData(Landscape, TEXT("Layer"), TEXT("Grass"), Weights); });

		const TArray<float> ReadBack = GetValue<TArray<float>>([this] { return Subsystem->GetWeightmapData(Landscape, TEXT("Layer"), TEXT("Grass")); });
		AssertNearlyEqualArrays(Weights, ReadBack, 0.5f / 255.0f, TEXT("Weights read back from the edit layer"));

		const TArray<float> Merged = GetValue<TArray<float>>([this] { return Subsystem->GetWeightmapData(Landscape, NAME_None, TEXT("Grass")); });
		AssertNearlyEqualArrays(Weights, Merged, 0.5f / 255.0f, TEXT("Merged weights"));
	}

	TEST_METHOD(SetWeightmapData_IsUndoable)
	{
		AddUnblendedTargetLayer(TEXT("Grass"));

		TArray<float> Weights;
		Weights.Init(1.0f, 15 * 15);
		ExpectNotRaised([this, &Weights] { Subsystem->SetWeightmapData(Landscape, TEXT("Layer"), TEXT("Grass"), Weights); });
		GEditor->UndoTransaction();

		const TArray<float> ReadBack = GetValue<TArray<float>>([this] { return Subsystem->GetWeightmapData(Landscape, TEXT("Layer"), TEXT("Grass")); });
		ASSERT_THAT(IsTrue(Algo::AllOf(ReadBack, [](float Weight) { return Weight == 0.0f; }), TEXT("Undo clears the written weights.")));
	}

	TEST_METHOD(SetWeightmapData_RaisesForTargetLayerWithoutLayerInfoAndForWrongSize)
	{
		AddTargetLayer(TEXT("Grass"), nullptr);
		ExpectRaised([this] { Subsystem->SetWeightmapData(Landscape, TEXT("Layer"), TEXT("Grass"), { 1.0f }); }, TEXT("target layer 'Grass' has no layer info"));
		ExpectRaised([this] { Subsystem->GetWeightmapData(Landscape, TEXT("Layer"), TEXT("Grass")); }, TEXT("target layer 'Grass' has no layer info"));

		ExpectNotRaised([this] { Landscape->SetTargetLayerInfo_Script(TEXT("Grass"), CreateTransientLayerInfo(TEXT("Grass"))); });
		ExpectRaised([this] { Subsystem->SetWeightmapData(Landscape, TEXT("Layer"), TEXT("Grass"), { 1.0f }); }, TEXT("Weights has 1 values"));
	}

	/**
	 * Runs Call with a script frame on the stack and checks it raised a script error containing ExpectedSubstring.
	 * Returns whether it did, so a caller that can't continue after a failure can stop with ASSERT_THAT.
	 */
	bool ExpectRaised(TFunction<void()>&& Call, const TCHAR* ExpectedSubstring, const TCHAR* Context = nullptr)
	{
		const FString RaisedError = Capture(MoveTemp(Call));
		return Assert.IsTrue(RaisedError.Contains(ExpectedSubstring),
			FString::Printf(TEXT("%s%sExpected a script error containing \"%s\", got \"%s\"."),
				Context ? Context : TEXT(""), Context ? TEXT(": ") : TEXT(""), ExpectedSubstring, *RaisedError));
	}

	/** Runs Call with a script frame on the stack and checks it raised no script error. Returns whether it raised none. */
	bool ExpectNotRaised(TFunction<void()>&& Call, const TCHAR* Context = nullptr)
	{
		const FString RaisedError = Capture(MoveTemp(Call));
		return Assert.IsTrue(RaisedError.IsEmpty(),
			FString::Printf(TEXT("%s%sExpected no script error, got \"%s\"."),
				Context ? Context : TEXT(""), Context ? TEXT(": ") : TEXT(""), *RaisedError));
	}

	/** Reads the edit layer names from ALandscape directly, not through the subsystem, so assertions don't depend on the code under test. */
	TArray<FName> GetEditLayerNames() const
	{
		TArray<FName> Names;
		for (const ULandscapeEditLayerBase* EditLayer : Landscape->GetEditLayersConst())
		{
			Names.Add(EditLayer->GetLayerName());
		}
		return Names;
	}

	/** Runs Call with a script frame on the stack and returns the script errors it raised, or an empty string. */
	FString Capture(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture ScriptExceptionCapture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return ScriptExceptionCapture.GetCapturedMessage();
	}

	/** Runs a getter that must not raise and returns its value. */
	template<typename ValueType>
	ValueType GetValue(TFunction<ValueType()>&& Getter)
	{
		ValueType Value = ValueType();
		if (!ExpectNotRaised([&Value, &Getter] { Value = Getter(); }))
		{
			return ValueType();
		}
		return Value;
	}

	/** Name of the edit layer Landscape mode targets. Scripts have no access to the selection; create, delete and move must preserve it. */
	FName GetActiveEditLayer()
	{
		return Landscape->GetEditLayerConst(Landscape->GetSelectedEditLayerIndex())->GetLayerName();
	}

	// Success-path helpers: each checks the call raised nothing and reports whether it did (CreateEditLayer returns None on
	// failure). Raise paths call the function under test inline in ExpectRaised.

	ULandscapeEditLayerBase* CreateEditLayer(FName EditLayerName, UClass* EditLayerType, int32 EditLayerStackIndex)
	{
		ULandscapeEditLayerBase* Created = nullptr;
		if (!ExpectNotRaised([this, EditLayerName, EditLayerType, EditLayerStackIndex, &Created]
			{
				Created = Landscape->CreateEditLayer_Script(EditLayerName, EditLayerType);
				// The script API creates on top of the stack : another position is a reorder
				if ((Created != nullptr) && (EditLayerStackIndex != INDEX_NONE))
				{
					Landscape->ReorderEditLayer_Script(Created, EditLayerStackIndex);
				}
			}))
		{
			return nullptr;
		}
		return Created;
	}

	/** Locks an edit layer through the layer's own setter, which is the script path for lock state. Not transacted. */
	void LockEditLayer(FName EditLayerName)
	{
		for (ULandscapeEditLayerBase* EditLayer : Landscape->GetEditLayers())
		{
			if (EditLayer->GetLayerName() == EditLayerName)
			{
				ExpectNotRaised([EditLayer] { EditLayer->SetLocked_Script(true); });
				return;
			}
		}
		Assert.Fail(FString::Printf(TEXT("No edit layer named '%s' to lock."), *EditLayerName.ToString()));
	}

	bool DeleteEditLayer(FName EditLayerName)
	{
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(EditLayerName);
		return ExpectNotRaised([this, EditLayer] { Landscape->DeleteEditLayer_Script(EditLayer); });
	}

	bool MoveEditLayer(FName EditLayerName, int32 NewEditLayerStackIndex)
	{
		ULandscapeEditLayerBase* EditLayer = Landscape->GetEditLayer(EditLayerName);
		return ExpectNotRaised([this, EditLayer, NewEditLayerStackIndex] { Landscape->ReorderEditLayer_Script(EditLayer, NewEditLayerStackIndex); });
	}

	/** Selects an edit layer the way the user does: through Landscape mode when it is editing this landscape, on the landscape otherwise. */
	void SetActiveEditLayer(FName EditLayerName)
	{
		const int32 EditLayerIndex = Landscape->GetLayerIndex(EditLayerName);
		if (EditLayerIndex == INDEX_NONE)
		{
			Assert.Fail(FString::Printf(TEXT("No edit layer named '%s' to select."), *EditLayerName.ToString()));
			return;
		}

		FEdModeLandscape* LandscapeEdMode = static_cast<FEdModeLandscape*>(GLevelEditorModeTools().GetActiveMode(FBuiltinEditorModes::EM_Landscape));
		if (LandscapeEdMode && LandscapeEdMode->GetLandscape() == Landscape)
		{
			LandscapeEdMode->SetSelectedEditLayer(EditLayerIndex);
		}
		else
		{
			Landscape->SetSelectedEditLayerIndex(EditLayerIndex);
		}
	}

	/** Leaves Landscape mode, as a Python script running with the mode closed would find the editor. Returns whether it is closed. */
	static bool CloseLandscapeMode()
	{
		FEditorModeTools& EditorModeTools = GLevelEditorModeTools();
		EditorModeTools.ActivateMode(FBuiltinEditorModes::EM_Default);
		return EditorModeTools.GetActiveMode(FBuiltinEditorModes::EM_Landscape) == nullptr;
	}

	/** Content folder the layer-info tests create assets in. Nothing is saved, so the packages only ever exist in memory. */
	const FString TestAssetFolder = TEXT("/Game/LandscapeEditorSubsystemTests");

	/** Path of a scratch file under the automation transient folder; the folder is deleted after each test. */
	FString TestFilePath(const TCHAR* Filename) const
	{
		return FPaths::AutomationTransientDir() / TEXT("LandscapeEditorSubsystem") / Filename;
	}

	/** Reads the target layer names from ALandscape directly, not through the subsystem, so assertions don't depend on the code under test. */
	static TArray<FName> GetTargetLayerNamesOf(const ALandscape* InLandscape)
	{
		TArray<FName> Names;
		InLandscape->GetTargetLayers().GenerateKeyArray(Names);
		return Names;
	}

	/** A transient material whose only expressions sample the given landscape layers, so it declares exactly those target layers. */
	static UMaterial* CreateMaterialWithTargetLayers(const TArray<FName>& PaintLayerNames)
	{
		UMaterial* Material = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		for (const FName PaintLayerName : PaintLayerNames)
		{
			UMaterialExpressionLandscapeLayerWeight* Expression = NewObject<UMaterialExpressionLandscapeLayerWeight>(Material);
			Expression->ParameterName = PaintLayerName;
			Material->GetExpressionCollection().AddExpression(Expression);
		}
		Material->UpdateCachedExpressionData();
		return Material;
	}

	/** A transient layer info for PaintLayerName; the subsystem's own CreateTargetLayerInfo creates real packages and has its own tests. */
	static ULandscapeLayerInfoObject* CreateTransientLayerInfo(FName PaintLayerName)
	{
		ULandscapeLayerInfoObject* LayerInfo = NewObject<ULandscapeLayerInfoObject>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
		LayerInfo->SetLayerName(PaintLayerName, /*bInModify = */false);
		return LayerInfo;
	}

	/** Lets the garbage collector in AFTER_EACH reclaim an asset created by CreateTargetLayerInfo, so a later test can create the same one. */
	static void DiscardCreatedLayerInfo(ULandscapeLayerInfoObject* LayerInfo)
	{
		if (LayerInfo == nullptr)
		{
			return;
		}
		UPackage* Package = LayerInfo->GetPackage();
		LayerInfo->ClearFlags(RF_Public | RF_Standalone);
		LayerInfo->MarkAsGarbage();
		Package->ClearFlags(RF_Public | RF_Standalone);
		Package->MarkAsGarbage();
	}

	ALandscape* CreateLandscapeThroughSubsystem(FVector Location, FVector Scale, FIntPoint ComponentCount, int32 SectionsPerComponent, int32 QuadsPerSection, UMaterialInterface* Material)
	{
		ALandscape* Created = nullptr;
		if (!ExpectNotRaised([this, Location, Scale, ComponentCount, SectionsPerComponent, QuadsPerSection, Material, &Created]
			{
				Created = Subsystem->CreateLandscape(Location, FRotator::ZeroRotator, Scale, ComponentCount, SectionsPerComponent, QuadsPerSection, Material, 2);
			}))
		{
			return nullptr;
		}
		return Created;
	}

	bool AddTargetLayer(FName PaintLayerName, ULandscapeLayerInfoObject* LayerInfo)
	{
		return ExpectNotRaised([this, PaintLayerName, LayerInfo] { Landscape->AddTargetLayer_Script(PaintLayerName, LayerInfo); });
	}

	/** Adds PaintLayerName with a transient layer info that does not weight-blend, so the merged result holds its weights as written. */
	void AddUnblendedTargetLayer(FName PaintLayerName)
	{
		ULandscapeLayerInfoObject* LayerInfo = CreateTransientLayerInfo(PaintLayerName);
		LayerInfo->SetBlendMethod(ELandscapeTargetLayerBlendMethod::None, /*bInModify = */false);
		AddTargetLayer(PaintLayerName, LayerInfo);
	}

	TArray<double> GetHeightmapData(FName EditLayerName)
	{
		return GetValue<TArray<double>>([this, EditLayerName] { return Subsystem->GetHeightmapData(Landscape, EditLayerName); });
	}

	/** Writes the height ramp to the fixture's base edit layer and exports it; returns the file path. */
	FString ExportHeightRamp(const TCHAR* Filename)
	{
		ExpectNotRaised([this] { Subsystem->SetHeightmapData(Landscape, TEXT("Layer"), MakeHeightRamp()); });
		const FString File = TestFilePath(Filename);
		ExpectNotRaised([this, &File] { Subsystem->ExportHeightmapToFile(Landscape, TEXT("Layer"), File, true); });
		return File;
	}

	/** Heights for a Resolution.X by Resolution.Y vertex grid, HeightAt(X, Y) per vertex, in the row-major order the subsystem's arrays use. */
	static TArray<double> MakeHeights(FIntPoint Resolution, TFunctionRef<double(int32 X, int32 Y)> HeightAt)
	{
		TArray<double> Heights;
		Heights.Reserve(Resolution.X * Resolution.Y);
		for (int32 Y = 0; Y < Resolution.Y; ++Y)
		{
			for (int32 X = 0; X < Resolution.X; ++X)
			{
				Heights.Add(HeightAt(X, Y));
			}
		}
		return Heights;
	}

	/** Heights for the 15x15 fixture rising 100 cm per vertex along X: whole multiples of the storable step (Scale.Z / 128 cm), so a round trip is exact. */
	static TArray<double> MakeHeightRamp()
	{
		return MakeHeights(FIntPoint(15, 15), [](int32 X, int32) { return X * 100.0; });
	}

	/** Weights for the 15x15 fixture rising one 1/255 step per vertex, so a round trip checks distinct stored values. */
	static TArray<float> MakeWeightRamp()
	{
		TArray<float> Weights;
		Weights.Reserve(15 * 15);
		for (int32 Index = 0; Index < 15 * 15; ++Index)
		{
			Weights.Add((Index % 256) / 255.0f);
		}
		return Weights;
	}

	template <typename T>
	void AssertNearlyEqualArrays(const TArray<T>& Expected, const TArray<T>& Actual, T Tolerance, const TCHAR* What)
	{
		if (Expected.Num() != Actual.Num())
		{
			Assert.Fail(FString::Printf(TEXT("%s: expected %d values, got %d."), What, Expected.Num(), Actual.Num()));
			return;
		}
		for (int32 Index = 0; Index < Expected.Num(); ++Index)
		{
			if (!FMath::IsNearlyEqual(Expected[Index], Actual[Index], Tolerance))
			{
				Assert.Fail(FString::Printf(TEXT("%s: value %d is %f, expected %f."), What, Index, Actual[Index], Expected[Index]));
				return;
			}
		}
	}

	/** Gives every component a full-weight allocation of LayerInfo on every edit layer, through the data interface the paint tools use. */
	void FillTargetLayerOnEveryEditLayer(ULandscapeLayerInfoObject* LayerInfo)
	{
		ULandscapeInfo* LandscapeInfo = Landscape->GetLandscapeInfo();
		Landscape->ForEachEditLayerConst([LandscapeInfo, LayerInfo](const ULandscapeEditLayerBase* EditLayer)
		{
			FLandscapeEditDataInterface LandscapeEdit(LandscapeInfo, EditLayer->GetGuid());
			for (const TPair<FIntPoint, ULandscapeComponent*>& Component : LandscapeInfo->XYtoComponentMap)
			{
				Component.Value->FillLayer(LayerInfo, LandscapeEdit);
			}
			return true;
		});
	}

	/** Number of edit layers in which at least one component still has a weightmap allocation for LayerInfo. */
	int32 CountEditLayersUsingLayerInfo(const ULandscapeLayerInfoObject* LayerInfo)
	{
		const ULandscapeInfo* LandscapeInfo = Landscape->GetLandscapeInfo();
		int32 Count = 0;
		Landscape->ForEachEditLayerConst([LandscapeInfo, LayerInfo, &Count](const ULandscapeEditLayerBase* EditLayer)
		{
			for (const TPair<FIntPoint, ULandscapeComponent*>& Component : LandscapeInfo->XYtoComponentMap)
			{
				const TArray<FWeightmapLayerAllocationInfo>& Allocations = Component.Value->GetWeightmapLayerAllocations(EditLayer->GetGuid());
				if (Allocations.ContainsByPredicate([LayerInfo](const FWeightmapLayerAllocationInfo& Allocation) { return Allocation.LayerInfo == LayerInfo; }))
				{
					++Count;
					break;
				}
			}
			return true;
		});
		return Count;
	}

	/** Creates a small 2x2-component landscape through the New Landscape panel, as a user would. Leaves Landscape mode open. */
	static ALandscape* CreateLandscape()
	{
		FEditorModeTools& EditorModeTools = GLevelEditorModeTools();
		EditorModeTools.ActivateMode(FBuiltinEditorModes::EM_Landscape);
		FEdModeLandscape* LandscapeEdMode = static_cast<FEdModeLandscape*>(EditorModeTools.GetActiveMode(FBuiltinEditorModes::EM_Landscape));
		if (LandscapeEdMode == nullptr)
		{
			return nullptr;
		}

		LandscapeEdMode->UISettings->NewLandscape_QuadsPerSection = 7;
		LandscapeEdMode->UISettings->NewLandscape_SectionsPerComponent = 1;
		LandscapeEdMode->UISettings->NewLandscape_ComponentCount = FIntPoint(2, 2);
		LandscapeEdMode->UISettings->NewLandscape_ClampSize();
		LandscapeEdMode->UISettings->NewLandscape_Material = GetDefault<ULandscapeSettings>()->GetDefaultLandscapeMaterial().LoadSynchronous();

		const TSharedRef<FLandscapeEditorDetailCustomization_NewLandscape> NewLandscape =
			MakeShared<FLandscapeEditorDetailCustomization_NewLandscape>();
		NewLandscape->OnCreateButtonClicked();
		return LandscapeEdMode->GetLandscape();
	}
};

PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

#endif // WITH_DEV_AUTOMATION_TESTS
