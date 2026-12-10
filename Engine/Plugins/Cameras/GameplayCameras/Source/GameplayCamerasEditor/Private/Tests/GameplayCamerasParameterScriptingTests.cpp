// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/EngineVersionComparison.h"

#if WITH_DEV_AUTOMATION_TESTS && UE_VERSION_NEWER_THAN_OR_EQUAL(6,0,0)

#include "Blueprint/ScriptExceptionCapture.h"
#include "Core/CameraAsset.h"
#include "Core/CameraObjectInterface.h"
#include "Core/CameraRigTransition.h"
#include "Core/CameraRigAsset.h"
#include "Core/CameraVariableAssets.h"
#include "Core/CameraVariableCollection.h"
#include "Directors/PriorityQueueCameraDirector.h"
#include "Directors/SingleCameraDirector.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameplayCameraComponent.h"
#include "GameplayCamerasEditorSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Nodes/Common/CameraRigCameraNode.h"
#include "Nodes/Blends/SmoothBlendCameraNode.h"
#include "Nodes/Common/LensParametersCameraNode.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::Cameras::Tests::ParameterScripting
{
	FString CaptureScriptErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	const FGameplayCameraParameterInfo* FindInfo(const TArray<FGameplayCameraParameterInfo>& Infos, const TCHAR* Name)
	{
		return Infos.FindByPredicate([Name](const FGameplayCameraParameterInfo& Info) { return Info.Name == Name; });
	}

	const FGameplayCameraParameterOverride* FindOverride(const TArray<FGameplayCameraParameterOverride>& Overrides, const TCHAR* Name)
	{
		return Overrides.FindByPredicate([Name](const FGameplayCameraParameterOverride& Override) { return Override.Name == Name; });
	}

	/** An asset in its own named package: variable removal only looks for references in assets, not in the transient package. */
	template<typename AssetType>
	AssetType* NewTestAsset(const TCHAR* Name)
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/GameplayCamerasParameterScriptingTests/%s"), Name));
		return NewObject<AssetType>(Package, Name, RF_Public | RF_Transactional);
	}

	const FName NodeTree(TEXT("NodeTree"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameplayCamerasParameterScriptingTests,
	"AI.GameplayCameras.EditorTools.CameraParameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FGameplayCamerasParameterScriptingTests::RunTest(const FString& Parameters)
{
	using namespace UE::Cameras::Tests::ParameterScripting;

	UGameplayCamerasEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UGameplayCamerasEditorSubsystem>() : nullptr;
	if (Subsystem == nullptr || GEditor->Trans == nullptr)
	{
		AddError(TEXT("The Gameplay Cameras editor subsystem and the editor's undo buffer exist"));
		return false;
	}

	for (const TCHAR* Name : { TEXT("SetCameraDirectorClass"), TEXT("AddCameraVariable"), TEXT("GetCameraVariableDisplayName"), TEXT("RenameCameraVariable"),
		TEXT("RemoveCameraVariable"), TEXT("GetCameraParameters"), TEXT("AddCameraParameter"), TEXT("AddCameraAssetParameter"), TEXT("RemoveCameraParameter"),
		TEXT("SetCameraParameterType"), TEXT("ExposeCameraNodeParameter"), TEXT("AddCameraParameterGetter"), TEXT("GetCameraParameterDefault"),
		TEXT("SetCameraParameterDefault"), TEXT("GetCameraParameterOverrides"), TEXT("SetCameraParameterOverride"), TEXT("ClearCameraParameterOverride") })
	{
		const UFunction* Function = UGameplayCamerasEditorSubsystem::StaticClass()->FindFunctionByName(Name);
		if (TestNotNull(Name, Function))
		{
			TestTrue(FString::Printf(TEXT("%s is exposed to Python, not Blueprint"), Name),
				Function->HasMetaData(TEXT("PythonCallable")) && !Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
	}

	// Camera rig parameters of each kind.
	TStrongObjectPtr<UCameraRigAsset> Rig(NewTestAsset<UCameraRigAsset>(TEXT("CR_Parameters")));
	const int32 QueueLengthBeforeAdd = GEditor->Trans->GetQueueLength();
	UObject* FieldOfView = Subsystem->AddCameraParameter(Rig.Get(), TEXT("FieldOfView"), TEXT("Float"));
	TestEqual(TEXT("Adding a parameter is one undo step"), GEditor->Trans->GetQueueLength(), QueueLengthBeforeAdd + 1);
	TestTrue(TEXT("A Float parameter is a blendable parameter"), FieldOfView && FieldOfView->IsA<UCameraObjectInterfaceBlendableParameter>()
		&& Rig->Interface.FindBlendableParameterByName(TEXT("FieldOfView")) == FieldOfView);
	Subsystem->AddCameraParameter(Rig.Get(), TEXT("Offset"), TEXT("Vector3d"));
	Subsystem->AddCameraParameter(Rig.Get(), TEXT("Tag"), TEXT("Name"));
	Subsystem->AddCameraParameter(Rig.Get(), TEXT("Actors"), TEXT("Object"), AActor::StaticClass(), true);
	Subsystem->AddCameraParameter(Rig.Get(), TEXT("Director"), TEXT("Object"), UCameraDirector::StaticClass());
	Subsystem->AddCameraParameter(Rig.Get(), TEXT("Tint"), TEXT("Struct"), TBaseStructure<FLinearColor>::Get());
	TArray<FGameplayCameraParameterInfo> Infos = Subsystem->GetCameraParameters(Rig.Get());
	const FGameplayCameraParameterInfo* ActorsInfo = FindInfo(Infos, TEXT("Actors"));
	TestTrue(TEXT("The parameters list with their types"), Infos.Num() == 6 && FindInfo(Infos, TEXT("Offset")) && FindInfo(Infos, TEXT("Offset"))->Type == TEXT("Vector3d")
		&& ActorsInfo && ActorsInfo->Type == TEXT("Object") && ActorsInfo->TypeObject == AActor::StaticClass() && ActorsInfo->bIsArray
		&& FindInfo(Infos, TEXT("Tint")) && FindInfo(Infos, TEXT("Tint"))->TypeObject == TBaseStructure<FLinearColor>::Get());
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo removes the last added parameter"), Subsystem->GetCameraParameters(Rig.Get()).Num(), 5);
	GEditor->RedoTransaction();

	Subsystem->SetCameraParameterType(Rig.Get(), TEXT("FieldOfView"), TEXT("Double"));
	const UCameraObjectInterfaceBlendableParameter* FieldOfViewParameter = Cast<UCameraObjectInterfaceBlendableParameter>(FieldOfView);
	TestTrue(TEXT("A parameter is retyped within its kind"), FieldOfViewParameter && FieldOfViewParameter->VariableType == ECameraVariableType::Double);
	Subsystem->SetCameraParameterType(Rig.Get(), TEXT("Tag"), TEXT("String"), nullptr, true);
	const UCameraObjectInterfaceDataParameter* Tag = Cast<UCameraObjectInterfaceDataParameter>(Rig->Interface.FindDataParameterByName(TEXT("Tag")));
	TestTrue(TEXT("A data parameter is retyped, here to a string array"), Tag && Tag->DataType == ECameraContextDataType::String
		&& Tag->DataContainerType == ECameraContextDataContainerType::Array);
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo restores its type"), Tag && Tag->DataType == ECameraContextDataType::Name && Tag->DataContainerType == ECameraContextDataContainerType::None);

	TestEqual(TEXT("Parameter names are unique"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT("Tag"), TEXT("Float")); }),
		FString(TEXT("'CR_Parameters' already has an interface parameter 'Tag'")));
	TestEqual(TEXT("'None' is not a name"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT("None"), TEXT("Float")); }),
		FString(TEXT("'None' cannot be a parameter name")));
	TestEqual(TEXT("A name is needed"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT(""), TEXT("Float")); }),
		FString(TEXT("Pass a parameter name")));
	TestTrue(TEXT("An unknown type is refused"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT("X"), TEXT("Banana")); })
		.StartsWith(TEXT("Unknown parameter type 'Banana'")));
	TestEqual(TEXT("Blendable parameters are not arrays"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT("X"), TEXT("Float"), nullptr, true); }),
		FString(TEXT("Blendable parameters cannot be arrays")));
	TestEqual(TEXT("A blendable type takes no type object"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT("X"), TEXT("Float"), AActor::StaticClass()); }),
		FString(TEXT("Float parameters take no type object")));
	TestEqual(TEXT("A blendable struct must be registered"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT("X"), TEXT("BlendableStruct"), TBaseStructure<FVector>::Get()); }),
		FString(TEXT("'Vector' is not a blendable struct type")));
	TestTrue(TEXT("Generated enum entries are not types"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT("X"), TEXT("ECameraVariableType_MAX")); })
		.StartsWith(TEXT("Unknown parameter type 'ECameraVariableType_MAX'")));
	TestEqual(TEXT("Blendable value structs are not data types"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT("X"), TEXT("Struct"), TBaseStructure<FVector>::Get()); }),
		FString(TEXT("'Vector' values are blendable; add a parameter of the blendable type instead")));
	TestEqual(TEXT("An Enum parameter needs its enum"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameter(Rig.Get(), TEXT("X"), TEXT("Enum")); }),
		FString(TEXT("Enum parameters need an enum; got None")));
	TestEqual(TEXT("A type change cannot cross kinds"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->SetCameraParameterType(Rig.Get(), TEXT("FieldOfView"), TEXT("Name")); }),
		FString(TEXT("'FieldOfView' is a blendable parameter and Name is a data type; remove the parameter and add a new one")));
	TestEqual(TEXT("An unknown parameter raises"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->RemoveCameraParameter(Rig.Get(), TEXT("Nope")); }),
		FString(TEXT("'CR_Parameters' has no interface parameter 'Nope'; see GetCameraParameters")));
	TestEqual(TEXT("None raises"), CaptureScriptErrors([Subsystem]() { Subsystem->GetCameraParameters(nullptr); }),
		FString(TEXT("Pass a camera asset, camera rig or camera shake; got None")));

	// Expose a node pin and add a getter; defaults exist once built.
	ULensParametersCameraNode* Lens = Cast<ULensParametersCameraNode>(Subsystem->AddCameraGraphNode(Rig.Get(), NodeTree, ULensParametersCameraNode::StaticClass(), FVector2D(300, 0)));
	if (!TestNotNull(TEXT("Lens node"), Lens))
	{
		return false;
	}
	Subsystem->ConnectCameraGraphPins(Rig.Get(), NodeTree, Rig.Get(), TEXT("RootNode"), Lens, TEXT("Self"));
	TestEqual(TEXT("Defaults need a build"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->GetCameraParameterDefault(Rig.Get(), TEXT("FieldOfView")); }),
		FString(TEXT("'FieldOfView' has no default value until 'CR_Parameters' is built; see BuildCameraAsset")));
	UObject* FocalLength = Subsystem->ExposeCameraNodeParameter(Rig.Get(), NodeTree, Lens, TEXT("FocalLength"), FVector2D(0, 0));
	TestTrue(TEXT("Exposing a pin adds a parameter named after it"), FocalLength && Rig->Interface.FindBlendableParameterByName(TEXT("FocalLength")) == FocalLength);
	const TArray<FGameplayCameraGraphPin> LensPins = Subsystem->GetCameraGraphPins(Rig.Get(), NodeTree, Lens);
	const FGameplayCameraGraphPin* FocalLengthPin = LensPins.FindByPredicate([](const FGameplayCameraGraphPin& Pin) { return Pin.Name == TEXT("FocalLength"); });
	TestTrue(TEXT("A getter for it drives the pin"), FocalLengthPin && FocalLengthPin->Links.Num() == 1 && FocalLengthPin->Links[0].Object
		&& FocalLengthPin->Links[0].Object->IsA<UCameraObjectInterfaceParameterGetter>());
	ULensParametersCameraNode* OtherLens = Cast<ULensParametersCameraNode>(Subsystem->AddCameraGraphNode(Rig.Get(), NodeTree, ULensParametersCameraNode::StaticClass(), FVector2D(300, 300)));
	TestEqual(TEXT("Exposing keeps parameter names unique"), CaptureScriptErrors([Subsystem, &Rig, OtherLens]() { Subsystem->ExposeCameraNodeParameter(Rig.Get(), NodeTree, OtherLens, TEXT("FocalLength"), FVector2D::ZeroVector); }),
		FString(TEXT("'CR_Parameters' already has an interface parameter 'FocalLength'; rename it first")));
	Subsystem->RemoveCameraGraphObject(Rig.Get(), NodeTree, OtherLens);
	TestEqual(TEXT("A driven pin cannot be exposed again"), CaptureScriptErrors([Subsystem, &Rig, Lens]() { Subsystem->ExposeCameraNodeParameter(Rig.Get(), NodeTree, Lens, TEXT("FocalLength"), FVector2D::ZeroVector); }),
		FString(TEXT("'FocalLength' is already driven; disconnect it first")));
	TestEqual(TEXT("Only camera parameter pins are exposed"), CaptureScriptErrors([Subsystem, &Rig, Lens]() { Subsystem->ExposeCameraNodeParameter(Rig.Get(), NodeTree, Lens, TEXT("Self"), FVector2D::ZeroVector); }),
		FString(TEXT("'Self' is not a camera parameter pin of a camera node; see GetCameraGraphPins")));
	const UCameraObjectInterfaceParameterGetter* Getter = Cast<UCameraObjectInterfaceParameterGetter>(Subsystem->AddCameraParameterGetter(Rig.Get(), NodeTree, TEXT("FieldOfView"), FVector2D(0, 200)));
	TestTrue(TEXT("A getter reads an existing parameter"), Getter && Getter->GetInterfaceParameter() == FieldOfView);
	TestEqual(TEXT("A getter needs an existing parameter"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->AddCameraParameterGetter(Rig.Get(), NodeTree, TEXT("Nope"), FVector2D::ZeroVector); }),
		FString(TEXT("'CR_Parameters' has no interface parameter 'Nope'; see GetCameraParameters")));

	TestEqual(TEXT("The rig builds"), Subsystem->BuildCameraAsset(Rig.Get()).Status, FString(TEXT("Clean")));
	Subsystem->AddCameraParameter(Rig.Get(), TEXT("Unbuilt"), TEXT("Float"));
	TestEqual(TEXT("A parameter added since the build has no default yet"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->SetCameraParameterDefault(Rig.Get(), TEXT("Unbuilt"), TEXT("1.0")); }),
		FString(TEXT("'Unbuilt' has no default value until 'CR_Parameters' is built; see BuildCameraAsset")));
	Subsystem->RemoveCameraParameter(Rig.Get(), TEXT("Unbuilt"));
	TestEqual(TEXT("An exposed parameter defaults to the pin's value"), Subsystem->GetCameraParameterDefault(Rig.Get(), TEXT("FocalLength")), FString(TEXT("35.000000")));
	Subsystem->SetCameraParameterDefault(Rig.Get(), TEXT("FieldOfView"), TEXT("60.0"));
	Subsystem->SetCameraParameterDefault(Rig.Get(), TEXT("Offset"), TEXT("(X=1,Y=2,Z=3)"));
	TestEqual(TEXT("A default value is set from text"), Subsystem->GetCameraParameterDefault(Rig.Get(), TEXT("FieldOfView")), FString(TEXT("60.000000")));
	TestEqual(TEXT("A struct default value is set from text"), Subsystem->GetCameraParameterDefault(Rig.Get(), TEXT("Offset")), FString(TEXT("(X=1.000000,Y=2.000000,Z=3.000000)")));
	TestEqual(TEXT("Text of the wrong type is refused"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->SetCameraParameterDefault(Rig.Get(), TEXT("FieldOfView"), TEXT("wide")); }),
		FString(TEXT("'wide' is not a double value for 'FieldOfView'")));
	TestEqual(TEXT("And changes nothing"), Subsystem->GetCameraParameterDefault(Rig.Get(), TEXT("FieldOfView")), FString(TEXT("60.000000")));
	TestEqual(TEXT("An object path that does not resolve is refused"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->SetCameraParameterDefault(Rig.Get(), TEXT("Director"), TEXT("/Temp/Nope.Nope")); }),
		FString(TEXT("'/Temp/Nope.Nope' is not a TObjectPtr<UCameraDirector> value for 'Director'")));
	Subsystem->SetCameraParameterType(Rig.Get(), TEXT("FieldOfView"), TEXT("Float"));
	TestEqual(TEXT("A parameter retyped since the build has no default of its new type yet"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->SetCameraParameterDefault(Rig.Get(), TEXT("FieldOfView"), TEXT("1.0")); }),
		FString(TEXT("'FieldOfView' has no default value until 'CR_Parameters' is built; see BuildCameraAsset")));
	Subsystem->SetCameraParameterType(Rig.Get(), TEXT("FieldOfView"), TEXT("Double"));

	// Camera asset parameters expose rig parameters; their defaults come from the rig.
	TStrongObjectPtr<UCameraAsset> CameraAsset(NewTestAsset<UCameraAsset>(TEXT("CA_Parameters")));
	USingleCameraDirector* SingleDirector = NewObject<USingleCameraDirector>(CameraAsset.Get(), NAME_None, RF_Transactional);
	SingleDirector->CameraRig = Rig.Get();
	CameraAsset->SetCameraDirector(SingleDirector);
	UCameraAssetInterfaceParameter* CameraFieldOfView = Subsystem->AddCameraAssetParameter(CameraAsset.Get(), TEXT("CameraFieldOfView"), Rig.Get(), TEXT("FieldOfView"));
	TestTrue(TEXT("A camera asset parameter exposes a rig parameter"), CameraFieldOfView && CameraFieldOfView->SourceCameraRig == Rig.Get()
		&& CameraFieldOfView->SourceParameterName == TEXT("FieldOfView"));
	TArray<FGameplayCameraParameterInfo> CameraInfos = Subsystem->GetCameraParameters(CameraAsset.Get());
	TestTrue(TEXT("Its type is known once built"), CameraInfos.Num() == 1 && CameraInfos[0].Type.IsEmpty());
	TestEqual(TEXT("The camera asset builds"), Subsystem->BuildCameraAsset(CameraAsset.Get()).Status, FString(TEXT("Clean")));
	CameraInfos = Subsystem->GetCameraParameters(CameraAsset.Get());
	TestTrue(TEXT("Then it has the rig parameter's type"), CameraInfos.Num() == 1 && CameraInfos[0].Type == TEXT("Double"));
	TestEqual(TEXT("And its default"), Subsystem->GetCameraParameterDefault(CameraAsset.Get(), TEXT("CameraFieldOfView")), FString(TEXT("60.000000")));
	TestTrue(TEXT("Its default is set on the rig"), CaptureScriptErrors([Subsystem, &CameraAsset]() { Subsystem->SetCameraParameterDefault(CameraAsset.Get(), TEXT("CameraFieldOfView"), TEXT("1.0")); })
		.StartsWith(TEXT("A camera asset parameter's default value is its source camera rig parameter's")));
	TestEqual(TEXT("The source must exist"), CaptureScriptErrors([Subsystem, &CameraAsset, &Rig]() { Subsystem->AddCameraAssetParameter(CameraAsset.Get(), TEXT("X"), Rig.Get(), TEXT("Nope")); }),
		FString(TEXT("'CR_Parameters' has no interface parameter 'Nope'; see GetCameraParameters")));
	TestEqual(TEXT("Camera asset parameter names are unique"), CaptureScriptErrors([Subsystem, &CameraAsset, &Rig]() { Subsystem->AddCameraAssetParameter(CameraAsset.Get(), TEXT("CameraFieldOfView"), Rig.Get(), TEXT("FieldOfView")); }),
		FString(TEXT("'CA_Parameters' already has an interface parameter 'CameraFieldOfView'")));
	TestEqual(TEXT("A rig parameter is exposed once"), CaptureScriptErrors([Subsystem, &CameraAsset, &Rig]() { Subsystem->AddCameraAssetParameter(CameraAsset.Get(), TEXT("X"), Rig.Get(), TEXT("FieldOfView")); }),
		FString(TEXT("'CameraFieldOfView' already exposes 'FieldOfView' of 'CR_Parameters'")));
	TestEqual(TEXT("A source camera rig is needed"), CaptureScriptErrors([Subsystem, &CameraAsset]() { Subsystem->AddCameraAssetParameter(CameraAsset.Get(), TEXT("X"), nullptr, TEXT("FieldOfView")); }),
		FString(TEXT("Pass the camera rig whose parameter the camera asset parameter exposes; got None")));
	USmoothBlendCameraNode* SharedBlend = Cast<USmoothBlendCameraNode>(Subsystem->AddCameraGraphNode(CameraAsset.Get(), TEXT("SharedTransitions"), USmoothBlendCameraNode::StaticClass(), FVector2D::ZeroVector));
	TestEqual(TEXT("Camera asset graph pins are not exposed"), CaptureScriptErrors([Subsystem, &CameraAsset, SharedBlend]() { Subsystem->ExposeCameraNodeParameter(CameraAsset.Get(), TEXT("SharedTransitions"), SharedBlend, TEXT("BlendTime"), FVector2D::ZeroVector); }),
		FString(TEXT("Only camera rig and camera shake pins can be exposed as interface parameters")));
	Subsystem->RemoveCameraGraphObject(CameraAsset.Get(), TEXT("SharedTransitions"), SharedBlend);
	TestEqual(TEXT("Camera assets add parameters their own way"), CaptureScriptErrors([Subsystem, &CameraAsset]() { Subsystem->AddCameraParameter(CameraAsset.Get(), TEXT("X"), TEXT("Float")); }),
		FString(TEXT("Add camera asset parameters with AddCameraAssetParameter")));
	TestEqual(TEXT("Nor are they retyped"), CaptureScriptErrors([Subsystem, &CameraAsset]() { Subsystem->SetCameraParameterType(CameraAsset.Get(), TEXT("CameraFieldOfView"), TEXT("Float")); }),
		FString(TEXT("A camera asset parameter has the type of its source camera rig parameter")));

	// Overrides on a camera rig prefab node and on a Gameplay Camera component.
	TStrongObjectPtr<UCameraRigAsset> OuterRig(NewTestAsset<UCameraRigAsset>(TEXT("CR_Outer")));
	UCameraRigCameraNode* Prefab = Cast<UCameraRigCameraNode>(Subsystem->AddCameraGraphNode(OuterRig.Get(), NodeTree, UCameraRigCameraNode::StaticClass(), FVector2D(300, 0)));
	if (!TestNotNull(TEXT("Prefab node"), Prefab))
	{
		return false;
	}
	Prefab->CameraRigReference.SetCameraRig(Rig.Get());
	TArray<FGameplayCameraParameterOverride> Overrides = Subsystem->GetCameraParameterOverrides(Prefab);
	const FGameplayCameraParameterOverride* FieldOfViewOverride = FindOverride(Overrides, TEXT("FieldOfView"));
	TestTrue(TEXT("A reference lists its parameters, not overridden, with their defaults"), FieldOfViewOverride && !FieldOfViewOverride->bIsOverridden
		&& FieldOfViewOverride->Value == TEXT("60.000000"));
	Subsystem->SetCameraParameterOverride(Prefab, NAME_None, TEXT("FieldOfView"), TEXT("45.0"));
	FieldOfViewOverride = FindOverride(Overrides = Subsystem->GetCameraParameterOverrides(Prefab), TEXT("FieldOfView"));
	TestTrue(TEXT("A parameter is overridden with a value"), FieldOfViewOverride && FieldOfViewOverride->bIsOverridden && FieldOfViewOverride->Value == TEXT("45.000000"));
	TestEqual(TEXT("A bad override value is refused"), CaptureScriptErrors([Subsystem, Prefab]() { Subsystem->SetCameraParameterOverride(Prefab, NAME_None, TEXT("Offset"), TEXT("far")); }),
		FString(TEXT("'far' is not a FVector value for 'Offset'")));
	const FGameplayCameraParameterOverride* OffsetOverride = FindOverride(Overrides = Subsystem->GetCameraParameterOverrides(Prefab), TEXT("Offset"));
	TestTrue(TEXT("And leaves it not overridden"), OffsetOverride && !OffsetOverride->bIsOverridden);
	GEditor->UndoTransaction();
	FieldOfViewOverride = FindOverride(Overrides = Subsystem->GetCameraParameterOverrides(Prefab), TEXT("FieldOfView"));
	TestTrue(TEXT("Undo takes an override back"), FieldOfViewOverride && !FieldOfViewOverride->bIsOverridden);
	GEditor->RedoTransaction();
	UCameraObjectInterfaceBlendableParameter* OffsetParameter = Rig->Interface.FindBlendableParameterByName(TEXT("Offset"));
	if (!TestNotNull(TEXT("Offset parameter"), OffsetParameter))
	{
		return false;
	}
	OffsetParameter->bIsVisible = false;
	Subsystem->BuildCameraAsset(Rig.Get());
	Prefab->CameraRigReference.RebuildParameters();
	TestNull(TEXT("A hidden parameter has no override row"), FindOverride(Overrides = Subsystem->GetCameraParameterOverrides(Prefab), TEXT("Offset")));
	TestEqual(TEXT("Nor can it be overridden"), CaptureScriptErrors([Subsystem, Prefab]() { Subsystem->SetCameraParameterOverride(Prefab, NAME_None, TEXT("Offset"), TEXT("(X=0,Y=0,Z=0)")); }),
		FString::Printf(TEXT("The camera reference 'CameraRigReference' of '%s' has no parameter 'Offset'; see GetCameraParameterOverrides"), *Prefab->GetName()));
	TestEqual(TEXT("An unknown parameter raises"), CaptureScriptErrors([Subsystem, Prefab]() { Subsystem->SetCameraParameterOverride(Prefab, NAME_None, TEXT("Nope"), TEXT("1")); }),
		FString::Printf(TEXT("The camera reference 'CameraRigReference' of '%s' has no parameter 'Nope'; see GetCameraParameterOverrides"), *Prefab->GetName()));
	Subsystem->ClearCameraParameterOverride(Prefab, NAME_None, TEXT("FieldOfView"));
	FieldOfViewOverride = FindOverride(Overrides = Subsystem->GetCameraParameterOverrides(Prefab), TEXT("FieldOfView"));
	TestTrue(TEXT("Clearing an override goes back to the default"), FieldOfViewOverride && !FieldOfViewOverride->bIsOverridden && FieldOfViewOverride->Value == TEXT("60.000000"));
	TestEqual(TEXT("Only an override is cleared"), CaptureScriptErrors([Subsystem, Prefab]() { Subsystem->ClearCameraParameterOverride(Prefab, NAME_None, TEXT("FieldOfView")); }),
		FString(TEXT("'FieldOfView' is not overridden")));
	TestEqual(TEXT("An object without a camera reference raises"), CaptureScriptErrors([Subsystem, &Rig]() { Subsystem->GetCameraParameterOverrides(Rig.Get()); }),
		FString(TEXT("'CR_Parameters' has no camera asset, camera rig or camera shake reference")));
	TestEqual(TEXT("A wrong reference name raises"), CaptureScriptErrors([Subsystem, Prefab]() { Subsystem->GetCameraParameterOverrides(Prefab, TEXT("Nope")); }),
		FString::Printf(TEXT("'%s' has no camera reference property 'Nope'"), *Prefab->GetName()));

	TStrongObjectPtr<UGameplayCameraComponent> Component(NewObject<UGameplayCameraComponent>(GetTransientPackage(), NAME_None, RF_Transactional));
	Component->CameraReference.SetCameraAsset(CameraAsset.Get());
	Subsystem->SetCameraParameterOverride(Component.Get(), TEXT("CameraReference"), TEXT("CameraFieldOfView"), TEXT("30.0"));
	const TArray<FGameplayCameraParameterOverride> ComponentOverrides = Subsystem->GetCameraParameterOverrides(Component.Get());
	const FGameplayCameraParameterOverride* ComponentOverride = FindOverride(ComponentOverrides, TEXT("CameraFieldOfView"));
	TestTrue(TEXT("A component's camera reference is overridden too"), ComponentOverride && ComponentOverride->bIsOverridden && ComponentOverride->Value == TEXT("30.000000"));

	// Replacing the camera director.
	UCameraDirector* NewDirector = Subsystem->SetCameraDirectorClass(CameraAsset.Get(), UPriorityQueueCameraDirector::StaticClass());
	TestTrue(TEXT("The director is replaced"), NewDirector && NewDirector->IsA<UPriorityQueueCameraDirector>() && CameraAsset->GetCameraDirector() == NewDirector);
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo restores the previous director"), CameraAsset->GetCameraDirector(), static_cast<UCameraDirector*>(SingleDirector));
	TestEqual(TEXT("The same director class is refused"), CaptureScriptErrors([Subsystem, &CameraAsset]() { Subsystem->SetCameraDirectorClass(CameraAsset.Get(), USingleCameraDirector::StaticClass()); }),
		FString(TEXT("'CA_Parameters' already has a SingleCameraDirector camera director")));
	TestEqual(TEXT("An abstract director class is refused"), CaptureScriptErrors([Subsystem, &CameraAsset]() { Subsystem->SetCameraDirectorClass(CameraAsset.Get(), UCameraDirector::StaticClass()); }),
		FString(TEXT("Pass a camera director class that can be created; got CameraDirector")));

	// Camera variables: add, rename, and remove, clearing a reference to the variable in another asset.
	TStrongObjectPtr<UCameraVariableCollection> Collection(NewTestAsset<UCameraVariableCollection>(TEXT("CVC_Parameters")));
	UCameraVariableAsset* Speed = Subsystem->AddCameraVariable(Collection.Get(), UFloatCameraVariable::StaticClass(), TEXT("Speed"));
	if (Speed == nullptr)
	{
		AddError(TEXT("AddCameraVariable returns the new variable"));
		return false;
	}
	TestTrue(TEXT("A variable is added to the collection"), Speed->IsA<UFloatCameraVariable>() && Subsystem->GetCameraVariables(Collection.Get()) == TArray<UCameraVariableAsset*>{ Speed });
	TestEqual(TEXT("With its name"), Subsystem->GetCameraVariableDisplayName(Speed), FString(TEXT("Speed")));
	Subsystem->RenameCameraVariable(Collection.Get(), Speed, TEXT("Velocity"));
	TestEqual(TEXT("A variable is renamed"), Subsystem->GetCameraVariableDisplayName(Speed), FString(TEXT("Velocity")));
	TestEqual(TEXT("An abstract variable class is refused"), CaptureScriptErrors([Subsystem, &Collection]() { Subsystem->AddCameraVariable(Collection.Get(), UCameraVariableAsset::StaticClass(), TEXT("X")); }),
		FString(TEXT("Pass a camera variable class that can be created; got CameraVariableAsset")));
	TestEqual(TEXT("None has no name"), CaptureScriptErrors([Subsystem]() { Subsystem->GetCameraVariableDisplayName(nullptr); }),
		FString(TEXT("Pass a camera variable; got None")));
	TestEqual(TEXT("An empty name is refused"), CaptureScriptErrors([Subsystem, &Collection, Speed]() { Subsystem->RenameCameraVariable(Collection.Get(), Speed, TEXT("")); }),
		FString(TEXT("Pass a name for the camera variable")));
	TStrongObjectPtr<UCameraVariableCollection> OtherCollection(NewTestAsset<UCameraVariableCollection>(TEXT("CVC_Other")));
	TestEqual(TEXT("Renaming a variable of another collection is refused"), CaptureScriptErrors([Subsystem, &OtherCollection, Speed]() { Subsystem->RenameCameraVariable(OtherCollection.Get(), Speed, TEXT("X")); }),
		FString::Printf(TEXT("'%s' is not in 'CVC_Other'; see GetCameraVariables"), *Speed->GetName()));
	TestEqual(TEXT("A variable of another collection is refused"), CaptureScriptErrors([Subsystem, &OtherCollection, Speed]() { Subsystem->RemoveCameraVariable(OtherCollection.Get(), Speed); }),
		FString::Printf(TEXT("'%s' is not in 'CVC_Other'; see GetCameraVariables"), *Speed->GetName()));
	Lens->Modify();
	Lens->Aperture.Variable = Cast<UFloatCameraVariable>(Speed);
	const TArray<UObject*> ChangedAssets = Subsystem->RemoveCameraVariable(Collection.Get(), Speed);
	TestTrue(TEXT("Removing a variable takes it out of the collection"), Subsystem->GetCameraVariables(Collection.Get()).IsEmpty());
	TestTrue(TEXT("And clears references to it, reporting the changed asset"), Lens->Aperture.Variable == nullptr && ChangedAssets == TArray<UObject*>{ Rig.Get() });

	// Removing parameters, as the panels do.
	Subsystem->RemoveCameraParameter(Rig.Get(), TEXT("Tag"));
	GEditor->UndoTransaction();
	TestNotNull(TEXT("Undo restores a removed parameter"), FindInfo(Subsystem->GetCameraParameters(Rig.Get()), TEXT("Tag")));
	GEditor->RedoTransaction();
	Subsystem->RemoveCameraParameter(CameraAsset.Get(), TEXT("CameraFieldOfView"));
	TestTrue(TEXT("Parameters are removed"), !FindInfo(Subsystem->GetCameraParameters(Rig.Get()), TEXT("Tag")) && Subsystem->GetCameraParameters(CameraAsset.Get()).IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
