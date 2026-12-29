#pragma once

#include "frame.hpp"

// Only the local army can contribute selection and health overlays. The
// spectator has a local player slot too, but its span is empty.
struct CommandHud : HudFrame
{
	explicit CommandHud(const HudFrame& frame);
	std::span<const SquadMember> units;
	const SquadMember* worker{};
	const SquadMember* collector{};
	const SquadMember* single{};
	const Order* route{};
	int selected{}, fighters{}, wounded{}, rearming{}, breaching{}, repair = -1;
	bool compact{}, tools{}, onChart{};
	int hoveredTool = -1;

	// The model, footprint, minimap and hints share a single placement check.
	Construction plan{};
	bool placing{}, preview{}, valid{}, anchor{};
	Color previewColor{};
	const char* reason{};
	std::optional<Vec3> radar;

	void Draw();
	void PreparePlacement();
	void DrawRanges();
	void DrawPreview();
	void DrawSites();
	void DrawResources();
	void DrawUnits();
	void DrawTray();
	void DrawMelt();
	void DrawSupport(int id);
	void DrawTactics();
	void DrawConstruction();
	void DrawProduction(const ProductionMenu& menu);
	void DrawHint();
	void SelectionHint();
	void PlacementHint();
	void BuildingHint(const Building& b);
	void BuilderHint();
	void CollectorHint();
};
