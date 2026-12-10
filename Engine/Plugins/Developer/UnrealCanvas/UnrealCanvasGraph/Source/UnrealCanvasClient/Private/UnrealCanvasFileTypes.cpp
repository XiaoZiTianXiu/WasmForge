// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasFileTypes.h"

#include "Misc/Paths.h"

namespace
{
	/** One row per family. A TMap built once beats a chain of comparisons and, more usefully, keeps
	 *  the whole table readable as a table. */
	const TMap<FString, EUnrealCanvasMediaKind>& GetExtensionTable()
	{
		static const TMap<FString, EUnrealCanvasMediaKind> Table = []
		{
			TMap<FString, EUnrealCanvasMediaKind> Map;

			auto AddAll = [&Map](std::initializer_list<const TCHAR*> Extensions, EUnrealCanvasMediaKind Kind)
			{
				for (const TCHAR* Extension : Extensions)
				{
					Map.Add(FString(Extension), Kind);
				}
			};

			AddAll({TEXT("png"), TEXT("jpg"), TEXT("jpeg"), TEXT("webp"), TEXT("bmp"), TEXT("gif"),
					TEXT("exr"), TEXT("tif"), TEXT("tiff"), TEXT("tga")}, EUnrealCanvasMediaKind::Image);
			AddAll({TEXT("mp4"), TEXT("webm"), TEXT("mov"), TEXT("avi"), TEXT("mkv")}, EUnrealCanvasMediaKind::Video);
			// DETECTION, not playback -- the question this table answers is "what is this file", and the
			// consequence of getting it wrong is not a silent viewer but a result classified as TEXT
			// (see FUnrealCanvasArtifact::FromOutputValue, which treats an unrecognised path as a literal) and
			// drawn as its own filename. `m4a` in particular is not hypothetical: the server's magic-byte
			// sniffing materialises ISO-BMFF audio under that extension, so an audio generation that came
			// back as one would have shown a string where a player belongs.
			AddAll({TEXT("wav"), TEXT("mp3"), TEXT("ogg"), TEXT("flac"), TEXT("m4a"), TEXT("pcm")},
					EUnrealCanvasMediaKind::Audio);
			AddAll({TEXT("glb"), TEXT("gltf"), TEXT("fbx"), TEXT("obj"), TEXT("usdz")}, EUnrealCanvasMediaKind::Mesh);
			// `ply` is claimed by splats rather than meshes because in Unreal Canvas it always is one: the
			// generators that emit `.ply` are splat generators, and the UE conversion cache imports it
			// through GaussianSplatFactory. A mesh `.ply` would be misfiled, and has never been seen.
			AddAll({TEXT("ply"), TEXT("spz"), TEXT("splat"), TEXT("ksplat")}, EUnrealCanvasMediaKind::Splat);
			// `markdown` and `text` are the long spellings the web's text family accepts; `json` is this
			// client's own addition and has no counterpart there.
			AddAll({TEXT("txt"), TEXT("text"), TEXT("md"), TEXT("markdown"), TEXT("json")},
					EUnrealCanvasMediaKind::Text);

			return Map;
		}();

		return Table;
	}
}

namespace UnrealCanvasFileTypes
{
	FString GetExtension(const FString& Path)
	{
		return FPaths::GetExtension(Path).ToLower();
	}

	EUnrealCanvasMediaKind KindFromExtension(const FString& Extension)
	{
		if (Extension.IsEmpty())
		{
			return EUnrealCanvasMediaKind::Unknown;
		}

		const EUnrealCanvasMediaKind* Found = GetExtensionTable().Find(Extension.ToLower());
		return Found ? *Found : EUnrealCanvasMediaKind::Unknown;
	}

	EUnrealCanvasMediaKind KindFromPath(const FString& Path)
	{
		return KindFromExtension(GetExtension(Path));
	}

	bool IsDecodableImageExtension(const FString& Extension)
	{
		// Mirrors EImageFormat's detectable set (IImageWrapper.h) rather than the image family above.
		// `gif` and `webp` are images Unreal Canvas recognises and this engine cannot decode; saying so here
		// is what lets a preview fall back honestly instead of drawing an empty tile.
		static const TSet<FString> Decodable = {
			TEXT("png"), TEXT("jpg"), TEXT("jpeg"), TEXT("bmp"), TEXT("ico"),
			TEXT("exr"), TEXT("icns"), TEXT("tga"), TEXT("hdr"), TEXT("tif"), TEXT("tiff"), TEXT("dds"),
		};

		return Decodable.Contains(Extension.ToLower());
	}

	EUnrealCanvasMediaKind KindFromDataType(FName DataType)
	{
		if (DataType.IsNone())
		{
			return EUnrealCanvasMediaKind::Unknown;
		}

		static const EUnrealCanvasMediaKind Kinds[] = {
			EUnrealCanvasMediaKind::Image, EUnrealCanvasMediaKind::Video, EUnrealCanvasMediaKind::Audio,
			EUnrealCanvasMediaKind::Mesh, EUnrealCanvasMediaKind::Splat, EUnrealCanvasMediaKind::Text
		};

		// Compared through ToString rather than against a second table, so the manifest's `dataType`
		// strings and the family names above cannot drift apart.
		const FString Name = DataType.ToString();
		for (const EUnrealCanvasMediaKind Kind : Kinds)
		{
			if (Name.Equals(ToString(Kind), ESearchCase::IgnoreCase))
			{
				return Kind;
			}
		}
		return EUnrealCanvasMediaKind::Unknown;
	}

	FString ToString(EUnrealCanvasMediaKind Kind)
	{
		switch (Kind)
		{
		case EUnrealCanvasMediaKind::Image: return TEXT("image");
		case EUnrealCanvasMediaKind::Video: return TEXT("video");
		case EUnrealCanvasMediaKind::Audio: return TEXT("audio");
		case EUnrealCanvasMediaKind::Mesh:  return TEXT("mesh");
		case EUnrealCanvasMediaKind::Splat: return TEXT("splat");
		case EUnrealCanvasMediaKind::Text:  return TEXT("text");
		default:                      return FString();
		}
	}
}
