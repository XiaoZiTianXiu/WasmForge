// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/EngineVersionComparison.h"

#if WITH_DEV_AUTOMATION_TESTS && UE_VERSION_NEWER_THAN_OR_EQUAL(6,0,0)

#include "Core/CameraRigAsset.h"
#include "Curves/CameraRotatorCurve.h"
#include "Curves/CameraSingleCurve.h"
#include "Curves/CameraVectorCurve.h"
#include "Editor.h"
#include "GameplayCamerasEditorSubsystem.h"
#include "IGameplayCamerasLiveEditListener.h"
#include "IGameplayCamerasLiveEditManager.h"
#include "IGameplayCamerasModule.h"
#include "Misc/AutomationTest.h"
#include "Nodes/Common/OffsetCameraNode.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::Cameras::Tests::ScriptPropertyEdits
{
	/** Counts the live edit notifications a camera node gets. */
	class FCountingLiveEditListener : public IGameplayCamerasLiveEditListener
	{
	public:
		int32 NumNotifications = 0;
		FName LastPropertyName;

	protected:
		virtual void OnPostEditChangeProperty(const UCameraNode* InCameraNode, const FPropertyChangedEvent& PropertyChangedEvent) override
		{
			++NumNotifications;
			LastPropertyName = PropertyChangedEvent.GetMemberPropertyName();
		}
	};

	/** Changes a property the way Python's set_editor_property does, outside any asset editor. */
	void EditPropertyAsScriptsDo(UObject& Object, FName PropertyName, TFunctionRef<void()> Change)
	{
		FProperty* Property = Object.GetClass()->FindPropertyByName(PropertyName);
		Object.PreEditChange(Property);
		Change();
		FPropertyChangedEvent ChangedEvent(Property, EPropertyChangeType::ValueSet);
		Object.PostEditChangeProperty(ChangedEvent);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameplayCamerasScriptPropertyEditTests,
	"AI.GameplayCameras.EditorTools.ScriptPropertyEdits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FGameplayCamerasScriptPropertyEditTests::RunTest(const FString& Parameters)
{
	using namespace UE::Cameras;
	using namespace UE::Cameras::Tests::ScriptPropertyEdits;

	UGameplayCamerasEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UGameplayCamerasEditorSubsystem>() : nullptr;
	TSharedPtr<IGameplayCamerasLiveEditManager> LiveEditManager = IGameplayCamerasModule::Get().GetLiveEditManager();
	if (Subsystem == nullptr || GEditor->Trans == nullptr || !LiveEditManager)
	{
		AddError(TEXT("The Gameplay Cameras editor subsystem, the live edit manager and the editor's undo buffer exist"));
		return false;
	}

	// Camera curves are open to scripts, so that unreal.RichCurve's key functions work on spline camera nodes.
	for (const UScriptStruct* CurveStruct : { FCameraSingleCurve::StaticStruct(), FCameraVectorCurve::StaticStruct(), FCameraRotatorCurve::StaticStruct() })
	{
		const FProperty* CurvesProperty = CurveStruct->FindPropertyByName(CurveStruct == FCameraSingleCurve::StaticStruct() ? TEXT("Curve") : TEXT("Curves"));
		TestTrue(FString::Printf(TEXT("%s's curves are script read-write"), *CurveStruct->GetName()), CurvesProperty && CurvesProperty->HasMetaData(TEXT("PythonReadWrite")));
	}

	// A property edit made outside an asset editor dirties the build status and reaches running cameras.
	TStrongObjectPtr<UCameraRigAsset> Rig(NewObject<UCameraRigAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	UOffsetCameraNode* Offset = Cast<UOffsetCameraNode>(Subsystem->AddCameraGraphNode(Rig.Get(), TEXT("NodeTree"), UOffsetCameraNode::StaticClass(), FVector2D::ZeroVector));
	if (!TestNotNull(TEXT("Offset node"), Offset))
	{
		return false;
	}
	Subsystem->ConnectCameraGraphPins(Rig.Get(), TEXT("NodeTree"), Rig.Get(), TEXT("RootNode"), Offset, TEXT("Self"));
	TestEqual(TEXT("The rig builds clean"), Subsystem->BuildCameraAsset(Rig.Get()).Status, FString(TEXT("Clean")));

	FCountingLiveEditListener Listener;
	LiveEditManager->AddListener(Offset, &Listener);
	EditPropertyAsScriptsDo(*Offset, GET_MEMBER_NAME_CHECKED(UOffsetCameraNode, TranslationOffset), [Offset]() { Offset->TranslationOffset.Value = FVector(0.0, 50.0, 0.0); });
	TestEqual(TEXT("A script edit of a node property dirties the rig's build status"), Subsystem->GetCameraBuildStatus(Rig.Get()), FString(TEXT("Dirty")));
	TestTrue(TEXT("And is sent to running cameras, as an edit in the details panel is"), Listener.NumNotifications == 1
		&& Listener.LastPropertyName == GET_MEMBER_NAME_CHECKED(UOffsetCameraNode, TranslationOffset));

	TestEqual(TEXT("Building makes it clean again"), Subsystem->BuildCameraAsset(Rig.Get()).Status, FString(TEXT("Clean")));
	TestEqual(TEXT("And stays clean"), Subsystem->GetCameraBuildStatus(Rig.Get()), FString(TEXT("Clean")));

	// Undo changes the asset too, so it dirties the build status like any other edit: here, undoing a node move.
	Subsystem->SetCameraGraphNodePosition(Rig.Get(), TEXT("NodeTree"), Offset, FVector2D(100.0, 0.0));
	TestEqual(TEXT("Moving a node keeps the build status"), Subsystem->GetCameraBuildStatus(Rig.Get()), FString(TEXT("Clean")));
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undoing the move dirties the build status"), Subsystem->GetCameraBuildStatus(Rig.Get()), FString(TEXT("Dirty")));

	LiveEditManager->RemoveListener(&Listener);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
