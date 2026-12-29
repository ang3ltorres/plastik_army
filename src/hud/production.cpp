#include "command.hpp"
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

void CommandHud::DrawProduction(const ProductionMenu& menu)
{
	const int hover = platform::mobile ? -1 : menu.Pick(mouse,width);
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
		if (label.Width(buf)>tray-8)
			std::snprintf(buf,sizeof buf,"%s   %d P   %d E   %ds   /   %s   /   %u queued",
				order.Name(),order.Cost(),order.Energy(),order.Seconds(),detail,card.queued);
	}
	else if (platform::mobile)
		std::snprintf(buf,sizeof buf,"%u queued    /    Tap a card to train    /    Hold to cancel    /    Tap ground to set rally",menu.queued);
	else if (game.groundOrder==Action::AttackMove)
		std::snprintf(buf,sizeof buf,"Attack rally   /   Right click ground   /   Esc to cancel");
	else if (game.factories.size()==1)
	{
		const auto& site = *game.factories.front();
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
	if (label.Width(buf)<=tray-8) Text(tray/2,539,buf,gold);
	else small.draw(renderer,buf,{(tray-small.Width(buf))*.5f,542},gold);

	// Cards never overlap. Paint all plates and portraits before adding
	// labels and progress bars so adjacent cards share texture uploads.
	struct Layout
	{
		simplegl::Rect cell;
		bool full, locked;
		bool Details() const { return cell.width>160 && cell.height>60; }
		bool Captioned() const { return !Details() && cell.height>60; }
	};
	std::array<Layout,ProductionMenu::capacity> layout;
	std::array<HudSkin::Picture,ProductionMenu::capacity> pictures;
	const bool room = army.HasSlot();
	const auto count = unsigned(menu.count);
	for (unsigned i=0;i<count;++i)
	{
		const auto& card = menu.cards[i];
		const auto& order = card.order;
		auto& item = layout[i];
		item = {menu.Box(int(i),width),!order.upgrade && !room,army.Requirement(order)!=nullptr};
		const auto [x,y,w,h] = item.cell;
		const bool disabled = item.locked || item.full || !card.eligible ||
			army.plastik<order.Cost() || army.energy<order.Energy();
		const float size = std::min(w-4,item.Captioned() ? h-20 : h-4);
		const float left = item.Details() ? x+3 : x+(w-size)/2;
		if (item.Details()) skin.Plate(scale,{x+1,y+1,w-2,h-3});
		pictures[i] = {Portrait(order),{left,y+1,size,size},hover==int(i),disabled};
	}
	skin.Portraits(scale,std::span(pictures).first(count));
	for (unsigned i=0;i<count;++i)
	{
		const auto& card = menu.cards[i];
		const auto& order = card.order;
		const auto& item = layout[i];
		const auto [x,y,w,h] = item.cell;
		const float left = pictures[i].box.x, size = pictures[i].box.width;
		const bool disabled = pictures[i].disabled;
		if (item.Details())
		{
			const float middle = (left+size+x+w)/2;
			Fitted(middle,y+10,w-size-14,order.Name(),paper);
			std::snprintf(buf,sizeof buf,"%dP  %dE",order.Cost(),order.Energy());
			Fitted(middle,y+37,w-size-14,item.locked ? "Locked" : item.full ? "Full" : buf,disabled ? amber : gold);
		}
		if (item.Captioned())
		{
			const auto name = order.Name();
			const float span = small.Width(name);
			if (span<=w-2) small.draw(renderer,name,{x+(w-span)/2,y+h-20},disabled ? amber : paper);
		}
		if (card.queued)
		{
			std::snprintf(buf,sizeof buf,"%u",card.queued);
			const float number = small.Width(buf);
			Rect(left+size-number-7,y+2,number+6,18,ink);
			small.draw(renderer,buf,{left+size-number-4,y+2},lime);
		}
		if (card.active)
		{
			Rect(left,y+size-3,size,5,ink);
			Rect(left+1,y+size-2,(size-2)*card.progress,3,lime);
		}
	}
}
