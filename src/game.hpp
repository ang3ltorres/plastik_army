#pragma once

#include "armymen.hpp"
#include "assets.hpp"
#include "boot_camp.hpp"
#include "camera.hpp"
#include "save/browser.hpp"
#include "debug_menu.hpp"
#include "debrief.hpp"
#include "map.hpp"
#include "minimap.hpp"
#include "mission.hpp"
#include "production.hpp"
#include "sfx.hpp"
#include "input/touch.hpp"
#include "multiplayer.hpp"

#include <simplegl/audio.hpp>
#include "hud_font.hpp"
#include "hud_skin.hpp"

#include <array>
#include <optional>

struct SandboxEdit;

struct VolumeSettings
{
	int sfx = 100, music = 0;
};

// The lobby owns only 2D assets and an optional connection. Game loads the world.
struct GameSession
{
	GameSession(const MultiplayerOptions& options, bool muted, bool sandbox = false);
	bool LoadCheckpoint(unsigned index = 0);
	bool HostCheckpoint(unsigned index);
	bool Rehosting() const { return multiplayer.Online() && save.Snapshot(); }
	void FreshMatch();
	struct NewMatch
	{
		MatchSetup setup;
		Battlefield level;
		Difficulty difficulty;
		unsigned seed;
	};
	std::optional<NewMatch> fresh;
	unsigned loadingTicks{};
	enum class Page { Main, Network, Join, Briefing };
	Page page = Page::Main;
	int choice{};
	int port = MultiplayerOptions{}.port;
	std::string address, error;
	Uint64 joinDeadline{};
	void ResetLobby(bool rematch = false);
	void Show(Page next);
	bool Choose();
	bool PollEvent(SDL_Event& event);
	bool MenuFrame();
	bool MenuEvent(const SDL_Event& event);
	void DrawMenu(std::optional<unsigned> loaded = {});

	Multiplayer multiplayer;
	bool mute, debugProfile;
	MatchSetup setup;
	int colorPicker = -1, mapPicker = -1;
	MatchSetup LobbySettings() const { return setup.ForMap(battlefields[unsigned(level)].padCount); }
	void SelectMap(Battlefield field);
	void StartMatch();
	void SetupClick(float x, float y, int step);
	simplegl::Texture backdrop, shade, sockets, lamps;
	unsigned slot{};
	bool launch{}, training{}, presentAgain{}, redraw = true;
	VolumeSettings volume;
	Team startingTeam = Team::Green; // Solo choice. LAN seats use setup.teams.
	Battlefield level = Battlefield::Hill;
	Difficulty difficulty = Difficulty::Normal;
	simplegl::Renderer renderer;
	SDL_Window* window;
	const AssetPaths assets;
	HudSkin skin;
	HudFont label, heading, wordmark;
	std::array<simplegl::Texture,std::size(battlefields)> previews;
	SaveSlot save;
	SaveBrowser browser;
};

class Game
{
public:
	explicit Game(GameSession& session);
	void OpenPause();
	void PauseEvent(const SDL_Event& event);
	void DrawPause();
	Debrief debrief;
	PerArmy<BootCamp> lessons;
	void LoadAudio(simplegl::AudioEngine& audio);
	void ApplyVolume();
	bool pauseOpen{}, blockFire{}, disconnect{}, exitRequested{};
	int pauseRow{}, slider{};

	[[nodiscard]] bool Update();
	[[nodiscard]] bool PollEvents();
	void Look(float dx, float dy);
	TouchControls touch;
	[[nodiscard]] bool IsAiming() const;
	void Draw();
	void Fire(Player& player, bool aiming);
	void Submit(Command command);
	void Execute(unsigned slot, Command command);
	void SyncControl();
	void ReadInput(bool focused);
	void Formation(int side, Command command);
	[[nodiscard]] UnitMask FieldSquad() const;
	void Signal(FieldOrder order);
	std::optional<Command> SignalOrder(unsigned slot, const Command& signal);
	void DrawFieldOrders(const DrawContext& context);
	void PlaceMarker();
	void DrawMarker(const DrawContext& context, const PlayerView& view);
	simplegl::Vec3 advancePoint{};
	int advanceUntil{};
	bool Start(unsigned seed);
	bool PollLoading();
	Uint64 loadDeadline{};
	bool Replaying() const { return restoring; }
	bool restoring{};
	UnitMask Selection() const;
	void ApplyEdit(const SandboxEdit& edit);
	void Grant(unsigned side, bool energy);
	bool Save(unsigned index = 0);
	bool Load(unsigned index = 0);
	bool Restore();
	std::string saveNotice;
	void PlayEvents();
	void Acknowledge(const Command& command);
	void PlayImpact(const Impact& impact);
	void AddShot(Shot shot);
	[[nodiscard]] PlayerView Camera(float interpolation) const;

	void MissionStep(float dt);
	void AdvanceSimulation(double elapsed);
	bool DebugAllowed() const { return mission.debugMode && !multiplayer.Online(); }
	double GameSpeed() const { return DebugAllowed() ? DebugMenu::rates[debug.speed].factor : 1.; }
	bool MissionEvent(const SDL_Event& event);
	bool MissionKey(SDL_Scancode code, SDL_Keymod mods);
	bool FieldKey(SDL_Scancode code, SDL_Keymod mods, bool soldier);
	void StrategyKey(SDL_Scancode code, SDL_Keymod mods);
	void StrategyMouse(const SDL_Event& event);
	void ToggleControl(int index = -1);
	void DrawMission(const DrawContext& context);
	void DrawCalls(const DrawContext& context);
	const FieldDrop* PickKit(simplegl::Vec2 cursor) const;
	void KitBadge(Kit kind, simplegl::Vec2 at, float size);
	void DrawSupplies();
	void DrawAlerts();
	[[nodiscard]] std::optional<int> AlertAt(simplegl::Vec2 p) const;
	void LocateAttack(int slot = -1);
	int SelectedOperator() const;
	int targetingCall = -1; // Local aiming mode only. The order travels at the click.
	void DrawPanel(const DrawContext& context);
	void DrawGrid(const Construction& plan, simplegl::Color color);
	static Shot WindowAim(const Tank& tank, const Player& player, unsigned seat);
	void DriveTank(Player& pilot, Tank& tank, float dt);
	bool UsingOptic() const;
	bool HasGunControl() const;
	Shot VehicleRay() const;
	int PickStock(simplegl::Vec2 cursor) const;
	simplegl::Rect HQBox(unsigned side, float width) const;
	void OrderAt(simplegl::Vec3 point, int focus = -1, int structure = -1, bool fromMap = false);
	bool ChartVisible() const;
	void ChartPan(simplegl::Vec2 p);
	void ChartOrder(simplegl::Vec2 p);
	void DrawMinimap(bool collecting, std::optional<simplegl::Vec3> radar, const Order* route = nullptr);
	void DrawRoute(const Order& order, bool chart);
	int First() const { return int(mission.Side())*Mission::teamSize; }
	enum class GroupAction { Recall, Extend, Save, Reset, Automatic };
	void SelectGroup(unsigned key, GroupAction action = GroupAction::Recall);
	void GroupShortcut(unsigned key, SDL_Keymod mods, bool right = false);
	[[nodiscard]] bool ShowGroups() const;
	[[nodiscard]] unsigned GroupAt(simplegl::Vec2 p) const;
	void DrawGroups();
	void SelectType(int exemplar, bool extend);
	void SelectProducers(Facility type, bool extend, const ProductionSite* clicked = nullptr);
	unsigned recalledGroup{};
	Uint64 recallUntil{};
	enum class RepairMode { Off, On, Mixed };
	RepairMode SelectedRepairMode() const;
	void CommandAction(int button);
	int PickProject(simplegl::Vec3 point) const;
	int PickProject(simplegl::Vec2 cursor) const;
	simplegl::Vec2 SiteMarker(const Construction& job) const;
	void Train(Recruitment order, bool each = false);
	void FactoryOrder(Action action, int code, simplegl::Vec3 point = {});
	void RallyAt(simplegl::Vec3 point, int leader);
	[[nodiscard]] simplegl::Vec3 RallyPoint(const ProductionSite& site) const;
	void DrawRallies(bool onChart);
	void ExecuteProduction(unsigned slot, Command command);
	void BakeConstructionIcons();
	std::array<simplegl::RenderTexture,unsigned(Structure::HQ)+1> constructionIcons;
	bool SelectFactories(bool box, SDL_Keymod mods);
	bool Selected(const ProductionSite& site) const;
	void ClearBuildingSelection(bool keepFactories = false);
	[[nodiscard]] std::optional<MeltOffer> SelectedMelt();
	[[nodiscard]] simplegl::Rect MeltButton() const { return {Width()-212,323,206,50}; }
	void RequestMelt();
	std::optional<std::size_t> PickBuilding(simplegl::Vec2 cursor, bool enemy = false) const;
	const ProductionSite* PickSite(simplegl::Vec2 cursor) const;
	[[nodiscard]] simplegl::Vec3 OrderTarget(const SquadMember& unit) const;
	[[nodiscard]] simplegl::Vec2 Project(simplegl::Vec3 p) const;
	[[nodiscard]] simplegl::Vec3 Unproject(simplegl::Vec2 p) const;
	[[nodiscard]] int Pick(simplegl::Vec2 p, int side) const;
	[[nodiscard]] float Width() const;
	void FocusSelection();
	void UpdateCamera(float dt);
	[[nodiscard]] simplegl::Rect BuildingBox(const Building& building, const ProductionSite* site = nullptr) const;
	[[nodiscard]] bool ShowSiteLabel(const ProductionSite& site) const;
	[[nodiscard]] simplegl::Rect SiteLabel(const ProductionSite& site, simplegl::Rect box) const;
	bool restart{}, dragging{};
	Action groundOrder = Action::Move;
	enum class Tactic { Advance, Patrol, Hold, Possess, Builders, Army, Trucks };
	struct TacticalCard
	{
		Tactic tactic;
		const char* title;
		const char* key;
	};
	[[nodiscard]] std::span<const TacticalCard> Tactics() const;
	void ChooseTactic(Tactic tactic);
	void SwitchTeam(unsigned side);
	DebugMenu debug;
	void DebugClick(bool pressed, bool right);
	void DebugSpawn(simplegl::Vec3 point);
	Construction PlacementPlan(simplegl::Vec3 point) const;
	simplegl::Vec2 dragStart{}, mouse{};
	StrategyCamera strategy;
	CameraFlight flight;
	enum class Placement { None, Depot, Clinic, AmmoTent, Wall, Door, Turret, Tower, Pillbox, Radar, WirePost, Garage, Airfield, Barracks };
	int selectedProject{};
	std::vector<const ProductionSite*> factories;
	// Received building IDs are independent of the local player's selection.
	std::array<std::vector<unsigned>,Multiplayer::capacity> productionTargets;
	// Support buildings are append-only. Indices survive vector reallocation.
	std::optional<std::size_t> selectedBuilding;
	Structure PlacementType() const { return Structure(unsigned(placement)-unsigned(Placement::Depot)); }
	int ActionCount()
	{
		if (factories.empty()) return mission.Builder(mission.Side()) ? int(std::size(buildMenu)) : int(Tactics().size());
		return ProductionMenu(factories).count;
	}
	Recruitment TrainingOption(int button) const { return ProductionMenu(factories).cards[unsigned(button)].order; }
	Placement placement{};
	std::optional<simplegl::Vec3> wallStart;
	Construction WallPlan(simplegl::Vec3 end) const;
	unsigned rotation{};
	float damageFlash{};
	[[nodiscard]] PlayerView Listener() const;
	Tank* vehicle{};
	float lookYaw{}, lookPitch{};
	Command lastInput{Action::Input,0};
	bool shotRequested{};

	GameSession& session;
	Multiplayer& multiplayer;
	simplegl::Renderer& renderer;
	simplegl::Renderer3D scene;
	Map map;
	std::vector<MeshGroup> unitGroups, wallGroups;
	Minimap minimap;
	FogLayer fogLayer;
	simplegl::Mesh3D markerArrow, markerRing;
	simplegl::MeshData ringSource;
	std::optional<simplegl::Vec3> ringCenter;
	Mission mission;
	HudFont& label;
	HudFont& hud_font;
	HudFont small;
	SDL_Window* window;
	simplegl::Sound music;
	Soundscape battlefield;
	std::array<SpatialEffect, Impact::variants> impacts, hurts;
	std::minstd_rand sound_random{std::random_device{}()};
	ShotEffects shot_effects{map.yard.extent};
	std::minstd_rand random{std::random_device{}()};

	Uint64 frame_start{};
	double accumulated{};
	bool minimized{};
};
