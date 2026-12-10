// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "Materials/MaterialExpressionsToMIRCommon.h"
#include "Materials/MIR/MIREmitter.h"
#include "Materials/MIR/MIRModule.h"
#include "Materials/MIR/MIRExtern.h"
#include "Materials/MIRToHLSLTranslator.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialExpressionReroute.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialSharedPrivate.h"
#include "Materials/MaterialExternalCodeRegistry.h"
#include "Engine/TextureCollection.h"
#include "SceneTypes.h"

namespace MaterialToMIR
{

static bool TryGetRerouteInput(UMaterialExpressionRerouteBase* Reroute, FExpressionInput& OutInput)
{
	if (UMaterialExpressionReroute* SimpleReroute = Cast<UMaterialExpressionReroute>(Reroute))
	{
		OutInput = SimpleReroute->Input;
		return true;
	}
	if (UMaterialExpressionNamedRerouteDeclaration* Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(Reroute))
	{
		OutInput = Declaration->Input;
		return true;
	}
	if (UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Reroute))
	{
		if (Usage->IsDeclarationValid())
		{
			OutInput = Usage->Declaration->Input;
			return true;
		}
	}
	return false;
}

void CheckInputIsConnected(MIR::FEmitter& Em, FExpressionInput& Input, const TCHAR* InputName)
{
	// Iteratively trace through reroute nodes to find the real connected expression.
	FExpressionInput TracedInput = Input;
	TArray<const UMaterialExpression*, TInlineAllocator<4>> Visited;
	while (UMaterialExpressionRerouteBase* Reroute = Cast<UMaterialExpressionRerouteBase>(TracedInput.Expression))
	{
		if (Visited.Contains(Reroute))
		{
			TracedInput.Expression = nullptr;
			break;
		}
		
		Visited.Add(Reroute);

		if (!TryGetRerouteInput(Reroute, TracedInput))
		{
			TracedInput.Expression = nullptr;
			break;
		}
	}

	if (!TracedInput.Expression)
	{
		Em.Errorf(TEXT("Input '%s' must be connected."), InputName);
	}
}

MIR::FValueRef EmitViewportUV(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("ViewportUV"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitCameraVector(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("CameraVector"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitReflectionVector(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("ReflectionVector"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitPixelDepth(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("PixelDepth"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitObjectLocalBoundsMin(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("ObjectLocalBoundsMin"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitObjectLocalBoundsMax(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("ObjectLocalBoundsMax"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitPreSkinnedLocalBoundsHalf(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("PreSkinnedLocalBoundsHalf"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitPreSkinnedLocalBoundsFull(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("PreSkinnedLocalBoundsFull"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitPreSkinnedLocalBoundsMin(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("PreSkinnedLocalBoundsMin"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitPreSkinnedLocalBoundsMax(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("PreSkinnedLocalBoundsMax"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitParticleSubUVCoords0(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("ParticleSubUVCoords0"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitParticleSubUVCoords0(MIR::FEmitter& Em, MIR::FValueRef Dependency)
{
	static const FName Name(TEXT("ParticleSubUVCoords0"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name, Dependency);
}

MIR::FValueRef EmitParticleSubUVCoords1(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("ParticleSubUVCoords1"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitParticleSubUVLerp(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("ParticleSubUVLerp"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitTangentToWorld(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("TangentToWorld"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetPreViewTranslation(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetPreViewTranslation"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetLocalToWorldDF(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetLocalToWorldDF"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetWorldToLocalDF(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetWorldToLocalDF"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetWorldToLocal(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetWorldToLocal"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitTranslatedWorldToCameraView(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("TranslatedWorldToCameraView"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitTranslatedWorldToView(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("TranslatedWorldToView"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitCameraViewToTranslatedWorld(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("CameraViewToTranslatedWorld"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitViewToTranslatedWorld(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("ViewToTranslatedWorld"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitWorldToParticle(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("WorldToParticle"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetWorldToParticle(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetWorldToParticle"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitParticleToWorld(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("ParticleToWorld"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetParticleToWorld(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetParticleToWorld"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetWorldToInstance(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetWorldToInstance"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetWorldToInstanceDF(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetWorldToInstanceDF"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetInstanceToWorldDF(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetInstanceToWorldDF"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

MIR::FValueRef EmitGetInstanceToWorld(MIR::FEmitter& Em)
{
	static const FName Name(TEXT("GetInstanceToWorld"));
	return Em.Extern<MIR::FExternFromMaterialDecl>(Name);
}

EShaderFrequencyMask StageToShaderFrequencyMask(MIR::EStage Stage)
{
	switch (Stage)
	{
		case MIR::EStage::Stage_Vertex:		return static_cast<EShaderFrequencyMask>(1u << SF_Vertex);
		case MIR::EStage::Stage_Pixel:		return static_cast<EShaderFrequencyMask>(1u << SF_Pixel);
		case MIR::EStage::Stage_Compute:	return static_cast<EShaderFrequencyMask>(1u << SF_Compute);
	}
	checkNoEntry();
	return static_cast<EShaderFrequencyMask>(0);
}

EMaterialValueType MaterialValueTypeFromMIRType(MIR::FType Type)
{
	using namespace MIR;

	switch (Type.GetKind())
	{
		case ETypeKind::Void:					return MCT_VoidStatement;
		case ETypeKind::Texture2D:				return MCT_Texture2D;
		case ETypeKind::TextureCube:			return MCT_TextureCube;
		case ETypeKind::Texture2DArray:			return MCT_Texture2DArray;
		case ETypeKind::TextureCubeArray:		return MCT_TextureCubeArray;
		case ETypeKind::Texture3D:				return MCT_VolumeTexture;
		case ETypeKind::TextureExternal:		return MCT_TextureExternal;
		case ETypeKind::VirtualTexture:			return MCT_TextureVirtual;
		case ETypeKind::RuntimeVirtualTexture:	return MCT_TextureVirtual;
		case ETypeKind::AdaptiveRuntimeVirtualTexture: return MCT_TextureVirtual;
		case ETypeKind::MeshPaintVirtualTexture: return MCT_TextureMeshPaint;
		case ETypeKind::SparseVolumeTexture:	return MCT_SparseVolumeTexture;
		case ETypeKind::TextureCollection:		return MCT_TextureCollection;
		case ETypeKind::SubstrateData:			return MCT_Substrate;
		case ETypeKind::Aggregate:				return MCT_MaterialAttributes;
		case ETypeKind::Primitive:
		{
			const FPrimitive& P = Type.GetPrimitive();
			// Scalars and row vectors.
			if (P.NumRows == 1)
			{
				switch (P.ScalarKind)
				{
					case EScalarKind::Boolean:
						if (P.NumColumns == 1) { return MCT_Bool; }
						break;
					case EScalarKind::Integer:
						if (P.NumColumns == 1) { return MCT_UInt1; }
						if (P.NumColumns == 2) { return MCT_UInt2; }
						if (P.NumColumns == 3) { return MCT_UInt3; }
						if (P.NumColumns == 4) { return MCT_UInt4; }
						break;
					case EScalarKind::Float:
						if (P.NumColumns == 1) { return MCT_Float1; }
						if (P.NumColumns == 2) { return MCT_Float2; }
						if (P.NumColumns == 3) { return MCT_Float3; }
						if (P.NumColumns == 4) { return MCT_Float4; }
						break;
					case EScalarKind::Double:
						if (P.NumColumns == 1) { return MCT_LWCScalar; }
						if (P.NumColumns == 2) { return MCT_LWCVector2; }
						if (P.NumColumns == 3) { return MCT_LWCVector3; }
						if (P.NumColumns == 4) { return MCT_LWCVector4; }
						break;
				}
				break;
			}
			// Matrices.
			if (P.NumRows == 3 && P.NumColumns == 3 && P.ScalarKind == EScalarKind::Float) { return MCT_Float3x3; }
			if (P.NumRows == 4 && P.NumColumns == 4)
			{
				if (P.ScalarKind == EScalarKind::Float) { return MCT_Float4x4; }
				if (P.ScalarKind == EScalarKind::Double) { return MCT_LWCMatrix; }
			}
			break;
		}
		default:
			break;
	}
	return MCT_Unknown;
}

MIR::FTextureSampleAttributes GetTextureSampleAttributes(MIR::FEmitter& Em, MIR::FValueRef Texture, const MIR::FTextureSampleAttributes& Attributes)
{
	MIR::FTextureSampleAttributes Result = Attributes;
	if (Texture)
	{
		// Virtual textures ignore r.MipMapLODBias: their mip selection takes only the view's upsampling bias.
		Result.bIgnoreMipMapLODBias = IsVirtualSamplerType(Em.GetTextureSampleSamplerType(Texture, Attributes.SamplerType));
	}
	return Result;
}

MIR::FValueRef EmitTexCoord(MIR::FEmitter& Em, int32 Index)
{
	check(Index >= 0);
	if (Index >= 8)
	{
		Em.Errorf(TEXT("Texture coordinate %d out of bounds (max is 8)"), Index);
		return Em.Poison();
	}

	struct FTexCoord
	{
		int32 Index;

		MIR::FExternInfo GetInfo() const
		{
			return
			{
				.Name  = TEXTVIEW("TexCoord"),
				.Type  = MIR::FType::MakeFloatVector(2),
				.Flags = MIR::EExternFlags::Inline,
			};
		}

		void AnalyzeInStage(MIR::FExternAnalysisContext& Context, MIR::EStage Stage)
		{
			// @massimo.tristano I think we can avoid fully interpolating texture coordinates when they're
			// only used inside a vertex stage. We should make a different #define to store the number of
			// texture coordinates we need in the MaterialVertexParameter, so that it is not automatically
			// interpolated for the pixel shader, saving perf. 
			// 	 if (Stage == MIR::EStage::Stage_Vertex)
			// 	 {
			//       <here bump the number of texcoords only used in vertex shader>
			//       return;
			// 	 }

			// @massimo.tristano this follows the logic in the old translator. A better way would instead be
			// to **allocate** an index to a texture coordinate based on usage and map that index here. 
			MIR::FModule::FStatistics& Statistics = Context.Module->GetStatistics();
			Statistics.NumInterpolatedTexCoords = FMath::Max(Statistics.NumInterpolatedTexCoords, Index + 1);
			Statistics.InterpolatedTexCoordsMask |= 1 << Index;
		}
	
		void ToHLSL(MIR::FExternPrinterHLSL& Printer) const
		{
			// Parameters.TexCoords<_DD?>[<Index>]
			Printer << TEXTVIEW("Parameters.TexCoords")
					<< MIR::FExternTag_IfDifferential(TEXTVIEW("_"))
				    << MIR::ExternTag_DD
					<< TEXT('[') << Index << TEXT(']');
		}
	};

	MIR::FValueRef Result = Em.Extern<FTexCoord>({ Index });

	// Force TexCoord to full precision. Most TexCoord consumers are texture reads using the raw value, where the
	// TexCoord precision doesn't affect perf in any way, and TexCoord precision importantly doesn't propagate
	// through texture reads to affect anything else downstream.  TexCoord math is especially precision sensitive
	// due to tiling, where UV values above 64 or so start to show visible quantization.  Authors who want a
	// half-precision UV chain can apply explicit Half markup to the TextureCoordinate expression.
	if (Result.IsValid())
	{
		Result->PrecisionFlags |= MIR::EPrecisionFlags::FullRequested;
	}
	return Result;
}

MIR::FValueRef EmitPotentiallyManipulatedTexCoord(MIR::FEmitter& Em, MIR::FValueRef SourceUV)
{
	if (!SourceUV)
	{
		return SourceUV;
	}

	// Pass-through marker extern. Its Analyze callback flags the module as potentially manipulating texture coordinates.
	// ToHLSL emits the wrapped value so that codegen is unaffected.
	struct FPotentiallyManipulatedTexCoordMarker
	{
		// The wrapped value's type.
		MIR::FType SourceType;

		MIR::FExternInfo GetInfo() const
		{
			return {
				.Name  = TEXTVIEW("PotentiallyManipulatedTexCoord"),
				.Type  = SourceType,
				.Flags = MIR::EExternFlags::Inline,
			};
		}

		void Analyze(MIR::FExternAnalysisContext& Context)
		{
			Context.Module->SetPotentiallyManipulateTexCoords();
		}

		void ToHLSL(MIR::FExternPrinterHLSL& Printer) const
		{
			Printer << TEXTVIEW("($0)");
		}

		void CopyTo(FPotentiallyManipulatedTexCoordMarker& Other) const
		{
			Other.SourceType = SourceType;
		}
	};

	return Em.Extern<FPotentiallyManipulatedTexCoordMarker>({ SourceUV->Type }, SourceUV);
}

MIR::FValueRef EmitLocalPosition(MIR::FEmitter& Em, ELocalPositionOrigin LocalOrigin, EPositionIncludedOffsets IncludedOffsets)
{
	struct FLocalPosition
	{
		bool bLocalOriginIsInstance;
		bool bIncludeOffsets;

		MIR::FExternInfo GetInfo() const
		{
			return {
				.Name = TEXTVIEW("LocalPosition"),
				.Type = MIR::FType::MakeFloatVector(3),
				.Flags = MIR::EExternFlags::Inline,
			};
		}

		void ToHLSL(MIR::FExternPrinterHLSL& Printer) const
		{
			switch (Printer.Differential)
			{
				case MIR::EExternDifferential::None:
					// Format: Get[Prev]Position[Instance|Primitive]Space[_NoMaterialOffsets](Parameters)
					Printer << TEXTVIEW("Get") << MIR::ExternTag_Prev << TEXTVIEW("Position");
					Printer << (bLocalOriginIsInstance ? TEXTVIEW("Instance") : TEXTVIEW("Primitive"));
					Printer << TEXTVIEW("Space");
					if (Printer.Stage == MIR::Stage_Pixel && !bIncludeOffsets)
					{
						Printer << TEXTVIEW("_NoMaterialOffsets");
					}
					Printer << TEXTVIEW("(Parameters)");
					break;

				default:
					Printer << TEXTVIEW("mul(Parameters.WorldPosition_") << MIR::ExternTag_DD;
					if (bLocalOriginIsInstance)
					{
						Printer << TEXTVIEW(", DFToFloat3x3(GetWorldToInstanceDF(Parameters)))");
					}
					else
					{
						Printer << (Printer.bIsPreviousFrame ? TEXTVIEW(", DFToFloat3x3(GetPrevWorldToLocalDF(Parameters)))") : TEXTVIEW(", DFToFloat3x3(GetWorldToLocalDF(Parameters)))"));
					}
					break;
			}
		}
	};

	// ELocalPositionOrigin::InstancePreSkinning uses a plain material-decl extern with no offset variants.
	if (LocalOrigin == ELocalPositionOrigin::InstancePreSkinning)
	{
		return Em.Extern<MIR::FExternFromMaterialDecl>({ TEXT("PreSkinnedPosition") });
	}

	if ((int32)LocalOrigin >= 3)
	{
		Em.Errorf(TEXT("Unsupported LocalPositionOrigin with value '%s'."), *UEnum::GetValueAsString(LocalOrigin));
		return Em.Poison();
	}
	if ((int32)IncludedOffsets >= 2)
	{
		Em.Errorf(TEXT("Unsupported PositionIncludedOffsets with value '%s'."), *UEnum::GetValueAsString(IncludedOffsets));
		return Em.Poison();
	}

	return Em.Extern<FLocalPosition>({ LocalOrigin == ELocalPositionOrigin::Instance, IncludedOffsets == EPositionIncludedOffsets::IncludeOffsets });
}

MIR::FValueRef EmitWorldPosition(MIR::FEmitter& Em, EWorldPositionIncludedOffsets WorldPositionShaderOffset)
{
	struct FWorldPosition
	{
		EWorldPositionIncludedOffsets WorldPositionShaderOffset;

		MIR::FExternInfo GetInfo() const
		{
			return {
				.Name = TEXTVIEW("WorldPosition"),
				.Type = (WorldPositionShaderOffset == WPT_Default || WorldPositionShaderOffset == WPT_ExcludeAllShaderOffsets)
				            ? MIR::FType::MakeDoubleVector(3)
				            : MIR::FType::MakeFloatVector(3),
			};
		}

		void Analyze(MIR::FExternAnalysisContext& Context)
		{
			Context.Module->SetUsesVertexPosition();

			// PostProcess materials reconstruct WorldPosition from SceneDepth.
			// So a WorldPosition read in a PostProcess domain implies a SceneDepth read too.
			UMaterial const* const Material = Context.MaterialInterface ? Context.MaterialInterface->GetMaterial() : nullptr;
			if (Material && Material->MaterialDomain == MD_PostProcess)
			{
				Context.Module->SetUsesSceneDepth();
			}

			Context.Module->GetCompilationOutput().SetIsSceneTextureUsed(PPI_SceneDepth);
		}

		void ToHLSL(MIR::FExternPrinterHLSL& Printer) const
		{
			switch (Printer.Differential)
			{
				case MIR::EExternDifferential::None:
					// Format: Get[Prev][Translated]WorldPosition[_NoMaterialOffsets](Parameters)
					Printer << TEXTVIEW("Get") << MIR::ExternTag_Prev;
					if (WorldPositionShaderOffset == WPT_CameraRelative || WorldPositionShaderOffset == WPT_CameraRelativeNoOffsets)
					{
						Printer << TEXTVIEW("Translated");
					}
					Printer << TEXTVIEW("WorldPosition");
					if (Printer.Stage == MIR::Stage_Pixel && (WorldPositionShaderOffset == WPT_ExcludeAllShaderOffsets || WorldPositionShaderOffset == WPT_CameraRelativeNoOffsets))
					{
						Printer << TEXTVIEW("_NoMaterialOffsets");
					}
					Printer << TEXTVIEW("(Parameters)");
					break;

				default:
					// Camera-relative variants use float vectors others require promotion to LWC.
					if (WorldPositionShaderOffset == WPT_Default || WorldPositionShaderOffset == WPT_ExcludeAllShaderOffsets)
					{
						Printer << TEXTVIEW("WSPromote(Parameters.WorldPosition_") << MIR::ExternTag_DD << TEXT(')');
					}
					else
					{
						Printer << TEXTVIEW("Parameters.WorldPosition_") << MIR::ExternTag_DD;
					}
					break;
			}
		}
	};

	MIR::FValueRef WorldPosition = Em.Extern<FWorldPosition>({ WorldPositionShaderOffset });

	// CastToNonLWCIfDisabled
	if (!UE::MaterialTranslatorUtils::IsLWCEnabled())
	{
		WorldPosition = Em.CastToFloatKind(WorldPosition);
	}

	return WorldPosition;
}

MIR::FValueRef EmitWorldPositionOrDefault(MIR::FEmitter& Em, MIR::FValueRef InWorldPosition, EPositionOrigin PositionOrigin)
{
	if (PositionOrigin != EPositionOrigin::Absolute && PositionOrigin != EPositionOrigin::CameraRelative)
	{
		Em.Error(TEXT("Invalid EPositionOrigin enum value."));
		return Em.Poison();
	}
	if (InWorldPosition)
	{
		// Sanitize the explicitly provided input to the correct vector type if needed.
		return Em.Cast(InWorldPosition, PositionOrigin == EPositionOrigin::Absolute ? MIR::FType::MakeDoubleVector(3) : MIR::FType::MakeFloatVector(3));
	}
	return EmitWorldPosition(Em, PositionOrigin == EPositionOrigin::CameraRelative ? EWorldPositionIncludedOffsets::WPT_CameraRelative : EWorldPositionIncludedOffsets::WPT_Default);
}

MIR::FValueRef EmitActorOrObjectPosition(MIR::FEmitter& Em, EActorOrObjectPosition Mode, EPositionOrigin Origin)
{
	struct FActorAndObjectPositionExtern
	{
		EActorOrObjectPosition Mode;
		bool bIsAbsolute;

		FActorAndObjectPositionExtern(EActorOrObjectPosition InMode, bool bInIsAbsolute)
		: Mode { InMode }
		, bIsAbsolute { bInIsAbsolute }
		{}

		MIR::FExternInfo GetInfo() const
		{
			return {
				.Name = TEXTVIEW("ActorAndObjectPosition"),
				.Type = bIsAbsolute ? MIR::FType::MakeDoubleVector(3) : MIR::FType::MakeFloatVector(3),
			};
		}

		void ToHLSL(MIR::FExternPrinterHLSL& Printer) const
		{
			if (Printer.Differential != MIR::EExternDifferential::None)
			{
				Printer << (bIsAbsolute ? TEXTVIEW("WSPromote((MaterialFloat3)0)") : TEXTVIEW("(MaterialFloat3)0"));
				return;
			}
			// Get<Previous><Actor|Object><Translated>WorldPosition(Parameters)
			Printer << TEXTVIEW("Get");
			if (Mode == EActorOrObjectPosition::Actor && Printer.bIsPreviousFrame)
			{
				// Object doesn't have previous
				Printer << TEXTVIEW("Previous");
			}
			Printer << (Mode == EActorOrObjectPosition::Actor ? TEXTVIEW("Actor") : TEXTVIEW("Object"));
			if (!bIsAbsolute)
			{
				Printer << TEXTVIEW("Translated");
			}
			Printer << TEXTVIEW("WorldPosition(Parameters)");
		}

		void EmitDebugInfo(FString& Out) const
		{
			Out.Appendf(TEXT("IsActorPosition=%d, bIsAbsolute=%d"), Mode == EActorOrObjectPosition::Actor, bIsAbsolute);
		}

		void CopyTo(FActorAndObjectPositionExtern& Other) const
		{
			Other.Mode = Mode;
			Other.bIsAbsolute = bIsAbsolute;
		}
	};

	MIR::FValueRef Value = Em.Extern<FActorAndObjectPositionExtern>({ Mode, Origin == EPositionOrigin::Absolute });
	if (Origin == EPositionOrigin::Absolute && !UE::MaterialTranslatorUtils::IsLWCEnabled())
	{
		Value = Em.CastToFloatKind(Value);
	}
	return Value;
}

MIR::FValueRef EmitPixelNormalWS(MIR::FEmitter& Em)
{
	static const MIR::FExternInlineDeclaration Decl{ .Type =MIR::FType::MakeFloatVector(3), .CodeHLSL = TEXT("Parameters.WorldNormal"), .GraphProperties = MIR::EGraphProperties::ReadsPixelNormal };
	return Em.Extern<MIR::FExternFromInlineDecl>(&Decl);
}

MIR::FValueRef EmitViewProperty(MIR::FEmitter& Em, EMaterialExposedViewProperty Property, bool bInvProperty)
{
	check(Property < MEVP_MAX);

	struct FViewPropertyExtern
	{
		const FMaterialExposedViewPropertyMeta* PropertyMeta;
		bool bInvProperty;

		MIR::FExternInfo GetInfo() const
		{
			return {
				.Name = TEXT("ViewProperty"),
				.Type = MIR::FType::FromMaterialValueType(PropertyMeta->Type),
				.Flags = MIR::EExternFlags::Inline | MIR::EExternFlags::ZeroDifferentials,
			};
		}

		void ToHLSL(MIR::FExternPrinterHLSL& Printer) const
		{
			Printer << (bInvProperty ? PropertyMeta->InvPropertyCode : PropertyMeta->PropertyCode);
		}

		void CopyTo(FViewPropertyExtern& Other) const
		{
			Other.PropertyMeta = PropertyMeta;
			Other.bInvProperty = bInvProperty;
		}
	};

	const FMaterialExposedViewPropertyMeta& PropertyMeta = MaterialExternalCodeRegistry::Get().GetExternalViewPropertyCode(Property);
	const bool bHasCustomInverseCode = PropertyMeta.InvPropertyCode != nullptr;

	MIR::FValueRef Result = Em.Extern<FViewPropertyExtern>({ &PropertyMeta, bInvProperty && bHasCustomInverseCode });

	// CastToNonLWCIfDisabled
	TOptional<MIR::FPrimitive> PrimitiveType = MIR::FType::FromMaterialValueType(PropertyMeta.Type).AsPrimitive();
	if (PrimitiveType && PrimitiveType->IsDouble() && !UE::MaterialTranslatorUtils::IsLWCEnabled())
	{
		Result = Em.CastToFloatKind(Result);
	}

	// Fall back to compute the property's inverse from PropertyCode, if no custom inverse.
	if (bInvProperty && !bHasCustomInverseCode)
	{
		Result = Em.Divide(Em.ConstantFloat(1.0f), Result);
	}

	return Result;
}

MIR::FValueRef EmitGameTime(MIR::FEmitter& Em)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Float1, TEXT("View.<PREVFRAME>GameTime") });
}

MIR::FValueRef EmitRealTime(MIR::FEmitter& Em)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Float1, TEXT("View.<PREVFRAME>RealTime") });
}

MIR::FValueRef EmitUnMirrored(MIR::FEmitter& Em)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Float1, TEXT("Parameters.UnMirrored") });
}

MIR::FValueRef EmitStateFrameIndexMod8(MIR::FEmitter& Em)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Int1, TEXT("int(View.StateFrameIndexMod8)") });
}

MIR::FValueRef EmitGIReplaceState(MIR::FEmitter& Em)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Bool1, TEXT("GetGIReplaceState()") });
}

MIR::FValueRef EmitMainDirectionalLightIlluminance(MIR::FEmitter& Em)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Float3, TEXT("MaterialExpressionMainDirectionalLightIlluminance()") });
}

MIR::FValueRef EmitMainDirectionalLightDirection(MIR::FEmitter& Em)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Float3, TEXT("MaterialExpressionMainDirectionalLightDirection()") });
}

MIR::FValueRef EmitDecalDDX(MIR::FEmitter& Em)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Float2, TEXT("ComputeDecalDDX(Parameters)") });
}

MIR::FValueRef EmitDecalDDY(MIR::FEmitter& Em)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Float2, TEXT("ComputeDecalDDY(Parameters)") });
}

MIR::FValueRef EmitBlackBody(MIR::FEmitter& Em, MIR::FValueRef Temperature)
{
	return Em.Extern<MIR::FExternSimpleHLSL>({ MIR::EExternSimpleType::Float3, TEXT("MaterialExpressionBlackBody($0)") }, Em.CastToFloat(Temperature, 1));
}

MIR::FValueRef EmitFresnel(MIR::FEmitter& Em, MIR::FValueRef Normal, MIR::FValueRef Exponent, MIR::FValueRef BaseReflectFraction)
{
	// pow(1 - max(0, Normal-dot-CameraVector), Exponent) * (1 - BaseReflectFraction) + BaseReflectFraction
	MIR::FValueRef N = Normal ? Em.Cast(Normal, MIR::FType::MakeFloatVector(3)) : EmitPixelNormalWS(Em);
	MIR::FValueRef Dot = Em.Max(Em.ConstantFloat(0.f), Em.Dot(N, EmitCameraVector(Em)));

	// Manually clamp the base (matches the legacy ClampedPow) so non-normalized normals stay well-defined.
	MIR::FValueRef Base  = Em.Max(Em.Abs(Em.Subtract(Em.ConstantFloat(1.f), Dot)), Em.ConstantFloat(UE_KINDA_SMALL_NUMBER));
	MIR::FValueRef Scale = Em.Multiply(Em.Pow(Base, Exponent), Em.Subtract(Em.ConstantFloat(1.f), BaseReflectFraction));
	return Em.Add(Scale, BaseReflectFraction);
}

MIR::FValueRef EmitVertexNormal(MIR::FEmitter& Em)
{
	static const FName NAME_VertexNormal("VertexNormal");
	return Em.Extern<MIR::FExternFromMaterialDecl>(NAME_VertexNormal);
}

MIR::FValueRef EmitVertexTangent(MIR::FEmitter& Em)
{
	static const FName NAME_VertexTangent("VertexTangent");
	return Em.Extern<MIR::FExternFromMaterialDecl>(NAME_VertexTangent);
}

MIR::FValueRef EmitCustomPrimitiveDataFloat1(MIR::FEmitter& Em, int32 Index)
{
	struct FCustomPrimitiveExtern
	{
		int32 Index;

		MIR::FExternInfo GetInfo() const
		{
			return
				{
					.Name = TEXT("CustomPrimitive"),
					.Type = MIR::FType::MakeFloatScalar(),
					.Flags = MIR::EExternFlags::Inline | MIR::EExternFlags::ZeroDifferentials,
				};
		}

		void ToHLSL(MIR::FExternPrinterHLSL& Printer) const
		{
			if (Index >= FCustomPrimitiveData::NumCustomPrimitiveDataFloats)
			{
				Printer << TEXT("0.0f");
				return;
			}

			const int32 CustomDataIndex = Index / 4;
			const int32 ElementIndex    = Index % 4; // Index x, y, z or w

			Printer.Appendf(TEXT("GetPrimitiveData(Parameters).CustomPrimitiveData[%d][%d]"), CustomDataIndex, ElementIndex);
		}

		void EmitDebugInfo(FString& Out) const
		{
			Out.Appendf(TEXT("Index=%d"), Index);
		}
	};

	if (Em.GetMaterialInterface()->GetMaterial()->MaterialDomain == MD_UI)
	{
		Em.Error(TEXT("Custom Primitive Data cannot be usd in materials with the UI domain."));
		return Em.Poison();
	}

	check(Index >= 0);
	return Em.Extern<FCustomPrimitiveExtern>({ Index });
}

MIR::FValueRef EmitCustomPrimitiveDataFloat4(MIR::FEmitter& Em, int32 Index)
{
	return Em.Vector4(
		EmitCustomPrimitiveDataFloat1(Em, Index + 0),
		EmitCustomPrimitiveDataFloat1(Em, Index + 1),
		EmitCustomPrimitiveDataFloat1(Em, Index + 2),
		EmitCustomPrimitiveDataFloat1(Em, Index + 3));
}

} // MaterialToMIR
#endif // WITH_EDITOR
