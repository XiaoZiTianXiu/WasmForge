// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/ConstructorHelpers.h"
#include "Interfaces/IPluginManager.h"
#include "Engine/SkeletalMesh.h"
#include "MetaHumanCharacterIdentity.h"
#include "MetaHumanCharacterBodyIdentity.h"
#include "SkelMeshDNAUtils.h"
#include "MetaHumanRigEvaluatedState.h"
#include "MetaHumanCharacterEditorSubsystem.h"
#include "MetaHumanCharacterSkelMeshUtils.h"
#include "InterchangeDnaModule.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "MetaHumanCommonDataUtils.h"
#include "DNA.h"

#if WITH_DEV_AUTOMATION_TESTS

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanCoreTechLibTest, Verbose, All)

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FTestMetaHumanCharacterIdentityTest, "MetaHumanCreator.CoreTech.MetaHumanCharacterIdentityTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FTestMetaHumanCharacterIdentityTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames.Add("Basic test of MetaHumanCharacterIdentity API for full MH");
	OutTestCommands.Add("MetaHumanCharacterIdentity_MH");
}

bool CheckNumVertices(TSharedPtr<FMetaHumanCharacterIdentity::FState> InState, int32 InExpectedNumVertices)
{
	bool bResult = true;
	TArray<FVector3f> Vertices = InState->Evaluate().Vertices;
	if (Vertices.Num() != InExpectedNumVertices)
	{
		UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of vertices in FState::Evaluate. Expected %d, got %d.", InExpectedNumVertices, Vertices.Num());
		bResult = false;
	}

	return bResult;
}

bool CheckValues(const TArray<FVector3f> & InNewPositions, const TArray<FVector3f>& InOldPositions, const FString & InLabel, float InMaxTolerance = 0.000001f, float InMedianTolerance = 0.000001f)
{
	bool bResult = true;
	TArray<float> Diffs;
	Diffs.SetNumUninitialized(InOldPositions.Num());

	if (InNewPositions.Num() != InOldPositions.Num())
	{
		UE_LOGF(LogMetaHumanCoreTechLibTest, Display, "Unexpected number of %ls. Expected %d, got %d.", *InLabel, InOldPositions.Num(), InNewPositions.Num());
		bResult = false;
	}
	else
	{
		float MaxDiff = 0;
		int32 MaxDiffInd = -1;

		for (int32 I = 0; I < InOldPositions.Num(); ++I)
		{
			const float Diff = (InOldPositions[I] - InNewPositions[I]).Length();
			if (Diff > MaxDiff)
			{
				MaxDiff = Diff;
				MaxDiffInd = I;
			}
			Diffs[I] = Diff;
		}

		if (MaxDiff > InMaxTolerance)
		{
			UE_LOGF(LogMetaHumanCoreTechLibTest, Display, "Max difference of %f between point in %ls exceeds tolerance of %f for vertex %d", MaxDiff, *InLabel, InMaxTolerance, MaxDiffInd);
			bResult = false;
		}

		const float MedianDiff = Diffs[Diffs.Num() / 2];
		if (MedianDiff > InMedianTolerance)
		{
			UE_LOGF(LogMetaHumanCoreTechLibTest, Display, "Median difference of %f between point in %ls exceeds tolerance of %f", MedianDiff, *InLabel, InMedianTolerance);
			bResult = false;
		}
	}

	return bResult;
}

TArray<FVector3f> GetHeadMeshVertices(TSharedPtr<IDNAReader> InDNAReader)
{

#if WITH_EDITORONLY_DATA // can only use InDNAAsset->GetGeometryReader() in editor
	TArray<FVector3f> HeadMeshVertices;
	TSharedPtr<IDNAReader> GeometryReader = InDNAReader;
	HeadMeshVertices.SetNum(GeometryReader->GetVertexPositionCount(0));
	for (int32 I = 0; I < static_cast<int32>(GeometryReader->GetVertexPositionCount(0)); ++I)
	{
		HeadMeshVertices[I] = FVector3f{ static_cast<float>(GeometryReader->GetVertexPosition(0, I).X),
			static_cast<float>(GeometryReader->GetVertexPosition(0, I).Y), 
			static_cast<float>(GeometryReader->GetVertexPosition(0, I).Z) };
	}
	return HeadMeshVertices;
#else
	UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "MHC API only works with EditorOnly Data ");
	{
		return {};
	}
#endif
}


bool FTestMetaHumanCharacterIdentityTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	if (InParameters == "MetaHumanCharacterIdentity_MH") // potentially extend this to other supported variants of MH going forward
	{
		// load a Skel Mesh with an embedded DNA
		FString ExampleSkelMeshPath = FMetaHumanCommonDataUtils::GetFaceDNAFilesystemPath();
		FString MHCDataRelativePath = TEXT("/Content/Face/IdentityTemplate/");
		FString MHCBodyDataRelativePath = TEXT("/Content/Body/IdentityTemplate/");
		int32 ExpectedNumberOfPresets = 0;
		int32 ExpectedNumVertices = 69614;
		int32 ExpectedNumGizmos = 22;
		int32 ExpectedNumLandmarks = 79;

		USkeletalMesh* ExampleSkelMesh = UMetaHumanCharacterEditorSubsystem::GetFaceArchetypeMesh(EMetaHumanCharacterTemplateType::MetaHuman);
		if (!ExampleSkelMesh)
		{
			UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to load SkeletalMesh asset from path: %ls", *ExampleSkelMeshPath);
			bResult = false;
		}
		else
		{
			// extract the DNA
			if (TSharedPtr<IDNAReader> DNAReader = USkelMeshDNAUtils::GetDNAReader(ExampleSkelMesh))
			{
				const auto HeadOrientation = EMetaHumanCharacterOrientation::Y_UP;
				FMetaHumanCharacterIdentity MetaHumanCharacterIdentity;
				FString MHCDataPath;
				FString MHCBodyDataPath;
				FString PluginDir = FPaths::ConvertRelativePathToFull(*IPluginManager::Get().FindPlugin(UE_PLUGIN_NAME)->GetBaseDir());

				if (!PluginDir.IsEmpty())
				{
					MHCDataPath = PluginDir + MHCDataRelativePath;
					MHCBodyDataPath = FMetaHumanCommonDataUtils::GetCombinedDNAFilesystemPath();
					TArray<FVector3f> OrigHeadMeshVertices = GetHeadMeshVertices(DNAReader);

					bool bInitializedAPI = MetaHumanCharacterIdentity.Init(MHCDataPath, MHCBodyDataPath, DNAReader->Unwrap(), HeadOrientation);

					if (bInitializedAPI)
					{
						TArray<FString> PresetNames = MetaHumanCharacterIdentity.GetPresetNames();
						if (PresetNames.Num() != ExpectedNumberOfPresets)
						{
							UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Incorrect number of presets. Found %d, expected %d", PresetNames.Num(), ExpectedNumberOfPresets);
							bResult = false;
						}

						TSharedPtr<FMetaHumanCharacterIdentity::FState> State = MetaHumanCharacterIdentity.CreateState();

						if (!State)
						{
							UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to create FMetaHumaneCharacterIdentity state");
							bResult = false;
						}
						else
						{

							// test / exercise the API
							TArray<FVector3f> OrigVertices = State->Evaluate().Vertices;

							TArray<FVector3f> NewLandmarks, NewVertices;
							if (OrigVertices.Num() != ExpectedNumVertices)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of vertices in FState::Evaluate. Expected %d, got %d.", ExpectedNumVertices, OrigVertices.Num());
								bResult = false;
							}

							TArray<FVector3f> OrigGizmoPositions = State->EvaluateGizmos(OrigVertices);
							if (OrigGizmoPositions.Num() != ExpectedNumGizmos)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of gizmo positions in FState::EvaluateGizmos. Expected %d, got %d.", ExpectedNumGizmos, OrigGizmoPositions.Num());
								bResult = false;
							}

							TArray<FVector3f> OrigLandmarks = State->EvaluateLandmarks(OrigVertices);
							if (OrigLandmarks.Num() != ExpectedNumLandmarks)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of landmarks in FState::EvaluateLandmarks. Expected %d, got %d.", ExpectedNumLandmarks, OrigLandmarks.Num());
								bResult = false;
							}

							check(!State->HasLandmark(2)); // check there is not a landmark there already
							State->AddLandmark(2);
							NewLandmarks = State->EvaluateLandmarks(OrigVertices);
							if (NewLandmarks.Num() != ExpectedNumLandmarks + 2) // note that 2 landmarks are added due to use of symmetry
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of landmarks in FState::EvaluateLandmarks. Expected %d, got %d.", ExpectedNumLandmarks + 2, NewLandmarks.Num());
								bResult = false;
							}

							// add another landmark and then take it away
							check(!State->HasLandmark(1));
							State->AddLandmark(1);
							State->RemoveLandmark(State->NumLandmarks() - 1); // remove the last one we added; note that RemoveLandmark uses landmark indices and not vertex indices
							check(!State->HasLandmark(1));
							NewLandmarks = State->EvaluateLandmarks(OrigVertices);
							if (NewLandmarks.Num() != ExpectedNumLandmarks + 2)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of landmarks in FState::EvaluateLandmarks. Expected %d, got %d.", ExpectedNumLandmarks + 2, NewLandmarks.Num());
								bResult = false;
							}

							State->Reset();
							NewVertices = State->Evaluate().Vertices;
							bResult &= CheckValues(NewVertices, OrigVertices, FString(TEXT("vertices")), 0.000001f, 0.000001f);

							TArray<FVector3f> NewGizmoPositions = State->EvaluateGizmos(NewVertices);
							bResult &= CheckValues(NewGizmoPositions, OrigGizmoPositions, FString(TEXT("gizmos")), 0.000001f, 0.000001f);

							// at the moment we don't expect landmarks to be reset in terms of number, so should still be the same number as before the reset
							NewLandmarks = State->EvaluateLandmarks(OrigVertices);
							if (NewLandmarks.Num() != ExpectedNumLandmarks + 2)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of landmarks in FState::EvaluateLandmarks. Expected %d, got %d.", ExpectedNumLandmarks + 2, NewLandmarks.Num());
								bResult = false;
							}

							State->Randomize(/*magnitude*/ 0.5f);
							bResult &= CheckNumVertices(State, ExpectedNumVertices);

							FVector3f GizmoPosition;
							State->GetGizmoPosition(1, GizmoPosition);
							GizmoPosition += FVector3f{ 1.0f, 1.0f, 11.0f };
							State->SetGizmoPosition(1 /*gizmo index*/, GizmoPosition, /*bInSymmetric*/ true, /*bInEnforceBounds*/ true); // delta translation
							bResult &= CheckNumVertices(State, ExpectedNumVertices);

							FVector3f GizmoRotation;
							State->GetGizmoRotation(2, GizmoRotation);
							GizmoRotation += FVector3f{ 5.0f, -10.0f, 0.0f };
							State->SetGizmoRotation(2 /*gizmo index*/, GizmoRotation, /*bInSymmetric*/ true, /*bInEnforceBounds*/ true); // delta eulers
							bResult &= CheckNumVertices(State, ExpectedNumVertices);

							State->TranslateLandmark(10 /*landmark index*/, { 0.5f, -0.1f, 1.0f }, /*bInSymmetric*/ true); // delta translation
							bResult &= CheckNumVertices(State, ExpectedNumVertices);

							// reset the neck exclusion mask so fitting to target should give the same result for the head mesh vertices
							State->ResetNeckExclusionMask();

							// test FitToTarget to the original vertices to check that this is still giving correct results
							FFitToTargetOptions FitToTargetOptions;
							FitToTargetOptions.AlignmentOptions = EAlignmentOptions::None;
							FitToTargetOptions.bDisableHighFrequencyDelta = true;
							State->FitToTarget(TMap<int, TArray<FVector3f>>{ { 0, OrigHeadMeshVertices } }, FitToTargetOptions);
							NewVertices = State->Evaluate().Vertices;

							// use GetVertex to extract the head mesh vertices from the state and check that they are the same as originally
							TArray<FVector3f> NewHeadMeshVertices = OrigHeadMeshVertices; // just take a copy of the correct size
							for (int32 I = 0; I < NewHeadMeshVertices.Num(); ++I)
							{
								NewHeadMeshVertices[I] = State->GetVertex(NewVertices, /*DNAMeshIndex*/ 0, /*DNAVertexIndex*/ I);
							}

							bResult &= CheckValues(NewHeadMeshVertices, OrigHeadMeshVertices, FString(TEXT("head mesh vertices extracted from state after FitToTarget")), 0.001f, 0.001f);

							// test FitToTarget from DNA
							UDNA* FaceDNAAsset = FMetaHumanCharacterSkelMeshUtils::GetArchetypeDNAAsset(EMetaHumanImportDNAType::Face, GetTransientPackage());
							check(FaceDNAAsset);
							TSharedRef<IDNAReader> FaceDNAReader = FaceDNAAsset->GetDNAReader().ToSharedRef();

							bResult &= State->FitToFaceDna(FaceDNAReader, FitToTargetOptions);

							// again compare against the original vertices
							for (int32 I = 0; I < NewHeadMeshVertices.Num(); ++I)
							{
								NewHeadMeshVertices[I] = State->GetVertex(NewVertices, /*DNAMeshIndex*/ 0, /*DNAVertexIndex*/ I);
							}
							bResult &= CheckValues(NewHeadMeshVertices, OrigHeadMeshVertices, FString(TEXT("head mesh vertices extracted from state after FitToTarget from DNA")), 0.001f, 0.001f);


							// test serialization and deserialization
							// IMPORTANT: variants, expressions, HF variant, face scale and global scale are not currently serialized
							// we may address this in future. For now, we test before we have changed any of these things
							FSharedBuffer Buffer;
							State->Serialize(Buffer);
							TSharedPtr<FMetaHumanCharacterIdentity::FState> State2 = MetaHumanCharacterIdentity.CreateState();
							bool bDeserialized = State2->Deserialize(Buffer);
							if (bDeserialized)
							{
								// compare the results of evaluating the state
								OrigVertices = State->Evaluate().Vertices;
								TArray<FVector3f> NewVertices2 = State2->Evaluate().Vertices;
								bool bCompare = CheckValues(OrigVertices, NewVertices2, FString(TEXT("state vertices")), 0.001f, 0.001f);
								bResult &= bCompare;
								if (!bCompare)
								{
									UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Deserialized face state vertices does not match original face state");
								}

								TArray<FVector3f> OrigVertexNormals = State->Evaluate().VertexNormals;
								TArray<FVector3f> NewVertexNormals2 = State2->Evaluate().VertexNormals;
								bCompare = CheckValues(OrigVertexNormals, NewVertexNormals2, FString(TEXT("state vertex normals")), 0.001f, 0.001f);
								bResult &= bCompare;
								if (!bCompare)
								{
									UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Deserialized face state vertex normals does not match original face state");
								}
							}
							else
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to deserialize the face state");
								bResult = false;
							}

							// simple test of setting and getting gizmo scale
							const float GizmoScale = 0.9f;
							State->SetGizmoScale(/*InGizmoIndex*/1, GizmoScale, /*bInSymmetric*/ true, /*bInEnforceBounds*/ true);
							float GotGizmoScale;
							State->GetGizmoScale(/*InGizmoIndex*/1, GotGizmoScale);
							if (FMath::Abs(GizmoScale - GotGizmoScale) > 0.000001f)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected GizmoScale does not match actual GizmoScale");
								bResult = false;
							}

							// simple test of setting and getting face scale 
							const float FaceScale = 0.9f;
							State->SetFaceScale(FaceScale);
							const float GotFaceScale = State->GetFaceScale();
							if (FMath::Abs(FaceScale - GotFaceScale) > 0.000001f)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected FaceScale does not match actual FaceScale");
								bResult = false;
							}

							// simple test of getting global scale
							float GotGlobalScale;

							bool bGotGlobalScale = State->GetGlobalScale(GotGlobalScale);
							const float ExpectedGlobalScale = 0.9f; // same as for face scale above in this case
							if (!bGotGlobalScale || FMath::Abs(ExpectedGlobalScale - GotGlobalScale) > 0.000001f)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to get GlobalScale which matches expected GlobalScale");
								bResult = false;
							}

							// simple test of GetModelIdentifier
							FString ModelIdentifier;
							State->GetModelIdentifier(ModelIdentifier);
							if (ModelIdentifier.IsEmpty())
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected a non-empty ModelIdentifier");
								bResult = false;
							}

							// SelectFaceVertex, checking a case where we expect an intersection and one where we don't
							const FVector3f Origin = { 0, 0, 0 };
							FVector3f Direction = { 0, 0, 1 };
							FVector3f Vertex;
							FVector3f Normal;

							int32 VertexID = State->SelectFaceVertex(Origin, Direction, Vertex, Normal);
							if (VertexID == -1)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected a value for selected face vertex not of -1");
								bResult = false;
							}

							Direction = { 0, 0, -1 };
							VertexID = State->SelectFaceVertex(Origin, Direction, Vertex, Normal);
							if (VertexID != -1)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected a value for selected face vertex of -1");
								bResult = false;
							}

							// test HF variants
							const int32 NumHFVariants = State->GetNumHighFrequencyVariants();
							if (NumHFVariants == ExpectedNumberOfPresets)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Number of HF varients is incorrect");
								bResult = false;
							}
							State->SetHighFrequencyVariant(4);
							if (State->GetHighFrequencyVariant() != 4)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "High Frequency variant is incorrect");
								bResult = false;
							}

							// test setting expressions and variants; mainly simple smoke tests as no functions to get variants in the UE side wrapper
							const int32 NumEyelashVariants = State->GetVariantsCount("eyelashes");
							if (NumEyelashVariants != 6)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of eyelash variants");
								bResult = false;
							}
							const int32 NumTeethVariants = State->GetVariantsCount("teeth");
							if (NumTeethVariants != 23)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of eyelash variants");
								bResult = false;
							}

							TMap<FString, float> ExpressionActivations;
							ExpressionActivations.Add("jaw_open", 0.3f);
							ExpressionActivations.Add("McornerPull_Mstretch_MupperLipRaise_MlowerLipDepress_tgt", 0.5f);
							State->SetExpressionActivations(ExpressionActivations);

							TArray<float> EyelashesVariantsWeights = { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f };
							State->SetVariant("eyelashes", EyelashesVariantsWeights);
							TArray<float> TeethVariantsWeights = { 0.0f, 0.1f, 0.2f, 0.0f, 0.5f, 1.0f, 0.1f, 0.0f, 0.1f, 0.2f, 0.0f, 0.5f, 1.0f, 0.1f, 0.0f, 0.1f, 0.2f, 0.0f, 0.5f, 1.0f, 0.1f, 0.2f, 0.5f };
							State->SetVariant("teeth", TeethVariantsWeights);


							// simple test of GetFaceModelCoefficients
							TArray<float> Coefficients;
							State->GetFaceModelCoefficients(Coefficients);
							const int32 ExpectedNumCoefficients = 1397;
							if (Coefficients.Num() != ExpectedNumCoefficients)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of Coefficients");
								bResult = false;
							}

							// simple smoke test of blending with various options
							TSharedPtr<FMetaHumanCharacterIdentity::FState> State1 = MetaHumanCharacterIdentity.CreateState();
							State1->SetGizmoPosition(2 /*gizmo index*/, /*InGizmoPosition*/{ 0.5f, 1.0f, 2.0f }, /*bInSymmetric*/ true, /*bInEnforceBounds*/ true); // delta translation
							TSharedPtr<FMetaHumanCharacterIdentity::FState> State3 = MetaHumanCharacterIdentity.CreateState();
							State3->SetGizmoPosition(3 /*gizmo index*/, /*InGizmoPosition*/{ 0.1f, -1.0f, -3.0f }, /*bInSymmetric*/ true, /*bInEnforceBounds*/ true); // delta translation
							TArray<TPair<float, const FMetaHumanCharacterIdentity::FState*>> StatesToBlend = { { 0.1f, State1.Get() }, { 0.9f, State3.Get() } };
							State->BlendPresets(/*InGizmoIndex*/ -1, StatesToBlend, EBlendOptions::Both, /*bInBlendSymmetrically*/ true);
							State->BlendPresets(/*InGizmoIndex*/ -1, StatesToBlend, EBlendOptions::Features, /*bInBlendSymmetrically*/ false);
							State->BlendPresets(/*InGizmoIndex*/ -1, StatesToBlend, EBlendOptions::Proportions, /*bInBlendSymmetrically*/ true);

							// simple smoke test of ResetNeckRegion
							State->ResetNeckRegion();

							// simple smoke test of ResetNeckExclusionMask
							State1->ResetNeckExclusionMask();

							// smoke test of StateToDna
							TSharedRef<IDNAReader> FaceDNAReader3 = State->StateToDna(FaceDNAReader->Unwrap());

							// smoke test CopyBodyJointsToFace
							UDNA* BodyDNAAsset = FMetaHumanCharacterSkelMeshUtils::GetArchetypeDNAAsset(EMetaHumanImportDNAType::Body, GetTransientPackage());
							check(BodyDNAAsset);
							TSharedRef<IDNAReader> BodyDNAReader = BodyDNAAsset->GetDNAReader().ToSharedRef();
							TSharedPtr<IDNAReader> FaceDNAReader4 = MetaHumanCharacterIdentity.CopyBodyJointsToFace(BodyDNAReader->Unwrap(), FaceDNAReader->Unwrap());

							// simple test of Get and SetSettings
							FMetaHumanCharacterIdentity::FSettings Settings = State->GetSettings();
							Settings.SetGlobalVertexDeltaScale(0.9f);
							Settings.SetGlobalHighFrequencyScale(0.8f);
							Settings.SetHighFrequencyIteration(5); // NB no way to get this atm
							State->SetSettings(Settings);
							FMetaHumanCharacterIdentity::FSettings Settings2 = State->GetSettings();
							const float Tolerance = 0.0000001f;
							if (FMath::Abs(Settings.GlobalVertexDeltaScale() - Settings2.GlobalVertexDeltaScale()) > Tolerance ||
								FMath::Abs(Settings.GlobalHighFrequencyScale() - Settings2.GlobalHighFrequencyScale()) > Tolerance)
							{
								UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Get/SetSettings gives unexpected result");
								bResult = false;
							}

							// test dump data for AR
							FString TestDirectoryPath = FPaths::ProjectSavedDir();
							State->WriteDebugAutoriggingData(TestDirectoryPath);
							// check that we have created the required files:
							// bind_pose.npy, eyeLeft_lod0_mesh.obj, eyeRight_lod0_mesh.obj, teeth_lod0_mesh.obj, head_lod0_mesh.obj, params.npy, targets.json
							TArray<FString> RequiredFiles = {
								"bind_pose.npy",
								"eyeLeft_lod0_mesh.obj",
								"eyeRight_lod0_mesh.obj",
								"teeth_lod0_mesh.obj",
								"head_lod0_mesh.obj",
								"params.npy",
								"targets.json"
							};

							for (int32 Index = 0; Index < RequiredFiles.Num(); ++Index)
							{
								FString FullPath = FPaths::Combine(TestDirectoryPath, RequiredFiles[Index]);
								if (!FPlatformFileManager::Get().GetPlatformFile().FileExists(*FullPath))
								{
									UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "In WriteDebugAutoriggingData function, expected file %ls does not exist", *FullPath);
									bResult = false;
								}
							}


							// Simple smoke test of UpdateFaceSkinWeightsFromBodyAndVertexNormals
							// create a Body API in order to get the number of vertices per lod
							FMetaHumanCharacterBodyIdentity MetaHumanCharacterBodyIdentity;
							FString BodyPCAModelPath = PluginDir / TEXT("Content/Body/IdentityTemplate");
							FString LegacyBodiesPath = PluginDir / TEXT("Content/Optional/Body/FixedCompatibility");
							bool bInitializedBodyAPI = MetaHumanCharacterBodyIdentity.Init(BodyPCAModelPath, LegacyBodiesPath);
							check(bInitializedBodyAPI);
							TSharedPtr<FMetaHumanCharacterBodyIdentity::FState> BodyState = MetaHumanCharacterBodyIdentity.CreateState();
							TArray<int32> NumVerticesPerLod = BodyState->GetNumVerticesPerLOD();
							FFloatTriplet Triplet1(0, 5, 1.0f);
							FFloatTriplet Triplet2(0, 6, 1.0f);
							FFloatTriplet Triplet3(100, 7, 1.0f);
							TArray<TPair<int32, TArray<FFloatTriplet>>> CombinedBodySkinWeights =
							{
								{ NumVerticesPerLod[0], TArray<FFloatTriplet>{ Triplet1, Triplet2, Triplet3 }},
								{ NumVerticesPerLod[1], TArray<FFloatTriplet>{ Triplet1, Triplet2, Triplet3 }},
								{ NumVerticesPerLod[2], TArray<FFloatTriplet>{ Triplet1, Triplet2, Triplet3 }},
								{ NumVerticesPerLod[3], TArray<FFloatTriplet>{ Triplet1, Triplet2, Triplet3 }}
							};
							TSharedPtr<IDNAReader> FaceDNAReader5 = MetaHumanCharacterIdentity.UpdateFaceSkinWeightsFromBodyAndVertexNormals(CombinedBodySkinWeights, FaceDNAReader->Unwrap(), *State);


							// Simple smoke test of SetBodyVertexNormals
							const FMetaHumanRigEvaluatedState BodyVerticesAndVertexNormals = BodyState->GetVerticesAndVertexNormals();
							State->SetBodyVertexNormals(BodyVerticesAndVertexNormals.VertexNormals, NumVerticesPerLod);

							// Simple smoke test of SetBodyJointsAndBodyFaceVertices (called when updating face from body)
							TArray<FVector3f> BodyFaceVertices;
							State->SetBodyJointsAndBodyFaceVertices(BodyState->CopyBindPose(), BodyVerticesAndVertexNormals.Vertices);
						}
					}
					else
					{
						UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to initialize MetaHumanCharacterIdentity");
						bResult = false;
					}
				}
				else
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to find plugin directory");
					bResult = false;
				}
			}
			else
			{
				UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to extract UDNAAsset data from SkeletalMesh asset from path: %ls", *ExampleSkelMeshPath);
				bResult = false;
			}
		}
	}
	else
	{
		UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected test: %ls", *InParameters);
		bResult = false;
	}

	return bResult;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FTestMetaHumanCharacterBodyIdentityTest, "MetaHumanCreator.CoreTech.MetaHumanCharacterBodyIdentityTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FTestMetaHumanCharacterBodyIdentityTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames.Add("Basic test of MetaHumanCharacterBodyIdentity API for full MH");
	OutTestCommands.Add("MetaHumanCharacterBodyIdentity_MH");
}

bool FTestMetaHumanCharacterBodyIdentityTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	if (InParameters == "MetaHumanCharacterBodyIdentity_MH") // potentially extend this to other supported variants of MH going forward
	{
		FString PluginDir = FPaths::ConvertRelativePathToFull(*IPluginManager::Get().FindPlugin(UE_PLUGIN_NAME)->GetBaseDir());

		UDNA* FaceDNAAsset = FMetaHumanCharacterSkelMeshUtils::GetArchetypeDNAAsset(EMetaHumanImportDNAType::Face, GetTransientPackage());
		if (!PluginDir.IsEmpty() && FaceDNAAsset)
		{
			// Add expected message (2 occurrences)
			AddExpectedMessage(TEXT("Error in setting viewport camera. Invalid image size"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

			FMetaHumanCharacterBodyIdentity MetaHumanCharacterBodyIdentity;
			const FString BodyPCAModelPath = PluginDir / TEXT("Content/Body/IdentityTemplate");
			const FString LegacyBodiesPath = PluginDir / TEXT("Content/Optional/Body/FixedCompatibility");
			const FString FaceMHCDataPath = PluginDir / TEXT("Content/Face/IdentityTemplate/");
			const FString CombinedBodyDataPath = FMetaHumanCommonDataUtils::GetBodyDNAFilesystemPath();

			TSharedPtr<FMetaHumanCharacterIdentity> MetaHumanCharacterIdentity = MakeShared<FMetaHumanCharacterIdentity>();
			bool bInitializedFaceAPI = MetaHumanCharacterIdentity->Init(FaceMHCDataPath, CombinedBodyDataPath, FaceDNAAsset->GetDNAReader()->Unwrap(), EMetaHumanCharacterOrientation::Y_UP);

			bool bInitializedAPI = MetaHumanCharacterBodyIdentity.Init(BodyPCAModelPath, LegacyBodiesPath, MetaHumanCharacterIdentity);

			if (bInitializedFaceAPI && bInitializedAPI)
			{ 
				TSharedPtr<FMetaHumanCharacterBodyIdentity::FState> State = MetaHumanCharacterBodyIdentity.CreateState();
				const TArray<FVector3f> Gizmos = State->GetRegionGizmos();
				if (Gizmos.Num() != 27)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of gizmos");
					bResult = false;
			 	}

				// simple tests of basic functionality
				const TArray<PhysicsBodyVolume> PhysicsVolumesThigh = State->GetPhysicsBodyVolumes(FName(TEXT("thigh_l")));
				if (PhysicsVolumesThigh.Num() != 1)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of physics volumes for thigh_l");
					bResult = false;
				}

				const TArray<PhysicsBodyVolume> PhysicsVolumesSpine04 = State->GetPhysicsBodyVolumes(FName(TEXT("spine_04")));
				if (PhysicsVolumesSpine04.Num() != 2)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of physics volumes for spine_04");
					bResult = false;
				}

				// test getting and setting constraints
				const int32 ExpectedNumConstraints = 30;
				TArray<FMetaHumanCharacterBodyConstraint> Constraints = State->GetBodyConstraints();
				State->EvaluateBodyConstraints(Constraints);

				if (Constraints.Num() != ExpectedNumConstraints || State->GetNumberOfConstraints() != ExpectedNumConstraints)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of body constraints");
					bResult = false;
				}

				for (int32 Constraint = 0; Constraint < Constraints.Num(); ++Constraint)
				{
					if (Constraints[Constraint].bIsActive)
					{
						UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expect all constraints to be inactive initially");
						bResult = false;
					}
				}


				const FMetaHumanRigEvaluatedState OrigVerticesAndNormals = State->GetVerticesAndVertexNormals();
				const int32 ExpectedNumVertices = 73823;
				if (OrigVerticesAndNormals.Vertices.Num() != ExpectedNumVertices || OrigVerticesAndNormals.VertexNormals.Num() != ExpectedNumVertices)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of vertices or vertex normals from evaluated state");
					bResult = false;
				}

				Constraints[1].bIsActive = true;
				Constraints[1].TargetMeasurement = Constraints[1].MaxMeasurement;
				State->EvaluateBodyConstraints(Constraints);

				FMetaHumanRigEvaluatedState UpdatedVerticesAndNormals = State->GetVerticesAndVertexNormals();

				// check that there is a difference between the original and updated vertices and normals
				bool bVerticesSame = CheckValues(OrigVerticesAndNormals.Vertices, UpdatedVerticesAndNormals.Vertices, FString(TEXT("body state vertices")), 0.001f, 0.001f);
				if (bVerticesSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertices to be different and they are the same");
					bResult = false;
				}				
				bool bVertexNormalsSame = CheckValues(OrigVerticesAndNormals.VertexNormals, UpdatedVerticesAndNormals.VertexNormals, FString(TEXT("body state vertex normals")), 0.001f, 0.001f);
				if (bVertexNormalsSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertex normals to be different and they are the same");
					bResult = false;
				}

				// remove the constraint and check get the original result
				Constraints[1].bIsActive = false;
				State->EvaluateBodyConstraints(Constraints);
				UpdatedVerticesAndNormals = State->GetVerticesAndVertexNormals();
				bVerticesSame = CheckValues(OrigVerticesAndNormals.Vertices, UpdatedVerticesAndNormals.Vertices, FString(TEXT("body state vertices")), 0.01f, 0.01f);
				if (!bVerticesSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertices to be the same and they are different");
					bResult = false;
				}
				bVertexNormalsSame = CheckValues(OrigVerticesAndNormals.VertexNormals, UpdatedVerticesAndNormals.VertexNormals, FString(TEXT("body state vertex normals")), 0.01f, 0.01f);
				if (!bVertexNormalsSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertex normals to be the same and they are different");
					bResult = false;
				}


				// add a constraint and check that the target measurement is similar to the actual measurement
				Constraints[5].bIsActive = true;
				const float TargetMeasurement = Constraints[5].MinMeasurement + (Constraints[5].MaxMeasurement - Constraints[5].MinMeasurement) * 0.3f;
				Constraints[5].TargetMeasurement = TargetMeasurement;
				State->EvaluateBodyConstraints(Constraints);
				const float ActualMeasurement = State->GetMeasurement(5);
				if (FMath::Abs(TargetMeasurement - ActualMeasurement) > 0.5f) // seem to have to use quite a large tolerance here
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected calculated measurement %f to be similar to target measurement %f and it is not", ActualMeasurement, TargetMeasurement);
					bResult = false;
				}

				const TArray<FVector> ContourVertices = State->GetContourVertices(5);
				if (ContourVertices.IsEmpty())
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected measurement contour vertices to contain values and it does not");
					bResult = false;
				}

				// test archiving and restoring and check that get the same result
				const FMetaHumanRigEvaluatedState BeforeArchiveVerticesAndNormals = State->GetVerticesAndVertexNormals();
				FSharedBuffer Archive;
				const bool bArchived = State->Serialize(Archive);
				if (!bArchived)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to archive state");
					bResult = false;
				}
				TSharedPtr<FMetaHumanCharacterBodyIdentity::FState> State2 = MetaHumanCharacterBodyIdentity.CreateState();
				const bool bRestored = State2->Deserialize(Archive);
				if (!bRestored)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to restore state");
					bResult = false;
				}

				const FMetaHumanRigEvaluatedState AfterArchiveVerticesAndNormals = State2->GetVerticesAndVertexNormals();
				bVerticesSame = CheckValues(BeforeArchiveVerticesAndNormals.Vertices, AfterArchiveVerticesAndNormals.Vertices, FString(TEXT("body state vertices")), 0.01f, 0.01f);
				if (!bVerticesSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertices to be the same and they are different");
					bResult = false;
				}
				bVertexNormalsSame = CheckValues(BeforeArchiveVerticesAndNormals.VertexNormals, AfterArchiveVerticesAndNormals.VertexNormals, FString(TEXT("body state vertex normals")), 0.01f, 0.01f);
				if (!bVertexNormalsSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertex normals to be the same and they are different");
					bResult = false;
				}


				// call Reset and check get the same as the original result
				State->Reset();
				const FMetaHumanRigEvaluatedState ResetVerticesAndNormals = State->GetVerticesAndVertexNormals();
				bVerticesSame = CheckValues(OrigVerticesAndNormals.Vertices, ResetVerticesAndNormals.Vertices, FString(TEXT("body state vertices")), 0.01f, 0.01f);
				if (!bVerticesSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertices to be the same and they are different");
					bResult = false;
				}
				bVertexNormalsSame = CheckValues(OrigVerticesAndNormals.VertexNormals, ResetVerticesAndNormals.VertexNormals, FString(TEXT("body state vertex normals")), 0.01f, 0.01f);
				if (!bVertexNormalsSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertex normals to be the same and they are different");
					bResult = false;
				}

				const float GlobalDeltaScale = 0.1f;
				State->SetGlobalDeltaScale(GlobalDeltaScale);
				const float ActualGlobalDeltaScale = State->GetGlobalDeltaScale();
				if (FMath::Abs(GlobalDeltaScale - ActualGlobalDeltaScale) > 0.00001f) 
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected global delta scale different from actual global delta scale");
					bResult = false;
				}

				const TArray<int32> NumVerticesPerLOD = State->GetNumVerticesPerLOD();
				if (NumVerticesPerLOD.Num() != 4 || NumVerticesPerLOD[0] != 54412 || NumVerticesPerLOD[1] != 13575 || NumVerticesPerLOD[2] != 4597 || NumVerticesPerLOD[3] != 1239)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of vertices per LOD result");
					bResult = false;
				}

				const TArray<int32> TriangleIndices = State->GetTrianglesIndices();
				if (TriangleIndices.Num() != 326460)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of triangle indices");
					bResult = false;
				}

				// simple test of getting a vertex just to exercise the function
				const FVector3f Vertex = State->GetVertex(OrigVerticesAndNormals.Vertices, /*InDNAMeshIndex*/ 2, /*InDNAVertexIndex*/ 10);
				const FVector3f ExpectedVertex = { -20.9420f, 13.3903f, 1.4788f };
				if (FMath::Abs((Vertex - ExpectedVertex).Length()) > 0.001f)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "GetVertex function returns unexpected value");
					bResult = false;
				}

				// check number of joints
				const int32 NumJoints = State->GetNumberOfJoints();
				if (NumJoints != 342)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "GetNumberOfJoints function returns unexpected value");
					bResult = false;
				}

				// copy the bind pose
				const TArray<FMatrix44f> BindPose = State->CopyBindPose();
				if (BindPose.Num() != NumJoints)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "CopyBindPose returned array of unexpected size");
					bResult = false;
				}
				
				// copy the component pose
				const TArray<FMatrix44f> ComponentPose = State->CopyComponentPose();
				if (ComponentPose.Num() != NumJoints)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "CopyComponentPose returned array of unexpected size");
					bResult = false;
				}
				
				// test SetEvaluatePose
				State->SetEvaluatePose(true);
				State->SetEvaluatePose(false);

				// test GetNeutralJointTransform
				for (int32 Joint = 0; Joint < NumJoints; ++Joint)
				{
					FVector3f JointTranslation;
					FRotator3f JointRotation;
					State->GetNeutralJointTransform( Joint, JointTranslation, JointRotation);
				}
				
				// test GetNeutralJointTransforms
				TArray<FVector3f> JointTranslations;
				TArray<FRotator3f> JointRotations;
				State->GetNeutralJointTransforms( BindPose, JointTranslations, JointRotations);
		
				// test CopyCombinedModelVertexInfluenceWeights
				TArray<TPair<int32, TArray<FFloatTriplet>>> VertexInfluenceWeights;
				State->CopyCombinedModelVertexInfluenceWeights(VertexInfluenceWeights);
				if (VertexInfluenceWeights.Num() != NumVerticesPerLOD.Num())
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected number of vertex influence weights");
					bResult = false;
				}

				for (int32 Index = 0; Index < VertexInfluenceWeights.Num(); ++Index)
				{
					for (int32 Weight = 0; Weight < VertexInfluenceWeights[Index].Value.Num(); ++Weight)
					{
						// the key of each pair is the number of vertices for that lod
						if (VertexInfluenceWeights[Index].Value[Weight].Row < 0 || VertexInfluenceWeights[Index].Value[Weight].Row >= VertexInfluenceWeights[Index].Key ||
							VertexInfluenceWeights[Index].Value[Weight].Col < 0 || VertexInfluenceWeights[Index].Value[Weight].Col >= NumJoints)
						{
							UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "VertexInfluenceWeight is out of range");
							bResult = false;
						}
					}
				}

				// test blending presets
				// blend between two states across all gizmos and check that the output matches what we expect
				TArray<TPair<float, const FMetaHumanCharacterBodyIdentity::FState*>> BlendStates;

				// create two states, each with one constraint applied, and evaluate them
				TArray<FMetaHumanCharacterBodyConstraint> Constraints1 = Constraints;
				TArray<FMetaHumanCharacterBodyConstraint> Constraints2 = Constraints;
				TSharedPtr<FMetaHumanCharacterBodyIdentity::FState> State1 = MetaHumanCharacterBodyIdentity.CreateState();
				State2 = MetaHumanCharacterBodyIdentity.CreateState();

				// ensure all constraints are turned off
				for (int32 Constraint = 0; Constraint < Constraints1.Num(); ++Constraint)
				{
					Constraints1[Constraint].bIsActive = false;
					Constraints2[Constraint].bIsActive = false;
				}
				// then set one constraint for each case
				Constraints1[3].bIsActive = true;
				Constraints1[3].TargetMeasurement = Constraints1[3].MinMeasurement + (Constraints1[3].MaxMeasurement - Constraints1[3].MinMeasurement) * 0.55f;
				Constraints2[1].bIsActive = true;
				Constraints2[1].TargetMeasurement = Constraints2[1].MinMeasurement + (Constraints2[1].MaxMeasurement - Constraints2[1].MinMeasurement) * 0.3f;

				State1->EvaluateBodyConstraints(Constraints1);
				State2->EvaluateBodyConstraints(Constraints2);

				BlendStates.Add(TPair<float, const FMetaHumanCharacterBodyIdentity::FState*>(0.0f, State1.Get()));
				BlendStates.Add(TPair<float, const FMetaHumanCharacterBodyIdentity::FState*>(1.0f, State2.Get()));

				// blend over all gizmos, giving a result which should match State2
				TSharedPtr<FMetaHumanCharacterBodyIdentity::FState> NewState = MakeShared<FMetaHumanCharacterBodyIdentity::FState>(*State);

				NewState->BlendPresets(/*InGizmoIndex*/ INDEX_NONE, BlendStates, EBodyBlendOptions::Both);

				// Compare the results
				FMetaHumanRigEvaluatedState NewStateVerticesAndNormals = NewState->GetVerticesAndVertexNormals();
				FMetaHumanRigEvaluatedState State2VerticesAndNormals = State2->GetVerticesAndVertexNormals();

				bVerticesSame = CheckValues(NewStateVerticesAndNormals.Vertices, State2VerticesAndNormals.Vertices, FString(TEXT("body state vertices")), 0.001f, 0.001f);
				if (!bVerticesSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertices to be the same and they are different");
					bResult = false;
				}
				bVertexNormalsSame = CheckValues(NewStateVerticesAndNormals.VertexNormals, State2VerticesAndNormals.VertexNormals, FString(TEXT("body state vertex normals")), 0.002f, 0.001f);
				if (!bVertexNormalsSame)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected vertex normals to be the same and they are different");
					bResult = false;
				}

				// exercise the other two ways of blending, but don't compare the numerical results
				State->BlendPresets(/*InGizmoIndex*/ INDEX_NONE, BlendStates, EBodyBlendOptions::Skeleton);
				State->BlendPresets(/*InGizmoIndex*/ INDEX_NONE, BlendStates, EBodyBlendOptions::Shape);

				// test get and set the body type
				EMetaHumanBodyType BodyType = State->GetMetaHumanBodyType();

				if (BodyType != EMetaHumanBodyType::BlendableBody)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expecting BlendableBody type");
					bResult = false;
				}

				// set a legacy body type
				State->SetMetaHumanBodyType(EMetaHumanBodyType::f_tal_nrw);
				BodyType = State->GetMetaHumanBodyType();

				if (BodyType != EMetaHumanBodyType::f_tal_nrw)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expecting f_tal_nrw type");
					bResult = false;
				}

				// then fit to legacy
				State->SetMetaHumanBodyType(EMetaHumanBodyType::BlendableBody, /*bFitFromLegacy*/ true);
				BodyType = State->GetMetaHumanBodyType();
				if (BodyType != EMetaHumanBodyType::BlendableBody)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expecting BlendableBody type");
					bResult = false;
				}

				// test various methods to do with wrangling DNA
				UDNA* BodyDNAAsset = FMetaHumanCharacterSkelMeshUtils::GetArchetypeDNAAsset(EMetaHumanImportDNAType::Body, GetTransientPackage());



				if (BodyDNAAsset && FaceDNAAsset)
				{
					TSharedRef<IDNAReader> FaceDNAReader = FaceDNAAsset->GetDNAReader().ToSharedRef();
					TSharedRef<IDNAReader> BodyDNAReader = BodyDNAAsset->GetDNAReader().ToSharedRef();

					// test GetMeasurementsForFaceAndBody
					TMap<FString, float> Measurements;
					State->GetMeasurementsForFaceAndBody(FaceDNAReader, BodyDNAReader, Measurements);
					const int32 ExpectedNumMeasurements = 27;

					if (Measurements.Num() != ExpectedNumMeasurements)
					{
						UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Number of measurements does not match expected number");
						bResult = false;
					}
					// NB we are not doing any numerical comparisons here, just exercising the functions
				}
				
				if (BodyDNAAsset)
				{
					TSharedRef<IDNAReader> BodyDNAReader = BodyDNAAsset->GetDNAReader().ToSharedRef();
					constexpr int32 MeshId = 0;
						
					TArray<FVector3f> Vertices;
					{
						const int32 NumVertices = BodyDNAReader->GetVertexPositionCount(MeshId);					
						Vertices.SetNumUninitialized(NumVertices);
						for (int32 i = 0; i < NumVertices; ++i)
						{
							Vertices[i] = FVector3f(BodyDNAReader->GetVertexPosition(MeshId, i));
						}
					}
					
					TArray<int32> VertexIndices;
					{
						const int32 NumFaces = BodyDNAReader->GetFaceCount(MeshId); 					
						for (int32 FaceIndex = 0; FaceIndex < NumFaces; ++FaceIndex)
						{
							TArrayView<const uint32> LayoutIndices = BodyDNAReader->GetFaceVertexLayoutIndices(MeshId, FaceIndex);
							for (const uint32 LayoutIndex : LayoutIndices)
							{
								int32 PositionIndex = BodyDNAReader->GetVertexLayout(MeshId, LayoutIndex).Position;
								VertexIndices.Add(PositionIndex);
							}
						}
					}
					
					FConformTargetParams TargetParams;
					TargetParams.ConformTargetMesh.BodyVertices = Vertices;
					TargetParams.ConformTargetMesh.BodyVertexIndices = VertexIndices;
					
					bool bIterationCalled = false;
					State->OnMeshConformIteration().BindLambda([&](const FMetaHumanRigEvaluatedState& InRigEvaluatedState, const TArray<FMatrix44f>& InBindPoseMatrices, int32 InIterationCount, ESolveStepType InSolveStepType)
					{
						bIterationCalled = true;
						return true;
					});
					
					// Run conform
					if (!State->ConformTarget(TargetParams))
					{
						UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Conform target failed");
						bResult = false;
					}
					
					// Check iteration callback
					if (!bIterationCalled)
					{
						UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Conform iteration callback failed");
						bResult = false;
					}
					
					FRefinementTargetParams Params;
					Params.ConformTargetMesh.BodyVertices = Vertices;
					Params.ConformTargetMesh.BodyVertexIndices = VertexIndices;
					if (!State->RefineVerticesToTarget(Params))
					{
						UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Refine vertices failed");
						bResult = false;
					}
				}

				// SelectVertex, checking a case where we expect an intersection and one where we don't
				const FVector3f Origin = { 0, 0, 0 };
				FVector3f Direction = { 0, 0, 1 };
				FVector3f BodyVertex;
				FVector3f Normal;

				int32 VertexID = State->SelectVertex(Origin, Direction, BodyVertex, Normal);
				if (VertexID == -1)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected a value for selected body vertex not of -1");
					bResult = false;
				}

				Direction = { 0, 0, -1 };
				VertexID = State->SelectVertex(Origin, Direction, BodyVertex, Normal);
				if (VertexID != -1)
				{
					UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Expected a value for selected body vertex of -1");
					bResult = false;
				}
			}
			else
			{
				UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Failed to initialize MetaHumanCharacterBodyIdentity");
				bResult = false;
			}
		}

	}
	else
	{
		UE_LOGF(LogMetaHumanCoreTechLibTest, Error, "Unexpected test: %ls", *InParameters);
		bResult = false;
	}

	return bResult;
}

#endif

