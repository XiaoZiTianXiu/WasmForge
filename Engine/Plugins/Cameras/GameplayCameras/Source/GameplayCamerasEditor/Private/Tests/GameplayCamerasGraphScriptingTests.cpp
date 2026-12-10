// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/EngineVersionComparison.h"

#if WITH_DEV_AUTOMATION_TESTS && UE_VERSION_NEWER_THAN_OR_EQUAL(6,0,0)

#include "Blueprint/ScriptExceptionCapture.h"
#include "Core/CameraAsset.h"
#include "Core/CameraObjectInterface.h"
#include "Core/CameraRigAsset.h"
#include "Core/CameraRigTransition.h"
#include "Core/CameraShakeAsset.h"
#include "Core/CameraVariableAssets.h"
#include "Core/CameraVariableCollection.h"
#include "Core/ObjectTreeGraphComment.h"
#include "Core/ObjectTreeGraphRootObject.h"
#include "Core/ShakeCameraNode.h"
#include "Directors/SingleCameraDirector.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "GameplayCamerasEditorSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Nodes/Blends/SmoothBlendCameraNode.h"
#include "Nodes/Common/ArrayCameraNode.h"
#include "Nodes/Common/LensParametersCameraNode.h"
#include "Nodes/Common/OffsetCameraNode.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::Cameras::Tests::GraphScripting
{
	FString CaptureScriptErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	const FGameplayCameraGraphPin* FindPin(const TArray<FGameplayCameraGraphPin>& Pins, const TCHAR* Name)
	{
		return Pins.FindByPredicate([Name](const FGameplayCameraGraphPin& Pin) { return Pin.Name == Name; });
	}

	const FName NodeTree(TEXT("NodeTree"));
	const FName Transitions(TEXT("Transitions"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameplayCamerasGraphScriptingTests,
	"AI.GameplayCameras.EditorTools.CameraGraphs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FGameplayCamerasGraphScriptingTests::RunTest(const FString& Parameters)
{
	using namespace UE::Cameras::Tests::GraphScripting;

	UGameplayCamerasEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UGameplayCamerasEditorSubsystem>() : nullptr;
	if (Subsystem == nullptr || GEditor->Trans == nullptr)
	{
		AddError(TEXT("The Gameplay Cameras editor subsystem and the editor's undo buffer exist"));
		return false;
	}

	for (const TCHAR* Name : { TEXT("GetCameraGraphNames"), TEXT("GetCameraGraphObjects"), TEXT("GetCameraGraphNodeClasses"), TEXT("AddCameraGraphNode"),
		TEXT("AddCameraGraphComment"), TEXT("RemoveCameraGraphObject"), TEXT("CopyCameraGraphObjects"), TEXT("GetCameraGraphPins"), TEXT("ConnectCameraGraphPins"),
		TEXT("DisconnectCameraGraphPins"), TEXT("BreakCameraGraphPinLinks"), TEXT("AddCameraGraphArrayPin"), TEXT("RemoveCameraGraphArrayPin"),
		TEXT("GetCameraGraphNodePosition"), TEXT("SetCameraGraphNodePosition"), TEXT("GetCameraGraphNodeComment"), TEXT("SetCameraGraphNodeComment"),
		TEXT("GetCameraGraphCommentBox"), TEXT("SetCameraGraphCommentBox"), TEXT("BuildCameraAsset"), TEXT("GetCameraBuildStatus"),
		TEXT("GetCameraDirector"), TEXT("GetCameraVariables") })
	{
		const UFunction* Function = UGameplayCamerasEditorSubsystem::StaticClass()->FindFunctionByName(Name);
		if (TestNotNull(Name, Function))
		{
			TestTrue(FString::Printf(TEXT("%s is exposed to Python, not Blueprint"), Name),
				Function->HasMetaData(TEXT("PythonCallable")) && !Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
	}

	TStrongObjectPtr<UCameraRigAsset> Rig(NewObject<UCameraRigAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	TestEqual(TEXT("A camera rig has a node tree and transitions"), Subsystem->GetCameraGraphNames(Rig.Get()), TArray<FName>{ NodeTree, Transitions });
	const TArray<UClass*> NodeClasses = Subsystem->GetCameraGraphNodeClasses(Rig.Get(), NodeTree);
	TestTrue(TEXT("The add menu's node classes are listed"), NodeClasses.Contains(UArrayCameraNode::StaticClass()) && NodeClasses.Contains(UOffsetCameraNode::StaticClass()));

	// Build a node tree: the rig's root is an array node with two children.
	UArrayCameraNode* Array = Cast<UArrayCameraNode>(Subsystem->AddCameraGraphNode(Rig.Get(), NodeTree, UArrayCameraNode::StaticClass(), FVector2D(300, 0)));
	UOffsetCameraNode* Offset = Cast<UOffsetCameraNode>(Subsystem->AddCameraGraphNode(Rig.Get(), NodeTree, UOffsetCameraNode::StaticClass(), FVector2D(600, 0)));
	ULensParametersCameraNode* Lens = Cast<ULensParametersCameraNode>(Subsystem->AddCameraGraphNode(Rig.Get(), NodeTree, ULensParametersCameraNode::StaticClass(), FVector2D(600, 200)));
	if (!TestNotNull(TEXT("Array node"), Array) || !TestNotNull(TEXT("Offset node"), Offset) || !TestNotNull(TEXT("Lens node"), Lens))
	{
		return false;
	}
	TestEqual(TEXT("The nodes are in the node tree"), Subsystem->GetCameraGraphObjects(Rig.Get(), NodeTree).Num(), 3);
	if (!TestEqual(TEXT("A new array node starts with two item pins, as in the editor"), Array->Children.Num(), 2))
	{
		return false;
	}

	const int32 QueueLengthBeforeAdd = GEditor->Trans->GetQueueLength();
	UObject* Extra = Subsystem->AddCameraGraphNode(Rig.Get(), NodeTree, UOffsetCameraNode::StaticClass(), FVector2D(900, 0));
	TestEqual(TEXT("Adding a node is one undo step"), GEditor->Trans->GetQueueLength(), QueueLengthBeforeAdd + 1);
	GEditor->UndoTransaction();
	TestFalse(TEXT("Undo removes the added node"), Subsystem->GetCameraGraphObjects(Rig.Get(), NodeTree).Contains(Extra));
	GEditor->RedoTransaction();
	TestTrue(TEXT("Redo restores it"), Subsystem->GetCameraGraphObjects(Rig.Get(), NodeTree).Contains(Extra));
	Subsystem->RemoveCameraGraphObject(Rig.Get(), NodeTree, Extra);
	TestFalse(TEXT("The extra node is deleted"), Subsystem->GetCameraGraphObjects(Rig.Get(), NodeTree).Contains(Extra));
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo restores a deleted node"), Subsystem->GetCameraGraphObjects(Rig.Get(), NodeTree).Contains(Extra));
	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo deletes it again"), Subsystem->GetCameraGraphObjects(Rig.Get(), NodeTree).Num(), 3);

	const int32 QueueLengthBeforeConnect = GEditor->Trans->GetQueueLength();
	Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Rig.Get(), TEXT("RootNode"), Array, TEXT("Self"));
	TestEqual(TEXT("Linking the rig's root pin sets its root node"), Rig->RootNode.Get(), static_cast<UCameraNode*>(Array));
	TestEqual(TEXT("A link is one undo step"), GEditor->Trans->GetQueueLength(), QueueLengthBeforeConnect + 1);
	GEditor->UndoTransaction();
	TestNull(TEXT("Undo removes the link"), Rig->RootNode.Get());
	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo restores it"), Rig->RootNode.Get(), static_cast<UCameraNode*>(Array));

	Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Array, TEXT("Children[0]"), Offset, TEXT("Self"));
	Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Array, TEXT("Children[1]"), Lens, TEXT("Self"));
	TestTrue(TEXT("The array node's children are set"), Array->Children[0] == Offset && Array->Children[1] == Lens);
	const TArray<FGameplayCameraGraphPin> ArrayPins = Subsystem->GetCameraGraphPins(Rig.Get(), NodeTree, Array);
	const FGameplayCameraGraphPin* ChildPin = FindPin(ArrayPins, TEXT("Children[0]"));
	TestTrue(TEXT("Pins list their links"), ChildPin && ChildPin->Kind == TEXT("ArrayItem") && ChildPin->Links.Num() == 1
		&& ChildPin->Links[0].Object == Offset && ChildPin->Links[0].Pin == TEXT("Self"));

	TestEqual(TEXT("An item pin is added at the end"), Subsystem->AddCameraGraphArrayPin(Rig.Get(), NodeTree, Array, TEXT("Children"), -1), FString(TEXT("Children[2]")));
	TestEqual(TEXT("The array grows"), Array->Children.Num(), 3);
	Subsystem->RemoveCameraGraphArrayPin(Rig.Get(), NodeTree, Array, TEXT("Children[2]"));
	TestEqual(TEXT("And shrinks"), Array->Children.Num(), 2);
	TestEqual(TEXT("An index one past the last item also appends"), Subsystem->AddCameraGraphArrayPin(Rig.Get(), NodeTree, Array, TEXT("Children"), 2), FString(TEXT("Children[2]")));
	TestEqual(TEXT("The array grows at the end"), Array->Children.Num(), 3);
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo removes the item pin and keeps the links"), Array->Children.Num() == 2 && Array->Children[0] == Offset && Array->Children[1] == Lens);

	TestEqual(TEXT("A new rig needs building"), Subsystem->GetCameraBuildStatus(Rig.Get()), FString(TEXT("Dirty")));
	const FGameplayCameraBuildResult BuildResult = Subsystem->BuildCameraAsset(Rig.Get());
	TestEqual(TEXT("The scripted node tree builds clean"), BuildResult.Status, FString(TEXT("Clean")));
	TestEqual(TEXT("The status reads back"), Subsystem->GetCameraBuildStatus(Rig.Get()), FString(TEXT("Clean")));

	Subsystem->SetCameraGraphNodePosition(Rig.Get(), NodeTree, Offset, FVector2D(650, 0));
	TestEqual(TEXT("Moving a node keeps the build status"), Subsystem->GetCameraBuildStatus(Rig.Get()), FString(TEXT("Clean")));
	UObjectTreeGraphComment* Note = Subsystem->AddCameraGraphComment(Rig.Get(), NodeTree, TEXT("Note"), FVector2D(0, -200), FVector2D(200, 100));
	Subsystem->RemoveCameraGraphObject(Rig.Get(), NodeTree, Note);
	TestEqual(TEXT("Adding and deleting a comment box keeps the build status"), Subsystem->GetCameraBuildStatus(Rig.Get()), FString(TEXT("Clean")));

	// Transitions: an enter transition with a blend.
	UCameraRigTransition* Transition = Cast<UCameraRigTransition>(Subsystem->AddCameraGraphNode(Rig.Get(), Transitions, UCameraRigTransition::StaticClass(), FVector2D(300, 0)));
	USmoothBlendCameraNode* Blend = Cast<USmoothBlendCameraNode>(Subsystem->AddCameraGraphNode(Rig.Get(), Transitions, USmoothBlendCameraNode::StaticClass(), FVector2D(600, 0)));
	if (!TestNotNull(TEXT("Transition"), Transition) || !TestNotNull(TEXT("Blend"), Blend))
	{
		return false;
	}
	TestEqual(TEXT("Adding a node dirties the build status, as in the editor"), Subsystem->GetCameraBuildStatus(Rig.Get()), FString(TEXT("Dirty")));
	TestEqual(TEXT("An enter transition pin is added"), Subsystem->AddCameraGraphArrayPin(Rig.Get(), Transitions, Rig.Get(), TEXT("EnterTransitions"), -1), FString(TEXT("EnterTransitions[0]")));
	Subsystem->ConnectCameraGraphPins(Rig.Get(), Transitions, Rig.Get(), TEXT("EnterTransitions[0]"), Transition, TEXT("Self"));
	Subsystem->ConnectCameraGraphPins(Rig.Get(), Transitions, Transition, TEXT("Blend"), Blend, TEXT("Self"));
	TestTrue(TEXT("The rig has the enter transition"), Rig->EnterTransitions.Num() == 1 && Rig->EnterTransitions[0] == Transition);
	TestEqual(TEXT("The transition has the blend"), Transition->Blend.Get(), static_cast<UBlendCameraNode*>(Blend));
	Subsystem->DisconnectCameraGraphPins(Rig.Get(), Transitions, Rig.Get(), TEXT("EnterTransitions[0]"), Transition, TEXT("Self"));
	TestTrue(TEXT("Disconnecting clears the item, as in the editor"), Rig->EnterTransitions.Num() == 1 && Rig->EnterTransitions[0] == nullptr);

	// A parameter getter drives a camera parameter; its link is removed whichever of its pins a script names first.
	UCameraObjectInterfaceBlendableParameter* FocalLengthParameter = NewObject<UCameraObjectInterfaceBlendableParameter>(Rig.Get(), NAME_None, RF_Transactional);
	FocalLengthParameter->InterfaceParameterName = TEXT("FocalLength");
	FocalLengthParameter->VariableType = ECameraVariableType::Float;
	Rig->Interface.BlendableParameters.Add(FocalLengthParameter);
	UCameraObjectInterfaceParameterGetter* Getter = Cast<UCameraObjectInterfaceParameterGetter>(
		Subsystem->AddCameraGraphNode(Rig.Get(), NodeTree, UCameraObjectInterfaceParameterGetter::StaticClass(), FVector2D(400, 200)));
	if (!TestNotNull(TEXT("Parameter getter"), Getter))
	{
		return false;
	}
	Getter->ParameterGuid = FocalLengthParameter->GetGuid();
	Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Getter, TEXT("Self"), Lens, TEXT("FocalLength"));
	TestEqual(TEXT("The getter drives the focal length"), Rig->Connections.Connections.Num(), 1);
	Subsystem->DisconnectCameraGraphPins(Rig.Get(), NodeTree, Lens, TEXT("FocalLength"), Getter, TEXT("Self"));
	TestEqual(TEXT("Its link is removed with the input pin named first"), Rig->Connections.Connections.Num(), 0);
	Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Getter, TEXT("Self"), Lens, TEXT("FocalLength"));
	UCameraObjectInterfaceParameterGetter* OtherGetter = Cast<UCameraObjectInterfaceParameterGetter>(
		Subsystem->AddCameraGraphNode(Rig.Get(), NodeTree, UCameraObjectInterfaceParameterGetter::StaticClass(), FVector2D(400, 300)));
	if (!TestNotNull(TEXT("Second parameter getter"), OtherGetter))
	{
		return false;
	}
	OtherGetter->ParameterGuid = FocalLengthParameter->GetGuid();
	TestEqual(TEXT("A camera parameter takes one driver"),
		CaptureScriptErrors([Subsystem, &Rig, OtherGetter, Lens]() { Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, OtherGetter, TEXT("Self"), Lens, TEXT("FocalLength")); }),
		FString::Printf(TEXT("'FocalLength' is already driven by '%s'; disconnect it first"), *Getter->GetName()));
	Subsystem->BreakCameraGraphPinLinks(Rig.Get(), NodeTree, Lens, TEXT("FocalLength"));
	TestEqual(TEXT("Breaking a parameter pin's links removes its connection"), Rig->Connections.Connections.Num(), 0);
	Subsystem->RemoveCameraGraphObject(Rig.Get(), NodeTree, OtherGetter);
	Subsystem->RemoveCameraGraphObject(Rig.Get(), NodeTree, Getter);

	// Layout, comments and node names.
	Subsystem->SetCameraGraphNodePosition(Rig.Get(), NodeTree, Offset, FVector2D(700, 50));
	TestEqual(TEXT("A node's position reads back"), Subsystem->GetCameraGraphNodePosition(Rig.Get(), NodeTree, Offset), FVector2D(700, 50));
	UObjectTreeGraphComment* Comment = Subsystem->AddCameraGraphComment(Rig.Get(), NodeTree, TEXT("Framing"), FVector2D(250, -50), FVector2D(600, 400));
	if (!TestNotNull(TEXT("Comment box"), Comment))
	{
		return false;
	}
	FGameplayCameraGraphCommentBox Box = Subsystem->GetCameraGraphCommentBox(Rig.Get(), NodeTree, Comment);
	TestTrue(TEXT("The comment box keeps its text, position and size"), Box.Text == TEXT("Framing") && Box.Position == FVector2D(250, -50) && Box.Size == FVector2D(600, 400));
	GEditor->UndoTransaction();
	TestFalse(TEXT("Undo removes the comment box in one step"), Subsystem->GetCameraGraphObjects(Rig.Get(), NodeTree).Contains(Comment));
	GEditor->RedoTransaction();
	Box = Subsystem->GetCameraGraphCommentBox(Rig.Get(), NodeTree, Comment);
	TestTrue(TEXT("Redo restores it with its size"), Box.Text == TEXT("Framing") && Box.Size == FVector2D(600, 400));
	Subsystem->SetCameraGraphCommentBox(Rig.Get(), NodeTree, Comment, FVector2D(700, 450), FLinearColor::Red);
	Subsystem->SetCameraGraphNodeComment(Rig.Get(), NodeTree, Comment, TEXT("Framing nodes"));
	Box = Subsystem->GetCameraGraphCommentBox(Rig.Get(), NodeTree, Comment);
	TestTrue(TEXT("Its size, color and text are edited"), Box.Size == FVector2D(700, 450) && Box.Color == FLinearColor::Red && Box.Text == TEXT("Framing nodes"));
	Subsystem->SetCameraGraphNodeComment(Rig.Get(), NodeTree, Offset, TEXT("Shoulder offset"));
	TestEqual(TEXT("A node's comment bubble is edited"), Subsystem->GetCameraGraphNodeComment(Rig.Get(), NodeTree, Offset), FString(TEXT("Shoulder offset")));

	// Copy, within the rig and into another rig with the links among the copies.
	const TArray<UObject*> Duplicates = Subsystem->CopyCameraGraphObjects(Rig.Get(), NodeTree, { Offset }, Rig.Get(), NodeTree, FVector2D(0, 300));
	TestTrue(TEXT("Duplicating makes a new node in the same graph"), Duplicates.Num() == 1 && Duplicates[0] != Offset && Duplicates[0]->IsA<UOffsetCameraNode>()
		&& Subsystem->GetCameraGraphObjects(Rig.Get(), NodeTree).Contains(Duplicates[0]));
	TStrongObjectPtr<UCameraRigAsset> OtherRig(NewObject<UCameraRigAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	const TArray<UObject*> Copies = Subsystem->CopyCameraGraphObjects(Rig.Get(), NodeTree, { Array, Offset, Lens }, OtherRig.Get(), NodeTree, FVector2D::ZeroVector);
	UArrayCameraNode* CopiedArray = nullptr;
	for (UObject* Copy : Copies)
	{
		CopiedArray = CopiedArray ? CopiedArray : Cast<UArrayCameraNode>(Copy);
	}
	TestTrue(TEXT("Copies keep the links among themselves"), Copies.Num() == 3 && CopiedArray && CopiedArray->GetOuter() == OtherRig.Get()
		&& CopiedArray->Children.Num() == 2 && Copies.Contains(CopiedArray->Children[0].Get()) && CopiedArray->Children[0] != Offset
		&& Copies.Contains(CopiedArray->Children[1].Get()) && CopiedArray->Children[1] != Lens
		&& CopiedArray->Children[0]->IsA<UOffsetCameraNode>() && CopiedArray->Children[1]->IsA<ULensParametersCameraNode>());
	if (!CopiedArray)
	{
		return false;
	}
	const TArray<UObject*> OtherRigObjects = Subsystem->GetCameraGraphObjects(OtherRig.Get(), NodeTree);
	TestFalse(TEXT("The copies are in the other rig's node tree"), Copies.ContainsByPredicate([&OtherRigObjects](UObject* Copy) { return !OtherRigObjects.Contains(Copy); }));
	// A node outered to another node, as older rigs can have, is in the graph but cannot be copied along with the rig's own nodes.
	UOffsetCameraNode* NestedNode = NewObject<UOffsetCameraNode>(CopiedArray, NAME_None, RF_Transactional);
	IObjectTreeGraphRootObject* OtherRigRoot = OtherRig.Get();
	OtherRigRoot->AddConnectableObject(UCameraRigAsset::NodeTreeGraphName, NestedNode);
	TestEqual(TEXT("Objects of different outers are not copied together"),
		CaptureScriptErrors([Subsystem, &OtherRig, CopiedArray, NestedNode]()
			{
				Subsystem->CopyCameraGraphObjects(OtherRig.Get(), NodeTree, { CopiedArray, NestedNode }, OtherRig.Get(), NodeTree, FVector2D::ZeroVector);
			}),
		FString::Printf(TEXT("'%s' and '%s' belong to different objects and cannot be copied together"), *CopiedArray->GetName(), *NestedNode->GetName()));

	// Deleting a node breaks its links.
	Subsystem->RemoveCameraGraphObject(Rig.Get(), NodeTree, Lens);
	TestFalse(TEXT("A deleted node leaves the graph"), Subsystem->GetCameraGraphObjects(Rig.Get(), NodeTree).Contains(Lens));
	TestTrue(TEXT("Links to it are broken"), Array->Children.Num() == 2 && Array->Children[1] == nullptr);

	// The editor's rules refuse what its UI refuses.
	TestEqual(TEXT("Two self pins cannot be linked"),
		CaptureScriptErrors([Subsystem, &Rig, Offset, Array]() { Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Offset, TEXT("Self"), Array, TEXT("Self")); }),
		FString(TEXT("'Self' cannot be linked to 'Self': Incompatible pins")));
	TestEqual(TEXT("An unknown pin raises"),
		CaptureScriptErrors([Subsystem, &Rig, Array, Offset]() { Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Array, TEXT("Nope"), Offset, TEXT("Self")); }),
		FString::Printf(TEXT("'%s' has no pin 'Nope'; see GetCameraGraphPins"), *Array->GetName()));
	TestEqual(TEXT("An unknown graph raises"),
		CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->GetCameraGraphObjects(Rig.Get(), TEXT("Nope")); }),
		FString::Printf(TEXT("'%s' has no graph 'Nope'; its graphs are: NodeTree, Transitions"), *Rig->GetName()));
	TestEqual(TEXT("A class the add menu does not offer is refused"),
		CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraGraphNode(Rig.Get(), NodeTree, UCameraRigAsset::StaticClass(), FVector2D::ZeroVector); }),
		FString(TEXT("'CameraRigAsset' cannot be placed in the 'NodeTree' graph; see GetCameraGraphNodeClasses")));
	TestEqual(TEXT("The asset's own node cannot be deleted"),
		CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->RemoveCameraGraphObject(Rig.Get(), NodeTree, Rig.Get()); }),
		FString::Printf(TEXT("'%s' cannot be deleted from the 'NodeTree' graph"), *Rig->GetName()));
	{
		UTransactor* Transactor = GEditor->Trans;
		GEditor->Trans = nullptr;
		const FString Error = CaptureScriptErrors([Subsystem, &Rig, Offset]() { Subsystem->SetCameraGraphNodePosition(Rig.Get(), NodeTree, Offset, FVector2D::ZeroVector); });
		GEditor->Trans = Transactor;
		TestEqual(TEXT("Edits are refused without the editor's undo history, as in a commandlet"), Error,
			FString(TEXT("Camera graph edits need the editor's undo history, which this process does not have; run the script in the editor")));
		TestEqual(TEXT("And change nothing"), Subsystem->GetCameraGraphNodePosition(Rig.Get(), NodeTree, Offset), FVector2D(700, 50));
	}
	TestEqual(TEXT("An array's own pin cannot be linked"),
		CaptureScriptErrors([Subsystem, &Rig, Array, Offset]() { Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Array, TEXT("Children"), Offset, TEXT("Self")); }),
		FString(TEXT("'Children' is an array; link one of its items, adding one with AddCameraGraphArrayPin if needed")));
	TestEqual(TEXT("An existing link is not made twice"),
		CaptureScriptErrors([Subsystem, &Rig, Array, Offset]() { Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Array, TEXT("Children[0]"), Offset, TEXT("Self")); }),
		FString(TEXT("Pin 'Children[0]' is already linked to pin 'Self'")));
	TestEqual(TEXT("A node cannot become its own ancestor"),
		CaptureScriptErrors([Subsystem, &Rig, Array]() { Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Array, TEXT("Children[1]"), Array, TEXT("Self")); }),
		FString(TEXT("'Children[1]' cannot be linked to 'Self': the node would become its own ancestor")));
	Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Array, TEXT("Children[1]"), Offset, TEXT("Self"));
	TestTrue(TEXT("Linking a node elsewhere moves it, clearing its old parent's property"), Array->Children.Num() == 2 && Array->Children[0] == nullptr && Array->Children[1] == Offset);
	{
		// A node that two properties reference, as older or hand-edited assets can have, loses both links.
		Array->Children[0] = Offset;
		Subsystem->BreakCameraGraphPinLinks(Rig.Get(), NodeTree, Offset, TEXT("Self"));
		TestTrue(TEXT("Breaking a self pin's links clears every property that referenced the node"),
			Array->Children.Num() == 2 && Array->Children[0] == nullptr && Array->Children[1] == nullptr);
	}
	Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Array, TEXT("Children[0]"), Offset, TEXT("Self"));
	TestEqual(TEXT("A pin without links cannot have them broken"),
		CaptureScriptErrors([Subsystem, &Rig, Array]() { Subsystem->BreakCameraGraphPinLinks(Rig.Get(), NodeTree, Array, TEXT("Children[1]")); }),
		FString(TEXT("Pin 'Children[1]' has no links")));
	TestEqual(TEXT("A copy cannot go into a graph that does not hold its class"),
		CaptureScriptErrors([Subsystem, &Rig, Offset]() { Subsystem->CopyCameraGraphObjects(Rig.Get(), NodeTree, { Offset }, Rig.Get(), Transitions, FVector2D::ZeroVector); }),
		FString::Printf(TEXT("'%s' cannot be placed in the 'Transitions' graph"), *Offset->GetName()));
	TestEqual(TEXT("An object from another graph is not found"),
		CaptureScriptErrors([Subsystem, &Rig, Transition]() { Subsystem->GetCameraGraphPins(Rig.Get(), NodeTree, Transition); }),
		FString::Printf(TEXT("'%s' is not in the 'NodeTree' graph of '%s'; see GetCameraGraphObjects"), *Transition->GetName(), *Rig->GetName()));
	TestEqual(TEXT("None raises"), CaptureScriptErrors([Subsystem]() { Subsystem->GetCameraGraphNames(nullptr); }),
		FString(TEXT("Pass a camera asset, camera rig or camera shake; got None")));

	// A camera asset's shared transitions graph, and the objects only listing by outer could reach before.
	TStrongObjectPtr<UCameraAsset> CameraAsset(NewObject<UCameraAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	USingleCameraDirector* Director = NewObject<USingleCameraDirector>(CameraAsset.Get(), NAME_None, RF_Transactional);
	Director->CameraRig = Rig.Get();
	CameraAsset->SetCameraDirector(Director);
	TestEqual(TEXT("A camera asset has shared transitions"), Subsystem->GetCameraGraphNames(CameraAsset.Get()), TArray<FName>{ TEXT("SharedTransitions") });
	TestEqual(TEXT("Its camera director is readable"), Subsystem->GetCameraDirector(CameraAsset.Get()), static_cast<UCameraDirector*>(Director));
	const FName SharedTransitions(TEXT("SharedTransitions"));
	UCameraRigTransition* SharedTransition = Cast<UCameraRigTransition>(
		Subsystem->AddCameraGraphNode(CameraAsset.Get(), SharedTransitions, UCameraRigTransition::StaticClass(), FVector2D(300, 0)));
	if (SharedTransition == nullptr)
	{
		AddError(TEXT("AddCameraGraphNode adds a transition to a camera asset's shared transitions"));
		return false;
	}
	TestEqual(TEXT("A shared enter transition pin is added"),
		Subsystem->AddCameraGraphArrayPin(CameraAsset.Get(), SharedTransitions, CameraAsset.Get(), TEXT("EnterTransitions"), -1), FString(TEXT("EnterTransitions[0]")));
	Subsystem->ConnectCameraGraphPins(CameraAsset.Get(), SharedTransitions, CameraAsset.Get(), TEXT("EnterTransitions[0]"), SharedTransition, TEXT("Self"));
	TestTrue(TEXT("The camera asset has the shared enter transition"),
		CameraAsset->GetEnterTransitions().Num() == 1 && CameraAsset->GetEnterTransitions()[0] == SharedTransition);

	TStrongObjectPtr<UCameraShakeAsset> Shake(NewObject<UCameraShakeAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	TestEqual(TEXT("A camera shake has a node tree"), Subsystem->GetCameraGraphNames(Shake.Get()), TArray<FName>{ NodeTree });
	const TArray<UClass*> ShakeNodeClasses = Subsystem->GetCameraGraphNodeClasses(Shake.Get(), NodeTree);
	UClass* const* ShakeNodeClass = ShakeNodeClasses.FindByPredicate(
		[](const UClass* Class) { return Class->GetName() == TEXT("PerlinNoiseLocationShakeCameraNode"); });
	UObject* ShakeNode = ShakeNodeClass ? Subsystem->AddCameraGraphNode(Shake.Get(), NodeTree, *ShakeNodeClass, FVector2D(300, 0)) : nullptr;
	if (!TestNotNull(TEXT("Shake node"), ShakeNode))
	{
		return false;
	}
	Subsystem->ConnectCameraGraphPins(Shake.Get(), NodeTree, Shake.Get(), TEXT("RootNode"), ShakeNode, TEXT("Self"));
	TestEqual(TEXT("Linking the shake's root pin sets its root node"), static_cast<UObject*>(Shake->RootNode.Get()), ShakeNode);
	TStrongObjectPtr<UCameraVariableCollection> Collection(NewObject<UCameraVariableCollection>(GetTransientPackage(), NAME_None, RF_Transactional));
	UFloatCameraVariable* Variable = NewObject<UFloatCameraVariable>(Collection.Get(), NAME_None, RF_Transactional);
	Collection->Variables.Add(Variable);
	TestEqual(TEXT("A collection's camera variables are readable"), Subsystem->GetCameraVariables(Collection.Get()), TArray<UCameraVariableAsset*>{ Variable });
	TestEqual(TEXT("A collection has no camera graph"), CaptureScriptErrors([Subsystem, &Collection]() { Subsystem->GetCameraGraphNames(Collection.Get()); }),
		FString::Printf(TEXT("'%s' is not a camera asset, camera rig or camera shake"), *Collection->GetName()));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
