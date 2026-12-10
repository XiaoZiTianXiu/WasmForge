// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MaterialExpressionEvaluate.h"

#if WITH_EDITOR
#include "Materials/MIR/MIRUtils.h"
#include "Materials/MIR/MIREmitter.h"
#include "Materials/MaterialAggregate.h"
#include "Materials/MIR/MIRExtern.h"
#include "Materials/MaterialExternalCodeRegistry.h"
#include "Materials/MaterialExpressionsToMIRCommon.h"
#include "EdGraph/EdGraphNode.h"
#include "MaterialGraph/MaterialGraphNode.h"
#include "MaterialEditor/MaterialNodes/SGraphNodeMaterialEvaluate.h"

#define LOCTEXT_NAMESPACE "MaterialExpressionEvaluate"

using FValueRef = MIR::FValueRef;

// Packs a 2- or 3-character operator into an int32 constant, e.g. CHARTOKEN(+=), CHARTOKEN(<<=).
// Replaces multi-character character literals ('+=') which trigger -Wmultichar on Clang/GCC.
#define CHARTOKEN(op) \
	((sizeof(#op) == 3) \
		? ((int32((#op)[0]) << 8) | int32((#op)[1])) \
		: ((int32((#op)[0]) << 16) | (int32((#op)[1]) << 8) | int32((#op)[2])))

static EMaterialValueType MaterialExpressionEvaluateTypeToValueType(EMaterialExpressionEvaluateType Type)
{
	switch (Type)
	{
		case EMaterialExpressionEvaluateType::Bool1:   return MCT_Bool;
		case EMaterialExpressionEvaluateType::Bool2:   return MCT_Unknown;
		case EMaterialExpressionEvaluateType::Bool3:   return MCT_Unknown;
		case EMaterialExpressionEvaluateType::Bool4:   return MCT_Unknown;
		case EMaterialExpressionEvaluateType::UInt1:   return MCT_UInt1;
		case EMaterialExpressionEvaluateType::UInt2:   return MCT_UInt2;
		case EMaterialExpressionEvaluateType::UInt3:   return MCT_UInt3;
		case EMaterialExpressionEvaluateType::UInt4:   return MCT_UInt4;
		case EMaterialExpressionEvaluateType::Float1:  return MCT_Float1;
		case EMaterialExpressionEvaluateType::Float2:  return MCT_Float2;
		case EMaterialExpressionEvaluateType::Float3:  return MCT_Float3;
		case EMaterialExpressionEvaluateType::Float4:  return MCT_Float4;
		case EMaterialExpressionEvaluateType::Double1: return MCT_LWCScalar;
		case EMaterialExpressionEvaluateType::Double2: return MCT_LWCVector2;
		case EMaterialExpressionEvaluateType::Double3: return MCT_LWCVector3;
		case EMaterialExpressionEvaluateType::Double4: return MCT_LWCVector4;
		case EMaterialExpressionEvaluateType::MaterialAttributes: return MCT_MaterialAttributes;
		case EMaterialExpressionEvaluateType::Texture:         return MCT_Texture;
		case EMaterialExpressionEvaluateType::Texture2D:        return MCT_Texture2D;
		case EMaterialExpressionEvaluateType::TextureCube:      return MCT_TextureCube;
		case EMaterialExpressionEvaluateType::Texture2DArray:   return MCT_Texture2DArray;
		case EMaterialExpressionEvaluateType::TextureCubeArray: return MCT_TextureCubeArray;
		case EMaterialExpressionEvaluateType::Texture3D:        return MCT_VolumeTexture;
		case EMaterialExpressionEvaluateType::TextureExternal: return MCT_TextureExternal;
		case EMaterialExpressionEvaluateType::VirtualTexture:  return MCT_TextureVirtual;
		case EMaterialExpressionEvaluateType::MeshPaintVirtualTexture: return MCT_TextureMeshPaint;
		case EMaterialExpressionEvaluateType::Unknown:
		default: return MCT_Unknown;
	}
}

// Converts a compound assignment token (+=, -=, etc.) to its base binary operator (+, -, etc.).
// Returns -1 if the token is not a compound assignment operator.
static int32 CompoundOpToBaseOp(int32 Token)
{
	switch (Token)
	{
		case CHARTOKEN(+=): return '+';
		case CHARTOKEN(-=): return '-';
		case CHARTOKEN(*=): return '*';
		case CHARTOKEN(/=): return '/';
		case CHARTOKEN(%=): return '%';
		case CHARTOKEN(&=): return '&';
		case CHARTOKEN(|=): return '|';
		case CHARTOKEN(^=): return '^';
		default:   return -1;
	}
}

// Returns the precedence of the binary operator token, or -1 if not a binary operator.
static int32 GetBinaryPrecedence(int32 TokenId)
{
	switch (TokenId)
	{
		case '*': case '/': case '%':
			return 110;

		case '+': case '-':               
			return 100;

		case CHARTOKEN(<<): case CHARTOKEN(>>):                 
			return 90;

		case '&':
			return 80;

		case '^':
			return 75;

		case '|':
			return 70;

		case '<': case '>': case CHARTOKEN(<=): case CHARTOKEN(>=):
			return 50;

		case CHARTOKEN(==): case CHARTOKEN(!=):
			return 40;

		case CHARTOKEN(&&):
			return 30;

		case CHARTOKEN(||):
			return 20;

		default:
			return -1;
	}
}

// Converts a binary operator token ID to its corresponding MIR operator enum.
static MIR::EOperator TokenIdToBinaryOperator(int32 TokenId)
{
	switch (TokenId)
	{
		case '*':			return MIR::BO_Multiply;
		case '/':			return MIR::BO_Divide;
		case '%':			return MIR::BO_Modulo;
		case '+':			return MIR::BO_Add;
		case '-':			return MIR::BO_Subtract;
		case CHARTOKEN(<<):	return MIR::BO_BitShiftLeft;
		case CHARTOKEN(>>):	return MIR::BO_BitShiftRight;
		case '&':			return MIR::BO_BitwiseAnd;
		case '^':			return MIR::BO_BitwiseXor;
		case '|':			return MIR::BO_BitwiseOr;
		case '<':			return MIR::BO_LessThan;
		case CHARTOKEN(<=): return MIR::BO_LessThanOrEquals;
		case '>':   		return MIR::BO_GreaterThan;
		case CHARTOKEN(>=):	return MIR::BO_GreaterThanOrEquals;
		case CHARTOKEN(==): return MIR::BO_Equals;
		case CHARTOKEN(!=): return MIR::BO_NotEquals;
		case CHARTOKEN(&&): return MIR::BO_And;
		case CHARTOKEN(||): return MIR::BO_Or;
		default:    		return MIR::OperatorCount;
	}
}

// Case-sensitive key funcs for FStringView-keyed maps (Evaluate identifiers match exactly, like C/HLSL).
template <typename TValue>
struct TStringViewCaseSensitiveKeyFuncs : BaseKeyFuncs<TPair<FStringView, TValue>, FStringView, false>
{
	static FStringView GetSetKey(const TPair<FStringView, TValue>& Element) { return Element.Key; }
	static bool Matches(FStringView A, FStringView B) { return A.Equals(B, ESearchCase::CaseSensitive); }
	static uint32 GetKeyHash(FStringView Key) { return FCrc::MemCrc32(Key.GetData(), Key.Len() * sizeof(TCHAR)); }
};

// Returns a static map of builtin function names to their MIR operators.
static const TMap<FStringView, MIR::EOperator, FDefaultSetAllocator, TStringViewCaseSensitiveKeyFuncs<MIR::EOperator>>& GetBuiltinFunctions()
{
	static const TMap<FStringView, MIR::EOperator, FDefaultSetAllocator, TStringViewCaseSensitiveKeyFuncs<MIR::EOperator>> Map = []()
	{
		TMap<FStringView, MIR::EOperator, FDefaultSetAllocator, TStringViewCaseSensitiveKeyFuncs<MIR::EOperator>> M;

		// Unary
		M.Add(TEXT("abs"),         MIR::UO_Abs);
		M.Add(TEXT("acos"),        MIR::UO_ACos);
		M.Add(TEXT("acosfast"),    MIR::UO_ACosFast);
		M.Add(TEXT("acosh"),       MIR::UO_ACosh);
		M.Add(TEXT("asin"),        MIR::UO_ASin);
		M.Add(TEXT("asinfast"),    MIR::UO_ASinFast);
		M.Add(TEXT("asinh"),       MIR::UO_ASinh);
		M.Add(TEXT("atan"),        MIR::UO_ATan);
		M.Add(TEXT("atanfast"),    MIR::UO_ATanFast);
		M.Add(TEXT("atanh"),       MIR::UO_ATanh);
		M.Add(TEXT("ceil"),        MIR::UO_Ceil);
		M.Add(TEXT("cos"),         MIR::UO_Cos);
		M.Add(TEXT("cosh"),        MIR::UO_Cosh);
		M.Add(TEXT("exp"),         MIR::UO_Exponential);
		M.Add(TEXT("exp2"),        MIR::UO_Exponential2);
		M.Add(TEXT("floor"),       MIR::UO_Floor);
		M.Add(TEXT("frac"),        MIR::UO_Frac);
		M.Add(TEXT("isfinite"),    MIR::UO_IsFinite);
		M.Add(TEXT("isinf"),       MIR::UO_IsInf);
		M.Add(TEXT("isnan"),       MIR::UO_IsNan);
		M.Add(TEXT("length"),      MIR::UO_Length);
		M.Add(TEXT("log"),         MIR::UO_Logarithm);
		M.Add(TEXT("log10"),       MIR::UO_Logarithm10);
		M.Add(TEXT("log2"),        MIR::UO_Logarithm2);
		M.Add(TEXT("rcp"),         MIR::UO_Reciprocal);
		M.Add(TEXT("round"),       MIR::UO_Round);
		M.Add(TEXT("rsqrt"),       MIR::UO_Rsqrt);
		M.Add(TEXT("saturate"),    MIR::UO_Saturate);
		M.Add(TEXT("sign"),        MIR::UO_Sign);
		M.Add(TEXT("sin"),         MIR::UO_Sin);
		M.Add(TEXT("sinh"),        MIR::UO_Sinh);
		M.Add(TEXT("sqrt"),        MIR::UO_Sqrt);
		M.Add(TEXT("tan"),         MIR::UO_Tan);
		M.Add(TEXT("tanh"),        MIR::UO_Tanh);
		M.Add(TEXT("transpose"),   MIR::UO_Transpose);
		M.Add(TEXT("trunc"),       MIR::UO_Truncate);

		// Binary
		M.Add(TEXT("atan2"),       MIR::BO_ATan2);
		M.Add(TEXT("atan2fast"),   MIR::BO_ATan2Fast);
		M.Add(TEXT("cross"),       MIR::BO_Cross);
		M.Add(TEXT("distance"),    MIR::BO_Distance);
		M.Add(TEXT("dot"),         MIR::BO_Dot);
		M.Add(TEXT("fmod"),        MIR::BO_Fmod);
		M.Add(TEXT("max"),         MIR::BO_Max);
		M.Add(TEXT("min"),         MIR::BO_Min);
		M.Add(TEXT("pow"),         MIR::BO_Pow);
		M.Add(TEXT("step"),        MIR::BO_Step);

		// Ternary
		M.Add(TEXT("clamp"),       MIR::TO_Clamp);
		M.Add(TEXT("lerp"),        MIR::TO_Lerp);
		M.Add(TEXT("select"),      MIR::TO_Select);
		M.Add(TEXT("smoothstep"),  MIR::TO_Smoothstep);

		return M;
	}();
	return Map;
}

// A named builtin: emits MIR via a trampoline; callable with no args (no parens) or [MinArgs, MaxArgs] args.
struct FBuiltinDesc
{
	// Trampoline emitting a value from the emitter and the parsed argument list.
	using TEmitFunction = MIR::FValueRef (*)(MIR::FEmitter& Em, TConstArrayView<MIR::FValueRef> Args);

	int32 MinArgs = 0;
	int32 MaxArgs = 0;
	TEmitFunction Emit = nullptr;

	FBuiltinDesc() = default;

	// Builds a descriptor from a trampoline; defaults to zero arguments.
	FBuiltinDesc(TEmitFunction InEmit, int32 InMinArgs = 0, int32 InMaxArgs = 0)
		: MinArgs(InMinArgs), MaxArgs(InMaxArgs), Emit(InEmit)
	{
	}
};

using TBuiltinMap = TMap<FStringView, FBuiltinDesc, FDefaultSetAllocator, TStringViewCaseSensitiveKeyFuncs<FBuiltinDesc>>;
					
// Case-sensitive registry of builtins; names already in BaseMaterialExpressions.ini are omitted (resolved via the extern path).
static const TBuiltinMap& GetBuiltins()
{
	using namespace MaterialToMIR;
	static const TBuiltinMap Map = []()
	{
		TBuiltinMap M;

		// Wraps an expression (Em and Args in scope) into a builtin trampoline function pointer.
		#define TRAMPOLINE(...) (+[](MIR::FEmitter& Em, TConstArrayView<MIR::FValueRef> Args) -> MIR::FValueRef { (void)Args; return (__VA_ARGS__); })

		// World-space pixel normal: the one surface value with no matching .ini external.
		M.Add(TEXT("PixelNormalWS"), TRAMPOLINE(EmitPixelNormalWS(Em)));

		// Positions, with sensible default modes.
		M.Add(TEXT("WorldPosition"),  TRAMPOLINE(EmitWorldPosition(Em, WPT_Default)));
		M.Add(TEXT("LocalPosition"),  TRAMPOLINE(EmitLocalPosition(Em, ELocalPositionOrigin::Primitive, EPositionIncludedOffsets::IncludeOffsets)));
		M.Add(TEXT("ActorPosition"),  TRAMPOLINE(EmitActorOrObjectPosition(Em, EActorOrObjectPosition::Actor,  EPositionOrigin::Absolute)));
		M.Add(TEXT("ObjectPosition"), TRAMPOLINE(EmitActorOrObjectPosition(Em, EActorOrObjectPosition::Object, EPositionOrigin::Absolute)));

		// Exposed view properties (camera/view, field of view, exposure, etc.).
		M.Add(TEXT("CameraPositionWS"),   TRAMPOLINE(EmitViewProperty(Em, MEVP_WorldSpaceCameraPosition)));
		M.Add(TEXT("ViewPositionWS"),     TRAMPOLINE(EmitViewProperty(Em, MEVP_WorldSpaceViewPosition)));
		M.Add(TEXT("ViewSize"),           TRAMPOLINE(EmitViewProperty(Em, MEVP_ViewSize)));
		M.Add(TEXT("BufferSize"),         TRAMPOLINE(EmitViewProperty(Em, MEVP_BufferSize)));
		M.Add(TEXT("ViewportOffset"),     TRAMPOLINE(EmitViewProperty(Em, MEVP_ViewportOffset)));
		M.Add(TEXT("FieldOfView"),        TRAMPOLINE(EmitViewProperty(Em, MEVP_FieldOfView)));
		M.Add(TEXT("TanHalfFieldOfView"), TRAMPOLINE(EmitViewProperty(Em, MEVP_TanHalfFieldOfView)));
		M.Add(TEXT("PreExposure"),        TRAMPOLINE(EmitViewProperty(Em, MEVP_PreExposure)));
		M.Add(TEXT("NearPlane"),          TRAMPOLINE(EmitViewProperty(Em, MEVP_NearPlane)));
		M.Add(TEXT("ResolutionFraction"), TRAMPOLINE(EmitViewProperty(Em, MEVP_ResolutionFraction)));

		// View/global values that have no external code declaration (emitted via standalone Common helpers).
		M.Add(TEXT("GameTime"),                        TRAMPOLINE(EmitGameTime(Em)));
		M.Add(TEXT("RealTime"),                        TRAMPOLINE(EmitRealTime(Em)));
		M.Add(TEXT("Time"),                            TRAMPOLINE(EmitGameTime(Em))); // alias of GameTime
		M.Add(TEXT("UnMirrored"),                      TRAMPOLINE(EmitUnMirrored(Em)));
		M.Add(TEXT("StateFrameIndexMod8"),             TRAMPOLINE(EmitStateFrameIndexMod8(Em)));
		M.Add(TEXT("GIReplaceState"),                  TRAMPOLINE(EmitGIReplaceState(Em)));
		M.Add(TEXT("MainDirectionalLightIlluminance"), TRAMPOLINE(EmitMainDirectionalLightIlluminance(Em)));
		M.Add(TEXT("MainDirectionalLightDirection"),   TRAMPOLINE(EmitMainDirectionalLightDirection(Em)));
		M.Add(TEXT("DecalDDX"),                        TRAMPOLINE(EmitDecalDDX(Em)));
		M.Add(TEXT("DecalDDY"),                        TRAMPOLINE(EmitDecalDDY(Em)));

		// Argument-taking builtins; index args must be compile-time constant ints (Em.ToConstantInt errors otherwise).
		M.Add(TEXT("TexCoord"),            { TRAMPOLINE(EmitTexCoord(Em, (int32)Em.ToConstantInt(Args[0]))), 1, 1 });
		M.Add(TEXT("CustomPrimitiveData"), { TRAMPOLINE(EmitCustomPrimitiveDataFloat1(Em, (int32)Em.ToConstantInt(Args[0]))), 1, 1 });
		M.Add(TEXT("BlackBody"),           { TRAMPOLINE(EmitBlackBody(Em, Args[0])), 1, 1 });

		// Fresnel([exponent[, baseReflectFraction[, normal]]]) — defaults: exponent 5.0, baseReflectFraction 0.04, normal = pixel normal.
		M.Add(TEXT("Fresnel"), { TRAMPOLINE(EmitFresnel(Em,
			Args.IsValidIndex(2) ? Args[2] : MIR::FValueRef{},
			Args.IsValidIndex(0) ? Args[0] : Em.ConstantFloat(5.0f),
			Args.IsValidIndex(1) ? Args[1] : Em.ConstantFloat(0.04f))), 0, 3 });

		#undef TRAMPOLINE

		return M;
	}();
	return Map;
}

// Token IDs for literals and keywords.
enum : int32
{
	TK_EndOfSource          = 0,
	TK_Identifier           = -1,
	TK_IntLiteral           = -2,
	TK_FloatLiteral         = -3,
	TK_true                 = -4,
	TK_false                = -5,
	TK_bool                 = -6,
	TK_int                  = -7,
	TK_float                = -8,
	TK_in                   = -9,
	TK_out                  = -10,
	TK_auto                 = -11,
	TK_FMaterialAttributes  = -12,
	TK_ObjectType           = -13 // An opaque object type name (e.g. Texture2D); resolved type carried in LookaheadType.
};

// Returns a static map of opaque object type names (e.g. "Texture2D") to their MIR types.
static const TMap<FStringView, MIR::FType, FDefaultSetAllocator, TStringViewCaseSensitiveKeyFuncs<MIR::FType>>& GetObjectTypeNames()
{
	static const TMap<FStringView, MIR::FType, FDefaultSetAllocator, TStringViewCaseSensitiveKeyFuncs<MIR::FType>> Map = []()
	{
		TMap<FStringView, MIR::FType, FDefaultSetAllocator, TStringViewCaseSensitiveKeyFuncs<MIR::FType>> M;
		M.Add(TEXT("Texture2D"),               MIR::FType::MakeTexture2D());
		M.Add(TEXT("TextureCube"),             MIR::FType::MakeTextureCube());
		M.Add(TEXT("Texture2DArray"),          MIR::FType::MakeTexture2DArray());
		M.Add(TEXT("TextureCubeArray"),        MIR::FType::MakeTextureCubeArray());
		M.Add(TEXT("Texture3D"),               MIR::FType::MakeTexture3D());
		M.Add(TEXT("TextureExternal"),         MIR::FType::MakeTextureExternal());
		M.Add(TEXT("VirtualTexture"),          MIR::FType::MakeVirtualTexture());
		M.Add(TEXT("MeshPaintVirtualTexture"), MIR::FType::MakeMeshPaintVirtualTexture());
		return M;
	}();
	return Map;
}

// Whether the type is an opaque object (e.g. a texture): bound as-is (not castable) and with no default value.
static bool IsObjectType(MIR::FType Type)
{
	return !Type.IsPrimitive() && !Type.AsAggregate() && !Type.IsVoid() && !Type.IsPoison();
}

// Returns a human-readable string representation of a token ID (for error reporting).
static const TCHAR* TokenIdToString(int32 TokenId)
{
	// Note: we only need to support tokens the parser Expect() or Consume().
	switch (TokenId)
	{
		case TK_Identifier:   return TEXT("identifier");
		case TK_IntLiteral:   return TEXT("integer literal");
		case '(':             return TEXT("'('");
		case ')':             return TEXT("')'");
		case '{':             return TEXT("'{'");
		case '}':             return TEXT("'}'");
		case '[':             return TEXT("'['");
		case ']':             return TEXT("']'");
		case ';':             return TEXT("';'");
		case ':':             return TEXT("':'");
		case '=':             return TEXT("'='");
		default:              return TEXT("unknown");
	}
}

// A local variable declared in the parsed code.
struct FLocal
{
	// Declared type of the variable.
	MIR::FType Type;

	// Current value held by the variable.
	FValueRef  Value;
};

// Describes what kind of left-hand side an expression represents for assignment purposes.
enum class ELhsKind
{
	// Not an assignable target.
	None,

	// Targets a local variable by name.
	Local,

	// Targets an output pin by index.
	Out,
};

// Result of parsing an expression, carrying both its value and assignment target info.
struct FExpr
{
	// The computed MIR value of the expression.
	MIR::FValueRef Value{};

	// What kind of assignable target this expression refers to, if any.
	ELhsKind LhsKind = ELhsKind::None;

	// Output slot index when LhsKind == Out.
	int32 LhsIndex{};

	// Variable name when LhsKind == Local.
	FStringView LhsName{};

	// If not INDEX_NONE, the expression targets an aggregate attribute within the LHS.
	int32 AggregateAttribIndex = INDEX_NONE;

	// Pending swizzle mask. NumComponents == 0 means no swizzle.
	MIR::FSwizzleMask Mask;
};

// "Expression Evaluate Check". Returns if some error occurred.
#define EE_CHECK() if (Em.IsInvalid()) return {}

// Lexer and parser for MaterialExpressionEvaluate code.
// Tokenizes input source and builds a MIR expression tree via recursive descent parsing.
struct FCompiler
{
	// The material expression node being compiled.
	UMaterialExpressionEvaluate* EvalExpr;

	// The MIR emitter for generating instructions.
	MIR::FEmitter& Em;

	FCompiler(UMaterialExpressionEvaluate* EvalExpr, MIR::FEmitter& Em)
		: EvalExpr{ EvalExpr }
	, Em{ Em }
		{}

		// Compiles the entire code string: initializes lexer, parses statements, validates and emits outputs.
		bool Run()
		{
			Setup();
			EE_CHECK();

			// Allocate and zero-initialize temporary output slots.
			int32 NumOutputs = FMath::Max(1, EvalExpr->GetOutputs().Num());
			MIR::TTemporaryArray<FValueRef> TempOutputs{ NumOutputs };
			MIR::ZeroArray(TempOutputs);
			Outputs = TempOutputs;

			// Parse all statements in the code block.
			FValueRef Last = ParseBlock();
			EE_CHECK();

			// If out[0] was never explicitly assigned, use the last evaluated expression.
			if (!TempOutputs[0])
			{
				TempOutputs[0] = Last;
			}

			// Emit all outputs, reporting errors for any that were left unassigned.
			for (int i = 0; i < TempOutputs.Num(); ++i)
			{
				if (!TempOutputs[i])
				{
					Errorf(TEXT("Unspecified output with index '%d' (missing 'out[%d] = ...')."), i, i);
				}
				else
				{
					Em.Output(i, TempOutputs[i]);
				}
			}

			return true;
		}

private:

		// Initializes the lexer position and scans the first token.
		void Setup()
		{
			CurrOffset = -1;
			CurrLine = 1;
			CurrColumn = 0;
			CurrRune = '\0';
			NextRune();
			Scan();
		}

		//---------------------------------------- Parser ----------------------------------------

		// Parses a sequence of statements, separated by optional semicolons.
		FValueRef ParseBlock()
		{
			// Skip leading semicolons.
			while (Accept(';'))
			{ }

			FValueRef Last{};
			while (!Peek(TK_EndOfSource))
			{
				Last = ParseStatement();
				EE_CHECK();

				// Skip trailing semicolons.
				while (Accept(';'))
				{ }
			}

			return Last;
		}

		// Parses a single statement: variable declaration, assignment, or expression.
		FValueRef ParseStatement()
		{
			switch (LookaheadId)
			{
				// Local declaration? float3 v = float3(0,1,2);
				case TK_auto:
				case TK_bool:
				case TK_int:
				case TK_float:
				case TK_FMaterialAttributes:
				case TK_ObjectType:
				{
					// Parse the type
					MIR::FType Type = ParseType();

					// If next token is an identifier, it's a variable declaration statement.
					if (Peek(TK_Identifier))
					{
						ParseLocalDeclStmt(Type);
						return {};
					}
					// 'auto' is a local declaration
					else if (Type.IsVoid()) // is auto?
					{
						SyntaxError();
						return {};
					}
			
					// Parse a constructor expression for the given type.
					FValueRef Value{};
					if (Type.IsPrimitive())
					{
						Value = ParsePrimitiveConstructor(Type);
					}
					else if (const UMaterialAggregate* Aggregate = Type.AsAggregate())
					{
						Value = ParseAggregateConstructor(Aggregate);
					}
					else
					{
						// Object types (e.g. Texture2D) have no constructor; they can only be declared and assigned.
						Errorf(TEXT("Type '%s' cannot be constructed; it can only be used as a variable or input type."), *Type.GetSpelling());
						return {};
					}

					EE_CHECK();

					// Parse the rest of the expression
					Value = ParseBinaryExpression({ Value }, 0).Value;
					EE_CHECK();

					ExpectEndOfStmt();
					return Value;
				}

				default:
				{
					// Parse an expression statement.
					FValueRef Value = ParseExpression().Value;
					EE_CHECK();

					ExpectEndOfStmt();
					return Value;
				}
			}
		}

		// Parses a local variable declaration statement, which may optionally include an initializer expression.
		int ParseLocalDeclStmt(MIR::FType Type)
		{
			FStringView Name{ LookaheadStr };
			Scan();
			EE_CHECK();

			// EE_CHECK for duplicate local variable names.
			if (Locals.Contains(Name))
			{
				Errorf(TEXT("Local '%.*s' already declared."), Name.Len(), Name.GetData());
				return {};
			}

			// Prevent local names from shadowing inputs, builtins, or externs.
			for (int32 i = 0; i < EvalExpr->Inputs.Num(); ++i)
			{
				if (EvalExpr->Inputs[i].Name == Name)
				{
					Errorf(TEXT("Local '%.*s' shadows an input."), Name.Len(), Name.GetData());
					return {};
				}
			}
			if (GetBuiltinFunctions().Contains(Name))
			{
				Errorf(TEXT("Local '%.*s' shadows a builtin function."), Name.Len(), Name.GetData());
				return {};
			}
			if (GetBuiltins().Contains(Name))
			{
				Errorf(TEXT("Local '%.*s' shadows a builtin."), Name.Len(), Name.GetData());
				return {};
			}
			if (MaterialExternalCodeRegistry::Get().FindExternalCode(FName(Name)))
			{
				Errorf(TEXT("Local '%.*s' shadows an external declaration."), Name.Len(), Name.GetData());
				return {};
			}

			FValueRef Initializer;
			if (Accept('='))
			{
				EE_CHECK();

				if (const UMaterialAggregate* Aggregate = Type.AsAggregate())
				{
					Initializer = ParseAggregateConstructor(Aggregate);
				}
				else
				{
					Initializer = ParseExpression().Value;
				}

				EE_CHECK();

				// For typed declarations, cast the value to the declared type.
				// Object types (e.g. textures) are opaque and not castable; bind the value as-is.
				if (!Type.IsVoid() && !IsObjectType(Type))
				{
					Initializer = Em.Cast(Initializer, Type);
					EE_CHECK();
				}
			}
			else if (IsObjectType(Type))
			{
				// Object types (e.g. textures) have no meaningful default value, so an initializer is mandatory.
				Errorf(TEXT("Object variable '%.*s' requires an initializer."), Name.Len(), Name.GetData());
				return {};
			}
			else if (!Type.IsVoid())
			{
				// For declarations without an initializer, use the default value for the type (e.g., zero for numeric types).
				Initializer = Em.ConstantDefault(Type);
			}
			else
			{
				Errorf(TEXT("Cannot declare variable with 'auto' type without initializer."));
				return {};
			}

			// Add the local variable to the map with its type and initializer value.
			Locals.Add(Name, { Initializer->Type, Initializer });

			ExpectEndOfStmt();
			return {};
		}

		// Parses an expression: primary, binary operators, then optional assignment.
		// Assignment is right-associative: a = b = 5 parses as a = (b = 5).
		FExpr ParseExpression()
		{
			FExpr Lhs = ParsePrimaryExpression();
			EE_CHECK();

			Lhs = ParseBinaryExpression(Lhs, 0);
			EE_CHECK();

			// Ternary conditional (cond ? true_expr : false_expr). Right-associative.
			if (Accept('?'))
			{
				ResolveSwizzle(Lhs);

				FValueRef TrueValue = ParseExpression().Value;
				EE_CHECK();

				Consume(':');
				EE_CHECK();

				FValueRef FalseValue = ParseExpression().Value;
				EE_CHECK();

				Lhs.Value = Em.Branch(Lhs.Value, TrueValue, FalseValue);
				Lhs.LhsKind = ELhsKind::None;
				Lhs.Mask = {};
			}
			// Simple assignment (=).
			else if (Accept('='))
			{
				EE_CHECK();

				FValueRef Rhs = ParseExpression().Value;
				EE_CHECK();

				PerformAssignment(Lhs, Rhs);
				EE_CHECK();

				Lhs.Value = Rhs;
				Lhs.Mask = {};
			}
			// Compound assignment (+=, -=, *=, etc.).
			else if (int32 BaseOp = CompoundOpToBaseOp(LookaheadId); BaseOp != -1) //-V547
			{
				Scan();
				EE_CHECK();

				FValueRef Rhs = ParseExpression().Value;
				EE_CHECK();

				// Read the swizzled value for the operator, but keep the original for write-back.
				FValueRef ReadValue = (Lhs.Mask.NumComponents > 0) ? Em.Swizzle(Lhs.Value, Lhs.Mask) : Lhs.Value;
				FValueRef NewValue = Em.Operator(TokenIdToBinaryOperator(BaseOp), ReadValue, Rhs);
				EE_CHECK();

				PerformAssignment(Lhs, NewValue);
				EE_CHECK();

				Lhs.Value = NewValue;
				Lhs.Mask = {};
			}

			// Materialize any pending swizzle left over from a plain expression (no-op if already cleared above).
			ResolveSwizzle(Lhs);
			Lhs.LhsKind = ELhsKind::None;
			return Lhs;
		}

		// Materializes any pending swizzle mask on the expression, updating its value.
		void ResolveSwizzle(FExpr& Expr)
		{
			if (Expr.Mask.NumComponents > 0)
			{
				Expr.Value = Em.Swizzle(Expr.Value, Expr.Mask);
				Expr.Mask = {};
			}
		}

		// Assigns a value to the target described by the left-hand side expression.
		void PerformAssignment(const FExpr& Lhs, FValueRef Rhs)
		{
			FValueRef* LhsValue{};
			switch (Lhs.LhsKind)
			{
				case ELhsKind::None:
					Errorf(TEXT("Left hand side is not assignable."));
					return;

				case ELhsKind::Local:
					LhsValue = &Locals[Lhs.LhsName].Value;
					break;

				case ELhsKind::Out:
					LhsValue = &Outputs[Lhs.LhsIndex];
					break;

				default:
					checkNoEntry();
					return;
			}

			// If a swizzle mask is present, rebuild Rhs into the complete target vector.
			// E.g. for ma.BaseColor.xz = float2(1,2) where BaseColor is float3(r, g, b):
			//   Target = BaseColor = float3(r, g, b)
			//   PerformSwizzleAssignment(Target, [X,Z], float2(1,2)) → float3(1, g, 2)
			//   Rhs = float3(1, g, 2), ready to be written back as the full BaseColor attribute.
			if (Lhs.Mask.NumComponents > 0)
			{
				// Get the vector being partially written to (aggregate attribute or the value itself).
				FValueRef Target = (Lhs.AggregateAttribIndex != INDEX_NONE) ? Em.Subscript(*LhsValue, Lhs.AggregateAttribIndex) : *LhsValue;
				// Replace only the masked components, keeping the rest from Target.
				PerformSwizzleAssignment(Target, Lhs.Mask, Rhs);
				// Use the modified vector as the value to write back.
				Rhs = Target;
			}

			// Write the final value: into an aggregate attribute (e.g. ma.BaseColor = ...) or
			// directly to the local/output slot.
			if (Lhs.AggregateAttribIndex != INDEX_NONE)
			{
				AssignAggregateAttribute(*LhsValue, Lhs.AggregateAttribIndex, Rhs);
			} 
			else
			{
				*LhsValue = Rhs;
			}
		}

		// Replaces only the swizzled components of Target with values from Rhs, keeping the rest intact.
		void PerformSwizzleAssignment(FValueRef& Target, const MIR::FSwizzleMask& Mask, FValueRef Rhs)
		{
			int32 NumTargetComponents = Target->Type.GetPrimitive().NumComponents();

			// Fill masked components from Rhs first.
			FValueRef Components[4]{};
			for (int32 i = 0; i < Mask.NumComponents; ++i)
			{
				int32 TargetIdx = static_cast<int32>(Mask.Components[i]);
				Components[TargetIdx] = Em.Subscript(Rhs, i);
			}

			// Fill remaining components from the original target only where needed.
			for (int32 i = 0; i < NumTargetComponents; ++i)
			{
				if (!Components[i])
				{
					Components[i] = Em.Subscript(Target, i);
				}
			}

			// Reassemble the vector.
			switch (NumTargetComponents)
			{
				case 1: Target = Components[0]; break;
				case 2: Target = Em.Vector2(Components[0], Components[1]); break;
				case 3: Target = Em.Vector3(Components[0], Components[1], Components[2]); break;
				case 4: Target = Em.Vector4(Components[0], Components[1], Components[2], Components[3]); break;
			}
		}

		// Replaces a single aggregate attribute in-place.
		void AssignAggregateAttribute(FValueRef& Target, int32 AttribIndex, FValueRef Rhs)
		{
			const UMaterialAggregate* AggDef = Target->Type.AsAggregate();
			FName AttribName = AggDef->Attributes[AttribIndex].Name;
			MIR::FAttributeAssignment Assignment{ AttribName, Rhs };
			Target = Em.Aggregate(AggDef, Target, TConstArrayView<MIR::FAttributeAssignment>{ &Assignment, 1 });
		}

		// Parses binary expressions using precedence climbing. Returns the constructed left-hand side expression.
		FExpr ParseBinaryExpression(FExpr Lhs, int32 MinPrecedence)
		{
			for (;;)
			{
				int32 Operator = LookaheadId;
				int32 Precedence = GetBinaryPrecedence(Operator);
				if (Precedence < MinPrecedence)
				{
					return Lhs;
				}

				// Materialize pending swizzle since the value is consumed by a binary operator.
				ResolveSwizzle(Lhs);

				Scan();
				EE_CHECK();

				FExpr Rhs = ParsePrimaryExpression();
				EE_CHECK();

				// If next operator has higher precedence, recurse to bind it tighter.
				int32 NextPrecedence = GetBinaryPrecedence(LookaheadId);
				if (NextPrecedence > Precedence)
				{
					Rhs = ParseBinaryExpression(Rhs, Precedence + 1);
					EE_CHECK();
				}

				ResolveSwizzle(Rhs);
				Lhs.Value = Em.Operator(TokenIdToBinaryOperator(Operator), Lhs.Value, Rhs.Value);
				Lhs.LhsKind = ELhsKind::None;
				EE_CHECK();
			}
		}

		// Parses and evaluates a builtin operator function call (e.g., abs(x), lerp(a, b, t)).
		// Validates argument count against the operator's arity.
		FValueRef TryParseBuiltinCall(FStringView BuiltinName)
		{
			const MIR::EOperator* Operator = GetBuiltinFunctions().Find(BuiltinName);
			if (!Operator)
			{
				// This name does not map to a builtin operator.
				return {};
			}

			Consume('(');
			EE_CHECK();

			int32 ExpectedArgs = MIR::GetOperatorArity(*Operator);

			FValueRef Args[3] = {};
			int32 NumArgs = 0;
			if (!Peek(')'))
			{
				do
				{
					if (NumArgs >= ExpectedArgs)
					{
						break;
					}
					Args[NumArgs++] = ParseExpression().Value;
					EE_CHECK();
				} while (Accept(','));
			}

			if (NumArgs != ExpectedArgs)
			{
				Errorf(TEXT("Wrong number of arguments for '%.*s' (expected %d, got %d)."), BuiltinName.Len(), BuiltinName.GetData(), ExpectedArgs, NumArgs);
				return {};
			}

			Consume(')');
			EE_CHECK();

			return Em.Operator(*Operator, Args[0], Args[1], Args[2]);
		}

		// Parses a texture sampling method call (e.g. tex.Sample(uv)); no SamplerState arg (derived from the asset). Returns float4.
		FValueRef ParseTextureSample(FValueRef Texture)
		{
			FStringView Method{ LookaheadStr };
			Scan();
			EE_CHECK();

			Consume('(');
			EE_CHECK();

			// Parse the comma-separated argument list (up to 3: coords plus mip/derivative arguments).
			FValueRef Args[3] = {};
			int32 NumArgs = 0;
			if (!Peek(')'))
			{
				do
				{
					if (NumArgs >= 3)
					{
						Errorf(TEXT("Too many arguments for texture method '%.*s'."), Method.Len(), Method.GetData());
						return {};
					}
					Args[NumArgs++] = ParseExpression().Value;
					EE_CHECK();
				} while (Accept(','));
			}

			Consume(')');
			EE_CHECK();

			// Verifies that the method received exactly the expected number of arguments.
			auto CheckArgCount = [&](int32 Expected) -> bool
			{
				if (NumArgs != Expected)
				{
					Errorf(TEXT("Texture method '%.*s' expects %d argument(s), got %d."), Method.Len(), Method.GetData(), Expected, NumArgs);
					return false;
				}
				return true;
			};

			// Sampler mode/type come from the texture asset; backing-less textures (e.g. FExtern) fall back to a shared sampler.
			MIR::FTextureSampleAttributes Attrs{};
			if (!Texture->GetTextureObject() && Texture->IsA(MIR::VK_Extern) && Attrs.SamplerSourceMode == SSM_FromTextureAsset)
			{
				Attrs.SamplerSourceMode = SSM_Wrap_WorldGroupSettings;
			}

			// View material mip bias isn't exposed here; keep it off.
			const bool bAddViewMaterialMipBias = false;

			// Method names are matched case-sensitively, like HLSL.
			if (Method.Equals(TEXT("Sample"), ESearchCase::CaseSensitive))
			{
				if (!CheckArgCount(1)) { return {}; }
				return Em.TextureSample(Texture, Args[0], bAddViewMaterialMipBias, Attrs);
			}
			else if (Method.Equals(TEXT("SampleLevel"), ESearchCase::CaseSensitive))
			{
				if (!CheckArgCount(2)) { return {}; }
				return Em.TextureSampleLevel(Texture, Args[0], Args[1], bAddViewMaterialMipBias, Attrs);
			}
			else if (Method.Equals(TEXT("SampleBias"), ESearchCase::CaseSensitive))
			{
				if (!CheckArgCount(2)) { return {}; }
				return Em.TextureSampleBias(Texture, Args[0], Args[1], bAddViewMaterialMipBias, Attrs);
			}
			else if (Method.Equals(TEXT("SampleGrad"), ESearchCase::CaseSensitive))
			{
				if (!CheckArgCount(3)) { return {}; }
				return Em.TextureSampleGrad(Texture, Args[0], Args[1], Args[2], bAddViewMaterialMipBias, Attrs);
			}
			else if (Method.Equals(TEXT("Gather"), ESearchCase::CaseSensitive))
			{
				if (!CheckArgCount(1)) { return {}; }
				return Em.TextureGather(Texture, Args[0], MIR::ETextureReadMode::GatherRed, Attrs);
			}

			Errorf(TEXT("'%.*s' is not a sampling method (expected Sample, SampleLevel, SampleBias, SampleGrad or Gather)."), Method.Len(), Method.GetData());
			return {};
		}

		// Tries to parse an identifier as a local variable.
		// Returns the local value if found, or null if not found.
		FValueRef TryParseLocal(FStringView Ident)
		{
			if (FLocal* Local = Locals.Find(Ident))
			{
				return Local->Value;
			}
			return {};
		}

		// Tries to parse an identifier as a builtin (e.g. GameTime, BlackBody(x)); zero-arg builtins need no parens.
		FValueRef TryParseBuiltin(FStringView Ident)
		{
			const FBuiltinDesc* Desc = GetBuiltins().Find(Ident);
			if (!Desc)
			{
				return {};
			}

			// Parse the argument list if present. A builtin with no '(' is treated as a zero-argument call.
			TArray<FValueRef, TInlineAllocator<4>> Args;
			if (Accept('('))
			{
				EE_CHECK();
				if (!Peek(')'))
				{
					do
					{
						Args.Add(ParseExpression().Value);
						EE_CHECK();
					} while (Accept(','));
				}
				Consume(')');
				EE_CHECK();
			}

			if (Args.Num() < Desc->MinArgs || Args.Num() > Desc->MaxArgs)
			{
				Errorf(TEXT("'%.*s' expects %d..%d argument(s), got %d."), Ident.Len(), Ident.GetData(), Desc->MinArgs, Desc->MaxArgs, Args.Num());
				return {};
			}

			return Desc->Emit(Em, Args);
		}

		// Tries to parse an identifier as an external code declaration from the MaterialExternalCodeRegistry.
		// Returns the extern value if found, or null if not found.
		FValueRef TryParseExtern(FStringView IdentName)
		{
			const FMaterialExternalCodeDeclaration* Decl = MaterialExternalCodeRegistry::Get().FindExternalCode(FName(IdentName));
			if (!Decl)
			{
				return {};
			}

			// If the extern expects arguments, parse them.
			if (Decl->NumArguments > 0)
			{
				if (!Accept('('))
				{
					Errorf(TEXT("External declaration '%.*s' expects %d argument(s)."), IdentName.Len(), IdentName.GetData(), Decl->NumArguments);
					return {};
				}
				EE_CHECK();

				TArray<FValueRef, TInlineAllocator<4>> Args;
				if (!Peek(')'))
				{
					do
					{
						if (Args.Num() >= Decl->NumArguments)
						{
							Errorf(TEXT("Too many arguments for '%.*s' (expected %d)."), IdentName.Len(), IdentName.GetData(), Decl->NumArguments);
							return {};
						}
						Args.Add(ParseExpression().Value);
						EE_CHECK();
					} while (Accept(','));
				}

				if (Args.Num() != Decl->NumArguments)
				{
					Errorf(TEXT("Wrong number of arguments for '%.*s' (expected %d, got %d)."), IdentName.Len(), IdentName.GetData(), Decl->NumArguments, Args.Num());
					return {};
				}

				Consume(')');
				EE_CHECK();

				// Dispatch by argument count (Em.Extern is variadic template).
				switch (Args.Num())
				{
					case 1: return Em.Extern<MIR::FExternFromMaterialDecl>(FName(IdentName), Args[0]);
					case 2: return Em.Extern<MIR::FExternFromMaterialDecl>(FName(IdentName), Args[0], Args[1]);
					case 3: return Em.Extern<MIR::FExternFromMaterialDecl>(FName(IdentName), Args[0], Args[1], Args[2]);
					case 4: return Em.Extern<MIR::FExternFromMaterialDecl>(FName(IdentName), Args[0], Args[1], Args[2], Args[3]);
					default:
						Errorf(TEXT("Too many arguments for extern '%.*s' (max supported is 4)."), IdentName.Len(), IdentName.GetData());
						return {};
				}
			}

			// Zero-argument extern declaration.
			return Em.Extern<MIR::FExternFromMaterialDecl>(FName(IdentName));
		}

		// Tries to parse an identifier as a named input from EvalExpr->Inputs.
		// Returns the input value if found, or null if not found.
		FValueRef TryParseInput(FStringView IdentName)
		{
			// Find the input by name.
			int32 Index = INDEX_NONE;
			for (int32 i = 0; i < EvalExpr->Inputs.Num(); ++i)
			{
				if (EvalExpr->Inputs[i].Name == IdentName)
				{
					Index = i;
					break;
				}
			}

			if (Index == INDEX_NONE)
			{
				return {};
			}

			// Get the input value from the IR emitter.
			FValueRef Value = Em.Input(&EvalExpr->Inputs[Index].Input);
			EE_CHECK();

			// Apply type cast if the input has a declared type.
			EMaterialExpressionEvaluateType DeclaredType = EvalExpr->Inputs[Index].Type;
			if (DeclaredType != EMaterialExpressionEvaluateType::Unknown)
			{
				EMaterialValueType ValueType = MaterialExpressionEvaluateTypeToValueType(DeclaredType);
				// Texture pin types are opaque objects; the input already carries its concrete type, so don't cast.
				if (!(ValueType & MCT_Texture))
				{
					Value = Em.Cast(Value, MIR::FType::FromMaterialValueType(ValueType));
					EE_CHECK();
				}
			}

			return Value;
		}

		// Parses an aggregate constructor with {} syntax.
		// Supports either positional or named attribute initialization, but not both.
		// Positional: { float3(1,0,0), ... }
		// Named:      { .BaseColor = float3(1,0,0), ... }
		FValueRef ParseAggregateConstructor(const UMaterialAggregate* Aggregate)
		{
			const int32 NumAttributes = Aggregate->Attributes.Num();
			MIR::TTemporaryArray<MIR::FAttributeAssignment> Assignments{ NumAttributes };
			int32 NumAssignments = 0;

			Consume('{');
			EE_CHECK();

			// Parse comma-separated list of attribute initializers (trailing comma allowed).
			if (!Peek('}'))
			{
				// Detect initializer style from the first entry and enforce consistency.
				bool bNamedStyle = Peek('.');
				int32 PositionalCount = 0;

				do
				{
					FName AttributeName{};

					// EE_CHECK for named attribute syntax (.AttributeName = value).
					if (Accept('.'))
					{
						EE_CHECK();

						if (!bNamedStyle)
						{
							Errorf(TEXT("Cannot mix positional and named initializers in aggregate constructor."));
							return {};
						}

						Expect(TK_Identifier);
						EE_CHECK();

						AttributeName = FName(LookaheadStr);

						// Validate the attribute name exists in the aggregate.
						if (Aggregate->FindAttributeIndexByName(AttributeName) == INDEX_NONE)
						{
							Errorf(TEXT("'%.*s' is not an attribute of this aggregate type."), LookaheadStr.Len(), LookaheadStr.GetData());
							return {};
						}

						// EE_CHECK for duplicate named attribute.
						for (int32 i = 0; i < NumAssignments; ++i)
						{
							if (Assignments[i].Name.IsEqual(AttributeName, ENameCase::CaseSensitive))
							{
								Errorf(TEXT("Attribute '%.*s' is assigned more than once."), LookaheadStr.Len(), LookaheadStr.GetData());
								return {};
							}
						}

						Scan();
						EE_CHECK();

						Consume('=');
						EE_CHECK();
					}
					else if (bNamedStyle)
					{
						Errorf(TEXT("Cannot mix positional and named initializers in aggregate constructor."));
						return {};
					}

					// Guard against too many assignments before parsing the value expression.
					if (NumAssignments >= NumAttributes)
					{
						Errorf(TEXT("Too many arguments in aggregate constructor."));
						return {};
					}

					// Parse the attribute value.
					FValueRef Value = ParseExpression().Value;
					EE_CHECK();

					if (AttributeName.IsNone())
					{
						// Positional assignment: derive attribute name from its position.
						AttributeName = Aggregate->Attributes[PositionalCount].Name;
						PositionalCount++;
					}

					Assignments[NumAssignments++] = { AttributeName, Value };

				} while (Accept(',') && !Peek('}'));
			}

			Consume('}');
			EE_CHECK();

			// Create the aggregate with the collected assignments.
			return Em.Aggregate(Aggregate, nullptr, { Assignments.GetData(), NumAssignments });
		}

		// Parses a primary expression: literals, parenthesized expressions, identifiers, inputs, or type constructors.
		// Then applies any suffix operations like swizzling (e.g., value.xyz).
		FExpr ParsePrimaryExpression()
		{
			FExpr Expr{};
			switch (LookaheadId)
			{
				case '(':
				{
					Scan();
					EE_CHECK();

					Expr = ParseExpression();
					EE_CHECK();

					Consume(')');
					break;
				}

				case '-':
				case '!':
				case '~':
				{
					MIR::EOperator Op = (LookaheadId == '-') ? MIR::UO_Negate
						: (LookaheadId == '!') ? MIR::UO_Not
						: MIR::UO_BitwiseNot;
					Scan();
					EE_CHECK();

					FExpr Operand = ParsePrimaryExpression();
					EE_CHECK();

					ResolveSwizzle(Operand);
					Expr.Value = Em.Operator(Op, Operand.Value);
					break;
				}

				case TK_true:
				case TK_false:
					Expr.Value = Em.ConstantBool(LookaheadId == TK_true);
					Scan();
					break;

				case TK_FloatLiteral:
					Expr.Value = Em.ConstantFloat(LookaheadFloat);
					Scan();
					break;

				case TK_IntLiteral:
					Expr.Value = Em.ConstantInt(LookaheadInt);
					Scan();
					break;

				case TK_in:
				{
					Scan();
					EE_CHECK();

					Consume('[');
					EE_CHECK();

					if (!Peek(TK_IntLiteral))
					{
						Errorf(TEXT("Expected integer index in 'in[...]'."));
						return {};
					}

					int32 Index = static_cast<int32>(LookaheadInt);
					Scan();
					EE_CHECK();

					Consume(']');
					EE_CHECK();

					if (Index < 0 || Index >= EvalExpr->Inputs.Num())
					{
						Errorf(TEXT("Input index %d out of range (have %d inputs)."), Index, EvalExpr->Inputs.Num());
						return {};
					}

					Expr.Value = Em.Input(&EvalExpr->Inputs[Index].Input);
					EE_CHECK();

					// Cast to the declared type if known.
					EMaterialExpressionEvaluateType DeclaredType = EvalExpr->Inputs[Index].Type;
					if (DeclaredType != EMaterialExpressionEvaluateType::Unknown)
					{
						EMaterialValueType ValueType = MaterialExpressionEvaluateTypeToValueType(DeclaredType);
						// Texture pin types are opaque objects; the input already carries its concrete type, so don't cast.
						if (!(ValueType & MCT_Texture))
						{
							Expr.Value = Em.Cast(Expr.Value, MIR::FType::FromMaterialValueType(ValueType));
							EE_CHECK();
						}
					}
					break;
				}

				case TK_out:
				{
					Scan();
					EE_CHECK();

					Consume('[');
					EE_CHECK();

					Expect(TK_IntLiteral);
					EE_CHECK();

					int32 Index = static_cast<int32>(LookaheadInt);

					Scan();
					EE_CHECK();

					Consume(']');
					EE_CHECK();

					if (Index < 0 || Index >= Outputs.Num())
					{
						Errorf(TEXT("Output index %d out of range (have %d outputs)."), Index, Outputs.Num());
						return {};
					}

					Expr.Value = Outputs[Index];
					Expr.LhsKind = ELhsKind::Out;
					Expr.LhsIndex = Index;
					break;
				}

				case TK_Identifier:
				{
					FStringView Ident = LookaheadStr;

					Scan();
					EE_CHECK();

					// If no ( after identifier, then try to parse the local or input reference
					if (!Peek('('))
					{
						// Try to parse as a local variable.
						if (FValueRef LocalValue = TryParseLocal(Ident))
						{
							Expr.Value = LocalValue;
							Expr.LhsKind = ELhsKind::Local;
							Expr.LhsName = Ident;
							break;
						}

						// Try to parse as a named input.
						if (FValueRef InputValue = TryParseInput(Ident))
						{
							Expr.Value = InputValue;
							break;
						}
					}
					else if (FValueRef BuiltinCall = TryParseBuiltinCall(Ident))
					{
						Expr.Value = BuiltinCall;
						break;
					}

					EE_CHECK();

					// Try a builtin (e.g. GameTime, BlackBody(x)); tried regardless of a following '(' since zero-arg builtins need none.
					if (FValueRef BuiltinValue = TryParseBuiltin(Ident))
					{
						Expr.Value = BuiltinValue;
						break;
					}

					EE_CHECK();

					// Try to parse as an external code declaration (e.g. ParticleColor, VertexColor).
					if (FValueRef ExternValue = TryParseExtern(Ident))
					{
						Expr.Value = ExternValue;
						break;
					}

					EE_CHECK();
					Errorf(TEXT("Unknown identifier '%.*s'."), Ident.Len(), Ident.GetData());
					return {};
				}

				case TK_bool:
				case TK_int:
				case TK_float:
				{
					MIR::FType Type = ParseType();
					EE_CHECK();

					Expr.Value = ParsePrimitiveConstructor(Type);
					break;
				}

				case TK_FMaterialAttributes:
				{
					Scan();
					EE_CHECK();

					Expr.Value = ParseAggregateConstructor(MaterialAttributesAggregate::Get());
					break;
				}

				default:
					SyntaxError();
			}

			EE_CHECK();

			return ParsePrimaryExpressionSuffix(Expr);
		}

		// Parses and applies suffix operations: swizzles (.xyzw or .rgba) or aggregate attribute access (.AttributeName).
		// Supports chaining for swizzles (e.g., val.xxy.rg) and member access (e.g., attr.BaseColor).
		FExpr ParsePrimaryExpressionSuffix(FExpr Expr)
		{
			while (Accept('.'))
			{
				EE_CHECK();

				Expect(TK_Identifier);
				EE_CHECK();

				if (Expr.Mask.NumComponents > 0)
				{
					// Pending swizzle — compose with the next swizzle (e.g. vec.xy.x → vec.x).
					MIR::FSwizzleMask NewMask = ParseSwizzleMask();
					EE_CHECK();
					MIR::FSwizzleMask Composed;
					for (int32 i = 0; i < NewMask.NumComponents; ++i)
					{
						int32 Idx = static_cast<int32>(NewMask.Components[i]);
						if (Idx >= Expr.Mask.NumComponents)
						{
							Errorf(TEXT("Swizzle component '%s' out of range for a %d-component value."),
								   MIR::VectorComponentToString(NewMask.Components[i]), Expr.Mask.NumComponents);
							return {};
						}
						Composed.Append(Expr.Mask.Components[Idx]);
					}
					Expr.Mask = Composed;
				}
				else if (const UMaterialAggregate* Aggregate = Expr.Value->Type.AsAggregate())
				{
					int32 AttrIndex = Aggregate->FindAttributeIndexByName(FName(LookaheadStr));
					if (AttrIndex == INDEX_NONE)
					{
						Errorf(TEXT("Aggregate does not have attribute '%.*s'."), LookaheadStr.Len(), LookaheadStr.GetData());
						return {};
					}

					Expr.Value = Em.Subscript(Expr.Value, AttrIndex);
					Expr.AggregateAttribIndex = AttrIndex;
				}
				else if (Expr.Value && (Expr.Value->Type.IsTexture() || Expr.Value->Type.IsMeshPaintVirtualTexture()))
				{
					// Texture sampling method call (e.g. tex.Sample(uv)); continue the loop to allow chaining like .Sample(uv).rgb.
					Expr.Value = ParseTextureSample(Expr.Value);
					Expr.LhsKind = ELhsKind::None;
					Expr.AggregateAttribIndex = INDEX_NONE;
					EE_CHECK();
					continue;
				}
				else
				{
					// First swizzle on this value.
					Expr.Mask = ParseSwizzleMask();
				}

				EE_CHECK();
				Scan(); // Consume the identifier.
			}
			return Expr;
		}

		// Parses a vector swizzle mask from the current lookahead token (e.g., xyzw or rgba).
		MIR::FSwizzleMask ParseSwizzleMask()
		{
			// Validate swizzle mask length (max 4 components).
			if (LookaheadStr.Len() > 4)
			{
				Errorf(TEXT("Swizzle mask '%.*s' has too many components (max 4)."), LookaheadStr.Len(), LookaheadStr.GetData());
				return {};
			}

			MIR::FSwizzleMask Mask;
			for (int32 i = 0; i < LookaheadStr.Len(); ++i)
			{
				TCHAR Ch = FChar::ToLower(LookaheadStr[i]);
				switch (Ch)
				{
					case 'x': case 'r': Mask.Append(MIR::EVectorComponent::X); break;
					case 'y': case 'g': Mask.Append(MIR::EVectorComponent::Y); break;
					case 'z': case 'b': Mask.Append(MIR::EVectorComponent::Z); break;
					case 'w': case 'a': Mask.Append(MIR::EVectorComponent::W); break;
					default:
						Errorf(TEXT("Invalid swizzle character '%c' in '%.*s'."), Ch, LookaheadStr.Len(), LookaheadStr.GetData());
						return {};
				}
			}

			return Mask;
		}
	
		// Parses a type constructor call like float3(1, 2, 3). Expects '(' as lookahead token.
		FValueRef ParsePrimitiveConstructor(MIR::FType Type)
		{
			check(Type.IsPrimitive());

			Consume('(');
			EE_CHECK();

			FValueRef Args[4] = {};
			int32 NumArgs = 0;
			do
			{
				int32 NumComponents = Type.GetPrimitive().NumComponents();
				if (NumArgs == NumComponents)
				{
					Errorf(TEXT("Too many arguments for constructor (expected %d or less)."), NumComponents);
					return {};
				}
				Args[NumArgs++] = ParseExpression().Value;
				EE_CHECK();
			} while (Accept(','));

			Consume(')');
			EE_CHECK();

			FValueRef Value = (NumArgs == 1)
				? Args[0]
				: Em.Vector(Args[0], Args[1], Args[2], Args[3]);

			Value = Em.Cast(Value, Type);

			return Value;
		}

		// Parses a type specifier and returns the corresponding MIR type.
		MIR::FType ParseType()
		{
			LookaheadArity = FMath::Max(LookaheadArity, 1);

			MIR::FType Type;
			switch (LookaheadId)
			{
				case TK_auto:               Type = MIR::FType::MakeVoid(); break;
				case TK_bool:               Type = MIR::FType::MakeBoolVector(LookaheadArity); break;
				case TK_int:                Type = MIR::FType::MakeIntVector(LookaheadArity); break;
				case TK_float:              Type = MIR::FType::MakeFloatVector(LookaheadArity); break;
				case TK_FMaterialAttributes: Type = MIR::FType::MakeAggregate(MaterialAttributesAggregate::Get()); break;
				case TK_ObjectType:         Type = LookaheadType; break;
				default:
					SyntaxError();
					return {};
			}
			Scan();
			return Type;
		}

		// Validates that the current token is a semicolon or end of source.
		void ExpectEndOfStmt()
		{
			if (!Peek(';') && !Peek(TK_EndOfSource))
			{
				Errorf(TEXT("Expected ';'."));
			}
		}

		// Validates the lookahead token and consumes it, reporting an error if it doesn't match.
		void Consume(int32 TokenId)
		{
			Expect(TokenId);
			Scan();
		}

		// Returns true if the lookahead token matches and consumes it; otherwise returns false.
		bool Accept(int32 TokenId)
		{
			if (Peek(TokenId))
			{
				Scan();
				return true;
			}
			return false;
		}

		// Reports an error if the lookahead token does not match the expected token ID.
		void Expect(int32 TokenId)
		{
			if (!Peek(TokenId))
			{
				Errorf(TEXT("Unexpected token '%.*s'. Expected %s instead."), LookaheadStr.Len(), LookaheadStr.GetData(), TokenIdToString(TokenId));
			}
		}

		// Returns true if the lookahead token matches the given token ID.
		bool Peek(int32 TokenId)
		{
			return LookaheadId == TokenId;
		}

		// Reports a syntax error for an unexpected token.
		void SyntaxError()
		{
			Errorf(TEXT("Unexpected token '%.*s'."), LookaheadStr.Len(), LookaheadStr.GetData());
		}

		//---------------------------------------- Lexer ----------------------------------------

		// Scans the next token from the source code and updates lookahead state (Id, Str, Float/Int, Line, Column). Skips whitespace and comments.
		void Scan()
		{
			LookaheadId = TK_EndOfSource;
			LookaheadStr = {};
			LookaheadArity = 0;

			for (;;)
			{
				LookaheadLine = CurrLine;
				LookaheadColumn = CurrColumn;

				switch (CurrRune)
				{
					case 0:
						return;

					case ' ':
					case '\t':
					case '\r':
					case '\n':
						NextRune();
						continue;

					case '/':
						PushRune();
						if (CurrRune == '/')
						{
							// Line comment: skip until end of line.
							while (CurrRune != 0 && CurrRune != '\n')
							{
								NextRune();
							}
							LookaheadStr = {};
							continue;
						}
						else if (CurrRune == '*')
						{
							// Block comment: skip until */.
							NextRune();
							while (CurrRune != 0)
							{
								if (CurrRune == '*')
								{
									NextRune();
									if (CurrRune == '/')
									{
										NextRune();
										break;
									}
								}
								else
								{
									NextRune();
								}
							}
							LookaheadStr = {};
							continue;
						}
						else
						{
							LookaheadId = '/';
							if (AcceptRune('='))
							{
								LookaheadId = CHARTOKEN(/=);
							}
							return;
						}

						// single-character tokens
					case '(': case ')': case '{': case '}': case '[': case ']': case ';': case ',': case '?': case ':':
						LookaheadId = CurrRune;
						PushRune();
						return;

					case '.':
						PushRune();
						// If followed by a digit, it's a float literal like .5.
						if (FChar::IsDigit(CurrRune))
						{
							goto scan_number;
						}
						LookaheadId = '.';
						return;

					case '*':
						LookaheadId = CurrRune;
						PushRune();
						if (AcceptRune('='))
						{
							LookaheadId = CHARTOKEN(*=);
						}
						return;

					case '%':
						LookaheadId = CurrRune;
						PushRune();
						if (AcceptRune('='))
						{
							LookaheadId = CHARTOKEN(%=);
						}
						return;

					case '^':
						LookaheadId = CurrRune;
						PushRune();
						if (AcceptRune('='))
						{
							LookaheadId = CHARTOKEN(^=);
						}
						return;

					case '!':
						LookaheadId = CurrRune;
						PushRune();
						if (AcceptRune('='))
						{
							LookaheadId = CHARTOKEN(!=);
						}
						return;

					case '=':
						LookaheadId = CurrRune;
						PushRune();
						if (AcceptRune('='))
						{
							LookaheadId = CHARTOKEN(==);
						}
						return;

					case '~':
						LookaheadId = CurrRune;
						PushRune();
						return;

					case '<':
						LookaheadId = CurrRune;
						PushRune();
						if (AcceptRune('='))
						{
							LookaheadId = CHARTOKEN(<=);
						}
						else if (AcceptRune('<'))
						{
							LookaheadId = CHARTOKEN(<<);
							if (AcceptRune('='))
							{
								LookaheadId = CHARTOKEN(<<=);
							}
						}
						return;

					case '>':
						LookaheadId = CurrRune;
						PushRune();
						if (AcceptRune('='))
						{
							LookaheadId = CHARTOKEN(>=);
						}
						else if (AcceptRune('>'))
						{
							LookaheadId = CHARTOKEN(>>);
							if (AcceptRune('='))
							{
								LookaheadId = CHARTOKEN(>>=);
							}
						}
						return;

					case '&':
						LookaheadId = CurrRune;
						PushRune();
						if (AcceptRune('&'))
						{
							LookaheadId = CHARTOKEN(&&);
						}
						else if (AcceptRune('='))
						{
							LookaheadId = CHARTOKEN(&=);
						}
						return;

					case '|':
						LookaheadId = CurrRune;
						PushRune();
						if (AcceptRune('|'))
						{
							LookaheadId = CHARTOKEN(||);
						}
						else if (AcceptRune('='))
						{
							LookaheadId = CHARTOKEN(|=);
						}
						return;

					case '+':
					case '-':
					{
						TCHAR Op = CurrRune;
						PushRune();
						LookaheadId = Op;
						if (AcceptRune('='))
						{
							LookaheadId = (Op == '+') ? CHARTOKEN(+=) : CHARTOKEN(-=);
						}
						else if (AcceptRune(Op))
						{
							LookaheadId = (Op == '+') ? CHARTOKEN(++) : CHARTOKEN(--);
						}
						return;
					}

					case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8': case '9':
						scan_number:
					{
						FMemMark Mark(FMemStack::Get());

						// Scan digits before decimal point.
						while (FChar::IsDigit(CurrRune))
						{
							PushRune();
						}

						bool bIsFloat = false;

						// Decimal point.
						if (CurrRune == '.')
						{
							bIsFloat = true;
							PushRune();
							while (FChar::IsDigit(CurrRune))
							{
								PushRune();
							}
						}

						// Exponent.
						if (CurrRune == 'e' || CurrRune == 'E')
						{
							bIsFloat = true;
							PushRune();
							if (CurrRune == '+' || CurrRune == '-')
							{
								PushRune();
							}
							if (!FChar::IsDigit(CurrRune))
							{
								Errorf(TEXT("Expected digit in exponent."));
								return;
							}
							while (FChar::IsDigit(CurrRune))
							{
								PushRune();
							}
						}

						// Float suffix (f or F).
						if (CurrRune == 'f' || CurrRune == 'F')
						{
							bIsFloat = true;
							PushRune();
						}

						// LookaheadStr is a non-null-terminated view into Code, so copy to a
						// temporary null-terminated buffer for Atof/Atoi64.
						TCHAR* Tmp = new(FMemStack::Get()) TCHAR[LookaheadStr.Len() + 1];
						FMemory::Memcpy(Tmp, LookaheadStr.GetData(), LookaheadStr.Len() * sizeof(TCHAR));
						Tmp[LookaheadStr.Len()] = TEXT('\0');

						if (bIsFloat)
						{
							LookaheadId = TK_FloatLiteral;
							LookaheadFloat = FCString::Atof(Tmp);
						}
						else
						{
							LookaheadId = TK_IntLiteral;
							LookaheadInt = FCString::Atoi64(Tmp);
						}
						return;
					}

					case 't':
						PushRune();
						LookaheadId = TK_Identifier;
						if (AcceptRunes(TEXT("rue")))
						{
							LookaheadId = TK_true;
						}
						goto continue_scan_identifier;

					case 'f':
						PushRune();
						LookaheadId = TK_Identifier;
						if (AcceptRunes(TEXT("alse")))
						{
							LookaheadId = TK_false;
						}
						else if (AcceptRunes(TEXT("loat")))
						{
							LookaheadId = TK_float;
							if (CurrRune >= '1' && CurrRune <= '4')
							{
								LookaheadArity = CurrRune - '0';
								PushRune();
							}
						}
						goto continue_scan_identifier;

					case 'a':
						PushRune();
						LookaheadId = TK_Identifier;
						if (AcceptRunes(TEXT("uto")))
						{
							LookaheadId = TK_auto;
						}
						goto continue_scan_identifier;

					case 'F':
						PushRune();
						LookaheadId = TK_Identifier;
						if (AcceptRunes(TEXT("MaterialAttributes")))
						{
							LookaheadId = TK_FMaterialAttributes;
						}
						goto continue_scan_identifier;

					case 'b':
						PushRune();
						LookaheadId = TK_Identifier;
						if (AcceptRunes(TEXT("ool")))
						{
							LookaheadId = TK_bool;
							if (CurrRune >= '1' && CurrRune <= '4')
							{
								LookaheadArity = CurrRune - '0';
								PushRune();
							}
						}
						goto continue_scan_identifier;

					case 'i':
						PushRune();
						LookaheadId = TK_Identifier;
						if (AcceptRunes(TEXT("n")))
						{
							LookaheadId = TK_in;
							if (AcceptRune('t'))
							{
								LookaheadId = TK_int;
								if (CurrRune >= '1' && CurrRune <= '4')
								{
									LookaheadArity = CurrRune - '0';
									PushRune();
								}
							}
						}
						goto continue_scan_identifier;

					case 'o':
						PushRune();
						LookaheadId = TK_Identifier;
						if (AcceptRunes(TEXT("ut")))
						{
							LookaheadId = TK_out;
						}
						goto continue_scan_identifier;

					default:
						if (!PeekIdentifierRune(true))
						{
							Errorf(TEXT("Unexpected character '%c'."), CurrRune);
							return;
						}
						// fallthrough

						continue_scan_identifier:
							// Consume remaining identifier runes. If a keyword matched but more
							// identifier runes follow, it's just a longer identifier
							if (PeekIdentifierRune(false))
							{
								LookaheadId = TK_Identifier;
								do
								{
									PushRune();
								} while (PeekIdentifierRune(false));
							}
							// If this identifier names an opaque object type (e.g. Texture2D), reclassify it.
							if (LookaheadId == TK_Identifier)
							{
								if (const MIR::FType* ObjectType = GetObjectTypeNames().Find(LookaheadStr))
								{
									LookaheadId = TK_ObjectType;
									LookaheadType = *ObjectType;
								}
							}
							return;
				}
			}
		}

		// Advances through the current rune if it matches each character in Chunk. Returns true if all matched.
		bool AcceptRunes(const TCHAR* Chunk)
		{
			while (*Chunk && AcceptRune(*Chunk))
			{
				++Chunk;
			}
			return *Chunk == 0;
		}

		// Advances to the next rune if the current rune matches; returns true if matched.
		bool AcceptRune(TCHAR Rune)
		{
			if (CurrRune == Rune)
			{
				PushRune();
				return true;
			}
			return false;
		}

		// Returns true if the current rune is valid in an identifier (letter, digit, or underscore).
		// If bFirst is true, only letters and underscores are allowed (no leading digits).
		bool PeekIdentifierRune(bool bFirst)
		{
			if (!bFirst && FChar::IsDigit(CurrRune))
			{
				return true;
			}
			return CurrRune == '_' || FChar::IsAlpha(CurrRune);
		}

		// Extends the lookahead view to include the current rune and advances to the next rune.
		void PushRune()
		{
			if (CurrRune)
			{
				if (LookaheadStr.IsEmpty())
				{
					LookaheadStr = FStringView(&EvalExpr->Code[CurrOffset], 1);
				}
				else
				{
					LookaheadStr = FStringView(LookaheadStr.GetData(), LookaheadStr.Len() + 1);
				}
			}
			NextRune();
		}

		// Advances to the next rune in the source code, updating line and column tracking.
		void NextRune()
		{
			if (CurrRune == '\n')
			{
				++CurrLine;
				CurrColumn = 0;
			}

			++CurrOffset;
			++CurrColumn;

			if (CurrOffset >= EvalExpr->Code.Len())
			{
				CurrOffset = EvalExpr->Code.Len();
				CurrRune = 0;
			}
			else
			{
				CurrRune = EvalExpr->Code[CurrOffset];
			}
		}

		// Reports a formatted error message with current line and column location.
		template <typename... TArgs>
		void Errorf(UE::Core::TCheckedFormatString<FString::FmtCharType, TArgs...> Fmt, TArgs... Args)
		{
			FString Msg = FString::Printf(Fmt, Args...);
			Em.Errorf(TEXT("at %d:%d: %s"), LookaheadLine, LookaheadColumn, *Msg);
		}
	
		// Array of output values, one per output pin.
		TArrayView<FValueRef> Outputs;

		// Case-sensitive key funcs for FStringView map keys.
		struct FStringViewCaseSensitiveKeyFuncs : BaseKeyFuncs<TPair<FStringView, FLocal>, FStringView, false>
		{
			static const FStringView& GetSetKey(const TPair<FStringView, FLocal>& Element) { return Element.Key; }
			static bool Matches(const FStringView& A, const FStringView& B) { return A.Equals(B, ESearchCase::CaseSensitive); }
			static uint32 GetKeyHash(const FStringView& Key) { return FCrc::MemCrc32(Key.GetData(), Key.Len() * sizeof(TCHAR)); }
		};

		// Local variables declared in the code.
		TMap<FStringView, FLocal, FDefaultSetAllocator, FStringViewCaseSensitiveKeyFuncs> Locals;

		// Token ID of the current lookahead token.
		int32 LookaheadId;

		// Line number where the current token starts.
		int32 LookaheadLine;

		// Column number where the current token starts.
		int32 LookaheadColumn;

		// Substring view of Code for the current token.
		FStringView LookaheadStr;

		// Arity suffix for type tokens (e.g., 3 for float3).
		int32 LookaheadArity;

		// Resolved object type for a TK_ObjectType token (e.g. Texture2D).
		MIR::FType LookaheadType;

		union
		{
			// Float literal value.
			MIR::TFloat LookaheadFloat;

			// Integer literal value.
			MIR::TInteger LookaheadInt;
		};

		// Character offset in the source string.
		int32 CurrOffset;

		// Current line number (1-based).
		int32 CurrLine;

		// Current column number (1-based).
		int32 CurrColumn;

		// Current character being lexed.
		TCHAR CurrRune;
};

#undef EE_CHECK

#endif // WITH_EDITOR

UMaterialExpressionEvaluate::UMaterialExpressionEvaluate(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Description = TEXT("Evaluate");
	Code = TEXT("1.0");
}

#if WITH_EDITOR

void UMaterialExpressionEvaluate::Build(MIR::FEmitter& Em)
{
	FCompiler Compiler{ this, Em };
	Compiler.Run();
}

void UMaterialExpressionEvaluate::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(Description);
}

TArrayView<FExpressionInput*> UMaterialExpressionEvaluate::GetInputsView()
{
	CachedInputs.Empty(Inputs.Num());
	CachedInputs.Reserve(Inputs.Num());
	for (int32 i = 0; i < Inputs.Num(); i++)
	{
		CachedInputs.Add(&Inputs[i].Input);
	}
	return CachedInputs;
}

FExpressionInput* UMaterialExpressionEvaluate::GetInput(int32 InputIndex)
{
	if (InputIndex < Inputs.Num())
	{
		return &Inputs[InputIndex].Input;
	}
	return nullptr;
}

FName UMaterialExpressionEvaluate::GetInputName(int32 InputIndex) const
{
	if (InputIndex < Inputs.Num())
	{
		return Inputs[InputIndex].Name;
	}
	return NAME_None;
}

EMaterialValueType UMaterialExpressionEvaluate::GetInputValueType(int32 InputIndex)
{
	if (InputIndex < Inputs.Num())
	{
		return MaterialExpressionEvaluateTypeToValueType(Inputs[InputIndex].Type);
	}
	return MCT_Unknown;
}

void UMaterialExpressionEvaluate::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	FProperty* PropertyThatChanged = PropertyChangedEvent.Property;
	if (PropertyThatChanged && PropertyThatChanged->GetFName() == GET_MEMBER_NAME_CHECKED(FMaterialExpressionEvaluateInput, Name))
	{
		for (FMaterialExpressionEvaluateInput& Input : Inputs)
		{
			FString InputName = Input.Name.ToString();
			if (InputName.ReplaceInline(TEXT(" "), TEXT("")) > 0)
			{
				Input.Name = *InputName;
			}
		}
	}

	const FName PropertyName = PropertyChangedEvent.GetMemberPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(ThisClass, Inputs)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(ThisClass, NumOutputs))
	{
		if (GraphNode)
		{
			GraphNode->ReconstructNode();
		}
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
}

TSharedPtr<class SGraphNodeMaterialBase> UMaterialExpressionEvaluate::CreateCustomGraphNodeWidget()
{
	if (UMaterialGraphNode* MaterialGraphNode = Cast<UMaterialGraphNode>(GraphNode))
	{
		return SNew(SGraphNodeMaterialEvaluate, MaterialGraphNode);
	}
	return nullptr;
}

int32 UMaterialExpressionEvaluate::GetWidth() const
{
	return 240 + (ME_STD_BORDER * 2);
}

TArray<FExpressionOutput>& UMaterialExpressionEvaluate::GetOutputs()
{
	while (Outputs.Num() < NumOutputs)
	{
		Outputs.Add(FExpressionOutput(TEXT("")));
	}
	Outputs.SetNum(NumOutputs);
	return Outputs;
}

EMaterialValueType UMaterialExpressionEvaluate::GetOutputValueType(int32 OutputIndex)
{
	return MCT_Unknown;
}

bool UMaterialExpressionEvaluate::CanDeletePin(EEdGraphPinDirection PinDirection, int32 PinIndex) const
{
	if (PinDirection == EEdGraphPinDirection::EGPD_Input)
	{
		return Inputs.IsValidIndex(PinIndex);
	}
	else
	{
		return NumOutputs > 1;
	}
}

void UMaterialExpressionEvaluate::DeletePin(EEdGraphPinDirection PinDirection, int32 PinIndex)
{
	if (PinDirection == EEdGraphPinDirection::EGPD_Input)
	{
		if (Inputs.IsValidIndex(PinIndex))
		{
			Inputs.RemoveAt(PinIndex);
		}
	}
	else
	{
		if (NumOutputs > 1)
		{
			--NumOutputs;
		}
	}

	if (GraphNode)
	{
		GraphNode->ReconstructNode();
	}
}

#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE