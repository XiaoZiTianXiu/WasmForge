// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreMinimal.h"
#include "Math/IntVector.h"

namespace Nanite
{

class FTessellationTable
{
public:
	static constexpr uint32 BarycentricMax = 1 << 15;
	static constexpr uint32 PackedTextureWidth = 256u;

	TArray< FUintVector2 >	OffsetTable;
	TArray< uint32 >		VertsAndIndexes;

public:
				FTessellationTable();
	 int32		GetPattern( FIntVector TessFactors ) const;

	uint32		GetNumVerts( int32 Pattern ) const;
	uint32		GetNumTris( int32 Pattern ) const;

	/**
	 * Packs OffsetTable (2 uint32 elements per entry) followed by VertsAndIndexes into a 2D PF_R32_UINT row-major
	 * buffer of width PackedTextureWidth, returning the element index where VertsAndIndexes begins.
	 */
	uint32		GetPackedTextureData( TArray< uint32 >& OutData, FIntPoint& OutExtent ) const;

private:
	FIntVector	GetBarycentrics( uint32 Vert ) const;
	void		SnapAtEdges( FIntVector& Barycentrics, const FIntVector& TessFactors ) const;

	void		AddPatch( const FIntVector& TessFactors );
	void		AddToVertsAndIndices( bool bImmediate, const FIntVector& TessFactors );

	void		ConstrainToCacheWindow();
	void		ConstrainForImmediateTessellation();

	void		WriteSVG( const FIntVector& TessFactors );

	TArray< uint32 >		Verts;
	TArray< uint32 >		Indexes;
};

inline uint32 FTessellationTable::GetNumVerts( int32 Pattern ) const
{
	return	OffsetTable[ Pattern + 1 ].X -
			OffsetTable[ Pattern ].X;
}

inline uint32 FTessellationTable::GetNumTris( int32 Pattern ) const
{
	return	OffsetTable[ Pattern + 1 ].Y -
			OffsetTable[ Pattern ].Y;
}

} // namespace Nanite