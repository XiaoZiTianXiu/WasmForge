// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowEngineUtil.h"

#include "Dataflow/DataflowAnyType.h"
#include "Dataflow/DataflowConnection.h"
#include "Dataflow/DataflowTypePolicy.h"
#include "ReferenceSkeleton.h"
#include "UObject/UnrealType.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "ImageCore.h"

namespace UE::Dataflow
{

	namespace Animation
	{
		void GlobalTransformsInternal(int32 Index, const FReferenceSkeleton& Ref, TArray<FTransform>& Mat, TArray<bool>& Visited)
		{
			if (!Visited[Index])
			{
				const TArray<FTransform>& RefMat = Ref.GetRefBonePose();

				int32 ParentIndex = Ref.GetParentIndex(Index);
				if (ParentIndex != INDEX_NONE && ParentIndex != Index) // why self check?
				{
					GlobalTransformsInternal(ParentIndex, Ref, Mat, Visited);
					Mat[Index].SetFromMatrix(RefMat[Index].ToMatrixWithScale() * Mat[ParentIndex].ToMatrixWithScale());
				}
				else
				{
					Mat[Index] = RefMat[Index];
				}

				Visited[Index] = true;
			}
		}

		void GlobalTransforms(const FReferenceSkeleton& Ref, TArray<FTransform>& Mat)
		{
			TArray<bool> Visited;
			Visited.Init(false, Ref.GetNum());
			Mat.SetNum(Ref.GetNum());

			int32 Index = Ref.GetNum() - 1;
			while (Index >= 0)
			{
				GlobalTransformsInternal(Index, Ref, Mat, Visited);
				Index--;
			}
		}
	}

	namespace Color
	{
		FLinearColor GetRandomColor(const int32 RandomSeed, int32 Idx)
		{
			FRandomStream RandomStream(RandomSeed * 7 + Idx * 41);

			const uint8 R = static_cast<uint8>(RandomStream.FRandRange(128, 255));
			const uint8 G = static_cast<uint8>(RandomStream.FRandRange(128, 255));
			const uint8 B = static_cast<uint8>(RandomStream.FRandRange(128, 255));

			return FLinearColor(FColor(R, G, B, 255));
		}

		FLinearColor MakePseudoRandomColor(int32 NumColorRotations, uint8 S, uint8 V)
		{
			constexpr uint8 Spread = 157;  // Prime number that gives a good spread of colors without getting too similar as a rand might do.
			uint8 Seed = Spread;
			
			for (int32 Rotation = 0; Rotation < NumColorRotations; ++Rotation)
			{
				Seed += Spread;
			}
			return FLinearColor::MakeFromHSV8(Seed, S, V);
		}

		FVector MakeRandomColorHSL(const FRandomStream& RandomStream, const double HueRandomMin, const double HueRandomMax,
			const double SaturationRandomMin, const double SaturationRandomMax, const double LightnessRandomMin, const double LightnessRandomMax)
		{
			constexpr double RangeMin = UE_KINDA_SMALL_NUMBER;

			if (HueRandomMin <= HueRandomMax &&
				SaturationRandomMin <= SaturationRandomMax &&
				LightnessRandomMin <= LightnessRandomMax)
			{
				double Hue = HueRandomMin;
				double HueRange = HueRandomMax - HueRandomMin;
				if (HueRange > RangeMin)
				{
					Hue = RandomStream.FRandRange(HueRandomMin, HueRandomMax);
					Hue = FMath::Clamp(Hue, HueRandomMin, HueRandomMax);
				}

				// ----------------------------------------------------------------------------------------------------------------

				double Saturation = SaturationRandomMin;
				double SaturationRange = SaturationRandomMax - SaturationRandomMin;
				if (SaturationRange > RangeMin)
				{
					Saturation = RandomStream.FRandRange(SaturationRandomMin, SaturationRandomMax);
					Saturation = FMath::Clamp(Saturation, SaturationRandomMin, SaturationRandomMax);
				}

				// ----------------------------------------------------------------------------------------------------------------

				double Lightness = LightnessRandomMin;
				double LightnessRange = LightnessRandomMax - LightnessRandomMin;
				if (LightnessRange > RangeMin)
				{
					Lightness = RandomStream.FRandRange(LightnessRandomMin, LightnessRandomMax);
					Lightness = FMath::Clamp(Lightness, LightnessRandomMin, LightnessRandomMax);
				}

				return FVector(Hue, Saturation, Lightness);
			}

			return FVector::ZeroVector;
		}

		FVector MakePseudoRandomColorHSL(const int32 NumColorRotations, const double HueRandomMin, const double HueRandomMax,
			const double SaturationRandomMin, const double SaturationRandomMax, const double LightnessRandomMin, const double LightnessRandomMax)
		{
			constexpr double RangeMin = UE_KINDA_SMALL_NUMBER;
			uint8 Spread, Seed;

			if (HueRandomMin <= HueRandomMax &&
				SaturationRandomMin <= SaturationRandomMax &&
				LightnessRandomMin <= LightnessRandomMax)
			{
				double Hue = HueRandomMin;
				double HueRange = HueRandomMax - HueRandomMin;
				if (HueRange > RangeMin)
				{
					Spread = 211;
					Seed = Spread;
					for (int32 Rotation = 0; Rotation < NumColorRotations; ++Rotation)
					{
						Seed += Spread;
					}
					
					Hue = FMath::Clamp(HueRandomMin + FMath::Fmod(Seed, HueRange + 1.0), HueRandomMin, HueRandomMax);
				}

				// ----------------------------------------------------------------------------------------------------------------

				double Saturation = SaturationRandomMin;
				double SaturationRange = SaturationRandomMax - SaturationRandomMin;
				if (SaturationRange > RangeMin)
				{
					Spread = 149;
					Seed = Spread;
					for (int32 Rotation = 0; Rotation < NumColorRotations + 307; ++Rotation)
					{
						Seed += Spread;
					}

					Saturation = FMath::Clamp(SaturationRandomMin + FMath::Fmod(Seed, SaturationRange + 1.0), SaturationRandomMin, SaturationRandomMax);
				}

				// ----------------------------------------------------------------------------------------------------------------

				double Lightness = LightnessRandomMin;
				double LightnessRange = LightnessRandomMax - LightnessRandomMin;
				if (LightnessRange > RangeMin)
				{
					Spread = 89;
					Seed = Spread;
					for (int32 Rotation = 0; Rotation < NumColorRotations + 181; ++Rotation)
					{
						Seed += Spread;
					}

					Lightness = FMath::Clamp(LightnessRandomMin + FMath::Fmod(Seed, LightnessRange + 1.0), LightnessRandomMin, LightnessRandomMax);
				}

				return FVector(Hue, Saturation, Lightness);
			}

			return FVector::ZeroVector;
		}

		auto ConvertHSLToRGBProc = [](const double H, double S, double L) -> FVector
			{
				FVector OutRGB(FVector::ZeroVector);

				if (H >= 0.0 && H <= 360.0 &&
					S >= 0.0 && S <= 100 &&
					L >= 0.0 && L <= 100)
				{
					S /= 100.0;
					L /= 100.0;

					double Chroma = (1.0 - FMath::Abs(2.0 * L - 1.0)) * S;
					double HMod = H / 60.0;
					double X = Chroma * (1.0 - FMath::Abs(FMath::Fmod(HMod, 2.0) - 1.0));
					double M = L - 0.5 * Chroma;

					if (HMod >= 0.0 && HMod < 1.0)
					{
						OutRGB = FVector(Chroma, X, 0.0);
					}
					else if (HMod >= 1.0 && HMod < 2.0)
					{
						OutRGB = FVector(X, Chroma, 0.0);
					}
					else if (HMod >= 2.0 && HMod < 3.0)
					{
						OutRGB = FVector(0.0, Chroma, X);
					}
					else if (HMod >= 3.0 && HMod < 4.0)
					{
						OutRGB = FVector(0.0, X, Chroma);
					}
					else if (HMod >= 4.0 && HMod < 5.0)
					{
						OutRGB = FVector(X, 0.0, Chroma);
					}
					else
					{
						OutRGB = FVector(Chroma, 0.0, X);
					}

					return OutRGB + M;
				}

				return OutRGB;
			};

		FLinearColor ConvertHSLToRGB(const double H, double S, double L)
		{
			FVector RGB = ConvertHSLToRGBProc(H, S, L);
			return FLinearColor(float(RGB.X), float(RGB.Y), float(RGB.Z), 1.f);
		}

		auto ConvertRGBToHSLProc = [](const double R, double G, double B) -> FVector
			{
				FVector OutHSL(FVector::ZeroVector);

				if (R >= 0.0 && R <= 1.0 &&
					G >= 0.0 && G <= 1.0 &&
					B >= 0.0 && B <= 1.0)
				{
					double H = 0.0, S = 0.0; // Chroma == 0.0

					double Max = FMath::Max3(R, G, B);
					double Min = FMath::Min3(R, G, B);
					double Chroma = Max - Min;

					// Compute L
					double L = 0.5 * (Min + Max);

					if (Chroma > SMALL_NUMBER) // Chroma != 0.0
					{
						// Compute S						
						if (FMath::Abs(L) < SMALL_NUMBER || FMath::Abs(L - 1.0) < SMALL_NUMBER) // L == 0 or L == 1 -> S = 0
						{
							S = 0.0;
						}
						else if (L > 0.0 && L <= 0.5)
						{
							S = Chroma / (Min + Max);
						}
						else if (L > 0.5)
						{
							S = Chroma / (2.0 - (Min + Max));
						}

						// Compute H
						if ((Max - R) < SMALL_NUMBER) // Max == R
						{
							H = (G - B) / Chroma;
							if (G < B)
							{
								H += 6.0;
							}
						}						
						else if ((Max - G) < SMALL_NUMBER) // Max == G
						{
							H = 2.0 + (B - R) / Chroma;
						}
						else if ((Max - B) < SMALL_NUMBER) // Max == B
						{
							H = 4.0 + (R - G) / Chroma;
						}

						H *= 60.0;

						if (H < 0.0)
						{
							H += 360.0;
						}

						S *= 100.0;
						L *= 100.0;

						H = FMath::Clamp(H, 0.0, 360.0);
						S = FMath::Clamp(S, 0.0, 100.0);
						L = FMath::Clamp(L, 0.0, 100.0);
					}

					OutHSL = FVector(H, S, L);
				}

				return OutHSL;
			};

		FVector ConvertRGBToHSL(const double R, double G, double B)
		{
			FVector HSL = ConvertRGBToHSLProc(R, G, B);
			return FVector(float(HSL.X), float(HSL.Y), float(HSL.Z));
		}

		bool CheckIfColorUnique(const TArray<FLinearColor>& InColors, const FLinearColor Color, const double Tolerance)
		{
			if (InColors.Num() > 0)
			{
				for (int Idx = 0; Idx < InColors.Num(); ++Idx)
				{
					if (FLinearColor::Dist(InColors[Idx], Color) < Tolerance)
					{
						return false;
					}
				}
			}

			return true;
		}

		void FilterColorArrayByTolerance(const TArray<FLinearColor>& InColors, TArray<FLinearColor>& OutColors, const double Tolerance)
		{
			if (InColors.Num() > 0)
			{
				for (int Idx = 0; Idx < InColors.Num(); ++Idx)
				{
					bool bFound = false;
					for (const FLinearColor& Other : OutColors)
					{
						if (FLinearColor::Dist(InColors[Idx], Other) < Tolerance)
						{
							bFound = true;
							break;
						}
					}

					if (!bFound)
					{
						OutColors.Add(InColors[Idx]);
					}
				}
			}
		}

		FLinearColor GetMeanColor(const TArray<FLinearColor>& InColors)
		{
			if (InColors.Num() > 0)
			{
				float R = 0.f, G = 0.f, B = 0.f, A = 0.f;

				for (int Idx = 0; Idx < InColors.Num(); ++Idx)
				{
					R += InColors[Idx].R;
					G += InColors[Idx].G;
					B += InColors[Idx].B;
					A += InColors[Idx].A;
				}

				R /= float(InColors.Num());
				G /= float(InColors.Num());
				B /= float(InColors.Num());
				A /= float(InColors.Num());

				return FLinearColor(R, G, B, A);
			}
			else
			{
				return FLinearColor::Black;
			}
		}

		double ComputeLuminance(const FLinearColor InColor, const uint8 Method)
		{
			double Y = 0.0;
			if (Method == 0) // Standard relative Luminance
			{
				FColor Color = InColor.ToFColor(true);
				FLinearColor RawColor = Color.ReinterpretAsLinear();

				Y = 0.2126 * RawColor.R + 0.7152 * RawColor.G + 0.0722 * RawColor.B;
			}
			else if (Method == 1) // Digital Luma
			{
				Y = 0.299 * InColor.R + 0.587 * InColor.G + 0.114 * InColor.B;
			}
			else if (Method == 2) // Perceived Brightness (HSP)
			{
				Y = FMath::Sqrt(0.299 * InColor.R * InColor.R + 0.587 * InColor.G * InColor.G + 0.114 * InColor.B * InColor.B);
			}

			return Y;
		}

		FLinearColor GetMedianColor(TArray<FLinearColor>& InColors)
		{
			if (InColors.Num() > 0)
			{
				InColors.Sort([](const FLinearColor& ColorA, const FLinearColor& ColorB)
					{
						return ComputeLuminance(ColorA) < ComputeLuminance(ColorB);
					});

				int32 CenterIndex = InColors.Num() / 2;

				if (InColors.Num() % 2 == 0)
				{
					FLinearColor ColorA = InColors[CenterIndex - 1];
					return 0.5 * (InColors[CenterIndex - 1] + InColors[CenterIndex]);
				}

				return InColors[CenterIndex];
			}

			return FLinearColor::Black;
		}
	}

	namespace Image
	{
		bool GetImageFromTexture2D(UTexture2D& InTexture, FImage& OutImage)
		{
			if (const FSharedImageConstRef CpuCopy = InTexture.GetCPUCopy())
			{
				CpuCopy->CopyTo(OutImage, ERawImageFormat::RGBA32F, EGammaSpace::Linear);
				return true;
			}
#if WITH_EDITORONLY_DATA
			if (InTexture.Source.IsValid())
			{
				FImage MipImage;
				if (InTexture.Source.GetMipImage(MipImage, 0))
				{
					MipImage.CopyTo(OutImage, ERawImageFormat::RGBA32F, EGammaSpace::Linear);
					return true;
				}
			}
#endif
			return false;
		}
	}

	namespace Type
	{
		FPropertyBagPropertyDesc GetPropertyBagPropertyDescFromDataflowType(const FName Name, const FName Type)
		{
			if (Type == UE::Dataflow::GetTypeName<bool>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Bool);
			}
			else if (Type == UE::Dataflow::GetTypeName<int32>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Int32);
			}
			else if (Type == UE::Dataflow::GetTypeName<int64>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Int64);
			}
			else if (Type == UE::Dataflow::GetTypeName<uint32>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::UInt32);
			}
			else if (Type == UE::Dataflow::GetTypeName<uint64>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::UInt64);
			}
			else if (Type == UE::Dataflow::GetTypeName<float>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Float);
			}
			else if (Type == UE::Dataflow::GetTypeName<double>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Double);
			}
			else if (Type == UE::Dataflow::GetTypeName<FName>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Name);
			}
			else if (Type == UE::Dataflow::GetTypeName<FString>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::String);
			}
			else if (Type == UE::Dataflow::GetTypeName<FText>())
			{
				return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Text);
			}
			else
			{
				const FString TypeStr(Type.ToString());

				// Make sure to remove the TObjectPtr
				FString ObjectPtrInnerType;
				if (FDataflowUObjectConvertibleTypePolicy::GetObjectPtrInnerType(TypeStr, ObjectPtrInnerType))
				{
					if (const UClass* ObjectClass = FindFirstObjectSafe<UClass>(*ObjectPtrInnerType))
					{
						return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Object, ObjectClass);
					}
				}
				if (TypeStr.StartsWith("U"))
				{
					const FString ShortTypeName = TypeStr.RightChop(1);
					if (const UClass* ObjectClass = FindFirstObjectSafe<UClass>(*ShortTypeName))
					{
						return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Object, ObjectClass);
					}
				}
				else if (TypeStr.StartsWith("F"))
				{
					const FString ShortTypeName = TypeStr.RightChop(1);
					if (const UScriptStruct* ScriptStruct = FindFirstObjectSafe<UScriptStruct>(*ShortTypeName))
					{
						return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Struct, ScriptStruct);
					}
				}
				else if (FDataflowArrayTypePolicy::SupportsTypeStatic(Type))
				{
					const FName ElementType = FDataflowArrayTypePolicy::GetElementType(Type);
					FPropertyBagPropertyDesc PropertyDesc = GetPropertyBagPropertyDescFromDataflowType(Name, ElementType);
					PropertyDesc.ContainerTypes = FPropertyBagContainerTypes{ EPropertyBagContainerType::Array };
					return PropertyDesc;
				}
			}
			// invalid value 
			return FPropertyBagPropertyDesc(Name, EPropertyBagPropertyType::Count);
		}

		FPropertyBagPropertyDesc GetPropertyBagPropertyDescFromDataflowConnection(const FDataflowConnection& Connection)
		{
			const FProperty* ConnectionProperty = Connection.GetProperty();
			check(ConnectionProperty);

			// AnyType require special treatment to make sure we give a concrete type
			if (Connection.IsAnyType())
			{
				if (Connection.HasConcreteType())
				{
					const FPropertyBagPropertyDesc Desc = GetPropertyBagPropertyDescFromDataflowType(Connection.GetName(), Connection.GetType());
					if (Desc.ValueType != EPropertyBagPropertyType::Count)
					{
						return Desc;
					}
				}
				// Fallback let's use the AnyType default (Value) type
				if (ConnectionProperty->GetClass()->IsChildOf(FStructProperty::StaticClass()))
				{
					if (const FStructProperty* StructProperty = CastField<FStructProperty>(ConnectionProperty))
					{
						if (const bool bInheritsFromAnyType = StructProperty->Struct->IsChildOf<FDataflowAnyType>())
						{
							for (TFieldIterator<FProperty> FieldIt(StructProperty->Struct); FieldIt; ++FieldIt)
							{
								FProperty* Prop = *FieldIt;
								if (Prop->GetFName() == "Value")
								{
									return FPropertyBagPropertyDesc(Connection.GetName(), Prop);
								}
							}
						}
					}
				}
			}
			// default simply set property desc from the property
			return FPropertyBagPropertyDesc(Connection.GetName(), Connection.GetProperty());
		}

		FName MakeUniqueNameForPropertyBag(FName OriginalName, const FInstancedPropertyBag& PropertyBag)
		{
			FName NewName = OriginalName;
			int32 SuffixNumber = 1;
			while (PropertyBag.FindPropertyDescByName(NewName))
			{
				NewName.SetNumber(SuffixNumber++);
			}
			return NewName;
		}
	}

	namespace RenderGeometry
	{
		UStaticMesh* GetDataflowBox()
		{
			const FStringView Path = TEXT("/Engine/EditorMeshes/Dataflow/SM_Dataflow_Box.SM_Dataflow_Box");

			return LoadObject<UStaticMesh>(nullptr, Path);
		}

		UStaticMesh* GetDataflowSphere()
		{
			const FStringView Path = TEXT("/Engine/EditorMeshes/Dataflow/SM_Dataflow_Sphere.SM_Dataflow_Sphere");
		
			return LoadObject<UStaticMesh>(nullptr, Path);
		}

		UStaticMesh* GetDataflowPlane()
		{
			const FStringView Path = TEXT("/Engine/EditorMeshes/Dataflow/SM_Dataflow_Plane.SM_Dataflow_Plane");

			return LoadObject<UStaticMesh>(nullptr, Path);
		}

		UStaticMesh* GetDataflowMaterialPreview()
		{
			const FStringView Path = TEXT("/Engine/EngineMeshes/SM_MatPreviewMesh_01.SM_MatPreviewMesh_01");

			return LoadObject<UStaticMesh>(nullptr, Path);
		}
	}

	namespace RenderMaterial
	{
		UMaterialInterface* GetDataflowColorMaterial(const bool bTwoSided)
		{
			const FStringView Path = bTwoSided
				? TEXT("/Engine/EditorMaterials/Dataflow/M_Dataflow_Color_TwoSided.M_Dataflow_Color_TwoSided")
				: TEXT("/Engine/EditorMaterials/Dataflow/M_Dataflow_Color.M_Dataflow_Color");

			return LoadObject<UMaterialInterface>(nullptr, Path);
		}

		UMaterialInterface* GetDataflowColorWireframeMaterial(const bool bTwoSided)
		{
			const FStringView Path = bTwoSided
				? TEXT("/Engine/EditorMaterials/Dataflow/M_Dataflow_Color_Wireframe_TwoSided.M_Dataflow_Color_Wireframe_TwoSided")
				: TEXT("/Engine/EditorMaterials/Dataflow/M_Dataflow_Color_Wireframe.M_Dataflow_Color_Wireframe");

			return LoadObject<UMaterialInterface>(nullptr, Path);
		}

		UMaterialInterface* GetDataflowCheckerBoardMaterial(const bool bUseVertexColor)
		{
			const FStringView Path = bUseVertexColor
				? TEXT("/Engine/EditorMaterials/Dataflow/M_Dataflow_Vertex_CheckerBoard.M_Dataflow_Vertex_CheckerBoard")
				: TEXT("/Engine/EditorMaterials/Dataflow/M_Dataflow_CheckerBoard.M_Dataflow_CheckerBoard");

			return LoadObject<UMaterialInterface>(nullptr, Path);
		}

		UMaterialInterface* GetDataflowVertexColorMaterial()
		{
			const FStringView Path = TEXT("/Engine/EditorMaterials/Dataflow/DataflowVertexMaterial.DataflowVertexMaterial");

			return LoadObject<UMaterialInterface>(nullptr, Path);
		}

		UMaterialInterface* GetDataflowPointsMaterial()
		{
			const FStringView Path = TEXT("/MeshModelingToolsetExp/Materials/PointSetOverlaidComponentMaterial");

			return LoadObject<UMaterialInterface>(nullptr, Path);
		}

		UMaterialInterface* GetDataflowLinesMaterial()
		{
			const FStringView Path = TEXT("/MeshModelingToolsetExp/Materials/LineSetOverlaidComponentMaterial");

			return LoadObject<UMaterialInterface>(nullptr, Path);
		}
	}

	namespace Mesh
	{
		int32 GetNumMeshVertices(const UE::Geometry::FDynamicMesh3* InMeshPtr)
		{
			if (InMeshPtr)
			{
				const int32 NumVertices = InMeshPtr->VertexCount();
				return NumVertices;
			}

			return 0;
		}

		int32 GetNumMeshFaces(const UE::Geometry::FDynamicMesh3* InMeshPtr)
		{
			if (InMeshPtr)
			{
				const int32 NumFaces = InMeshPtr->TriangleCount();
				return NumFaces;
			}

			return 0;
		}

		bool GetMeshVertices(const UE::Geometry::FDynamicMesh3* InMeshPtr, TArray<FVector3f>& OutVertices)
		{
			OutVertices.Reset();

			if (InMeshPtr)
			{
				const int32 NumVertices = InMeshPtr->VertexCount();

				OutVertices.Reserve(NumVertices);

				for (const int32 VertexID : InMeshPtr->VertexIndicesItr())
				{
					if (InMeshPtr->IsVertex(VertexID))
					{
						OutVertices.Add((FVector3f)InMeshPtr->GetVertex(VertexID));
					}
				}

				return true;
			}

			return false;
		}

		bool GetMeshVertexNormals(const UE::Geometry::FDynamicMesh3* InMeshPtr, TArray<FVector3f>& OutVertexNormals)
		{
			OutVertexNormals.Reset();

			if (InMeshPtr)
			{
				const int32 NumVertices = InMeshPtr->VertexCount();

				OutVertexNormals.Reserve(NumVertices);

				if (InMeshPtr->HasVertexNormals())
				{
					for (const int32 VertexId : InMeshPtr->VertexIndicesItr())
					{
						if (InMeshPtr->IsVertex(VertexId))
						{
							OutVertexNormals.Add(InMeshPtr->GetVertexNormal(VertexId));
						}
					}
				}
				else if (InMeshPtr->HasAttributes() && InMeshPtr->Attributes()->PrimaryNormals())
				{
					const UE::Geometry::FDynamicMeshNormalOverlay* const NormalOverlay = InMeshPtr->Attributes()->PrimaryNormals();

					TArray<int> OverlayElements;
					for (const int32 VertexId : InMeshPtr->VertexIndicesItr())
					{
						if (InMeshPtr->IsVertex(VertexId))
						{
							OverlayElements.Reset();
							NormalOverlay->GetVertexElements(VertexId, OverlayElements);

							FVector3f AvgNormal(0.0f, 0.0f, 0.0f);
							if (OverlayElements.Num() > 0)
							{
								for (int32 ElementID : OverlayElements)
								{
									AvgNormal += NormalOverlay->GetElement(ElementID);
								}
								AvgNormal /= (float)OverlayElements.Num();

								OutVertexNormals.Add(AvgNormal);
							}
						}
					}
				}

				return true;
			}

			return false;
		}

		bool GetMeshUVs(const UE::Geometry::FDynamicMesh3* InDynMeshPtr, TArray<FVector2f>& OutUVs, const int32 InUVLayer)
		{
			if (InDynMeshPtr && InDynMeshPtr->HasAttributes() && InDynMeshPtr->Attributes()->NumUVLayers() > 0)
			{
				OutUVs.Init(FVector2f::ZeroVector, InDynMeshPtr->MaxVertexID()); // RenderFacade->DynamicMesh code expects all vertices to have full UV sets.

				int32 NumUVLayers = InDynMeshPtr->Attributes()->NumUVLayers();

				if (InUVLayer >= NumUVLayers)
				{
					return false;
				}

				TArray<const UE::Geometry::FDynamicMeshUVOverlay*> UVLayers;
				UVLayers.SetNum(NumUVLayers);

				for (int32 Layer = 0; Layer < NumUVLayers; ++Layer)
				{
					UVLayers[Layer] = InDynMeshPtr->Attributes()->GetUVLayer(Layer);
				}

				for (const int32 TriangleIndex : InDynMeshPtr->TriangleIndicesItr())
				{
					const UE::Geometry::FIndex3i Tri = InDynMeshPtr->GetTriangle(TriangleIndex);

					for (int32 TriangleVertexIndex = 0; TriangleVertexIndex < 3; ++TriangleVertexIndex)
					{
						const int32 VertexIndex = Tri[TriangleVertexIndex];
						if (InDynMeshPtr->IsVertex(VertexIndex))
						{
							OutUVs[VertexIndex] = UVLayers[InUVLayer]->GetElementAtVertex(TriangleIndex, VertexIndex);
						}
					}
				}

				return true;
			}

			return false;
		}

		void AddFloatAttributeAsColorToMesh(UE::Geometry::FDynamicMesh3& InOutMesh, const TArray<float>& AttributeArr)
		{
			using namespace UE::Geometry;

			checkf(InOutMesh.VertexCount() == AttributeArr.Num(), TEXT("Expected to have the same number of vertices in LodMesh and ClothCollection mesh"));

			if (!InOutMesh.HasAttributes())
			{
				InOutMesh.EnableAttributes();
			}

			if (!InOutMesh.Attributes()->HasPrimaryColors())
			{
				InOutMesh.Attributes()->EnablePrimaryColors();
				InOutMesh.Attributes()->PrimaryColors()->CreateFromPredicate([](int ParentVID, int TriIDA, int TriIDB)
					{
						return false; // make sure we have a value per corner
					}
				, 0.0f);
			}

			if (FDynamicMeshColorOverlay* const ColorAttributeLayer = InOutMesh.Attributes()->PrimaryColors())
			{
				auto GetVertexColor = [&AttributeArr](int32 VtxIdx)
					{
						if (AttributeArr.IsValidIndex(VtxIdx))
						{
							const float Value = AttributeArr[VtxIdx];
							return FVector4f{ Value , Value , Value, 1.0f };
						}
						return FVector4f{ 1, 0, 0, 1.0f };
					};

				for (int32 TriID : InOutMesh.TriangleIndicesItr())
				{
					FIndex3i AttrTri;
					if (ColorAttributeLayer->GetTriangleIfValid(TriID, AttrTri))
					{
						const int32 VtxIdx0 = ColorAttributeLayer->GetParentVertex(AttrTri[0]);
						const int32 VtxIdx1 = ColorAttributeLayer->GetParentVertex(AttrTri[1]);
						const int32 VtxIdx2 = ColorAttributeLayer->GetParentVertex(AttrTri[2]);

						ColorAttributeLayer->SetElement(AttrTri[0], GetVertexColor(VtxIdx0));
						ColorAttributeLayer->SetElement(AttrTri[1], GetVertexColor(VtxIdx1));
						ColorAttributeLayer->SetElement(AttrTri[2], GetVertexColor(VtxIdx2));
					}
				}
			}
		}

		void AddVertexColorToMesh(UE::Geometry::FDynamicMesh3& InOutMesh, TArray<FLinearColor> ColorArr)
		{
			using namespace UE::Geometry;

			checkf(InOutMesh.MaxVertexID() == ColorArr.Num(), TEXT("Expected to have the same number of vertices in LodMesh and ClothCollection mesh"));

			if (!InOutMesh.HasAttributes())
			{
				InOutMesh.EnableAttributes();
			}

			if (!InOutMesh.Attributes()->HasPrimaryColors())
			{
				InOutMesh.Attributes()->EnablePrimaryColors();
				//InOutMesh.EnableVertexColors(FVector4f::One());
				//InOutMesh.Attributes()->PrimaryColors()->CreatePerVertex(0.f, true);
			}

			if (FDynamicMeshColorOverlay* ColorOverlay = InOutMesh.Attributes()->PrimaryColors())
			{
				ColorOverlay->CreatePerVertex(0.f);
				for (int32 VertexIndex = 0; VertexIndex < InOutMesh.VertexCount(); ++VertexIndex)
				{
					ColorOverlay->SetElement(VertexIndex, FVector4f(ColorArr[VertexIndex]));
				}
			}
		}

		void SetVertexColorOnMesh(UE::Geometry::FDynamicMesh3& InOutMesh, const FDataflowVertexSelection& VertexSelection, const FLinearColor Color)
		{
			using namespace UE::Geometry;

			if (InOutMesh.VertexCount() == VertexSelection.Num())
			{
				if (!InOutMesh.HasAttributes())
				{
					InOutMesh.EnableAttributes();
				}

				if (!InOutMesh.Attributes()->HasPrimaryColors())
				{
					InOutMesh.Attributes()->EnablePrimaryColors();
				}

				if (FDynamicMeshColorOverlay* ColorOverlay = InOutMesh.Attributes()->PrimaryColors())
				{
					ColorOverlay->CreatePerVertex(0.f);
					for (int32 VertexIndex = 0; VertexIndex < InOutMesh.VertexCount(); ++VertexIndex)
					{
						if (VertexSelection.IsSelected(VertexIndex))
						{
							ColorOverlay->SetElement(VertexIndex, FVector4f(Color));
						}
					}
				}
			}
		}
	}
}

