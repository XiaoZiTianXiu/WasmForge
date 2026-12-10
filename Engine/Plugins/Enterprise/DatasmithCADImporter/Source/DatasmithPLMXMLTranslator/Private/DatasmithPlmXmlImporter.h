// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

class FDatasmithSceneSource;
class IDatasmithScene;
class IDatasmithMeshElement;
struct FDatasmithMeshElementPayload;
struct FDatasmithTessellationOptions;

namespace PlmXml
{
	class FPlmXmlMeshLoaderWithDatasmithDispatcher;
	using FPlmXmlMeshLoader = FPlmXmlMeshLoaderWithDatasmithDispatcher;
}

class FDatasmithPlmXmlImporter : FNoncopyable
{
public:
	explicit FDatasmithPlmXmlImporter(TSharedRef<IDatasmithScene> OutScene);
	~FDatasmithPlmXmlImporter();

	bool OpenFile(const FString& InFilePath, const FDatasmithSceneSource& Source, FDatasmithTessellationOptions& TessellationOptions);
	bool LoadStaticMesh(const TSharedRef<IDatasmithMeshElement> MeshElement, FDatasmithMeshElementPayload& OutMeshPayload);

	void UnloadScene();
private:
	TSharedRef<IDatasmithScene> DatasmithScene;

	TUniquePtr<PlmXml::FPlmXmlMeshLoader> MeshLoader;
	
};

