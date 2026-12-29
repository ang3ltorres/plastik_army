#include "game.hpp"
#include "platform.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

using simplegl::Color;
using simplegl::Vec2;

static constexpr float left = -284, right = 350, upper = 364, baseline = 481;
static constexpr float panelWidth = 756, column = 236, tabs = 307, actions = 528;
static constexpr Color paper{248,242,211}, gold{255,197,80}, muted{164,192,193};
static constexpr Color ink{17,30,38}, tile{35,56,65};

static float Scale(float width, float height)
{
	return std::min(width/(panelWidth+20),height/640);
}

void Debrief::Record(const Mission& m)
{
	// A simulation may keep running after the local army falls. Close the
	// graph at the first result so subsequent ticks cannot add more finals.
	if (finalized) return;
	finalized = m.Finished();
	for (unsigned i=0;i<m.armies.size();++i)
		if (m.armies[i].eliminated && !lostAt[i]) lostAt[i] = m.ticks;
	if (!finalized && m.ticks%interval) return;
	if (!samples.empty() && samples.back().tick==m.ticks) samples.pop_back();
	// Keep a bounded series even in very long matches. Always retain
	// the opening sample and take an exact final reading.
	if (samples.size()>=512)
	{
		interval *= 2;
		std::erase_if(samples,[&](const auto& s){ return s.tick%interval; });
		if (!finalized && m.ticks%interval) return;
	}
	auto& sample = samples.emplace_back();
	sample.tick = m.ticks;
	for (unsigned i=0;i<m.armies.size();++i)
	{
		const auto& force = m.armies[i];
		sample.values[Strength][i] = force.strength;
		sample.values[Plastik][i] = force.plastik;
		sample.values[Energy][i] = force.energy;
	}
}

void Debrief::Handle(Game& game, const SDL_Event& event)
{
	if (event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat)
	{
		const auto key = event.key.scancode;
		if (key>=SDL_SCANCODE_1 && key<=SDL_SCANCODE_3) metric = Metric(key-SDL_SCANCODE_1);
		if (key==SDL_SCANCODE_ESCAPE) game.disconnect = true;
		if (key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_KP_ENTER)
		{
			if (game.multiplayer.Client()) game.disconnect = true;
			else game.restart = true;
		}
	}
	const bool hover = event.type==SDL_EVENT_MOUSE_MOTION;
	if (!hover && (event.type!=SDL_EVENT_MOUSE_BUTTON_DOWN || event.button.button!=SDL_BUTTON_LEFT)) return;
	int w,h;
	if (!SDL_GetWindowSize(game.window,&w,&h) || w<=0 || h<=0) return;
	const float scale = Scale(float(w),float(h));
	const float x = ((hover ? event.motion.x : event.button.x)-float(w)/2)/scale;
	const float y = ((hover ? event.motion.y : event.button.y)-float(h)/2)/scale+320;
	inspected = -1;
	if (!samples.empty() && x>=left && x<=right && y>=upper && y<=baseline)
	{
		const int tick = int((x-left)/(right-left)*float(samples.back().tick));
		auto after = std::ranges::lower_bound(samples,tick,{},&Sample::tick);
		if (after==samples.end() || (after!=samples.begin() && tick-(after-1)->tick<after->tick-tick)) --after;
		inspected = int(after-samples.begin());
	}
	if (hover) return;
	for (int i=0;i<3;++i)
	{
		if (std::abs(x-column*float(i-1))>=column/2-3) continue;
		if (y>=tabs && y<tabs+33) metric = Metric(i);
		if (y<actions || y>=actions+45) return;
		if (i==2) game.exitRequested = true;
		else if (i==1 || game.multiplayer.Client()) game.disconnect = true;
		else game.restart = true;
	}
}

static std::string Clock(int tick)
{
	char value[24];
	std::snprintf(value,sizeof value,"%d:%02d",tick/3600,tick/60%60);
	return value;
}

void Debrief::Draw(Game& game) const
{
	auto& renderer = game.renderer;
	auto& label = game.label;
	auto& small = game.small;
	const auto& m = game.mission;
	const auto size = renderer.framebuffer_size();
	const auto scale = Scale(float(size.width),float(size.height));
	const float mid = float(size.width)*.5f/scale, top = float(size.height)*.5f/scale-320;
	const auto rect = [&](float x,float y,float w,float h,Color color) {
		renderer.fill_rect({(mid+x)*scale,(top+y)*scale,w*scale,h*scale},color);
	};
	const auto text = [&](const HudFont& font,float x,float y,std::string_view message,Color color) {
		font.draw(renderer,message,{mid+x-font.Width(message)*.5f,top+y},color);
	};
	label.Resize(renderer,scale);
	game.hud_font.Resize(renderer,scale);
	small.Resize(renderer,scale);
	renderer.set_blend(simplegl::Blend::alpha);
	rect(-mid,-top,2*mid,float(size.height)/scale,{8,16,24,183});
	rect(-panelWidth/2,34,panelWidth,572,ink);
	rect(-panelWidth/2,34,panelWidth,4,gold);

	const auto live = std::ranges::count(m.armies,false,&Force::eliminated);
	const auto victor = std::ranges::find(m.armies,false,&Force::eliminated);
	const auto winner = unsigned(victor-m.armies.begin());
	const auto outcome = m.Observing() ? "Match over" :
		m.phase==Mission::Phase::Victory ? "Victory" : m.phase==Mission::Phase::Defeat ? "Defeat" : "Draw";
	std::string result = outcome;
	result += "   /   ";
	result += live==1 ? std::string(teamNames[winner])+" holds the yard" : live ? "Your HQ fell" : "All HQs lost";
	text(game.hud_font,0,49,result,live==1 ? hudTeams[winner] : gold);
	const std::string map = battlefields[unsigned(game.session.level)].title;
	const bool mixed = std::ranges::any_of(m.setup.bots,[&](unsigned level) {
		return level<MatchSetup::closed && level!=unsigned(m.difficulty);
	});
	text(label,0,85,map+"   /   "+(mixed ? "Custom AI" : difficulties[unsigned(m.difficulty)])+"   /   "+Clock(m.ticks),paper);

	static constexpr float x[]{-310,-222,-144,-76,12,108,203,298};
	static constexpr const char* headers[]{"Team","HQ","Trained","KOs","PLASTIK","Energy","Recycled","Kits"};
	for (unsigned i=0;i<std::size(headers);++i) text(small,x[i],119,headers[i],muted);
	for (unsigned i=0;i<m.armies.size();++i)
	{
		const auto& army = m.armies[i];
		const auto c = hudTeams[i];
		const bool compact = m.armies.size()>4;
		const float row = compact ? 20.f : 33.f;
		const auto& face = compact ? small : label;
		const float y = 142+row*float(i);
		const bool mine = !m.Observing() && i==m.Side();
		rect(-351,y,702,row-2,mine ? Color{49,70,75} : tile);
		if (mine) rect(-351,y,4,row-2,gold);
		text(face,x[0],y+(compact ? 0 : 4),teamNames[i],c);
		text(small,x[1],y+(compact ? 0 : 6),army.eliminated ? Clock(lostAt[i]) : "Held",army.eliminated ? muted : c);
		const std::array values{army.trained,army.kills,army.delivered,army.deliveredEnergy,army.recycled,army.supplies.collected};
		for (unsigned k=0;k<values.size();++k) text(face,x[2+k],y+(compact ? 0 : 4),std::to_string(values[k]),paper);
	}
	if (m.armies.size()<8) text(small,0,276,"HQ shows time of loss   /   Resources delivered to depots   /   Recycled from wreckage",muted);

	static constexpr const char* plots[]{"1   Army size","2   PLASTIK bank","3   Energy bank"};
	const auto first = game.multiplayer.Client() ? "Disconnect" : game.multiplayer.Online() ? "Multiplayer" : "Rematch";
	const char* buttons[]{first,"Choose map","Exit"};
	for (unsigned i=0;i<3;++i)
	{
		const float center = (float(i)-1)*column;
		rect(center-column/2+3,tabs,column-6,33,i==metric ? gold : tile);
		text(label,center,tabs+5,plots[i]+(platform::mobile ? 4 : 0),i==metric ? ink : paper);
		rect(center-column/2+3,actions,column-6,45,i ? tile : hudTeams[0]);
		text(label,center,actions+11,buttons[i],i==0 ? ink : i==1 ? paper : Color{255,145,100});
	}

	int maximum = 1;
	for (const auto& sample : samples)
		maximum = std::max(maximum,std::ranges::max(sample.values[metric]));
	const float step = (right-left)/float(std::max(1,m.ticks));
	for (int i=0;i<=4;++i) rect(left,upper+float(i)*(baseline-upper)/4,right-left,1,tile);
	text(small,-320,upper-9,std::to_string(maximum),muted);
	text(small,-320,baseline-9,"0",muted);
	text(small,left,487,"0:00",muted);
	text(small,right-17,487,Clock(m.ticks),muted);
	for (unsigned side=0;side<m.armies.size();++side)
	{
		Vec2 p{};
		for (const auto& sample : samples)
		{
			const int tick = lostAt[side] ? std::min(sample.tick,lostAt[side]) : sample.tick;
			const Vec2 q{left+step*float(tick),baseline-(baseline-upper)*float(sample.values[metric][side])/float(maximum)};
			// The entire army falls at once, even between samples.
			if (lostAt[side] && sample.tick>=lostAt[side])
			{
				rect(p.x,p.y,q.x-p.x,2,hudTeams[side]);
				rect(q.x-1,p.y,2,baseline-p.y,hudTeams[side]);
				p = q;
				break;
			}
			if (sample.tick)
			{
				const float dx = q.x-p.x, dy = q.y-p.y;
				renderer.fill_rect({(mid+p.x)*scale,(top+p.y)*scale,std::hypot(dx,dy)*scale,2*scale},
					hudTeams[side],{.rotation=std::atan2(dy,dx)});
			}
			p = q;
		}
		rect(p.x-2,p.y-2,5,5,hudTeams[side]);
	}
	if (inspected<0) text(small,20,487,"Move over the graph for details",muted);
	else
	{
		const auto& sample = samples[unsigned(inspected)];
		rect(left+float(sample.tick)*step,upper,1,baseline-upper,paper);
		text(small,-217,487,Clock(sample.tick),gold);
		for (unsigned side=0;side<m.armies.size();++side)
		{
			const bool out = lostAt[side] && sample.tick>=lostAt[side];
			const auto amount = out ? "Out" : std::to_string(sample.values[metric][side]);
			text(small,-111+float(side%4)*118,487+18*float(side/4),std::string(teamNames[side])+"   "+amount,hudTeams[side]);
		}
	}
}
