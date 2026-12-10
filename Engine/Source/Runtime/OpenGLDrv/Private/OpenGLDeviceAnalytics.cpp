// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenGLDeviceAnalytics.h"
#include "OpenGLDrv.h"
#include "OpenGLDrvPrivate.h"
#include "RenderingThread.h"
#include "Hash/Fnv.h"

namespace RHI::DeviceAnalytics
{
#if !UE_BUILD_SHIPPING
static_assert(VerifyKeysAreUnique(GOpenGLDeviceAnalyticsKeyValues));
#endif

using EKey = EOpenGLDeviceAnalyticsKey;

static void ProbeInt(FRHIDeviceAnalytics& Out, const EKey Key, const GLenum Enum)
{
	GLint Value = 0;
	glGetIntegerv(Enum, &Value);
	if (glGetError() == 0)
	{
		Out.Add(Key, static_cast<int32>(Value));
	}
}

static void ProbeInt64(FRHIDeviceAnalytics& Out, const EKey Key, const GLenum Enum)
{
	GLint64 Value = 0;
	glGetInteger64v(Enum, &Value);
	if (glGetError() == 0)
	{
		Out.Add(Key, static_cast<int64>(Value));
	}
}

static void ProbeFloat(FRHIDeviceAnalytics& Out, const EKey Key, const GLenum Enum)
{
	GLfloat Value = 0.0f;
	glGetFloatv(Enum, &Value);
	if (glGetError() == 0)
	{
		Out.Add(Key, static_cast<float>(Value));
	}
}

static void ProbeString(FRHIDeviceAnalytics& Out, const EKey Key, const GLenum Enum)
{
	const GLubyte* S = glGetString(Enum);
	if (glGetError() == 0 && S)
	{
		Out.Add(Key, StringCast<TCHAR>(reinterpret_cast<const ANSICHAR*>(S)).Get());
	}
}

static void ProbeIndexed3(FRHIDeviceAnalytics& Out, const EKey BaseKey, const GLenum Enum)
{
	for (GLuint i = 0; i < 3; ++i)
	{
		GLint Value = 0;
		glGetIntegeri_v(Enum, i, &Value);
		if (glGetError() == 0)
		{
			Out.Add(static_cast<EKey>(static_cast<uint32>(BaseKey) + i), static_cast<int32>(Value));
		}
	}
}

#define GL_DEVICE_ANALYTICS_PROBE(Out, Name, Enum, Num, Type) \
	Probe##Type(Out, EKey::Name, static_cast<GLenum>(Enum));

#define GL_DEVICE_ANALYTICS_PROBE_INDEXED3(Out, Name, Enum, Num) \
	ProbeIndexed3(Out, EKey::Name##_0, static_cast<GLenum>(Enum));

#if PLATFORM_ANDROID

struct FFormatCapsBit
{
	const GLenum Pname;
	const uint32 Bit;
};

static constexpr FFormatCapsBit GFormatCapsBits[] =
{
	{ 0x8289 /*GL_FRAMEBUFFER_RENDERABLE*/,         1  },
	{ 0x828A /*GL_FRAMEBUFFER_RENDERABLE_LAYERED*/, 2  },
	{ 0x828B /*GL_FRAMEBUFFER_BLEND*/,              3  },
	{ 0x829A /*GL_FILTER*/,                         4  },
	{ 0x8295 /*GL_AUTO_GENERATE_MIPMAP*/,           5  },
	{ 0x8294 /*GL_MANUAL_GENERATE_MIPMAP*/,         6  },
	{ 0x8286 /*GL_COLOR_RENDERABLE*/,               7  },
	{ 0x8287 /*GL_DEPTH_RENDERABLE*/,               8  },
	{ 0x8288 /*GL_STENCIL_RENDERABLE*/,             9  },
	{ 0x829B /*GL_VERTEX_TEXTURE*/,                 10 },
	{ 0x829C /*GL_TESS_CONTROL_TEXTURE*/,           11 },
	{ 0x829D /*GL_TESS_EVALUATION_TEXTURE*/,        12 },
	{ 0x829E /*GL_GEOMETRY_TEXTURE*/,               13 },
	{ 0x829F /*GL_FRAGMENT_TEXTURE*/,               14 },
	{ 0x82A0 /*GL_COMPUTE_TEXTURE*/,                15 },
	{ 0x82A1 /*GL_TEXTURE_SHADOW*/,                 16 },
	{ 0x82A2 /*GL_TEXTURE_GATHER*/,                 17 },
	{ 0x82A3 /*GL_TEXTURE_GATHER_SHADOW*/,          18 },
	{ 0x82A4 /*GL_SHADER_IMAGE_LOAD*/,              19 },
	{ 0x82A5 /*GL_SHADER_IMAGE_STORE*/,             20 },
	{ 0x82A6 /*GL_SHADER_IMAGE_ATOMIC*/,            21 },
	{ 0x828C /*GL_READ_PIXELS*/,                    22 },
	{ 0x8293 /*GL_MIPMAP*/,                         23 },
};

static void ProbeFormatCaps(FRHIDeviceAnalytics& Out, const EKey Key, const GLenum Target, const GLenum Format)
{
	GLint Supported = 0;
	glGetInternalformativ(Target, Format, 0x826F /*GL_INTERNALFORMAT_SUPPORTED*/, 1, &Supported);
	if (glGetError() != 0 || !Supported)
	{
		return;
	}

	uint32 Bits = 1u; // bit 0 = supported
	for (const FFormatCapsBit& Probe : GFormatCapsBits)
	{
		GLint Val = 0;
		glGetInternalformativ(Target, Format, Probe.Pname, 1, &Val);
		if (glGetError() == 0 && Val != GL_NONE)
		{
			Bits |= (1u << Probe.Bit);
		}
	}

	Out.Add(Key, static_cast<int32>(Bits));
}

#define GL_DEVICE_ANALYTICS_PROBE_FMT_CAPS(Out, Name, Target, Format, Num) \
	ProbeFormatCaps(Out, EKey::Name, static_cast<GLenum>(Target), static_cast<GLenum>(Format));

#else

#define GL_DEVICE_ANALYTICS_PROBE_FMT_CAPS(Out, Name, Target, Format, Num) // glGetInternalformativ is not supported

#endif

static bool MapKnownExtension(const uint32 ExtensionNameHash, EKey& OutKey)
{
	#define GL_DEVICE_ANALYTICS_EXT_CASE(Out, Prefix, Name, Num) \
	case UE::HashStringFNV1a32("GL_" #Name): \
	{ \
		OutKey = EKey::RHI_CONCAT(Prefix, Name); \
		return true; \
	}

	switch (ExtensionNameHash)
	{
		GL_DEVICE_ANALYTICS_KEYS_EXT(GL_DEVICE_ANALYTICS_EXT_CASE, _)
		default:
			return false;
	}

	#undef GL_DEVICE_ANALYTICS_EXT_CASE
}

static bool MapKnownSpvExtension(const uint32 ExtensionNameHash, EKey& OutKey)
{
	#define GL_DEVICE_ANALYTICS_SPV_EXT_CASE(Out, Prefix, Name, Num) \
	case UE::HashStringFNV1a32("SPV_" #Name): \
	{ \
		OutKey = EKey::RHI_CONCAT(Prefix, Name); \
		return true; \
	}

	switch (ExtensionNameHash)
	{
		GL_DEVICE_ANALYTICS_KEYS_SPV_EXT(GL_DEVICE_ANALYTICS_SPV_EXT_CASE, _)
		default:
			return false;
	}

	#undef GL_DEVICE_ANALYTICS_SPV_EXT_CASE
}

static bool MapKnownCompressedFormat(const uint32 FormatEnum, EKey& OutKey)
{
	#define GL_DEVICE_ANALYTICS_COMPRESSED_CASE(Out, Name, Enum, Num) \
	case Enum: \
	{ \
		OutKey = EKey::Name; \
		return true; \
	}

	switch (FormatEnum)
	{
		GL_DEVICE_ANALYTICS_KEYS_COMPRESSED(GL_DEVICE_ANALYTICS_COMPRESSED_CASE, _)
		default:
			return false;
	}

	#undef GL_DEVICE_ANALYTICS_COMPRESSED_CASE
}

static void DumpExtensions(FRHIDeviceAnalytics& Out)
{
	auto AddExtension = [&Out](const ANSICHAR* S)
	{
		if (!S || *S == '\0')
		{
			return;
		}

		EKey Key;
		if (MapKnownExtension(UE::HashStringFNV1a32(FAnsiStringView(S)), Key))
		{
			Out.Add(Key, 1);
		}
		else
		{
			TStringBuilder<128> KeyStr;
			KeyStr << TEXT("ext.") << StringCast<TCHAR>(S).Get();
			Out.Add(KeyStr.ToView(), 1);
		}
	};

	if (FOpenGL::SupportsIndexedExtensions())
	{
		GLint NumExtensions = 0;
		glGetIntegerv(GL_NUM_EXTENSIONS, &NumExtensions);
		if (glGetError() != 0)
		{
			return;
		}

		for (GLint i = 0; i < NumExtensions; ++i)
		{
			const ANSICHAR* S = FOpenGL::GetStringIndexed(GL_EXTENSIONS, static_cast<GLuint>(i));
			if (glGetError() != 0 || !S)
			{
				continue;
			}

			AddExtension(S);
		}
	}
	else
	{
		const ANSICHAR* AllExtensions = reinterpret_cast<const ANSICHAR*>(glGetString(GL_EXTENSIONS));
		if (glGetError() != 0 || AllExtensions == nullptr)
		{
			return;
		}

		TAnsiStringBuilder<128> Token;
		for (const ANSICHAR* Cursor = AllExtensions; ; ++Cursor)
		{
			const ANSICHAR Ch = *Cursor;
			if (Ch == ' ' || Ch == '\0')
			{
				if (Token.Len() > 0)
				{
					AddExtension(Token.ToString());
					Token.Reset();
				}

				if (Ch == '\0')
				{
					break;
				}
			}
			else
			{
				Token.AppendChar(Ch);
			}
		}
	}
}

static void DumpCompressedFormats(FRHIDeviceAnalytics& Out)
{
	GLint NumCompressed = 0;
	glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &NumCompressed);
	if (glGetError() != 0 || NumCompressed <= 0 || NumCompressed >= 1024)
	{
		return;
	}

	TArray<GLint> Formats;
	Formats.SetNumZeroed(NumCompressed);
	glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, Formats.GetData());
	if (glGetError() != 0)
	{
		return;
	}

	for (GLint Fmt : Formats)
	{
		EKey Key;
		if (MapKnownCompressedFormat(static_cast<uint32>(Fmt), Key))
		{
			Out.Add(Key, 1);
		}
		else
		{
			TStringBuilder<64> KeyStr;
			KeyStr.Appendf(TEXT("compressed.0x%04X"), static_cast<uint32>(Fmt));
			Out.Add(KeyStr.ToView(), 1);
		}
	}
}

static void DumpSpirvExtensions(FRHIDeviceAnalytics& Out)
{
	// SPIR-V extensions can only be enumerated via the indexed accessor (glGetStringi)
	if (!FOpenGL::SupportsIndexedExtensions())
	{
		return;
	}

	GLint NumSpirvExt = 0;
	glGetIntegerv(0x9554 /*GL_NUM_SPIR_V_EXTENSIONS*/, &NumSpirvExt);
	if (glGetError() != 0)
	{
		return;
	}

	for (GLint i = 0; i < NumSpirvExt; ++i)
	{
		const ANSICHAR* S = FOpenGL::GetStringIndexed(0x9553 /*GL_SPIR_V_EXTENSIONS*/, static_cast<GLuint>(i));
		if (glGetError() != 0 || !S)
		{
			continue;
		}

		EKey Key;
		if (MapKnownSpvExtension(UE::HashStringFNV1a32(FAnsiStringView(S)), Key))
		{
			Out.Add(Key, 1);
		}
		else
		{
			TStringBuilder<128> KeyStr;
			KeyStr << TEXT("spirv.ext.") << StringCast<TCHAR>(S).Get();
			Out.Add(KeyStr.ToView(), 1);
		}
	}
}

// Cross-RHI globals from GRHIGlobals. The actual emission lives in the RHI
// module (RHIDeviceAnalytics.cpp) so all backends share one implementation;
// this wrapper exists for symmetry with the Dump* family above.
static void DumpCore(FRHIDeviceAnalytics& Out)
{
	DumpGlobals(Out);
}

static void PopulateOpenGLDeviceAnalytics_GLThread(FRHIDeviceAnalytics& Out)
{
	check(IsInRenderingThread() || IsInRHIThread());

	Out.SchemaVersion = GetRHIDeviceAnalyticsCombinedSchemaVersion(RHIDeviceAnalyticsBaseSchemaVersion, RHIDeviceAnalyticsOpenGLSchemaVersion);

	DumpCore(Out);

	GL_DEVICE_ANALYTICS_KEYS         (GL_DEVICE_ANALYTICS_PROBE,          Out)
	GL_DEVICE_ANALYTICS_KEYS_INDEXED3(GL_DEVICE_ANALYTICS_PROBE_INDEXED3, Out)
	GL_DEVICE_ANALYTICS_KEYS_FMT_CAPS(GL_DEVICE_ANALYTICS_PROBE_FMT_CAPS, Out)

	DumpCompressedFormats(Out);
	DumpExtensions(Out);
	DumpSpirvExtensions(Out);
}

#undef GL_DEVICE_ANALYTICS_PROBE_FMT_CAPS
#undef GL_DEVICE_ANALYTICS_PROBE_INDEXED3
#undef GL_DEVICE_ANALYTICS_PROBE

}

void FOpenGLDynamicRHI::RHIGetDeviceAnalytics(FRHIDeviceAnalytics& OutDeviceAnalytics) const
{
	if (PlatformOpenGLThreadHasRenderingContext())
	{
		RHI::DeviceAnalytics::PopulateOpenGLDeviceAnalytics_GLThread(OutDeviceAnalytics);
		return;
	}

	ENQUEUE_RENDER_COMMAND(GetOpenGLDeviceAnalytics)([&OutDeviceAnalytics](FRHICommandListImmediate& RHICmdList)
	{
			RHICmdList.EnqueueLambda([&OutDeviceAnalytics](FRHICommandListImmediate&)
			{
					RHI::DeviceAnalytics::PopulateOpenGLDeviceAnalytics_GLThread(OutDeviceAnalytics);
			});
			RHICmdList.ImmediateFlush(EImmediateFlushType::FlushRHIThread);
	});
	FlushRenderingCommands();
}
