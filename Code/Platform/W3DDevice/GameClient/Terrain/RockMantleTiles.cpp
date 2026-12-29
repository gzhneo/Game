/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RockMantleTiles.cpp -- see RockMantleTiles.h.

#include "W3DDevice/GameClient/RockMantleTiles.h"

#include <chrono>
#include <stdio.h>
#include <string.h>

#include "Common/GameEngine.h"
#include "Engine/JobSystem.h"
#include "Engine/RockMantle.h"
#include "W3DDevice/GameClient/TerrainTessMask.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/Buffers/indexbuffer.h"
#include "WW3D2/Buffers/vertexbuffer.h"
#include "WW3D2/Common/renderdevice.h"
#include "WW3D2/Scene/camera.h"

namespace
{
	const Int TILE = Engine::ROCK_MANTLE_TILE_CELLS;
	const Int CELLS_RETRY = 60;
	const size_t TILES_AHEAD = 4;		///< tiles outside the window per frame
	/// Position, color and two texture coordinates with four parts, see RockMantleVertex.
	const unsigned MANTLE_FVF = WW3D_FVF_XYZ | WW3D_FVF_DIFFUSE | WW3D_FVF_TEX2 | WW3D_FVF_TEXCOORDSIZE4(0) | WW3D_FVF_TEXCOORDSIZE4(1);

	void readCell(void *user, int x, int y, Engine::RockMantleCell &cell)
	{
		WorldHeightMap *map = static_cast<WorldHeightMap *>(user);
		Bool flip = false;
		map->getUVData(x - map->getDrawOrgX(), y - map->getDrawOrgY(), cell.u0, cell.v0, false);
		map->getAlphaUVData(x - map->getDrawOrgX(), y - map->getDrawOrgY(), cell.u1, cell.v1, cell.alpha, &flip, false);
		cell.flip = flip != 0;
	}
}

RockMantleTiles::RockMantleTiles() : m_mask(std::make_unique<TerrainTessMask>(FALSE))
{
}

RockMantleTiles::~RockMantleTiles()
{
	release();
	REF_PTR_RELEASE(m_indexBuffer);
}

void RockMantleTiles::release()
{
	for (Tile &tile : m_tiles)
		REF_PTR_RELEASE(tile.buffer);
	m_tiles.clear();
	m_windowX1 = m_windowY1 = -1;
}

UnsignedInt RockMantleTiles::inputsOf(Int tileX, Int tileY) const
{
	const Int reach = Engine::ROCK_MANTLE_REACH;
	const Int x0 = max(tileX * TILE - reach, 0), x1 = min(tileX * TILE + TILE + reach, m_width - 1);
	const Int y0 = max(tileY * TILE - reach, 0), y1 = min(tileY * TILE + TILE + reach, m_height - 1);
	const UnsignedByte *arrays[2] = { m_map->getDataPtr(), m_mask->getMask() };
	UnsignedInt sum = 2166136261u;
	for (const UnsignedByte *data : arrays) {
		if (!data)
			continue;
		for (Int y = y0; y <= y1; ++y)
			for (Int x = x0; x <= x1; ++x)
				sum = (sum ^ data[y * m_width + x]) * 16777619u;
	}
	return sum;
}

void RockMantleTiles::checkInputs()
{
	for (Int y = 0; y < m_tilesY; ++y)
		for (Int x = 0; x < m_tilesX; ++x) {
			Tile &tile = m_tiles[static_cast<size_t>(y * m_tilesX + x)];
			if (!tile.stale && tile.inputs != inputsOf(x, y))
				tile.stale = TRUE;
		}
}

void RockMantleTiles::build(const std::vector<Int> &tiles)
{
	Engine::RockMantleField field;
	field.heights = m_map->getDataPtr();
	field.mask = m_mask->getMask();
	field.width = m_width;
	field.height = m_height;
	field.border = m_map->getBorderSizeInline();
	std::vector<Engine::RockMantleTile> meshes(tiles.size());
	Engine::parallelFor(tiles.size(), 1, [&](size_t begin, size_t end) {
		for (size_t i = begin; i < end; ++i)
			Engine::buildRockMantleTile(field, (tiles[i] % m_tilesX) * TILE, (tiles[i] / m_tilesX) * TILE, TILE, TILE, m_strength,
				&readCell, m_map, meshes[i]);
	});
	for (size_t i = 0; i < tiles.size(); ++i) {
		Tile &tile = m_tiles[static_cast<size_t>(tiles[i])];
		const Engine::RockMantleTile &mesh = meshes[i];
		REF_PTR_RELEASE(tile.buffer);
		tile.stale = FALSE;
		tile.inputs = inputsOf(tiles[i] % m_tilesX, tiles[i] / m_tilesX);
		tile.cells = mesh.cells;
		if (mesh.cells == 0)
			continue;
		tile.bounds.Init_Min_Max(Vector3(mesh.lo[0], mesh.lo[1], mesh.lo[2]), Vector3(mesh.hi[0], mesh.hi[1], mesh.hi[2]));
		tile.buffer = NEW_REF(DeviceVertexBufferClass, (MANTLE_FVF, static_cast<unsigned>(mesh.vertices.size()), DeviceVertexBufferClass::USAGE_DEFAULT));
		DeviceVertexBufferClass::WriteLockClass lock(tile.buffer);
		memcpy(lock.Get_Vertex_Array(), mesh.vertices.data(), mesh.vertices.size() * sizeof(Engine::RockMantleVertex));
	}
}

void RockMantleTiles::reportCells() const
{
	std::vector<RenderTerrainCellTexture> cells(static_cast<size_t>(m_width) * static_cast<size_t>(m_height));
	for (Int y = 0; y < m_height - 1; ++y)
		for (Int x = 0; x < m_width - 1; ++x) {
			Engine::RockMantleCell cell;
			readCell(m_map, x, y, cell);
			RenderTerrainCellTexture &out = cells[static_cast<size_t>(y * m_width + x)];
			out.u0 = 0.25f * (cell.u0[0] + cell.u0[1] + cell.u0[2] + cell.u0[3]);
			out.v0 = 0.25f * (cell.v0[0] + cell.v0[1] + cell.v0[2] + cell.v0[3]);
			out.u1 = 0.25f * (cell.u1[0] + cell.u1[1] + cell.u1[2] + cell.u1[3]);
			out.v1 = 0.25f * (cell.v1[0] + cell.v1[1] + cell.v1[2] + cell.v1[3]);
			out.blend = static_cast<float>(cell.alpha[0] + cell.alpha[1] + cell.alpha[2] + cell.alpha[3]) / (4.0f * 255.0f);
		}
	RenderDevice::Set_Terrain_Ground_Cells(cells.data(), m_width, m_height);
}

void RockMantleTiles::update(WorldHeightMap *map, UnsignedInt heightVersion, const TextureClass *atlas, Real strength,
	Int firstX, Int firstY, Int lastX, Int lastY)
{
	if (map != m_map || atlas != m_atlas || strength != m_strength || map->getXExtent() != m_width || map->getYExtent() != m_height) {
		release();
		m_map = map;
		m_atlas = atlas;
		m_strength = strength;
		m_width = map->getXExtent();
		m_height = map->getYExtent();
		m_tilesX = (m_width > 1) ? (m_width - 2) / TILE + 1 : 0;
		m_tilesY = (m_height > 1) ? (m_height - 2) / TILE + 1 : 0;
		m_tiles.resize(static_cast<size_t>(m_tilesX) * static_cast<size_t>(m_tilesY));
		m_heightVersion = heightVersion;
		m_reported = FALSE;
		m_cellsSent = FALSE;
		m_cellsWait = 0;
	}
	// The render device may not have the height field or the detail table of the map yet, or was lost: try again, but not
	// with every frame.
	if (m_cellsWait > 0)
		--m_cellsWait;
	else if (!m_cellsSent || RenderDevice::Terrain_Ground_Cells_Missing()) {
		reportCells();
		m_cellsSent = TRUE;
		m_cellsWait = CELLS_RETRY;
	}
	m_mask->update(map, nullptr, 0);
	if (heightVersion != m_heightVersion || m_mask->getVersion() != m_maskVersion) {
		m_heightVersion = heightVersion;
		m_maskVersion = m_mask->getVersion();
		checkInputs();
	}
	if (m_tiles.empty())
		return;
	m_windowX0 = max(firstX, 0) / TILE;
	m_windowY0 = max(firstY, 0) / TILE;
	m_windowX1 = min(lastX / TILE, m_tilesX - 1);
	m_windowY1 = min(lastY / TILE, m_tilesY - 1);

	std::vector<Int> now, ahead;
	size_t waiting = 0;
	for (Int i = 0; i < static_cast<Int>(m_tiles.size()); ++i) {
		if (!m_tiles[static_cast<size_t>(i)].stale)
			continue;
		const Int x = i % m_tilesX, y = i / m_tilesX;
		if (x >= m_windowX0 && x <= m_windowX1 && y >= m_windowY0 && y <= m_windowY1)
			now.push_back(i);
		else if (ahead.size() < TILES_AHEAD)
			ahead.push_back(i);
		else
			++waiting;
	}
	now.insert(now.end(), ahead.begin(), ahead.end());
	if (now.empty())
		return;
	if (!m_indexBuffer) {
		const Int cells = TILE * TILE;
		m_indexBuffer = NEW_REF(DeviceIndexBufferClass, (static_cast<unsigned>(cells * Engine::ROCK_MANTLE_CELL_INDICES)));
		DeviceIndexBufferClass::WriteLockClass lock(m_indexBuffer);
		Engine::fillRockMantleIndices(lock.Get_Index_Array(), cells);
	}
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	build(now);
	if (!m_reported && waiting == 0) {
		m_reported = TRUE;
		Int cells = 0, filled = 0;
		for (const Tile &tile : m_tiles) {
			cells += tile.cells;
			filled += tile.buffer != nullptr;
		}
		char line[160];
		snprintf(line, sizeof(line), "ROCKMANTLE tiles %d of %d cells %d vertex_kb %d last_build_ms %.1f", filled, static_cast<Int>(m_tiles.size()), cells,
			static_cast<Int>(static_cast<size_t>(cells) * Engine::ROCK_MANTLE_CELL_VERTICES * sizeof(Engine::RockMantleVertex) / 1024),
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
		DEBUG_LOG(("%s\n", line));
		GameEngine_RunnerLog(line);
	}
}

void RockMantleTiles::draw(CameraClass *camera, DrawMode mode)
{
	if (!m_indexBuffer)
		return;
	RenderDevice::Set_Index_Buffer(m_indexBuffer, 0);
	for (Int y = m_windowY0; y <= m_windowY1; ++y)
		for (Int x = m_windowX0; x <= m_windowX1; ++x) {
			const Tile &tile = m_tiles[static_cast<size_t>(y * m_tilesX + x)];
			if (!tile.buffer)
				continue;
			const Bool outside = camera && camera->Cull_Box(tile.bounds);
			if (outside && mode == DRAW_VISIBLE)
				continue;
			const Bool casterOnly = outside || mode == DRAW_CASTERS;
			RenderDevice::Set_Vertex_Buffer(tile.buffer);
			if (casterOnly)
				RenderDevice::Set_Shadow_Caster_Only(true);
			RenderDevice::Draw_Triangles(0, static_cast<unsigned>(tile.cells * Engine::ROCK_MANTLE_CELL_INDICES / 3), 0,
				static_cast<unsigned>(tile.cells * Engine::ROCK_MANTLE_CELL_VERTICES));
			if (casterOnly)
				RenderDevice::Set_Shadow_Caster_Only(false);
		}
}
