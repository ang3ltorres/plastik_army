#include "view.hpp"

void GameSession::DrawMenu(std::optional<unsigned> loaded)
{
	const bool loading = launch || multiplayer.receiving || loaded;
	// Map previews are small 2D textures. Leave world assets untouched
	// until the user starts a game or resumes a checkpoint.
	if (!backdrop) backdrop = renderer.load_texture((assets.menu+"if_background1.tga").c_str(),simplegl::Filter::linear);
	if (page==Page::Briefing && !loading && !browser.Visible())
		for (unsigned i=0;i<previews.size();++i)
			if (!previews[i] && (mapPicker>=0 || i==unsigned(level)))
				previews[i] = renderer.load_texture((assets.maps+battlefields[i].asset+".png").c_str(),
					simplegl::Filter::linear);

	renderer.begin({11,23,30});
	const MenuView view{*this};
	label.Resize(renderer,view.scale);
	heading.Resize(renderer,view.scale);
	view.Background(!loading && (page==Page::Main || page==Page::Network));
	if (browser.Visible()) browser.Draw(*this);
	else if (loading) view.Deploy(loaded);
	else if (page!=Page::Briefing) view.Navigation();
	else
	{
		skin.Panel(view.scale,{view.mid/view.scale-460,view.top/view.scale+5,920,626});
		if (multiplayer.Client() && !multiplayer.welcomed)
		{
			view.Text(heading,0,258,"Connecting to "+address,HudSkin::gold);
			view.Text(label,0,310,platform::mobile ? "Use Back to cancel" : "Esc to cancel",HudSkin::paper);
		}
		else if (mapPicker>=0) view.Maps();
		else view.Briefing();
	}
	renderer.end();
}

void MenuView::Background(bool front) const
{
	const float w = float(size.width), h = float(size.height);
	const float zoom = std::max(w/510,h/358);
	renderer.draw_region(session.backdrop,{1,144,510,358},{mid-255*zoom,(h-358*zoom)/2,510*zoom,358*zoom});
	if (front)
	{
		// Fade only the navigation side. A tiny linear texture covers any aspect ratio.
		if (!session.shade)
		{
			std::array<Color,128> gradient;
			for (unsigned i=0;i<gradient.size();++i)
			{
				const float t = std::clamp((float(i)-23)/78,0.f,1.f);
				gradient[i] = {7,19,16,std::uint8_t(250-214*t*t*(3-2*t))};
			}
			session.shade = renderer.create_texture({128,1},gradient,simplegl::Filter::linear);
		}
		renderer.draw(session.shade,{0,0,w,h});
	}
	else renderer.fill_rect({0,0,w,h},{8,19,14,172});
}

void MenuView::Deploy(std::optional<unsigned> loaded) const
{
	const float progress = loaded && session.loadingTicks ? float(*loaded)/float(session.loadingTicks) : 0;
	const auto title = session.multiplayer.receiving ? "Receiving mission" :
		(loaded || session.Rehosting()) ? "Restoring mission" : "Deploying armies";
	skin.Panel(scale,{mid/scale-264,top/scale+220,528,200});
	Text(heading,0,251,title,paper);
	Text(label,0,294,battlefields[unsigned(session.level)].title,gold);
	Box(-211,340,422,4,tile);
	if (loaded)
	{
		if (progress>0) Box(-211,340,422*progress,4,lime);
		Text(label,0,362,std::to_string(int(progress*100))+"%",paper);
		if (!platform::mobile) Text(label,155,362,"Esc to cancel",muted);
	}
	else Box(-211,340,62,4,gold);
}

void MenuView::Address() const
{
	const float offset = platform::mobile ? 0.f : 81.f;
	skin.Panel(scale,{mid/scale-226,top/scale+84+offset,452,platform::mobile ? 474.f : 302.f});
	Text(heading,0,106+offset,"Join LAN game",paper);
	Text(label,0,146+offset,"Host IPv4 address",muted);
	Plate(-195,178+offset,390,48);
	Text(heading,0,182+offset,session.address.empty() ? "0.0.0.0" : session.address,session.address.empty() ? muted : gold);
	if (platform::mobile)
		for (unsigned i=0;i<addressKeys.size();++i)
		{
			const auto [x,y,bw,bh] = AddressKey(i);
			Plate(x,y,bw,bh);
			Text(label,x+bw/2,y+10,addressKeys[i]=='<' ? "Delete" : addressKeys.substr(i,1),paper);
		}
}

void MenuView::Navigation() const
{
	const FrontPage nav(float(size.width)/scale);
	const float left = nav.left;
	const auto buttons = Buttons(session.page);
	const auto align = [&](const HudFont& font,float dx,float y,std::string_view name,Color tone) {
		font.draw(renderer,name,{mid/scale+left+dx,top/scale+y},tone);
	};
	if (session.page==Page::Join) Address();
	else
	{
		session.wordmark.Resize(renderer,scale);
		align(session.wordmark,0,39,"PLASTIK",paper);
		align(session.wordmark,0,108,"ARMY",gold);
		// Three slanted bars pick up the vehicle markings in the yard.
		const float edge = mid+(left+session.wordmark.Width("ARMY")+19)*scale;
		for (int i=0;i<3;++i)
		{
			const float x = edge+float(i)*23*scale;
			const simplegl::Vec2 a{x,top+180*scale}, b{x+14*scale,top+180*scale};
			const simplegl::Vec2 c{x+19*scale,top+135*scale}, d{x+33*scale,top+135*scale};
			renderer.fill_triangle(a,b,c,gold);
			renderer.fill_triangle(b,d,c,gold);
		}
		align(label,2,206,session.page==Page::Network ? "MULTIPLAYER" : "CONQUEST     /     1 - 8 PLAYERS",muted);
	}
	for (int i=0;i<int(buttons.size());++i)
	{
		const auto [x,y,bw,bh] = nav.Button(session.page,i);
		const bool chosen = i==session.choice;
		const auto tone = chosen ? ink : paper;
		if (session.page==Page::Join)
		{
			Plate(x,y,bw,bh,chosen);
			Text(label,x+bw/2,y+14,buttons[unsigned(i)].label,tone);
		}
		else
		{
			Box(x,y,bw,bh,chosen ? gold : Color{29,46,40,235});
			align(heading,22,y+9,buttons[unsigned(i)].label,tone);
			if (chosen) Text(heading,x+bw-27,y+9,">",tone);
		}
	}
	const auto [x,y,bw,bh] = nav.Extra();
	if (session.page==Page::Network)
	{
		Box(x,y,bw,bh,HudSkin::ink);
		Text(label,x+24,y+13,"-",gold);
		Text(label,x+bw/2,y+13,platform::Endpoint(session.port),paper);
		Text(label,x+bw-24,y+13,"+",gold);
	}
	else if (session.page==Page::Main && !session.save.description.empty())
	{
		Box(x,y,bw,bh,HudSkin::ink);
		align(label,20,y+13,platform::mobile ? "Continue" : "Continue    F10",gold);
		if (label.Width(session.save.description)<bw-146)
			align(label,bw-18-label.Width(session.save.description),y+13,session.save.description,paper);
	}
	if (!session.error.empty())
	{
		const float yError = session.page==Page::Join ? (platform::mobile ? 519.f : 422.f) : 591.f;
		if (session.page==Page::Join) Text(label,0,yError,session.error,gold);
		else
		{
			Box(left,yError,std::max(bw,label.Width(session.error)+28),36,ink);
			align(label,14,yError+5,session.error,gold);
		}
	}
}

void MenuView::Maps() const
{
	Text(heading,0,14,"Select battlefield",gold);
	for (unsigned i=0;i<std::size(battlefields);++i)
	{
		const auto card = MapCard(i);
		const auto& f = battlefields[i];
		const bool focus = int(i)==session.mapPicker;
		Plate(card.x,card.y,card.width,card.height,focus);
		const float x = card.x+card.width/2;
		renderer.draw(session.previews[i],{mid+(x-52)*scale,top+(card.y+6)*scale,104*scale,104*scale});
		Text(label,x,card.y+110,f.title,focus ? ink : gold);
		Text(label,x,card.y+132,std::to_string(f.Teams())+" armies",focus ? ink : paper);
	}
	Plate(-446,567,171,51);
	Text(label,-360,580,"Back",paper);
	Text(label,88,580,platform::mobile ? "Tap a battlefield to select it" : battlefields[session.mapPicker].hint,muted);
}
