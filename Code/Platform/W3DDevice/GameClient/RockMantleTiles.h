/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RockMantleTiles.h ------------------------------------------------------------------------------
//
// Vertex buffers of the rock mantle (Engine/RockMantle.h), one per square of ROCK_MANTLE_TILE_CELLS cells of
// the map that contains steep ground.
// The tiles are fixed to the map, not to the drawn window, so scrolling builds nothing again. A tile is rebuilt when the
// heights or the mask in its reach change. Tiles of the drawn window are always finished before they are drawn, the
// rest of the map follows a few tiles per frame.
//
// The mask is a TerrainTessMask of its own: no mantle under water, on roads and bridges and under buildings.
// ------------------------------------------------------------------------------------------------

#pragma once

#include <memory>
#include <vector>

#include "Lib/BaseType.h"
#include "aabox.h"

class CameraClass;
class DeviceIndexBufferClass;
class DeviceVertexBufferClass;
class TerrainTessMask;
class TextureClass;
class WorldHeightMap;

class RockMantleTiles
{
public:
	RockMantleTiles();
	~RockMantleTiles();
	RockMantleTiles(const RockMantleTiles&) = delete;
	RockMantleTiles& operator=(const RockMantleTiles&) = delete;

	/// Brings the tiles of the window (first and last cell, map indices) up to date. heightVersion changes with every
	/// change of the height field, atlas with the texture coordinates.
	void update(WorldHeightMap *map, UnsignedInt heightVersion, const TextureClass *atlas, Real strength,
		Int firstX, Int firstY, Int lastX, Int lastY);

	enum DrawMode
	{
		DRAW_VISIBLE,		///< the tiles in the view
		DRAW_ALL,			///< and those outside it as shadow casters
		DRAW_CASTERS		///< all of them only as shadow casters
	};
	/// Draws the tiles of the window with the current shader.
	void draw(CameraClass *camera, DrawMode mode);

private:
	struct Tile
	{
		DeviceVertexBufferClass *buffer = nullptr;	///< missing: nothing steep here
		Int cells = 0;
		AABoxClass bounds;
		UnsignedInt inputs = 0;		///< checksum of the heights and the mask the tile was built from
		Bool stale = TRUE;
	};

	void release();
	void checkInputs();				///< marks the tiles whose heights or mask changed
	UnsignedInt inputsOf(Int tileX, Int tileY) const;
	void build(const std::vector<Int> &tiles);
	void reportCells() const;		///< the textures of the map cells to the render device

	WorldHeightMap *m_map = nullptr;	///< only compared and read during update
	const TextureClass *m_atlas = nullptr;	///< only compared
	Real m_strength = 0.0f;
	UnsignedInt m_heightVersion = 0;
	UnsignedInt m_maskVersion = 0;
	Int m_width = 0, m_height = 0;		///< grid points
	Int m_tilesX = 0, m_tilesY = 0;
	Int m_windowX0 = 0, m_windowY0 = 0, m_windowX1 = -1, m_windowY1 = -1;	///< tiles
	Bool m_reported = FALSE;
	Bool m_cellsSent = FALSE;			///< reportCells() was called for this map
	Int m_cellsWait = 0;				///< updates until reportCells() is tried again
	std::vector<Tile> m_tiles;
	std::unique_ptr<TerrainTessMask> m_mask;
	DeviceIndexBufferClass *m_indexBuffer = nullptr;
};
