// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/SUnrealCanvasPunchPlanPicture.h"

#include "Dom/JsonObject.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Rendering/DrawElements.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/CoreStyle.h"
#include "UObject/Package.h"

namespace UnrealCanvasPunchPlanDefs
{
	/** The page's grip (TransformPreview handleStyle): 10 px, white, a 1 px accent border. */
	constexpr float GripSize = 10.0f;

	/** The page's transparent background (CHECKERBOARD): 16 px tiles of 8 px cells, two greys. */
	constexpr float CheckerCell = 8.0f;

	/** Dash length of the picture's outline, the page's 1 px dashed border. */
	constexpr float OutlineDash = 4.0f;

	static const FLinearColor& Accent()
	{
		static const FLinearColor Color = FLinearColor::FromSRGBColor(FColor(0x4A, 0x9E, 0xFF));
		return Color;
	}

}

namespace UnrealCanvasPunchPlanImpl
{
	/** The blend modes, in the order the blend material's Mode parameter counts them. */
	static const TCHAR* const BlendModes[] = {TEXT("over"), TEXT("screen"), TEXT("add"), TEXT("lighten"), TEXT("darken"), TEXT("multiply"), TEXT("difference")};

	/**
	 * Composites a Merge preview: the background texture fills the canvas, the
	 * foreground lands where the plan puts it. Canvas UV maps to each texture
	 * through affine rows set per paint (the plan, its crop and a clip's
	 * quarter turn all compose into one). The blend runs on sRGB values, as
	 * CSS and the run's ffmpeg blend do, with the exact curves: Slate shows the
	 * output through LinearToSrgb. UVs stop half a texel inside each texture,
	 * which its own sampler may wrap (a still's does).
	 */
	static const TCHAR* const BlendCode = TEXT(R"(
float3 Canvas = float3(UV, 1);
float2 BgUV = float2(dot(BgRow0.xyz, Canvas), dot(BgRow1.xyz, Canvas));
float2 BgDim;
BgTex.GetDimensions(BgDim.x, BgDim.y);
float3 Bl = saturate(Texture2DSample(BgTex, BgTexSampler, clamp(BgUV, 0.5 / BgDim, 1 - 0.5 / BgDim)).rgb);
float3 B = lerp(Bl * 12.92, 1.055 * pow(Bl, 1.0 / 2.4) - 0.055, step(0.0031308, Bl));
float2 St = float2(dot(LayerRow0.xyz, Canvas), dot(LayerRow1.xyz, Canvas));
float Inside = all(St >= 0) && all(St <= 1) ? 1 : 0;
float3 Layer = float3(St, 1);
float2 FgUV = float2(dot(TexRow0.xyz, Layer), dot(TexRow1.xyz, Layer));
float2 FgDim;
FgTex.GetDimensions(FgDim.x, FgDim.y);
float4 Fg = Texture2DSample(FgTex, FgTexSampler, clamp(FgUV, 0.5 / FgDim, 1 - 0.5 / FgDim));
float3 Fl = saturate(Fg.rgb);
float3 F = lerp(Fl * 12.92, 1.055 * pow(Fl, 1.0 / 2.4) - 0.055, step(0.0031308, Fl));
float3 R = F;
if (Mode > 5.5) R = abs(B - F);
else if (Mode > 4.5) R = B * F;
else if (Mode > 3.5) R = min(B, F);
else if (Mode > 2.5) R = max(B, F);
else if (Mode > 1.5) R = min(B + F, 1);
else if (Mode > 0.5) R = 1 - (1 - B) * (1 - F);
float3 S = saturate(lerp(B, R, Fg.a * Opacity * Inside));
return lerp(S / 12.92, pow((S + 0.055) / 1.055, 2.4), step(0.04045, S));
)");

	/** The blend material, built in code on a Merge preview's first paint. Its
	 *  shaders compile async (on its first draw where the engine compiles on
	 *  demand). Slate skips a box whose shaders are not in: the UI domain's
	 *  fallback material is a surface one, with no Slate shaders. */
	static UMaterial* GetBlendMaterial()
	{
		static TStrongObjectPtr<UMaterial> Blend;
		if (Blend.IsValid())
		{
			return Blend.Get();
		}
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("UnrealCanvasPunchBlendMaterial")), RF_Transient);
		M->MaterialDomain = MD_UI;
		// Opaque: a parent's fade would not reach the preview, and the panel has none.
		M->BlendMode = BLEND_Opaque;
		UMaterialEditorOnlyData* EditorOnly = M->GetEditorOnlyData();
		UTexture* DefaultTexture = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));

		UMaterialExpressionCustom* Custom = NewObject<UMaterialExpressionCustom>(M);
		Custom->OutputType = CMOT_Float3;
		Custom->Description = TEXT("UnrealCanvasPunchBlend");
		Custom->Code = BlendCode;
		Custom->Inputs.Reset();
		auto Input = [Custom, EditorOnly](const TCHAR* Name, UMaterialExpression* Expression)
		{
			EditorOnly->ExpressionCollection.Expressions.Add(Expression);
			FCustomInput& In = Custom->Inputs.AddDefaulted_GetRef();
			In.InputName = Name;
			In.Input.Expression = Expression;
		};
		auto Texture = [M, DefaultTexture](const TCHAR* Name)
		{
			UMaterialExpressionTextureObjectParameter* Param = NewObject<UMaterialExpressionTextureObjectParameter>(M);
			Param->ParameterName = Name;
			Param->Texture = DefaultTexture;
			return Param;
		};
		auto Vector = [M](const TCHAR* Name)
		{
			UMaterialExpressionVectorParameter* Param = NewObject<UMaterialExpressionVectorParameter>(M);
			Param->ParameterName = Name;
			return Param;
		};
		auto Scalar = [M](const TCHAR* Name)
		{
			UMaterialExpressionScalarParameter* Param = NewObject<UMaterialExpressionScalarParameter>(M);
			Param->ParameterName = Name;
			return Param;
		};
		Input(TEXT("BgTex"), Texture(TEXT("Background")));
		Input(TEXT("FgTex"), Texture(TEXT("Foreground")));
		Input(TEXT("UV"), NewObject<UMaterialExpressionTextureCoordinate>(M));
		Input(TEXT("BgRow0"), Vector(TEXT("BgRow0")));
		Input(TEXT("BgRow1"), Vector(TEXT("BgRow1")));
		Input(TEXT("LayerRow0"), Vector(TEXT("LayerRow0")));
		Input(TEXT("LayerRow1"), Vector(TEXT("LayerRow1")));
		Input(TEXT("TexRow0"), Vector(TEXT("TexRow0")));
		Input(TEXT("TexRow1"), Vector(TEXT("TexRow1")));
		Input(TEXT("Opacity"), Scalar(TEXT("Opacity")));
		Input(TEXT("Mode"), Scalar(TEXT("Mode")));
		EditorOnly->ExpressionCollection.Expressions.Add(Custom);
		EditorOnly->EmissiveColor.Connect(0, Custom);
		M->PostEditChange();
		Blend.Reset(M);
		return M;
	}

	/** Rows A after rows B, both affine maps in the same convention. */
	static void Compose(const FVector3f& A0, const FVector3f& A1, const FVector3f& B0, const FVector3f& B1, FVector3f& Out0, FVector3f& Out1)
	{
		Out0 = FVector3f(A0.X * B0.X + A0.Y * B1.X, A0.X * B0.Y + A0.Y * B1.Y, A0.X * B0.Z + A0.Y * B1.Z + A0.Z);
		Out1 = FVector3f(A1.X * B0.X + A1.Y * B1.X, A1.X * B0.Y + A1.Y * B1.Y, A1.X * B0.Z + A1.Y * B1.Z + A1.Z);
	}

	static FLinearColor Row(const FVector3f& R)
	{
		return FLinearColor(R.X, R.Y, R.Z, 0.0f);
	}

	/** Texture UV rows (x' = a*u + b*v + c) for upright coordinates (u, v), for a
	 *  texture that turns RotationCCW counterclockwise to stand upright. */
	static void UprightToTexture(const int32 RotationCCW, FVector3f& Row0, FVector3f& Row1)
	{
		switch (RotationCCW)
		{
		case 90: Row0 = FVector3f(0.0f, -1.0f, 1.0f); Row1 = FVector3f(1.0f, 0.0f, 0.0f); break;
		case 180: Row0 = FVector3f(-1.0f, 0.0f, 1.0f); Row1 = FVector3f(0.0f, -1.0f, 1.0f); break;
		case 270: Row0 = FVector3f(0.0f, 1.0f, 0.0f); Row1 = FVector3f(-1.0f, 0.0f, 1.0f); break;
		default: Row0 = FVector3f(1.0f, 0.0f, 0.0f); Row1 = FVector3f(0.0f, 1.0f, 0.0f); break;
		}
	}

	/**
	 * Draws Crop of Brush, as fractions of the upright picture, into Box. The
	 * texture turns RotationCCW degrees counterclockwise to stand upright, so
	 * the region maps back to texture UVs and the quad turns the other way.
	 */
	static void DrawUpright(FSlateWindowElementList& Out, const int32 Layer, const FGeometry& Box, const FSlateBrush& Brush,
		const FBox2f& Crop, const int32 RotationCCW, const FLinearColor& Tint)
	{
		FVector3f Row0, Row1;
		UprightToTexture(RotationCCW, Row0, Row1);
		auto ToTexture = [&Row0, &Row1](const FVector2f& P)
		{
			return FVector2f(Row0.X * P.X + Row0.Y * P.Y + Row0.Z, Row1.X * P.X + Row1.Y * P.Y + Row1.Z);
		};
		const FVector2f A = ToTexture(Crop.Min);
		const FVector2f B = ToTexture(Crop.Max);
		FSlateBrush Region = Brush;
		Region.SetUVRegion(FBox2f(FVector2f(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y)), FVector2f(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y))));
		if (RotationCCW != 90 && RotationCCW != 180 && RotationCCW != 270)
		{
			FSlateDrawElement::MakeBox(Out, Layer, Box.ToPaintGeometry(), &Region, ESlateDrawEffect::None, Tint);
			return;
		}
		// A quarter turn swaps the quad's sides; Slate turns clockwise for a positive angle.
		const FVector2f Size(Box.GetLocalSize());
		const FVector2f QuadSize = RotationCCW == 180 ? Size : FVector2f(Size.Y, Size.X);
		const FGeometry Quad = Box.MakeChild(QuadSize, FSlateLayoutTransform((Size - QuadSize) * 0.5f),
			FSlateRenderTransform(FQuat2f(FMath::DegreesToRadians(-static_cast<float>(RotationCCW)))), FVector2f(0.5f, 0.5f));
		FSlateDrawElement::MakeBox(Out, Layer, Quad.ToPaintGeometry(), &Region, ESlateDrawEffect::None, Tint);
	}
}

TOptional<FUnrealCanvasPunchPlan> FUnrealCanvasPunchPlan::Parse(const FString& Json)
{
	if (Json.IsEmpty())
	{
		return {};
	}
	TSharedPtr<FJsonObject> Obj;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Obj) || !Obj.IsValid())
	{
		return {};
	}

	// A fixed-length array of numbers, or false.
	auto Numbers = [&Obj](const TCHAR* Field, int32 Count, TArray<double>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Obj->TryGetArrayField(Field, Values) || Values->Num() != Count)
		{
			return false;
		}
		Out.Reset();
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			double Number = 0.0;
			if (!Value.IsValid() || !Value->TryGetNumber(Number))
			{
				return false;
			}
			Out.Add(Number);
		}
		return true;
	};

	FUnrealCanvasPunchPlan Plan;
	FString Mode;
	Obj->TryGetStringField(TEXT("mode"), Mode);
	Plan.bCropMode = Mode == TEXT("crop");

	TArray<double> N;
	if (!Numbers(TEXT("crop"), 4, N))
	{
		return {};
	}
	auto Pair = [](double X, double Y) { return FVector2f(static_cast<float>(X), static_cast<float>(Y)); };
	Plan.Crop = FBox2f(Pair(N[0], N[1]), Pair(N[0] + N[2], N[1] + N[3]));
	if (Numbers(TEXT("center"), 2, N))
	{
		Plan.Center = Pair(N[0], N[1]);
	}
	if (Numbers(TEXT("size"), 2, N))
	{
		Plan.Size = Pair(N[0], N[1]);
	}
	double Rotate = 0.0;
	if (Obj->TryGetNumberField(TEXT("rotate"), Rotate))
	{
		Plan.RotateDeg = static_cast<float>(Rotate);
	}
	const TArray<TSharedPtr<FJsonValue>>* Flip = nullptr;
	if (Obj->TryGetArrayField(TEXT("flip"), Flip) && Flip->Num() == 2)
	{
		(*Flip)[0]->TryGetBool(Plan.bFlipH);
		(*Flip)[1]->TryGetBool(Plan.bFlipV);
	}
	Obj->TryGetStringField(TEXT("background"), Plan.Background);
	Obj->TryGetBoolField(TEXT("outline"), Plan.bOutline);
	Obj->TryGetBoolField(TEXT("underlay"), Plan.bUnderlay);
	Obj->TryGetStringField(TEXT("blend"), Plan.Blend);
	FString End;
	Obj->TryGetStringField(TEXT("end"), End);
	Plan.bLoop = End == TEXT("loop");
	Plan.bHideAtEnd = End == TEXT("hide");
	double Opacity = 1.0;
	if (Obj->TryGetNumberField(TEXT("opacity"), Opacity))
	{
		Plan.Opacity = FMath::Clamp(static_cast<float>(Opacity), 0.0f, 1.0f);
	}
	const TArray<TSharedPtr<FJsonValue>>* Grips = nullptr;
	if (Obj->TryGetArrayField(TEXT("grips"), Grips))
	{
		for (const TSharedPtr<FJsonValue>& Grip : *Grips)
		{
			const TArray<TSharedPtr<FJsonValue>>* Point = nullptr;
			double X = 0.0, Y = 0.0;
			if (Grip.IsValid() && Grip->TryGetArray(Point) && Point->Num() == 2
				&& (*Point)[0]->TryGetNumber(X) && (*Point)[1]->TryGetNumber(Y))
			{
				Plan.Grips.Add(Pair(X, Y));
			}
		}
	}
	return Plan;
}

void FUnrealCanvasPunchPlan::CropPicturePlacement(const FVector2f& SurfaceSize, FVector2f& OutPictureSize, FSlateRenderTransform& OutTransform) const
{
	const bool bOddTurn = FMath::RoundToInt32(RotateDeg / 90.0f) % 2 != 0;
	OutPictureSize = bOddTurn ? FVector2f(SurfaceSize.Y, SurfaceSize.X) : SurfaceSize;
	// As in result mode: flipped in the picture's own frame, then rotated clockwise.
	OutTransform = FSlateRenderTransform(Concatenate(
		FScale2f(bFlipH ? -1.0f : 1.0f, bFlipV ? -1.0f : 1.0f),
		FQuat2f(FMath::DegreesToRadians(RotateDeg))));
}

void SUnrealCanvasPunchPlanPicture::ReleaseBlend()
{
	BlendMaterial.Reset();
	BlendBrush.SetResourceObject(nullptr);
}

void SUnrealCanvasPunchPlanPicture::PaintBlended(FSlateWindowElementList& Out, const int32 DrawLayer, const FGeometry& CanvasGeometry,
	const FUnrealCanvasPunchPlan& P, const FSlateBrush& Under, const int32 UnderRotationCCW, const FSlateBrush& Picture,
	const int32 PictureRotationCCW, const FLinearColor& Tint) const
{
	using namespace UnrealCanvasPunchPlanImpl;

	// Over is two Slate boxes, which need no material.
	int32 Mode = 0;
	for (int32 Index = 1; Index < UE_ARRAY_COUNT(BlendModes); ++Index)
	{
		if (P.Blend.Equals(BlendModes[Index], ESearchCase::IgnoreCase))
		{
			Mode = Index;
			break;
		}
	}
	UTexture* Background = Cast<UTexture>(Under.GetResourceObject());
	UTexture* Foreground = Cast<UTexture>(Picture.GetResourceObject());
	UMaterial* Material = Mode != 0 && Background && Foreground ? GetBlendMaterial() : nullptr;
	if (!Material)
	{
		return;
	}
	if (!BlendMaterial.IsValid())
	{
		BlendMaterial.Reset(UMaterialInstanceDynamic::Create(Material, GetTransientPackage()));
		BlendBrush.DrawAs = ESlateBrushDrawType::Image;
		BlendBrush.SetResourceObject(BlendMaterial.Get());
	}

	// The background fills the canvas: canvas UV is its upright UV.
	FVector3f Bg0, Bg1;
	UprightToTexture(UnderRotationCCW, Bg0, Bg1);

	// Canvas UV to the picture's own 0..1 frame, inverting the plan's placement:
	// centre, size, then the flips in its own frame and its clockwise turn.
	const FVector2f Size(CanvasGeometry.GetLocalSize());
	const FVector2f Centre = P.Center * Size;
	const FVector2f LayerSize = FVector2f(FMath::Max(P.Size.X * Size.X, 1e-3f), FMath::Max(P.Size.Y * Size.Y, 1e-3f));
	const float Radians = FMath::DegreesToRadians(P.RotateDeg);
	const float Cos = FMath::Cos(Radians);
	const float Sin = FMath::Sin(Radians);
	const float FlipX = P.bFlipH ? -1.0f : 1.0f;
	const float FlipY = P.bFlipV ? -1.0f : 1.0f;
	const FVector3f Layer0(FlipX * Cos * Size.X / LayerSize.X, FlipX * Sin * Size.Y / LayerSize.X,
		FlipX * (-Cos * Centre.X - Sin * Centre.Y) / LayerSize.X + 0.5f);
	const FVector3f Layer1(-FlipY * Sin * Size.X / LayerSize.Y, FlipY * Cos * Size.Y / LayerSize.Y,
		FlipY * (Sin * Centre.X - Cos * Centre.Y) / LayerSize.Y + 0.5f);

	// The picture's frame to its texture: the crop, then the clip's quarter turn.
	const FVector2f CropMin = P.Crop.Min;
	const FVector2f CropSize = P.Crop.GetSize();
	const FVector3f Crop0(CropSize.X, 0.0f, CropMin.X);
	const FVector3f Crop1(0.0f, CropSize.Y, CropMin.Y);
	FVector3f Turn0, Turn1, Tex0, Tex1;
	UprightToTexture(PictureRotationCCW, Turn0, Turn1);
	Compose(Turn0, Turn1, Crop0, Crop1, Tex0, Tex1);

	static const FName BackgroundName(TEXT("Background")), ForegroundName(TEXT("Foreground"));
	static const FName BgRow0Name(TEXT("BgRow0")), BgRow1Name(TEXT("BgRow1"));
	static const FName LayerRow0Name(TEXT("LayerRow0")), LayerRow1Name(TEXT("LayerRow1"));
	static const FName TexRow0Name(TEXT("TexRow0")), TexRow1Name(TEXT("TexRow1"));
	static const FName OpacityName(TEXT("Opacity")), ModeName(TEXT("Mode"));
	UMaterialInstanceDynamic* Instance = BlendMaterial.Get();
	Instance->SetTextureParameterValue(BackgroundName, Background);
	Instance->SetTextureParameterValue(ForegroundName, Foreground);
	Instance->SetVectorParameterValue(BgRow0Name, Row(Bg0));
	Instance->SetVectorParameterValue(BgRow1Name, Row(Bg1));
	Instance->SetVectorParameterValue(LayerRow0Name, Row(Layer0));
	Instance->SetVectorParameterValue(LayerRow1Name, Row(Layer1));
	Instance->SetVectorParameterValue(TexRow0Name, Row(Tex0));
	Instance->SetVectorParameterValue(TexRow1Name, Row(Tex1));
	Instance->SetScalarParameterValue(OpacityName, P.Opacity);
	Instance->SetScalarParameterValue(ModeName, static_cast<float>(Mode));
	FSlateDrawElement::MakeBox(Out, DrawLayer, CanvasGeometry.ToPaintGeometry(), &BlendBrush, ESlateDrawEffect::None, Tint);
}

const FSlateBrush& SUnrealCanvasPunchPlanPicture::CheckerBrush() const
{
	if (!CheckerTexture.IsValid())
	{
		// The page's tile: dark top left and bottom right, light between.
		const FColor Dark(0x2A, 0x2A, 0x2A);
		const FColor Light(0x3A, 0x3A, 0x3A);
		const FColor Pixels[] = {Dark, Light, Light, Dark};
		if (UTexture2D* Texture = UTexture2D::CreateTransient(2, 2, PF_B8G8R8A8, NAME_None,
			TConstArrayView64<uint8>(reinterpret_cast<const uint8*>(Pixels), sizeof(Pixels))))
		{
			// A texel a cell, not blurred across it.
			Texture->Filter = TF_Nearest;
			Texture->UpdateResource();
			CheckerTexture.Reset(Texture);
			CheckerTile.SetResourceObject(Texture);
			CheckerTile.DrawAs = ESlateBrushDrawType::Image;
			CheckerTile.Tiling = ESlateBrushTileType::Both;
			CheckerTile.ImageSize = FVector2f(static_cast<float>(2.0 * UnrealCanvasPunchPlanDefs::CheckerCell));
		}
	}
	return CheckerTile;
}

void SUnrealCanvasPunchPlanPicture::Construct(const FArguments& InArgs)
{
	Brush = InArgs._Brush;
	UnderBrush = InArgs._UnderBrush;
	Rotation = InArgs._Rotation;
	UnderRotation = InArgs._UnderRotation;
	Plan = InArgs._Plan;
	SetCanTick(false);
}

int32 SUnrealCanvasPunchPlanPicture::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace UnrealCanvasPunchPlanDefs;
	using UnrealCanvasPunchPlanImpl::DrawUpright;

	const FUnrealCanvasPunchPlan* const P = Plan.Get();
	auto Shows = [](const FSlateBrush* B) { return B != nullptr && B->GetResourceObject() != nullptr; };
	const FSlateBrush* const PictureBrush = Brush.Get();
	const FSlateBrush* const Picture = Shows(PictureBrush) ? PictureBrush : nullptr;
	const int32 PictureRotation = Rotation.Get();
	const FBox2f Whole(FVector2f(0.0f, 0.0f), FVector2f(1.0f, 1.0f));

	if (!P)
	{
		// A turned clip with no plan: fitted upright into the surface.
		if (!Picture || PictureRotation == 0)
		{
			return LayerId;
		}
		const FVector2f Coded(Picture->ImageSize);
		const FVector2f Upright = PictureRotation == 180 ? Coded : FVector2f(Coded.Y, Coded.X);
		const FVector2f Surface(AllottedGeometry.GetLocalSize());
		if (Upright.X <= 0.0f || Upright.Y <= 0.0f)
		{
			return LayerId;
		}
		const FVector2f Fitted = Upright * FMath::Min(Surface.X / Upright.X, Surface.Y / Upright.Y);
		const FGeometry Box = AllottedGeometry.MakeChild(Fitted, FSlateLayoutTransform((Surface - Fitted) * 0.5f));
		DrawUpright(OutDrawElements, LayerId, Box, *Picture, Whole, PictureRotation, InWidgetStyle.GetColorAndOpacityTint());
		return LayerId;
	}
	// A Merge preview's background is up before its foreground has opened.
	const FSlateBrush* const UnderPicture = P && P->bUnderlay ? UnderBrush.Get() : nullptr;
	const FSlateBrush* const Under = Shows(UnderPicture) ? UnderPicture : nullptr;
	if (!Picture && !Under)
	{
		return LayerId;
	}

	const FVector2f Canvas(AllottedGeometry.GetLocalSize());
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	const ESlateDrawEffect Effect = ESlateDrawEffect::None;
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
	auto Box = [&AllottedGeometry](const FVector2f& Min, const FVector2f& Size)
	{
		return AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform(Min));
	};

	// Back to front, a layer each: Slate batches within a layer by brush, which
	// can reorder elements drawn with different textures.
	const int32 BackLayer = LayerId;
	const int32 PictureLayer = LayerId + 1;
	const int32 BlendLayer = LayerId + 2;
	const int32 OverLayer = LayerId + 3;
	const int32 GripLayer = LayerId + 4;

	// Clipped to the output, as the render is. The grips are drawn after, whole.
	OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry));

	if (P->bCropMode)
	{
		// The whole source fills the surface, which has its aspect turned by the
		// plan's quarter turns: the inline media edit's crop mode shows the
		// picture turned and flipped, with the box in that frame.
		if (Picture)
		{
			FVector2f PictureSize;
			FSlateRenderTransform Turn;
			P->CropPicturePlacement(Canvas, PictureSize, Turn);
			const FGeometry PictureGeometry = AllottedGeometry.MakeChild(PictureSize, FSlateLayoutTransform((Canvas - PictureSize) * 0.5f),
				Turn, FVector2f(0.5f, 0.5f));
			DrawUpright(OutDrawElements, PictureLayer, PictureGeometry, *Picture, Whole, PictureRotation, Tint);
		}

		// Dim what the crop removes: bands above and below, then either side.
		const FVector2f Min = P->Crop.Min * Canvas;
		const FVector2f Max = P->Crop.Max * Canvas;
		const FLinearColor Dim(0.0f, 0.0f, 0.0f, 0.55f);
		FSlateDrawElement::MakeBox(OutDrawElements, OverLayer, Box(FVector2f(0.0f, 0.0f), FVector2f(Canvas.X, Min.Y)), White, Effect, Dim);
		FSlateDrawElement::MakeBox(OutDrawElements, OverLayer, Box(FVector2f(0.0f, Max.Y), FVector2f(Canvas.X, Canvas.Y - Max.Y)), White, Effect, Dim);
		FSlateDrawElement::MakeBox(OutDrawElements, OverLayer, Box(FVector2f(0.0f, Min.Y), FVector2f(Min.X, Max.Y - Min.Y)), White, Effect, Dim);
		FSlateDrawElement::MakeBox(OutDrawElements, OverLayer, Box(FVector2f(Max.X, Min.Y), FVector2f(Canvas.X - Max.X, Max.Y - Min.Y)), White, Effect, Dim);

		TArray<FVector2f> Outline = {Min, FVector2f(Max.X, Min.Y), Max, FVector2f(Min.X, Max.Y), Min};
		FSlateDrawElement::MakeLines(OutDrawElements, OverLayer, AllottedGeometry.ToPaintGeometry(), MoveTemp(Outline), Effect, FLinearColor::White, true, 1.0f);
	}
	else
	{
		if (P->bUnderlay)
		{
			// Build the blend material while the layers open.
			UnrealCanvasPunchPlanImpl::GetBlendMaterial();
		}
		if (Under)
		{
			// The output is the background's size, so its clip fills the canvas.
			DrawUpright(OutDrawElements, BackLayer, AllottedGeometry, *Under, Whole, UnderRotation.Get(), Tint);
		}
		else if (P->Background == TEXT("black") || P->Background == TEXT("white"))
		{
			FSlateDrawElement::MakeBox(OutDrawElements, BackLayer, AllottedGeometry.ToPaintGeometry(), White, Effect,
				P->Background == TEXT("white") ? FLinearColor::White : FLinearColor::Black);
		}
		else if (P->Background == TEXT("transparent"))
		{
			FSlateDrawElement::MakeBox(OutDrawElements, BackLayer, AllottedGeometry.ToPaintGeometry(), &CheckerBrush(), Effect, Tint);
		}

		// The picture: the crop as UVs, placed at its centre and size, then, as
		// the page and the ffmpeg graph do, flipped in its own frame and rotated
		// clockwise about its centre.
		const FVector2f LayerSize = P->Size * Canvas;
		const FVector2f TopLeft = P->Center * Canvas - LayerSize * 0.5f;
		const FSlateRenderTransform Placement(Concatenate(
			FScale2f(P->bFlipH ? -1.0f : 1.0f, P->bFlipV ? -1.0f : 1.0f),
			FQuat2f(FMath::DegreesToRadians(P->RotateDeg))));
		const FGeometry LayerGeometry = AllottedGeometry.MakeChild(LayerSize, FSlateLayoutTransform(TopLeft), Placement, FVector2f(0.5f, 0.5f));
		if (Picture)
		{
			FLinearColor PictureTint = Tint;
			PictureTint.A *= P->Opacity;
			DrawUpright(OutDrawElements, PictureLayer, LayerGeometry, *Picture, P->Crop, PictureRotation, PictureTint);
		}

		// A Merge preview's blend mode: one opaque box over the two layers, which
		// show through as Over until its shaders are in, or if they fail.
		if (Under && Picture)
		{
			PaintBlended(OutDrawElements, BlendLayer, AllottedGeometry, *P, *Under, UnderRotation.Get(), *Picture, PictureRotation, Tint);
		}

		if (P->bOutline)
		{
			TArray<FVector2f> Outline = {FVector2f(0.0f, 0.0f), FVector2f(LayerSize.X, 0.0f), LayerSize, FVector2f(0.0f, LayerSize.Y), FVector2f(0.0f, 0.0f)};
			FSlateDrawElement::MakeDashedLines(OutDrawElements, OverLayer, LayerGeometry.ToPaintGeometry(), MoveTemp(Outline), Effect,
				FLinearColor(1.0f, 1.0f, 1.0f, 0.5f), 1.0f, OutlineDash);
		}
	}

	OutDrawElements.PopClip();

	for (const FVector2f& Grip : P->Grips)
	{
		const FVector2f GripTopLeft = Grip * Canvas - FVector2f(GripSize * 0.5f);
		FSlateDrawElement::MakeBox(OutDrawElements, GripLayer, Box(GripTopLeft, FVector2f(GripSize)), White, Effect, Accent());
		FSlateDrawElement::MakeBox(OutDrawElements, GripLayer + 1, Box(GripTopLeft + FVector2f(1.0f), FVector2f(GripSize - 2.0f)), White, Effect, FLinearColor::White);
	}
	return GripLayer + 1;
}
