// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Math/Float16Color.h"

#include "Curves/CurveLinearColor.h"
#include "Curves/CurveLinearColorAtlas.h"
#include "CurveAtlasToolset.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CurveAtlasToolsetTest
{
	/* Sandbox giving one test a writable, mounted content root for the atlas and gradient assets
	 * it creates, via the shared FTestAssetSandbox (directory-delete cleanup).
	 */
	class FCurveAssetSandbox : public FTestAssetSandbox
	{
	public:
		FCurveAssetSandbox() : FTestAssetSandbox(TEXT("CurveAtlasToolsetTest")) {}

		~FCurveAssetSandbox() override
		{
			// Drop atlas-to-gradient references first: an atlas holds a curve-update delegate on
			// every gradient it contains, including ones already removed from its array. Must run
			// before the base class destructor deletes the underlying assets.
			for (const TWeakObjectPtr<UCurveLinearColorAtlas>& Atlas : Atlases)
			{
				if (UCurveLinearColorAtlas* Live = Atlas.Get())
				{
					Live->GradientCurves.Reset();
				}
			}
		}

		FCurveAssetSandbox(const FCurveAssetSandbox&) = delete;
		FCurveAssetSandbox& operator=(const FCurveAssetSandbox&) = delete;

		UCurveLinearColorAtlas* CreateAtlas(int32 TextureSize = 64)
		{
			UCurveLinearColorAtlas* Atlas =
				UCurveAtlasToolset::CreateAtlas(Folder(), UniqueName(TEXT("Atlas")), TextureSize);
			Atlases.Add(Atlas);
			return Atlas;
		}

		UCurveLinearColor* CreateGradient()
		{
			return UCurveAtlasToolset::CreateGradient(Folder(), UniqueName(TEXT("Gradient")));
		}

		/** Creates a two-stop linear black-to-white gradient, keeping the factory's opaque alpha keys. */
		UCurveLinearColor* CreateRamp()
		{
			UCurveLinearColor* Gradient = CreateGradient();
			UCurveAtlasToolset::SetColorStops(Gradient, {
				MakeStop(0.0f, FLinearColor::Black),
				MakeStop(1.0f, FLinearColor::White),
			});
			return Gradient;
		}

		static FColorGradientStop MakeStop(
			float Time, const FLinearColor& Color, ERichCurveInterpMode InterpMode = RCIM_Linear)
		{
			FColorGradientStop Stop;
			Stop.Time = Time;
			Stop.Color = Color;
			Stop.InterpMode = InterpMode;
			return Stop;
		}

		static FAlphaGradientStop MakeAlphaStop(
			float Time, float Alpha, ERichCurveInterpMode InterpMode = RCIM_Linear)
		{
			FAlphaGradientStop Stop;
			Stop.Time = Time;
			Stop.Alpha = Alpha;
			Stop.InterpMode = InterpMode;
			return Stop;
		}

		/** Two cubic keys carrying tangents, for exercising stop representability. */
		static TArray<FRichCurveKey> MakeCubicKeys(
			ERichCurveTangentMode TangentMode,
			ERichCurveTangentWeightMode WeightMode = RCTWM_WeightedNone)
		{
			TArray<FRichCurveKey> Keys;
			for (int32 Index = 0; Index < 2; ++Index)
			{
				FRichCurveKey& Key = Keys.AddDefaulted_GetRef();
				Key.Time = (float)Index;
				Key.Value = (float)Index;
				Key.InterpMode = RCIM_Cubic;
				Key.TangentMode = TangentMode;
				Key.TangentWeightMode = WeightMode;
				Key.ArriveTangent = 3.0f;
				Key.LeaveTangent = 3.0f;
				if (WeightMode != RCTWM_WeightedNone)
				{
					Key.ArriveTangentWeight = 0.5f;
					Key.LeaveTangentWeight = 0.5f;
				}
			}
			return Keys;
		}

		/** Writes the same keys to red, green and blue, so the channels stay stop-aligned. */
		static void SetColorChannels(UCurveLinearColor* Gradient, const TArray<FRichCurveKey>& Keys)
		{
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				UCurveAtlasToolset::SetChannelKeys(
					Gradient, static_cast<EColorCurveChannel>(Channel), Keys);
			}
		}

		/** Reads one pixel of a baked atlas row, or black when the source cannot be read. */
		static FLinearColor ReadAtlasPixel(UCurveLinearColorAtlas* Atlas, int32 Row, int32 Column)
		{
			TArray64<uint8> MipData;
			if (!Atlas || !Atlas->Source.GetMipData(MipData, 0))
			{
				return FLinearColor::Black;
			}

			const int64 Index = Row * (int64)Atlas->TextureSize + Column;
			if ((Index + 1) * sizeof(FFloat16Color) > (uint64)MipData.Num())
			{
				return FLinearColor::Black;
			}

			const FFloat16Color& Pixel =
				reinterpret_cast<const FFloat16Color*>(MipData.GetData())[Index];
			return FLinearColor(
				Pixel.R.GetFloat(), Pixel.G.GetFloat(), Pixel.B.GetFloat(), Pixel.A.GetFloat());
		}

	private:
		TArray<TWeakObjectPtr<UCurveLinearColorAtlas>> Atlases;
	};
}

BEGIN_DEFINE_SPEC(FCurveAtlasToolsetSpec, "AIAssistant.Toolsets.EditorToolset.CurveAtlasToolset",
	EAutomationTestFlags::EditorContext
	| EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

END_DEFINE_SPEC(FCurveAtlasToolsetSpec)

void FCurveAtlasToolsetSpec::Define()
{
	using namespace CurveAtlasToolsetTest;

	Describe(TEXT("CreateAtlas"), [this]()
	{
		It(TEXT("creates an empty atlas of the requested width"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(32);
			if (TestNotNull(TEXT("Atlas is created"), Atlas))
			{
				TestEqual(TEXT("Texture size matches"), (int32)Atlas->TextureSize, 32);
				TestEqual(TEXT("New atlas has no gradients"),
					UCurveAtlasToolset::GetGradients(Atlas).Num(), 0);
			}
		});

		It(TEXT("accepts the minimum texture size"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(2);
			if (TestNotNull(TEXT("Atlas is created"), Atlas))
			{
				TestEqual(TEXT("Texture size is 2"), (int32)Atlas->TextureSize, 2);
			}
		});

		It(TEXT("raises when the texture size is below the minimum"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::CreateAtlas(Sandbox.Folder(), TEXT("TooSmall"), 1);
			});
			TestTrue(TEXT("Undersized texture raises"), Error.Contains(TEXT("must be at least 2")));
		});

		It(TEXT("raises when the asset name is empty"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::CreateAtlas(Sandbox.Folder(), TEXT(""), 64);
			});
			TestTrue(TEXT("Empty name raises"), Error.Contains(TEXT("must not be empty")));
		});

		It(TEXT("raises when an asset already exists at the path"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			if (TestNotNull(TEXT("First create succeeds"), Atlas))
			{
				const FString Name = Atlas->GetName();
				const FString Error = CaptureError([&]()
				{
					UCurveAtlasToolset::CreateAtlas(Sandbox.Folder(), Name, 64);
				});
				TestTrue(TEXT("Duplicate path raises"), Error.Contains(TEXT("already exists")));
			}
		});

		It(TEXT("raises when the folder is outside the project's asset roots"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::CreateAtlas(TEXT("/NotAMountedRoot/Nope"), TEXT("Atlas"), 64);
			});
			TestTrue(TEXT("Invalid root raises"), Error.Contains(TEXT("valid asset roots")));
		});
	});

	Describe(TEXT("CreateGradient"), [this]()
	{
		It(TEXT("creates a gradient seeded with an opaque black-to-white ramp"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			if (TestNotNull(TEXT("Gradient is created"), Gradient))
			{
				const TArray<FColorGradientStop> Stops = UCurveAtlasToolset::GetColorStops(Gradient);
				if (TestEqual(TEXT("Two color stops"), Stops.Num(), 2))
				{
					TestEqual(TEXT("Starts black"), Stops[0].Color.R, 0.0f);
					TestEqual(TEXT("Ends white"), Stops[1].Color.R, 1.0f);
				}

				const TArray<FAlphaGradientStop> AlphaStops = UCurveAtlasToolset::GetAlphaStops(Gradient);
				if (TestEqual(TEXT("Two alpha stops"), AlphaStops.Num(), 2))
				{
					TestEqual(TEXT("Starts opaque"), AlphaStops[0].Alpha, 1.0f);
					TestEqual(TEXT("Ends opaque"), AlphaStops[1].Alpha, 1.0f);
				}
			}
		});

		It(TEXT("raises when the folder path is empty"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::CreateGradient(TEXT(""), TEXT("Gradient"));
			});
			TestTrue(TEXT("Empty folder raises"), Error.Contains(TEXT("must not be empty")));
		});

		It(TEXT("raises when the folder is outside the project's asset roots"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::CreateGradient(TEXT("/NotAMountedRoot/Nope"), TEXT("Gradient"));
			});
			TestTrue(TEXT("Invalid root raises"), Error.Contains(TEXT("valid asset roots")));
		});
	});

	Describe(TEXT("Atlas gradients"), [this]()
	{
		It(TEXT("appends gradients in row order"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			UCurveLinearColor* First = Sandbox.CreateRamp();
			UCurveLinearColor* Second = Sandbox.CreateRamp();

			UCurveAtlasToolset::AddGradient(Atlas, First);
			UCurveAtlasToolset::AddGradient(Atlas, Second);

			const TArray<UCurveLinearColor*> Gradients = UCurveAtlasToolset::GetGradients(Atlas);
			if (TestEqual(TEXT("Two rows"), Gradients.Num(), 2))
			{
				TestTrue(TEXT("First gradient is row 0"), Gradients[0] == First);
				TestTrue(TEXT("Second gradient is row 1"), Gradients[1] == Second);
			}
		});

		It(TEXT("rebuilds the atlas texture to one row per gradient"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(32);
			UCurveAtlasToolset::AddGradient(Atlas, Sandbox.CreateRamp());
			UCurveAtlasToolset::AddGradient(Atlas, Sandbox.CreateRamp());

			TestEqual(TEXT("Texture width is the atlas texture size"), (int32)Atlas->Source.GetSizeX(), 32);
			TestEqual(TEXT("Texture height is the gradient count"), (int32)Atlas->Source.GetSizeY(), 2);
		});

		It(TEXT("removes a gradient and shifts later rows up"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			UCurveLinearColor* First = Sandbox.CreateRamp();
			UCurveLinearColor* Second = Sandbox.CreateRamp();
			UCurveAtlasToolset::SetGradients(Atlas, { First, Second });

			UCurveAtlasToolset::RemoveGradient(Atlas, First);

			const TArray<UCurveLinearColor*> Gradients = UCurveAtlasToolset::GetGradients(Atlas);
			if (TestEqual(TEXT("One row remains"), Gradients.Num(), 1))
			{
				TestTrue(TEXT("Second gradient moved to row 0"), Gradients[0] == Second);
			}
		});

		It(TEXT("removes the last remaining gradient"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(32);
			UCurveLinearColor* Only = Sandbox.CreateRamp();
			UCurveAtlasToolset::AddGradient(Atlas, Only);

			UCurveAtlasToolset::RemoveGradient(Atlas, Only);

			TestEqual(TEXT("No rows remain"), UCurveAtlasToolset::GetGradients(Atlas).Num(), 0);
			TestEqual(TEXT("Texture keeps a single placeholder row"), (int32)Atlas->Source.GetSizeY(), 1);
		});

		It(TEXT("reorders gradients"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			UCurveLinearColor* First = Sandbox.CreateRamp();
			UCurveLinearColor* Second = Sandbox.CreateRamp();
			UCurveAtlasToolset::SetGradients(Atlas, { First, Second });

			UCurveAtlasToolset::SetGradients(Atlas, { Second, First });

			const TArray<UCurveLinearColor*> Gradients = UCurveAtlasToolset::GetGradients(Atlas);
			if (TestEqual(TEXT("Two rows"), Gradients.Num(), 2))
			{
				TestTrue(TEXT("Second gradient is now row 0"), Gradients[0] == Second);
				TestTrue(TEXT("First gradient is now row 1"), Gradients[1] == First);
			}
		});

		It(TEXT("clears the atlas when given no gradients"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(32);
			UCurveAtlasToolset::SetGradients(Atlas, { Sandbox.CreateRamp(), Sandbox.CreateRamp() });

			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetGradients(Atlas, {});
			});

			TestTrue(TEXT("Clearing does not raise"), Error.IsEmpty());
			TestEqual(TEXT("No rows remain"), UCurveAtlasToolset::GetGradients(Atlas).Num(), 0);
			TestEqual(TEXT("Texture collapses to a single row"), (int32)Atlas->Source.GetSizeY(), 1);
		});

		It(TEXT("SetGradients raises on a null entry"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetGradients(Atlas, { Sandbox.CreateRamp(), nullptr });
			});
			TestTrue(TEXT("Null entry raises"), Error.Contains(TEXT("index 1 is null")));
			TestEqual(TEXT("Atlas is unchanged"), UCurveAtlasToolset::GetGradients(Atlas).Num(), 0);
		});

		It(TEXT("SetGradients raises on a repeated gradient"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetGradients(Atlas, { Gradient, Gradient });
			});
			TestTrue(TEXT("Repeat raises"), Error.Contains(TEXT("only one row")));
			TestEqual(TEXT("Atlas is unchanged"), UCurveAtlasToolset::GetGradients(Atlas).Num(), 0);
		});

		It(TEXT("AddGradient raises when the gradient is already in the atlas"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			UCurveAtlasToolset::AddGradient(Atlas, Gradient);

			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::AddGradient(Atlas, Gradient);
			});
			TestTrue(TEXT("Duplicate add raises"), Error.Contains(TEXT("already in the atlas")));
			TestEqual(TEXT("Still one row"), UCurveAtlasToolset::GetGradients(Atlas).Num(), 1);
		});

		It(TEXT("RemoveGradient raises when the gradient is not in the atlas"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			UCurveLinearColor* Absent = Sandbox.CreateRamp();
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::RemoveGradient(Atlas, Absent);
			});
			TestTrue(TEXT("Absent gradient raises"), Error.Contains(TEXT("not in the atlas")));
		});

		It(TEXT("GetGradients raises when the atlas is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetGradients(nullptr);
			});
			TestTrue(TEXT("Null atlas raises"), Error.Contains(TEXT("Atlas must not be null")));
		});

		It(TEXT("SetGradients raises when the atlas is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetGradients(nullptr, {});
			});
			TestTrue(TEXT("Null atlas raises"), Error.Contains(TEXT("Atlas must not be null")));
		});

		It(TEXT("AddGradient raises when the atlas is null"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::AddGradient(nullptr, Sandbox.CreateRamp());
			});
			TestTrue(TEXT("Null atlas raises"), Error.Contains(TEXT("Atlas must not be null")));
		});

		It(TEXT("AddGradient raises when the gradient is null"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::AddGradient(Atlas, nullptr);
			});
			TestTrue(TEXT("Null gradient raises"), Error.Contains(TEXT("Gradient must not be null")));
		});

		It(TEXT("RemoveGradient raises when the atlas is null"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::RemoveGradient(nullptr, Sandbox.CreateRamp());
			});
			TestTrue(TEXT("Null atlas raises"), Error.Contains(TEXT("Atlas must not be null")));
		});

		It(TEXT("RemoveGradient raises when the gradient is null"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas();
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::RemoveGradient(Atlas, nullptr);
			});
			TestTrue(TEXT("Null gradient raises"), Error.Contains(TEXT("Gradient must not be null")));
		});
	});

	Describe(TEXT("Atlas rebaking"), [this]()
	{
		It(TEXT("rebakes the row when a gradient's color stops change"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(4);
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			UCurveAtlasToolset::AddGradient(Atlas, Gradient);
			// The ramp starts black, so red at pixel 0 can only come from the rebake.
			TestEqual(TEXT("Row starts black"),
				FCurveAssetSandbox::ReadAtlasPixel(Atlas, 0, 0).R, 0.0f, 0.01f);

			UCurveAtlasToolset::SetColorStops(Gradient, {
				FCurveAssetSandbox::MakeStop(0.0f, FLinearColor::Red),
				FCurveAssetSandbox::MakeStop(1.0f, FLinearColor::Red),
			});

			const FLinearColor Pixel = FCurveAssetSandbox::ReadAtlasPixel(Atlas, 0, 0);
			TestEqual(TEXT("Row rebaked to red"), Pixel.R, 1.0f, 0.01f);
			TestEqual(TEXT("Row has no green"), Pixel.G, 0.0f, 0.01f);
		});

		It(TEXT("rebakes the row when a gradient's alpha stops change"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(4);
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			UCurveAtlasToolset::AddGradient(Atlas, Gradient);

			UCurveAtlasToolset::SetAlphaStops(Gradient, {
				FCurveAssetSandbox::MakeAlphaStop(0.0f, 0.0f),
				FCurveAssetSandbox::MakeAlphaStop(1.0f, 0.0f),
			});

			TestEqual(TEXT("Row rebaked to transparent"),
				FCurveAssetSandbox::ReadAtlasPixel(Atlas, 0, 0).A, 0.0f, 0.01f);
		});

		It(TEXT("rebakes the row when a gradient's raw channel keys change"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(4);
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			UCurveAtlasToolset::AddGradient(Atlas, Gradient);

			UCurveAtlasToolset::SetChannelKeys(Gradient, EColorCurveChannel::Green, {
				FRichCurveKey(0.0f, 1.0f),
				FRichCurveKey(1.0f, 1.0f),
			});

			TestEqual(TEXT("Row rebaked with full green"),
				FCurveAssetSandbox::ReadAtlasPixel(Atlas, 0, 0).G, 1.0f, 0.01f);
		});

		It(TEXT("rebakes the correct row when the gradient is not the first"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(4);
			UCurveLinearColor* First = Sandbox.CreateRamp();
			UCurveLinearColor* Second = Sandbox.CreateRamp();
			UCurveAtlasToolset::SetGradients(Atlas, { First, Second });

			UCurveAtlasToolset::SetColorStops(Second, {
				FCurveAssetSandbox::MakeStop(0.0f, FLinearColor::Red),
				FCurveAssetSandbox::MakeStop(1.0f, FLinearColor::Red),
			});

			TestEqual(TEXT("Row 1 rebaked to red"),
				FCurveAssetSandbox::ReadAtlasPixel(Atlas, 1, 0).R, 1.0f, 0.01f);
			TestEqual(TEXT("Row 0 still starts black"),
				FCurveAssetSandbox::ReadAtlasPixel(Atlas, 0, 0).R, 0.0f, 0.01f);
		});

		It(TEXT("rebakes every atlas holding the gradient"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* FirstAtlas = Sandbox.CreateAtlas(4);
			UCurveLinearColorAtlas* SecondAtlas = Sandbox.CreateAtlas(4);
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			UCurveAtlasToolset::AddGradient(FirstAtlas, Gradient);
			UCurveAtlasToolset::AddGradient(SecondAtlas, Gradient);

			UCurveAtlasToolset::SetColorStops(Gradient, {
				FCurveAssetSandbox::MakeStop(0.0f, FLinearColor::Red),
				FCurveAssetSandbox::MakeStop(1.0f, FLinearColor::Red),
			});

			TestEqual(TEXT("First atlas rebaked"),
				FCurveAssetSandbox::ReadAtlasPixel(FirstAtlas, 0, 0).R, 1.0f, 0.01f);
			TestEqual(TEXT("Second atlas rebaked"),
				FCurveAssetSandbox::ReadAtlasPixel(SecondAtlas, 0, 0).R, 1.0f, 0.01f);
		});

		It(TEXT("stops rebaking a gradient once it is removed"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColorAtlas* Atlas = Sandbox.CreateAtlas(4);
			UCurveLinearColor* Kept = Sandbox.CreateRamp();
			UCurveLinearColor* Removed = Sandbox.CreateRamp();
			UCurveAtlasToolset::SetGradients(Atlas, { Kept, Removed });
			UCurveAtlasToolset::RemoveGradient(Atlas, Removed);

			UCurveAtlasToolset::SetColorStops(Removed, {
				FCurveAssetSandbox::MakeStop(0.0f, FLinearColor::Red),
				FCurveAssetSandbox::MakeStop(1.0f, FLinearColor::Red),
			});

			TestEqual(TEXT("Remaining row is untouched by the removed gradient"),
				FCurveAssetSandbox::ReadAtlasPixel(Atlas, 0, 0).R, 0.0f, 0.01f);
		});
	});

	Describe(TEXT("Color stops"), [this]()
	{
		It(TEXT("round-trips stops through set and get"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			UCurveAtlasToolset::SetColorStops(Gradient, {
				FCurveAssetSandbox::MakeStop(0.0f, FLinearColor::Black),
				FCurveAssetSandbox::MakeStop(0.5f, FLinearColor::Red),
				FCurveAssetSandbox::MakeStop(1.0f, FLinearColor::White),
			});

			const TArray<FColorGradientStop> Stops = UCurveAtlasToolset::GetColorStops(Gradient);
			if (TestEqual(TEXT("Three stops"), Stops.Num(), 3))
			{
				TestEqual(TEXT("Middle stop time"), Stops[1].Time, 0.5f);
				TestEqual(TEXT("Middle stop is red"), Stops[1].Color.R, 1.0f);
				TestEqual(TEXT("Middle stop has no green"), Stops[1].Color.G, 0.0f);
				TestEqual(TEXT("Middle stop interpolates linearly"),
					(int32)Stops[1].InterpMode.GetValue(), (int32)RCIM_Linear);
			}
		});

		It(TEXT("reports opaque alpha on stops, which carry no alpha of their own"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			UCurveAtlasToolset::SetAlphaStops(Gradient, {
				FCurveAssetSandbox::MakeAlphaStop(0.0f, 0.0f),
				FCurveAssetSandbox::MakeAlphaStop(1.0f, 0.0f),
			});

			const TArray<FColorGradientStop> Stops = UCurveAtlasToolset::GetColorStops(Gradient);
			if (TestEqual(TEXT("Two stops"), Stops.Num(), 2))
			{
				TestEqual(TEXT("Stop alpha is 1 despite a transparent alpha track"),
					Stops[0].Color.A, 1.0f);
			}
		});

		It(TEXT("round-trips cubic stops, whose tangents are derived"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			UCurveAtlasToolset::SetColorStops(Gradient, {
				FCurveAssetSandbox::MakeStop(0.0f, FLinearColor::Black, RCIM_Cubic),
				FCurveAssetSandbox::MakeStop(0.5f, FLinearColor::Red, RCIM_Cubic),
				FCurveAssetSandbox::MakeStop(1.0f, FLinearColor::White, RCIM_Cubic),
			});

			const TArray<FColorGradientStop> Stops = UCurveAtlasToolset::GetColorStops(Gradient);
			if (TestEqual(TEXT("Three stops"), Stops.Num(), 3))
			{
				TestEqual(TEXT("Interp mode preserved"),
					(int32)Stops[0].InterpMode.GetValue(), (int32)RCIM_Cubic);
			}

			const TArray<FRichCurveKey> Keys =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red);
			if (TestEqual(TEXT("Three keys"), Keys.Num(), 3))
			{
				TestEqual(TEXT("Keys are auto-tangent"),
					(int32)Keys[1].TangentMode.GetValue(), (int32)RCTM_Auto);
				TestNotEqual(TEXT("Middle tangent was derived"), Keys[1].ArriveTangent, 0.0f);
				TestEqual(TEXT("Auto tangents are unified"),
					Keys[1].LeaveTangent, Keys[1].ArriveTangent);
			}
		});

		It(TEXT("replaces the previous stops rather than merging with them"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			UCurveAtlasToolset::SetColorStops(Gradient, {
				FCurveAssetSandbox::MakeStop(0.25f, FLinearColor::Green),
			});

			const TArray<FColorGradientStop> Stops = UCurveAtlasToolset::GetColorStops(Gradient);
			if (TestEqual(TEXT("Only the new stop remains"), Stops.Num(), 1))
			{
				TestEqual(TEXT("New stop time"), Stops[0].Time, 0.25f);
			}
		});

		It(TEXT("clears color keys when given no stops"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetColorStops(Gradient, {});
			});

			TestTrue(TEXT("Clearing does not raise"), Error.IsEmpty());
			TestEqual(TEXT("No color stops remain"),
				UCurveAtlasToolset::GetColorStops(Gradient).Num(), 0);
			TestEqual(TEXT("Red channel is empty"),
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red).Num(), 0);
		});

		It(TEXT("leaves alpha keys untouched"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			// Three stops with distinctive values, so a clobber back to the seeded two opaque
			// alpha keys cannot pass as "unchanged".
			UCurveAtlasToolset::SetAlphaStops(Gradient, {
				FCurveAssetSandbox::MakeAlphaStop(0.0f, 0.0f),
				FCurveAssetSandbox::MakeAlphaStop(0.5f, 0.25f),
				FCurveAssetSandbox::MakeAlphaStop(1.0f, 1.0f),
			});

			UCurveAtlasToolset::SetColorStops(Gradient, {
				FCurveAssetSandbox::MakeStop(0.0f, FLinearColor::Red),
			});

			const TArray<FAlphaGradientStop> Stops = UCurveAtlasToolset::GetAlphaStops(Gradient);
			if (TestEqual(TEXT("Alpha stops survive"), Stops.Num(), 3))
			{
				TestEqual(TEXT("First alpha value survives"), Stops[0].Alpha, 0.0f);
				TestEqual(TEXT("Middle alpha value survives"), Stops[1].Alpha, 0.25f);
				TestEqual(TEXT("Middle alpha time survives"), Stops[1].Time, 0.5f);
			}
		});

		It(TEXT("raises when the channels have differing key counts"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			// Give red a key that green and blue do not have.
			TArray<FRichCurveKey> RedKeys =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red);
			RedKeys.Insert(FRichCurveKey(0.5f, 0.5f), 1);
			UCurveAtlasToolset::SetChannelKeys(Gradient, EColorCurveChannel::Red, RedKeys);

			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetColorStops(Gradient);
			});
			TestTrue(TEXT("Mismatched key counts raise"), Error.Contains(TEXT("do not form color stops")));
			TestTrue(TEXT("Error points at GetChannelKeys"), Error.Contains(TEXT("GetChannelKeys")));
		});

		It(TEXT("raises when the channels are keyed at different times"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			// Move red's final key so the channels have equal counts but unequal times.
			TArray<FRichCurveKey> RedKeys =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red);
			RedKeys.Last().Time = 0.75f;
			UCurveAtlasToolset::SetChannelKeys(Gradient, EColorCurveChannel::Red, RedKeys);

			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetColorStops(Gradient);
			});
			TestTrue(TEXT("Misaligned times raise"), Error.Contains(TEXT("does not form")));
			TestTrue(TEXT("Error points at GetChannelKeys"), Error.Contains(TEXT("GetChannelKeys")));
		});

		It(TEXT("raises when the channels disagree on interpolation"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			// Change red's interpolation so the channels disagree at an otherwise valid stop.
			TArray<FRichCurveKey> RedKeys =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red);
			RedKeys[0].InterpMode = RCIM_Constant;
			UCurveAtlasToolset::SetChannelKeys(Gradient, EColorCurveChannel::Red, RedKeys);

			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetColorStops(Gradient);
			});
			TestTrue(TEXT("Mismatched interpolation raises"),
				Error.Contains(TEXT("interpolates differently")));
		});

		It(TEXT("raises when a cubic key carries user tangents"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			FCurveAssetSandbox::SetColorChannels(
				Gradient, FCurveAssetSandbox::MakeCubicKeys(RCTM_User));

			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetColorStops(Gradient);
			});
			TestTrue(TEXT("Authored tangents raise"), Error.Contains(TEXT("authored tangents")));
			TestTrue(TEXT("Error points at GetChannelKeys"), Error.Contains(TEXT("GetChannelKeys")));
		});

		It(TEXT("raises when a cubic key carries weighted tangents"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			// Auto tangent mode, so only the weight mode can make this unrepresentable.
			FCurveAssetSandbox::SetColorChannels(
				Gradient, FCurveAssetSandbox::MakeCubicKeys(RCTM_Auto, RCTWM_WeightedBoth));

			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetColorStops(Gradient);
			});
			TestTrue(TEXT("Weighted tangents raise"), Error.Contains(TEXT("authored tangents")));
		});

		It(TEXT("raises when a cubic key uses smart-auto tangents, which FRichCurve does not derive"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			FCurveAssetSandbox::SetColorChannels(
				Gradient, FCurveAssetSandbox::MakeCubicKeys(RCTM_SmartAuto));

			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetColorStops(Gradient);
			});
			TestTrue(TEXT("Smart-auto tangents raise"), Error.Contains(TEXT("authored tangents")));
		});

		It(TEXT("accepts a gradient whose alpha keys do not align with its color keys"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			UCurveAtlasToolset::SetAlphaStops(Gradient, {
				FCurveAssetSandbox::MakeAlphaStop(0.1f, 0.0f),
				FCurveAssetSandbox::MakeAlphaStop(0.4f, 0.5f),
				FCurveAssetSandbox::MakeAlphaStop(0.9f, 1.0f),
			});

			TArray<FColorGradientStop> Stops;
			const FString Error = CaptureError([&]()
			{
				Stops = UCurveAtlasToolset::GetColorStops(Gradient);
			});

			TestTrue(TEXT("Misaligned alpha does not raise"), Error.IsEmpty());
			TestEqual(TEXT("Color stops still read back"), Stops.Num(), 2);
		});

		It(TEXT("SetColorStops raises when stop times do not strictly increase"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			const TArray<FColorGradientStop> Before = UCurveAtlasToolset::GetColorStops(Gradient);
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetColorStops(Gradient, {
					FCurveAssetSandbox::MakeStop(1.0f, FLinearColor::Black),
					FCurveAssetSandbox::MakeStop(0.0f, FLinearColor::White),
				});
			});
			TestTrue(TEXT("Out-of-order stops raise"), Error.Contains(TEXT("must strictly increase")));
			TestEqual(TEXT("Gradient is unchanged"),
				UCurveAtlasToolset::GetColorStops(Gradient).Num(), Before.Num());
		});

		It(TEXT("SetColorStops raises on duplicate stop times"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetColorStops(Gradient, {
					FCurveAssetSandbox::MakeStop(0.5f, FLinearColor::Black),
					FCurveAssetSandbox::MakeStop(0.5f, FLinearColor::White),
				});
			});
			TestTrue(TEXT("Duplicate times raise"), Error.Contains(TEXT("must strictly increase")));
		});

		It(TEXT("GetColorStops raises when the gradient is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetColorStops(nullptr);
			});
			TestTrue(TEXT("Null gradient raises"), Error.Contains(TEXT("Gradient must not be null")));
		});

		It(TEXT("SetColorStops raises when the gradient is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetColorStops(nullptr, {});
			});
			TestTrue(TEXT("Null gradient raises"), Error.Contains(TEXT("Gradient must not be null")));
		});
	});

	Describe(TEXT("Alpha stops"), [this]()
	{
		It(TEXT("round-trips stops through set and get"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			UCurveAtlasToolset::SetAlphaStops(Gradient, {
				FCurveAssetSandbox::MakeAlphaStop(0.0f, 0.0f),
				FCurveAssetSandbox::MakeAlphaStop(1.0f, 1.0f, RCIM_Constant),
			});

			const TArray<FAlphaGradientStop> Stops = UCurveAtlasToolset::GetAlphaStops(Gradient);
			if (TestEqual(TEXT("Two stops"), Stops.Num(), 2))
			{
				TestEqual(TEXT("First alpha"), Stops[0].Alpha, 0.0f);
				TestEqual(TEXT("Second alpha"), Stops[1].Alpha, 1.0f);
				TestEqual(TEXT("Second interp mode"),
					(int32)Stops[1].InterpMode.GetValue(), (int32)RCIM_Constant);
			}
		});

		It(TEXT("leaves color keys untouched"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			// Three stops with distinctive values, so a clobber back to the seeded two-stop ramp
			// cannot pass as "unchanged".
			UCurveAtlasToolset::SetColorStops(Gradient, {
				FCurveAssetSandbox::MakeStop(0.0f, FLinearColor::Red),
				FCurveAssetSandbox::MakeStop(0.5f, FLinearColor::Green),
				FCurveAssetSandbox::MakeStop(1.0f, FLinearColor::Blue),
			});

			UCurveAtlasToolset::SetAlphaStops(Gradient, {
				FCurveAssetSandbox::MakeAlphaStop(0.5f, 0.5f),
			});

			const TArray<FColorGradientStop> Stops = UCurveAtlasToolset::GetColorStops(Gradient);
			if (TestEqual(TEXT("Color stops survive"), Stops.Num(), 3))
			{
				TestEqual(TEXT("First stop is still red"), Stops[0].Color.R, 1.0f);
				TestEqual(TEXT("Middle stop is still green"), Stops[1].Color.G, 1.0f);
				TestEqual(TEXT("Middle stop time survives"), Stops[1].Time, 0.5f);
			}
		});

		It(TEXT("clears alpha keys when given no stops"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			UCurveAtlasToolset::SetAlphaStops(Gradient, {
				FCurveAssetSandbox::MakeAlphaStop(0.0f, 0.0f),
			});

			UCurveAtlasToolset::SetAlphaStops(Gradient, {});

			TestEqual(TEXT("No alpha stops remain"),
				UCurveAtlasToolset::GetAlphaStops(Gradient).Num(), 0);
			TestFalse(TEXT("Gradient reports no alpha keys"), Gradient->HasAnyAlphaKeys());
		});

		It(TEXT("raises when a key carries authored tangents"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			UCurveAtlasToolset::SetChannelKeys(Gradient, EColorCurveChannel::Alpha,
				FCurveAssetSandbox::MakeCubicKeys(RCTM_Break));

			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetAlphaStops(Gradient);
			});
			TestTrue(TEXT("Authored tangents raise"), Error.Contains(TEXT("authored tangents")));
		});

		It(TEXT("SetAlphaStops raises when stop times do not strictly increase"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			const TArray<FAlphaGradientStop> Before = UCurveAtlasToolset::GetAlphaStops(Gradient);
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetAlphaStops(Gradient, {
					FCurveAssetSandbox::MakeAlphaStop(1.0f, 1.0f),
					FCurveAssetSandbox::MakeAlphaStop(0.5f, 0.0f),
				});
			});
			TestTrue(TEXT("Out-of-order stops raise"), Error.Contains(TEXT("must strictly increase")));
			TestEqual(TEXT("Gradient is unchanged"),
				UCurveAtlasToolset::GetAlphaStops(Gradient).Num(), Before.Num());
		});

		It(TEXT("GetAlphaStops raises when the gradient is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetAlphaStops(nullptr);
			});
			TestTrue(TEXT("Null gradient raises"), Error.Contains(TEXT("Gradient must not be null")));
		});

		It(TEXT("SetAlphaStops raises when the gradient is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetAlphaStops(nullptr, {});
			});
			TestTrue(TEXT("Null gradient raises"), Error.Contains(TEXT("Gradient must not be null")));
		});
	});

	Describe(TEXT("Channel keys"), [this]()
	{
		It(TEXT("has one channel per curve in UCurveLinearColor"), [this]()
		{
			// The toolset indexes the fixed four-element FloatCurves array with this enum, so a
			// fifth enumerator would read and write past the end of it.
			const UEnum* Channels = StaticEnum<EColorCurveChannel>();
			if (TestNotNull(TEXT("Channel enum is reflected"), Channels))
			{
				// NumEnums counts the implicit _MAX entry, which is not a channel.
				TestEqual(TEXT("Four channels"), Channels->NumEnums() - 1, 4);
				TestEqual(TEXT("Alpha is the last channel"),
					(int32)Channels->GetValueByIndex(Channels->NumEnums() - 2),
					(int32)EColorCurveChannel::Alpha);
			}
		});

		It(TEXT("returns the keys of the requested channel"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			UCurveAtlasToolset::SetColorStops(Gradient, {
				FCurveAssetSandbox::MakeStop(0.0f, FLinearColor(0.25f, 0.5f, 0.75f)),
			});

			const TArray<FRichCurveKey> Red =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red);
			const TArray<FRichCurveKey> Green =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Green);
			const TArray<FRichCurveKey> Blue =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Blue);
			if (TestEqual(TEXT("One key per channel"), Red.Num() + Green.Num() + Blue.Num(), 3))
			{
				TestEqual(TEXT("Red value"), Red[0].Value, 0.25f);
				TestEqual(TEXT("Green value"), Green[0].Value, 0.5f);
				TestEqual(TEXT("Blue value"), Blue[0].Value, 0.75f);
			}
		});

		It(TEXT("round-trips authored tangents and weights exactly"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			TArray<FRichCurveKey> Keys;
			FRichCurveKey& First = Keys.AddDefaulted_GetRef();
			First.Time = 0.0f;
			First.Value = 0.0f;
			First.InterpMode = RCIM_Cubic;
			First.TangentMode = RCTM_User;
			First.TangentWeightMode = RCTWM_WeightedBoth;
			First.ArriveTangent = 1.5f;
			First.LeaveTangent = 2.5f;
			First.ArriveTangentWeight = 0.25f;
			First.LeaveTangentWeight = 0.75f;

			FRichCurveKey& Second = Keys.AddDefaulted_GetRef();
			Second.Time = 1.0f;
			Second.Value = 1.0f;
			Second.InterpMode = RCIM_Cubic;
			Second.TangentMode = RCTM_User;
			Second.ArriveTangent = 3.5f;
			Second.LeaveTangent = 4.5f;

			UCurveAtlasToolset::SetChannelKeys(Gradient, EColorCurveChannel::Red, Keys);

			const TArray<FRichCurveKey> ReadBack =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red);
			if (TestEqual(TEXT("Two keys"), ReadBack.Num(), 2))
			{
				TestEqual(TEXT("Leave tangent preserved"), ReadBack[0].LeaveTangent, 2.5f);
				TestEqual(TEXT("Arrive tangent preserved"), ReadBack[1].ArriveTangent, 3.5f);
				TestEqual(TEXT("Tangent mode preserved"),
					(int32)ReadBack[0].TangentMode.GetValue(), (int32)RCTM_User);
				TestEqual(TEXT("Weight mode preserved"),
					(int32)ReadBack[0].TangentWeightMode.GetValue(), (int32)RCTWM_WeightedBoth);
				TestEqual(TEXT("Arrive weight preserved"), ReadBack[0].ArriveTangentWeight, 0.25f);
				TestEqual(TEXT("Leave weight preserved"), ReadBack[0].LeaveTangentWeight, 0.75f);
			}
		});

		It(TEXT("writes one channel without disturbing the others"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			UCurveAtlasToolset::SetChannelKeys(Gradient, EColorCurveChannel::Red, {
				FRichCurveKey(0.0f, 1.0f),
				FRichCurveKey(1.0f, 1.0f),
			});

			const TArray<FRichCurveKey> Green =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Green);
			const TArray<FRichCurveKey> Red =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red);
			if (TestEqual(TEXT("Green still has two keys"), Green.Num(), 2))
			{
				TestEqual(TEXT("Green still starts at zero"), Green[0].Value, 0.0f);
				TestEqual(TEXT("Green still ends at one"), Green[1].Value, 1.0f);
			}
			if (TestEqual(TEXT("Red still has two keys"), Red.Num(), 2))
			{
				TestEqual(TEXT("Red was overwritten to a flat one"), Red[0].Value, 1.0f);
			}
		});

		It(TEXT("raises when key times do not strictly increase"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateGradient();
			const TArray<FRichCurveKey> Before =
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red);
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetChannelKeys(Gradient, EColorCurveChannel::Red, {
					FRichCurveKey(1.0f, 0.0f),
					FRichCurveKey(0.0f, 1.0f),
				});
			});
			TestTrue(TEXT("Unsorted keys raise"), Error.Contains(TEXT("must strictly increase")));
			TestEqual(TEXT("Channel is unchanged"),
				UCurveAtlasToolset::GetChannelKeys(Gradient, EColorCurveChannel::Red).Num(),
				Before.Num());
		});

		It(TEXT("GetChannelKeys raises when the gradient is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::GetChannelKeys(nullptr, EColorCurveChannel::Red);
			});
			TestTrue(TEXT("Null gradient raises"), Error.Contains(TEXT("Gradient must not be null")));
		});

		It(TEXT("SetChannelKeys raises when the gradient is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SetChannelKeys(nullptr, EColorCurveChannel::Red, {});
			});
			TestTrue(TEXT("Null gradient raises"), Error.Contains(TEXT("Gradient must not be null")));
		});
	});

	Describe(TEXT("SampleGradient"), [this]()
	{
		It(TEXT("interpolates between stops"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			const FLinearColor Midpoint = UCurveAtlasToolset::SampleGradient(Gradient, 0.5f);
			TestEqual(TEXT("Midpoint of a black-to-white ramp is mid grey"), Midpoint.R, 0.5f, 0.001f);
			TestEqual(TEXT("Alpha comes from the alpha track"), Midpoint.A, 1.0f, 0.001f);
		});

		It(TEXT("holds the nearest key outside the keyed range"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			TestEqual(TEXT("Before the first key holds black"),
				UCurveAtlasToolset::SampleGradient(Gradient, -1.0f).R, 0.0f, 0.001f);
			TestEqual(TEXT("After the last key holds white"),
				UCurveAtlasToolset::SampleGradient(Gradient, 2.0f).R, 1.0f, 0.001f);
		});

		It(TEXT("applies the gradient's color adjustments"), [this]()
		{
			FCurveAssetSandbox Sandbox;
			UCurveLinearColor* Gradient = Sandbox.CreateRamp();
			Gradient->AdjustBrightness = 0.5f;

			TestEqual(TEXT("Brightness adjustment scales the sample"),
				UCurveAtlasToolset::SampleGradient(Gradient, 0.5f).R, 0.25f, 0.01f);
		});

		It(TEXT("raises when the gradient is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UCurveAtlasToolset::SampleGradient(nullptr, 0.0f);
			});
			TestTrue(TEXT("Null gradient raises"), Error.Contains(TEXT("Gradient must not be null")));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
