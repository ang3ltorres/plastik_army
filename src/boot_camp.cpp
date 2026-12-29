#include "boot_camp.hpp"
#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <span>

using simplegl::Color;
using simplegl::Rect;
using platform::mobile;

static const char* const panTip = mobile ? "Drag to pan. Pinch to zoom." : "Right drag to pan. Wheel to zoom.";
static const char* const haulTip = mobile ? "Tap a truck, then a resource." : "8 selects trucks. J starts hauling.";

static Rect BuildTarget(const Game& game, Structure type)
{
	const auto card = std::ranges::find(buildMenu,BuildChoice{type},&BuildCard::action);
	return BuildBox(int(card-std::begin(buildMenu)),game.Width());
}

// Use the actual card geometry, even for mixed factory selections. If the
// camera has wandered away, the team shortcut gets us back to the base.
static Rect FactoryTarget(const Game& game, const ProductionSite& site, Recruitment order)
{
	if (game.Selected(site))
	{
		const ProductionMenu menu(game.factories);
		for (int i=0;i<menu.count;++i)
			if (menu.cards[unsigned(i)].order.Code()==order.Code()) return menu.Box(i,game.Width());
		return {};
	}
	return game.BuildingBox(game.mission.buildings[site.building],&site);
}

static BootCamp::Tip FactoryTip(const Game& game, BootCamp::Step step, const ProductionSite& site,
	Recruitment order, const char* action, const char* detail)
{
	const auto side = game.mission.Side();
	if (game.mission.armies[side].plastik<order.Cost())
		return {step,"Gather more PLASTIK",haulTip};
	const auto box = FactoryTarget(game,site,order);
	if (game.Selected(site)) return {step,action,detail,box};
	const simplegl::Vec2 center{box.x+box.width/2,box.y+box.height/2};
	if (box.width==0 || center.x<0 || center.x>game.Width() || center.y<57 || center.y>game.FieldBottom() ||
		(game.ChartVisible() && game.minimap.Contains(center)) || game.GroupAt(center))
	{
		if (site.type==Facility::HQ)
			return {step,"Return to base",mobile ? "Tap your team on the top bar." : "Click your team on the top bar.",game.HQBox(side,game.Width())};
		if (!game.ChartVisible()) return {step,"Find your barracks",panTip};
		const auto p = game.minimap.Plot(site.point);
		return {step,"Find your barracks",mobile ? "Drag to the minimap mark." : "Click the mark on the minimap.",{p.x-11,p.y-11,22,22}};
	}
	return {step,site.type==Facility::HQ ? "Select your HQ" : "Select your barracks",action,box};
}

BootCamp::Tip BootCamp::Next(const Game& game) const
{
	const auto& m = game.mission;
	const auto side = m.Side();
	const auto& army = m.armies[side];
	const auto& hq = army.Headquarters();
	constexpr Tip done{Complete,"Boot camp complete","Keep guards at HQ when you raid."};
	if (finished>=0) return done;
	if (!m.Strategic())
	{
		if (mobile) return {Lead,"Lead from the field","Tap RTS to return to command."};
		if (led) return {Lead,"Tab   /   Back to command","Your escort keeps its orders."};
		if (!game.FieldSquad()) return {Lead,"Tab   /   Pick your squad","Q selects troops. C takes Sarge."};
		return {Lead,"Q   /   Call your squad","WASD to move. Left click to fire."};
	}
	if (game.placement)
	{
		if (game.placement==Structure::Barracks)
			return {Barracks,"Place the barracks",mobile ? "Rotate the exit. Tap green cells." : "R turns the exit. Click green cells."};
		if (game.placement==Structure::Tower)
			return {Lead,"Cover the approach","Place the tower just ahead of HQ."};
		return {Barracks,"Placing a building",mobile ? "Tap Cancel to stop placing." : "Right click to leave placement."};
	}

	const auto units = std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize);
	if (!army.HasBarracks())
	{
		for (const auto& [id,site] : m.projects)
		{
			if (site.side!=side || site.type!=Structure::Barracks) continue;
			if (site.Started())
			{
				if (site.blocker==Construction::Blocker::Funds)
					return {Barracks,"Replace lost PLASTIK",haulTip};
				return {Barracks,"Building barracks","Your dozer is free for another job."};
			}
			if (!army.builders) continue;
			if (!site.assigned)
			{
				const auto p = game.SiteMarker(site);
				return {Barracks,"Resume construction",mobile ? "Tap a dozer, then the site." : "Select a dozer. Right click the site.",{p.x-25,p.y-2,50,11}};
			}
			if (site.blocker==Construction::Blocker::Enemy)
				return {Barracks,"Enemies on site","Send troops to defend the dozer."};
			if (site.blocker!=Construction::Blocker::None)
				return {Barracks,"Clear the building site","Move units off the footprint."};
			if (site.setup) return {Barracks,"Preparing site","Wait for the first pour."};
			return {Barracks,"Dozer on the way","It will prepare the site."};
		}
		if (!army.builders)
		{
			if (std::ranges::any_of(hq.queue,[](auto order){return order.vehicle==VehicleKind::Bulldozer;}))
				return {Dozer,"Bulldozer on order",panTip};
			return FactoryTip(game,Dozer,hq,{VehicleKind::Bulldozer},"Order a bulldozer","Your truck already gathers supplies.");
		}
		if (!m.Builders(side,{}))
		{
			for (const auto& u : units)
			{
				if (!u.Alive() || !u.tank || !u.tank->Builder() || u.soldier->facility>=0) continue;
				const auto p = game.Project(u.Position());
				const bool custom = m.savedGroups[side]&GroupBit(7);
				return {Barracks,mobile || custom ? "Select your dozer" : "7   /   Select the dozer",
					mobile ? "Then tap Barracks on the left." : "N opens the barracks blueprint.",{p.x-15,p.y-17,30,30}};
			}
			return {Barracks,"Dozer leaving HQ","Keep the factory exit clear."};
		}
		if (army.plastik<Cost(Structure::Barracks))
			return {Barracks,"Need more PLASTIK",haulTip};
		return {Barracks,mobile ? "Tap Barracks" : "N   /   Build a barracks","Leave room for soldiers to exit.",
			BuildTarget(game,Structure::Barracks)};
	}

	// Check the original assignment. Rebinding group 2 must not count a
	// starting Grunt as a fresh recruit, or hide one who joined another squad.
	const bool trained = std::ranges::any_of(units,[](const auto& u) {
		return u.Alive() && u.automaticGroup==GroupBit(2) && u.Actor().rank!=Rank::Paratrooper && u.soldier->facility<0;
	});
	if (!trained)
	{
		const ProductionSite* producer = nullptr;
		for (const auto& site : army.sites)
		{
			if (!site.built || site.type!=Facility::Barracks) continue;
			if (std::ranges::any_of(site.queue,[](auto order){return !order.upgrade;}) ||
				m.buildings[site.building].passage.slot>=0)
				return {Recruit,"Training infantry",mobile ? "Tap ground to set a rally." : "Right click ground to set a rally."};
			if (!producer || game.Selected(site)) producer = &site;
		}
		return FactoryTip(game,Recruit,*producer,{},mobile ? "Tap Grunt to train" : "R   /   Train a Grunt","The exit leads to the rally flag.");
	}
	// Send the starting squad out while new recruits protect the base.
	if (hq.level==1 && !hq.Upgrading())
		return FactoryTip(game,Upgrade,hq,Recruitment::HQ(2),"Order Super HQ","This unlocks garages and radar.");
	const bool squad = std::ranges::any_of(units,[](const auto& u) {
		return u.Alive() && u.selected && !u.Passenger() && u.soldier->facility<0 &&
			(u.tank ? u.tank->Combat() : u.Actor().rank!=Rank::Radio && u.Actor().rank!=Rank::Sarge);
	});
	if ((!advanced || !led) && (!squad || m.Builders(side,{})))
	{
		if (!(m.savedGroups[side] & GroupBit(1)) && std::ranges::any_of(units,[](const auto& u) {
			return u.Alive() && (u.groups & GroupBit(1)) && !u.Passenger() && u.soldier->facility<0;
		}))
			return {advanced ? Lead : Advance,mobile ? "Tap Squads, then 1" : "1   /   Select first squad","Leave new recruits to guard HQ."};
		return {advanced ? Lead : Advance,mobile ? "Tap Army" : "Q   /   Select combat troops","Workers stay on their jobs."};
	}
	if (!advanced)
	{
		if (mobile) return {Advance,"Hold a destination","Choose Attack move to fight en route."};
		if (game.groundOrder==Action::AttackMove)
			return {Advance,"Right click ahead","Troops stop to fight on the way."};
		return {Advance,"F   /   Attack move","Send the squad beyond your sight."};
	}
	if (!led)
	{
		if (mobile) return {Lead,"Lead a soldier","Double-tap a friendly soldier."};
		if (!m.roster[side*Mission::teamSize].Alive())
			return {Lead,"Tab   /   Lead a soldier","Sarge is recovering at HQ."};
		return {Lead,"C   /   Take Sarge","Call your troops from the field."};
	}
	if (hq.level>1) return done;

	// The HQ upgrade leaves time for one optional defensive order. Stop
	// prompting as soon as the tower is paid for, even before work starts.
	const auto nearHQ = [&](simplegl::Vec3 point) {
		return std::hypot(point.x-hq.point.x,point.z-hq.point.z)<40;
	};
	if (army.builders && army.plastik>=Cost(Structure::Tower) &&
		std::ranges::none_of(m.buildings,[&](const auto& b) {
			return b.side==int(side) && b.type==Structure::Tower && b.health && nearHQ(b.point);
		}) && std::ranges::none_of(m.projects,[&](const auto& entry) {
			const auto& site = entry.second;
			return site.side==side && site.type==Structure::Tower && nearHQ(site.point);
		}))
	{
		if (m.Builders(side,{}))
			return {Lead,mobile ? "Tap Tower" : "I   /   Guard tower","Cover the road to your HQ.",BuildTarget(game,Structure::Tower)};
		if (mobile) return {Lead,"Protect your HQ","Select a dozer, then tap Tower."};
		const auto* hint = m.savedGroups[side] & GroupBit(7) ? "Select a dozer. I builds a tower." :
			"Press 7 then I for a guard tower.";
		return {Lead,"Protect your HQ",hint};
	}
	return {Lead,"Scout for supplies","Blue pickup labels mean energy."};
}

void BootCamp::Draw(Game& game)
{
	const int now = game.mission.ticks;
	if (finished>=0 && now-finished>=8*60) return;
	// The touch lesson ends with direct control. The keyboard lesson
	// also asks the player to signal a follow order from the field.
	if (mobile && game.mission.Local().controlled>=0) led = true;
	const auto tip = Next(game);
	if (tip.step==Complete && finished<0) finished = now;
	const float scale = game.label.scale;
	const auto rect = [&](float x,float y,float w,float h,Color color) {
		game.renderer.fill_rect({x*scale,y*scale,w*scale,h*scale},color);
	};
	constexpr Color gold{255,197,80}, paper{248,242,211}, lime{143,240,126}, dim{142,169,170};
	const auto [left,top,width,height] = tip.highlight;
	if (width>0 && left<game.Width() && left+width>0 && top+height>0 && top<640)
	{
		const float arm = std::min({width/3,height/3,11.f});
		for (float x : {left,left+width}) for (float y : {top,top+height})
		{
			rect(x==left ? x : x-arm,y==top ? y : y-3,arm,3,gold);
			rect(x==left ? x : x-3,y==top ? y : y-arm,3,arm,gold);
		}
	}
	const float w = std::max({252.f,game.label.Width(tip.action)+22,game.small.Width(tip.detail)+22});
	// Keep the card clear of the highlighted target and the cursor.
	const float x = game.Width()-w-9;
	const float y = left+width>x && top<208 && top+height>=126 ? 218.f : 126.f;
	if (game.mission.Strategic() && game.mouse.x>=x-5 && game.mouse.y>=y-5 && game.mouse.y<y+85) return;
	rect(x,y,w,79,{17,30,38,238});
	const float cell = w/float(Complete);
	for (int i=0;i<Complete;++i)
		rect(x+float(i)*cell,y,cell-1,3,i<tip.step ? lime : i==tip.step ? gold : dim);
	constexpr auto hide = "F12   Hide";
	game.small.draw(game.renderer,"Boot camp",{x+9,y+6},gold);
	if (!mobile) game.small.draw(game.renderer,hide,{x+w-9-game.small.Width(hide),y+6},dim);
	game.label.draw(game.renderer,tip.action,{x+9,y+25},tip.step==Complete ? lime : paper);
	game.small.draw(game.renderer,tip.detail,{x+9,y+51},paper);
}
