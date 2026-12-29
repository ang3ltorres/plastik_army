#include "common.hpp"
#include "portraits.hpp"

// Teach the counters while the player weighs cost against queue time.
static const char* RoleHint(Recruitment order)
{
	static constexpr const char* troops[]{
		"Rifle infantry", "Lob grenades over cover", "Detect and disarm mines", "Anti armor",
		"Automatic fire", "Long range", "High arc siege", "Flamethrower   14 m"};
	static constexpr const char* vehicles[]{
		"Heavy cannon", "Minelayer   Mines, glue bombs and tacks", "Four seats", "Air support", "Build and repair",
		"Haul 150 PLASTIK or energy", "Heal nearby units", "Prioritizes aircraft", "Remote bomb   0.3s fuse"};
	static_assert(std::size(troops)==unsigned(Rank::Sarge) && std::size(vehicles)==std::size(fleet));
	if (order.rank==Rank::Radio) return "Call Paratroopers, a magnifying glass or bombers";
	return order.vehicle ? vehicles[unsigned(*order.vehicle)] : troops[unsigned(order.rank)];
}

void Game::DrawProduction(const ProductionMenu& menu)
{
	const auto& army = mission.armies[mission.Side()];
	const float screen = Width(), width = screen-chartSpace, scale = label.scale;
	const int hover = platform::mobile ? -1 : menu.Pick(mouse,screen);
	const auto rect = [&](float x,float y,float w,float h,Color color) {
		renderer.fill_rect({x*scale,y*scale,w*scale,h*scale},color);
	};
	const auto center = [&](float x,float y,std::string_view line,Color color) {
		label.draw(renderer,line,{x-label.Width(line)/2,y},color);
	};
	char buf[160];
	if (hover>=0)
	{
		const auto& card = menu.cards[unsigned(hover)];
		const auto& order = card.order;
		const auto* lock = army.Requirement(order);
		const char* detail = lock ? lock :
			order.hqLevel==2 ? "Garage, AA, pillbox, radar and Super barracks" :
			order.hqLevel==3 ? "Super garage, airfield and Radio Operator" :
			order.upgrade ? (order.Site()==Facility::Garage ? "Dumdum and airfield helicopter" : "Unlocks specialist infantry") :
			RoleHint(order);
		std::snprintf(buf,sizeof buf,"%s   %d PLASTIK   %d energy   %ds   /   %s   /   %u eligible   %u active   %u queued",
			order.Name(),order.Cost(),order.Energy(),order.Seconds(),detail,lock ? 0u : card.eligible,card.active,card.queued);
		if (label.Width(buf)>width-8)
			std::snprintf(buf,sizeof buf,"%s   %d P   %d E   %ds   /   %s   /   %u queued",
				order.Name(),order.Cost(),order.Energy(),order.Seconds(),detail,card.queued);
	}
	else if (platform::mobile)
		std::snprintf(buf,sizeof buf,"%u queued    /    Tap to produce    /    Hold to cancel or set rally",menu.queued);
	else if (groundOrder==Action::AttackMove)
		std::snprintf(buf,sizeof buf,"Attack rally   /   Right click ground   /   Esc to cancel");
	else if (factories.size()==1)
	{
		const auto& site = *factories.front();
		const auto* name = site.Name();
		if (!site.queue.empty())
			std::snprintf(buf,sizeof buf,"%s   /   %s   %.1fs   /   %zu queued   /   Right click card to cancel",
				name,site.queue.front().Name(),double(site.production),site.queue.size());
		else if (site.type==Facility::HQ)
			std::snprintf(buf,sizeof buf,"%s   /   Ctrl H home   /   Shift click to add   /   Ctrl drag factories   /   Right click rally",name);
		else if (site.rallyLeader>=0)
		{
			const auto& leader = mission.roster[unsigned(site.rallyLeader)];
			std::snprintf(buf,sizeof buf,"%s   /   Reinforcing %s   /   Right click ground to reset",name,
				leader.tank ? leader.tank->spec.name : Spec(leader.Actor().rank).name);
		}
		else std::snprintf(buf,sizeof buf,"%s   /   %s   /   Right click ally to reinforce   /   F attack rally",
			name,site.attackRally ? "Attack rally" : "Right click ground to rally");
	}
	else
	{
		const auto& n = menu.buildings;
		std::string summary;
		for (unsigned i=0;i<n.size();++i)
			if (n[i])
			{
				if (!summary.empty()) summary += "   /   ";
				summary += std::to_string(n[i])+" "+siteNames[i];
				if (n[i]>1 && i!=unsigned(Facility::Barracks)) summary += "s";
			}
		std::snprintf(buf,sizeof buf,"%s   /   %u busy   /   %u queued   /   Right click rally or reinforce",
			summary.c_str(),menu.active,menu.queued);
	}
	if (label.Width(buf)<=width-8) center(width/2,539,buf,gold);
	else small.draw(renderer,buf,{(width-small.Width(buf))*.5f,542},gold);

	const bool room = army.HasSlot();
	for (int i=0;i<menu.count;++i)
	{
		const auto& card = menu.cards[unsigned(i)];
		const auto& order = card.order;
		const auto [x,y,w,h] = menu.Box(i,screen);
		const bool full = !order.upgrade && !room;
		const auto* lock = army.Requirement(order);
		const bool disabled = lock || full || !card.eligible || army.plastik<order.Cost() || army.energy<order.Energy();
		const bool details = w>160 && h>60;
		const bool captioned = !details && h>60;
		const float size = std::min(w-4,captioned ? h-20 : h-4);
		const float left = details ? x+3 : x+(w-size)/2;
		if (details) session.skin.Plate(scale,{x+1,y+1,w-2,h-3});
		session.skin.Portrait(scale,Portrait(order),{left,y+1,size,size},hover==i,disabled);
		if (details)
		{
			const float middle = (left+size+x+w)/2;
			const auto caption = [&](std::string_view name,float top,Color color) {
				if (label.Width(name)<=w-size-14) center(middle,top,name,color);
				else small.draw(renderer,name,{middle-small.Width(name)/2,top+2},color);
			};
			caption(order.Name(),y+10,paper);
			std::snprintf(buf,sizeof buf,"%dP  %dE",order.Cost(),order.Energy());
			caption(lock ? "Locked" : full ? "Full" : buf,y+37,disabled ? amber : gold);
		}
		if (captioned)
		{
			const auto name = order.Name();
			const float span = small.Width(name);
			if (span<=w-2) small.draw(renderer,name,{x+(w-span)/2,y+h-20},disabled ? amber : paper);
		}
		if (card.queued)
		{
			std::snprintf(buf,sizeof buf,"%u",card.queued);
			const float number = small.Width(buf);
			rect(left+size-number-7,y+2,number+6,18,ink);
			small.draw(renderer,buf,{left+size-number-4,y+2},lime);
		}
		if (card.active)
		{
			rect(left,y+size-3,size,5,ink);
			rect(left+1,y+size-2,(size-2)*card.progress,3,lime);
		}
	}
}
