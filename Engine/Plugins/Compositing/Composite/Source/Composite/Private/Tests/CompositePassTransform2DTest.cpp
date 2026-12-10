// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "RenderGraphBuilder.h"
#include "RHI.h"
#include "ScreenPass.h"

#include "Passes/CompositePassTransform2D.h"
#include "Tests/CompositeTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EntitySystem/MovieScenePropertyBinding.h"
#include "EntitySystem/MovieScenePropertyRegistry.h"
#include "Misc/AutomationTest.h"
#include "TrackInstancePropertyBindings.h"
#include "UObject/UnrealType.h"
#endif

namespace UE::Composite::Tests
{

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeTransform2DScaleSetterTest,
	"Composite.UnitTests.Transform2D.ScaleSetters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositeTransform2DScaleSetterTest::RunTest(const FString& Parameter)
{
	UCompositePassTransform2D* Pass = NewObject<UCompositePassTransform2D>();
	Pass->SetManualScale(FVector2f(2.0f, 4.0f));
	Pass->SetEnableUniformManualScale(true);
	TestEqual(TEXT("Uniform proxy starts at the current average"), Pass->GetUniformManualScale(), 3.0f);
	Pass->SetUniformManualScale(6.0f);
	TestEqual(TEXT("Uniform setter preserves the per-axis aspect"), Pass->GetManualScale(), FVector2f(4.0f, 8.0f));
	for (const FVector2f MirroredScale : { FVector2f(-1.0f, 1.0f), FVector2f(1.0f, -1.0f),
		FVector2f(-1.0f, -1.0f), FVector2f(-1.001f, 1.0f) })
	{
		Pass->SetManualScale(MirroredScale);
		Pass->SetEnableUniformManualScale(true);
		Pass->SetUniformManualScale(Pass->GetUniformManualScale() * 2.0f);
		TestEqual(TEXT("Uniform scaling preserves mirrors, including cancelling signed axes"),
			Pass->GetManualScale(), MirroredScale * 2.0f);
		TestTrue(TEXT("The uniform editor proxy is a positive magnitude"), Pass->UniformManualScale > 0.0f);
	}
	Pass->SetManualScale(FVector2f(0.0f, -200.0f));
	TestEqual(TEXT("Per-axis setter clamps magnitude and preserves flips"), Pass->GetManualScale(),
		FVector2f(UCompositePassTransform2D::MinManualScale, -UCompositePassTransform2D::MaxManualScale));

#if WITH_EDITOR
	// A component edit reports X as the leaf property and ManualScale as the member.
	FStructProperty* ScaleProperty = FindFProperty<FStructProperty>(Pass->GetClass(), GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale));
	FProperty* AxisProperty = FindFProperty<FProperty>(ScaleProperty->Struct, TEXT("X"));
	Pass->PreEditChange(ScaleProperty);
	Pass->ManualScale.X = 0.0f;
	FPropertyChangedEvent Event(AxisProperty, EPropertyChangeType::ValueSet);
	Event.MemberProperty = ScaleProperty;
	Pass->PostEditChangeProperty(Event);
	TestEqual(TEXT("Editing an individual axis uses the same clamp"), Pass->ManualScale.X, UCompositePassTransform2D::MinManualScale);
#endif

	Pass->SetEnableUniformManualScale(false);
	Pass->SetManualScale(FVector2f(2.0f, 6.0f));
	TestEqual(TEXT("Uniform getter tracks per-axis edits while disabled"), Pass->GetUniformManualScale(), 4.0f);
	TestEqual(TEXT("Per-axis setter also refreshes the editor proxy"), Pass->UniformManualScale, 4.0f);
	Pass->ManualScale = FVector2f(8.0f, 12.0f);
	TestEqual(TEXT("Uniform getter reflects direct property writes"), Pass->GetUniformManualScale(), 10.0f);
	Pass->SetEnableUniformManualScale(false);
	TestEqual(TEXT("Disabling uniform editing also refreshes the editor proxy"), Pass->UniformManualScale, 10.0f);
	Pass->SetEnableUniformManualScale(true);
	TestEqual(TEXT("Toggling uniform editing preserves the per-axis scale"), Pass->GetManualScale(), FVector2f(8.0f, 12.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeTransform2DScaleEvaluationTest,
	"Composite.UnitTests.Transform2D.ScaleEvaluation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositeTransform2DScaleEvaluationTest::RunTest(const FString& Parameter)
{
	UCompositePassTransform2D* Pass = NewObject<UCompositePassTransform2D>();
	Pass->ScaleMode = ECompositePassScaleMode::Manual;
	const FVector2f Inputs[] = { FVector2f(0.0f, -200.0f), FVector2f(-0.001f, 0.001f), FVector2f(-2.0f, 4.0f) };
	for (const FVector2f& Input : Inputs)
	{
		// Deliberately bypass all setters, as a direct property write or deserialization can do.
		Pass->ManualScale = Input;
		const FVector2f DirectScaleUV = Pass->CalculateScale();
		TestEqual(TEXT("Evaluation does not rewrite the stored animation value"), Pass->ManualScale, Input);
		Pass->SetManualScale(Input);
		TestEqual(TEXT("Direct writes and setters produce the same safe UV scale"), DirectScaleUV, Pass->CalculateScale());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeTransform2DSequencerScaleSetterTest,
	"Composite.UnitTests.Transform2D.SequencerScaleSetter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositeTransform2DSequencerScaleSetterTest::RunTest(const FString& Parameter)
{
	using namespace UE::MovieScene;
	UCompositePassTransform2D* Pass = NewObject<UCompositePassTransform2D>();
	const FName PropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale);
	TOptional<FResolvedProperty> Resolved = FPropertyRegistry::ResolveProperty(Pass,
		FMovieScenePropertyBinding(PropertyName, PropertyName.ToString()), FCustomAccessorView());
	UTEST_TRUE(TEXT("Sequencer resolves ManualScale"), Resolved.IsSet());
	TSharedPtr<FTrackInstancePropertyBindings>* Bindings = Resolved->TryGet<TSharedPtr<FTrackInstancePropertyBindings>>();
	if (!TestNotNull(TEXT("Sequencer uses the setter binding instead of a direct memory offset"), Bindings))
	{
		return false;
	}
	(*Bindings)->CallFunction<FVector2f>(*Pass, FVector2f(0.0f, -200.0f));
	TestEqual(TEXT("Sequencer invokes the signed scale clamp"), Pass->GetManualScale(),
		FVector2f(UCompositePassTransform2D::MinManualScale, -UCompositePassTransform2D::MaxManualScale));
	return true;
}

// -- Upload/download parameter structs --

BEGIN_SHADER_PARAMETER_STRUCT(FTransform2DTestUploadParameters, )
	RDG_TEXTURE_ACCESS(InputTexture, ERHIAccess::CopyDest)
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FTransform2DTestDownloadParameters, )
	RDG_TEXTURE_ACCESS(OutputTexture, ERHIAccess::CopySrc)
END_SHADER_PARAMETER_STRUCT()

namespace Transform2D  // unique name prevents symbol collision in unity builds
{

// -- CPU reference --

// Input: horizontal gradient (Red = col/(W-1), G=B=0, A=1).
// Computes the 2D affine transform matching the shader (output UV -> input UV), then bilinear-samples the gradient.
static float Transform2DExpectedR(FVector2f ScaleUV, FVector2f Translation, float RotationDegrees,
	FVector2f Pivot, float AspectRatio, int32 SampleCol, int32 SampleRow, int32 W, int32 H)
{
	const float UOut = (SampleCol + 0.5f) / W;
	const float VOut = (SampleRow + 0.5f) / H;

	const float RotRad = -FMath::DegreesToRadians(RotationDegrees);

	// Y-up user convention -> Y-down UV space: flip Translation.Y and Pivot.Y.
	const float UVPivotX = Pivot.X;
	const float UVPivotY = 1.0f - Pivot.Y;

	float U = UOut - Translation.X;
	float V = VOut + Translation.Y;
	U -= UVPivotX;
	V -= UVPivotY;

	V /= AspectRatio;
	const float c = FMath::Cos(RotRad);
	const float s = FMath::Sin(RotRad);
	const float RotU = U * c - V * s;
	const float RotV = U * s + V * c;
	U = RotU;
	V = RotV;
	U *= ScaleUV.X;
	V *= ScaleUV.Y;
	V *= AspectRatio;
	U += UVPivotX;
	V += UVPivotY;

	// Bilinear on a horizontal linear gradient: red = clamp(u*W - 0.5, 0, W-1) / (W-1).
	return FMath::Clamp(U * W - 0.5f, 0.0f, float(W - 1)) / (W - 1);
}

// -- Test scenarios --

struct FTransform2DScenario
{
	const TCHAR* Label;
	FVector2f    ScaleUV;
	FVector2f    Translation;
	float        RotationDegrees;
	FVector2f    Pivot;
	float        AspectRatio;
};

// Input: horizontal gradient (Red = col/(W-1), G=B=0, A=1).
// Sampled at column W/4, row H/2 - offset from center so transforms shift the sample point.
static const FTransform2DScenario GScenarios[] =
{
	// Scale-only scenarios (backwards compatible with original CenteredScale tests)
	{ TEXT("Identity"),        FVector2f(1.0f,  1.0f),  FVector2f(0.0f, 0.0f), 0.0f,  FVector2f(0.5f, 0.5f), 1.0f },
	{ TEXT("ZoomIn"),          FVector2f(0.5f,  0.5f),  FVector2f(0.0f, 0.0f), 0.0f,  FVector2f(0.5f, 0.5f), 1.0f },
	{ TEXT("ZoomOut"),         FVector2f(2.0f,  2.0f),  FVector2f(0.0f, 0.0f), 0.0f,  FVector2f(0.5f, 0.5f), 1.0f },
	{ TEXT("ZoomOutMirrorX"),  FVector2f(-2.0f, 1.0f),  FVector2f(0.0f, 0.0f), 0.0f,  FVector2f(0.5f, 0.5f), 1.0f },
	{ TEXT("ZoomOutMirrorXY"), FVector2f(-2.0f, -2.0f), FVector2f(0.0f, 0.0f), 0.0f,  FVector2f(0.5f, 0.5f), 1.0f },
	{ TEXT("HorizontalOnly"), FVector2f(0.75f, 1.0f),  FVector2f(0.0f, 0.0f), 0.0f,  FVector2f(0.5f, 0.5f), 1.0f },
	// Translation
	{ TEXT("TranslateX"),      FVector2f(1.0f, 1.0f),  FVector2f(0.1f, 0.0f), 0.0f,  FVector2f(0.5f, 0.5f), 1.0f },
	// Rotation (square aspect ratio for predictable results)
	{ TEXT("Rotate90"),        FVector2f(1.0f, 1.0f),  FVector2f(0.0f, 0.0f), 90.0f, FVector2f(0.5f, 0.5f), 1.0f },
	// Custom pivot with scale
	{ TEXT("CustomPivot"),     FVector2f(0.5f, 0.5f),  FVector2f(0.0f, 0.0f), 0.0f,  FVector2f(0.25f, 0.5f), 1.0f },
	// Rotation with non-square aspect ratio
	{ TEXT("Rotate45_Wide"),   FVector2f(1.0f, 1.0f),  FVector2f(0.0f, 0.0f), 45.0f, FVector2f(0.5f, 0.5f), 16.0f / 9.0f },
	// Combined transform
	{ TEXT("Combined"),        FVector2f(0.5f, 0.5f),  FVector2f(0.1f, 0.0f), 45.0f, FVector2f(0.5f, 0.5f), 1.0f },
};

}  // namespace Transform2D

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeTransform2DPassTest, "Composite.UnitTests.Transform2DPass",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeTransform2DPassTest::RunTest(const FString& Parameter)
{
	using namespace UE::Composite::Private;
	using namespace UE::CompositeCore;
	using namespace Transform2D;

	const int32 NumScenarios = UE_ARRAY_COUNT(GScenarios);

	TArray<FLinearColor> ResultRDG;
	ResultRDG.SetNumZeroed(NumScenarios);

	TArray<FTransform2DPassProxy> Proxies;
	Proxies.Reserve(NumScenarios);
	for (int32 i = 0; i < NumScenarios; ++i)
	{
		const FTransform2DScenario& S = GScenarios[i];
		FTransform2DPassProxy Proxy(GetDefaultInputDeclArray());
		Proxy.Transform.ScaleUV = S.ScaleUV;
		Proxy.Transform.Translation = S.Translation;
		Proxy.Transform.RotationRadians = -FMath::DegreesToRadians(S.RotationDegrees);
		Proxy.Transform.Pivot = S.Pivot;
		Proxy.Transform.AspectRatio = S.AspectRatio;
		const FVector2f OutputUV((GTestViewSize.X / 4 + 0.5f) / GTestViewSize.X, (GTestViewSize.Y / 2 + 0.5f) / GTestViewSize.Y);
		const FVector2f InputUV = Proxy.Transform.OutputUVToInputUV(OutputUV);
		TestTrue(TEXT("Shared transform round-trips output UV"), Proxy.Transform.InputUVToOutputUV(InputUV).Equals(OutputUV, 1e-5f));
		const float ExpectedR = Transform2DExpectedR(S.ScaleUV, S.Translation, S.RotationDegrees, S.Pivot, S.AspectRatio,
			GTestViewSize.X / 4, GTestViewSize.Y / 2, GTestViewSize.X, GTestViewSize.Y);
		TestNearlyEqual(TEXT("Shared sampling transform matches the independent shader reference"),
			FMath::Clamp(InputUV.X * GTestViewSize.X - 0.5f, 0.0f, float(GTestViewSize.X - 1)) / (GTestViewSize.X - 1), ExpectedR, 1e-5f);
		Proxies.Emplace(MoveTemp(Proxy));
	}

	FCompositeTestView TestView;
	DispatchAndWait(TestView.Get(),
		[&ResultRDG, NumScenarios, Proxies = MoveTemp(Proxies)](FRDGBuilder& GraphBuilder, const FSceneView& View) mutable
		{
			const FIntRect PixelRect(0, 0, GTestViewSize.X, GTestViewSize.Y);

			for (int32 i = 0; i < NumScenarios; ++i)
			{
				const FRDGTextureDesc InputDesc = FRDGTextureDesc::Create2D(
					GTestViewSize, PF_A32B32G32R32F,
					FClearValueBinding::Black, ETextureCreateFlags::None);
				FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(InputDesc, TEXT("Transform2DTest.Input"));

				const FRDGTextureDesc OutputDesc = FRDGTextureDesc::Create2D(
					GTestViewSize, PF_A32B32G32R32F,
					FClearValueBinding::Black, ETextureCreateFlags::RenderTargetable);
				FRDGTextureRef OutputTexture = GraphBuilder.CreateTexture(OutputDesc, TEXT("Transform2DTest.Output"));

				{
					FTransform2DTestUploadParameters* Params = GraphBuilder.AllocParameters<FTransform2DTestUploadParameters>();
					Params->InputTexture = InputTexture;

					GraphBuilder.AddPass(
						RDG_EVENT_NAME("Transform2DTest.Upload[%d]", i), Params,
						ERDGPassFlags::Readback,
						[Params](FRHICommandListImmediate& RHICmdList)
						{
							uint32 Stride = 0;
							void* Data = RHICmdList.LockTexture2D(Params->InputTexture->GetRHI(), 0, RLM_WriteOnly, Stride, false);
							for (int32 Row = 0; Row < GTestViewSize.Y; ++Row)
							{
								FLinearColor* RowPtr = reinterpret_cast<FLinearColor*>(static_cast<uint8*>(Data) + Row * Stride);
								for (int32 Col = 0; Col < GTestViewSize.X; ++Col)
								{
									RowPtr[Col] = FLinearColor(Col / (GTestViewSize.X - 1.0f), 0.0f, 0.0f, 1.0f);
								}
							}
							RHICmdList.UnlockTexture2D(Params->InputTexture->GetRHI(), 0, false);
						});
				}

				FPassInputArray Inputs;
				{
					FPassInput& In = Inputs.GetInputs().AddDefaulted_GetRef();
					In.Texture         = FScreenPassTexture{ InputTexture, PixelRect };
					In.Metadata.Filter = SF_Bilinear;
				}
				Inputs.OverrideOutput = FScreenPassRenderTarget{
					FScreenPassTexture{ OutputTexture, PixelRect }, ERenderTargetLoadAction::ENoAction };

				FPassContext PassContext;
				PassContext.OutputViewRect = PixelRect;

				Proxies[i].Add(GraphBuilder, View, Inputs, PassContext);

				{
					FTransform2DTestDownloadParameters* Params = GraphBuilder.AllocParameters<FTransform2DTestDownloadParameters>();
					Params->OutputTexture = OutputTexture;

					FLinearColor* ResultPtr = &ResultRDG[i];
					GraphBuilder.AddPass(
						RDG_EVENT_NAME("Transform2DTest.Download[%d]", i), Params,
						ERDGPassFlags::Readback,
						[ResultPtr, Params](FRHICommandListImmediate& RHICmdList)
						{
							uint32 Stride = 0;
							const void* Data = RHICmdList.LockTexture2D(Params->OutputTexture->GetRHI(), 0, RLM_ReadOnly, Stride, false);
							const FLinearColor* RowPtr = reinterpret_cast<const FLinearColor*>(
								static_cast<const uint8*>(Data) + (GTestViewSize.Y / 2) * Stride);
							FMemory::Memcpy(ResultPtr, &RowPtr[GTestViewSize.X / 4], sizeof(FLinearColor));
							RHICmdList.UnlockTexture2D(Params->OutputTexture->GetRHI(), 0, false);
						});
				}
			}
		});

	constexpr float Tolerance = 1e-3f;
	const int32 SampleCol = GTestViewSize.X / 4;
	const int32 SampleRow = GTestViewSize.Y / 2;
	for (int32 i = 0; i < NumScenarios; ++i)
	{
		const FTransform2DScenario& S  = GScenarios[i];
		const FLinearColor&         Actual = ResultRDG[i];

		const float ExpectedR = Transform2DExpectedR(
			S.ScaleUV, S.Translation, S.RotationDegrees, S.Pivot, S.AspectRatio,
			SampleCol, SampleRow, GTestViewSize.X, GTestViewSize.Y);

		UTEST_EQUAL_TOLERANCE(S.Label, Actual.R, ExpectedR, Tolerance);
		UTEST_EQUAL_TOLERANCE(S.Label, Actual.A, 1.0f, Tolerance);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

} // namespace UE::Composite::Tests
