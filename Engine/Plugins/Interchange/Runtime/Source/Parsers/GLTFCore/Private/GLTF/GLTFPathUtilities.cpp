// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GLTFPathUtilities.h"

#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "InterchangeGLTFPathUtilities"

namespace GLTF
{
	bool ResolveExternalResourcePath(const FString& BaseDirectory, const FString& DecodedURI, const FText& ResourceType, TArray<FLogMessage>& Messages, FString& OutFullPath)
	{
		OutFullPath.Reset();

		if (DecodedURI.IsEmpty())
		{
			// Nothing to resolve; also avoids "BaseDirectory / \"\"" silently yielding the base directory itself.
			Messages.Emplace(EMessageSeverity::Error, FText::Format(LOCTEXT("ExternalURIEmpty", "Cannot resolve external {0} URI: the URI is empty."), ResourceType));
			return false;
		}

		if (BaseDirectory.IsEmpty())
		{
			// No base directory to resolve an external URI against (e.g. an in-memory buffer, or a source path with no directory component).
			Messages.Emplace(EMessageSeverity::Error, FText::Format(LOCTEXT("ExternalURINoBasePath", "Cannot resolve external {0} URI '{1}': the glTF has no base directory to resolve it against."), ResourceType, FText::FromString(DecodedURI)));
			return false;
		}

		const FString FullPath = BaseDirectory / DecodedURI;
		if (!FPaths::IsUnderDirectory(FullPath, BaseDirectory))
		{
			// Reject URIs that resolve outside the glTF's own directory (path traversal, CWE-22).
			Messages.Emplace(EMessageSeverity::Error, FText::Format(LOCTEXT("ExternalURIOutsideOfBaseFolder", "Path traversal blocked for {0} URI '{1}': it points outside the glTF directory."), ResourceType, FText::FromString(DecodedURI)));
			return false;
		}

		OutFullPath = FullPath;
		return true;
	}
}  // namespace GLTF

#undef LOCTEXT_NAMESPACE
