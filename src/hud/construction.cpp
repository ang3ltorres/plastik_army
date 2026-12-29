#include "common.hpp"
#include "portraits.hpp"

// The PC sheet has no portraits for our additional buildings. Render
// their actual models once per mission, without loading the map in the menu.
void Game::BakeConstructionIcons()
{
	struct Miniature { Structure type; float radius, height; };
	constexpr Miniature shots[]{
		{Structure::Wall,3,1.4f}, {Structure::Door,7,1.6f}, {Structure::Radar,5,4},
		{Structure::Clinic,4.5f,1.5f}, {Structure::AmmoTent,2.6f,1}, {Structure::Airfield,7,2}
	};
	constexpr simplegl::PhongLighting light{.ambient=.65f,.diffuse=.7f,.specular=.1f};
	constexpr Color green{92,205,58};
	for (const auto& [type,radius,height] : shots)
	{
		auto& icon = constructionIcons[unsigned(type)];
		icon = renderer.create_render_texture({64,64},{simplegl::Filter::linear,true});
		renderer.begin(icon,{120,111,78});
		const Vec3 base = map.yard.Surface({});
		const auto target = base+Vec3{0,height,0};
		const auto eye = target+Vec3{1,1.45f,2.6f}*radius;
		const auto view = simplegl::perspective(.65f,1,.1f,80)*simplegl::look_at(eye,target);
		const DrawContext context{scene,view,eye,light,0,{}};
		if (type==Structure::Door) map.DrawDoor(context,base,green,0,9);
		else if (type==Structure::Wall) map.DrawWall(context,base,green,0x11,false);
		else map.Model(type,1).Draw(context,base,green,0,false);
		renderer.end();
	}
}

void Game::DrawConstruction(int hovered)
{
	const float s = label.scale;
	const auto& army = mission.armies[mission.Side()];
	const auto& skin = session.skin;
	const auto repair = SelectedRepairMode();
	const float width = Width();
	const auto middle = [&](float x,float y,std::string_view line,Color color) {
		label.draw(renderer,line,{x-label.Width(line)/2,y},color);
	};
	const bool placing = placement!=Placement::None;
	for (int i=0;i<int(std::size(buildMenu));++i)
	{
		const auto& card = buildMenu[i];
		const auto [x,y,w,h] = BuildBox(i,width);
		if (!card.type && card.action!=repairButton)
		{
			skin.Plate(s,{x,y,w,h},hovered==i);
			middle(x+w/2,y+21,platform::mobile ? "Drive" : card.label,hovered==i ? ink : lime);
			continue;
		}
		const float center = x+w/2;
		bool active = repair==RepairMode::On, blocked = false;
		std::string_view caption = active ? "F Auto" : repair==RepairMode::Mixed ? "F Mixed" : "F Off";
		int icon = 21;
		const simplegl::Texture* image = nullptr;
		if (card.type)
		{
			const auto type = *card.type;
			const auto price = BlueprintFor(type);
			active = placing && PlacementType()==type;
			blocked = army.Requirement(type) || army.plastik<price.plastik || army.energy<price.energy;
			caption = card.label;
			icon = Portrait(type);
			if (const auto& custom = constructionIcons[unsigned(type)]) image = &custom.texture();
		}
		skin.Portrait(s,icon,{center-23,y,46,46},hovered==i || active,blocked,image);
		if (platform::mobile) caption.remove_prefix(caption.starts_with("Ctrl ") ? 7 : 2);
		const float span = small.Width(caption);
		renderer.fill_rect({(center-span/2-3)*s,(y+43)*s,(span+6)*s,18*s},ink);
		small.draw(renderer,caption,{center-span/2,y+43},hovered==i ? gold : active ? lime : blocked ? amber : paper);
	}
	skin.Portrait(s,24,{10,567,63,63});
	if (platform::mobile) return;
	const auto center = (width-chartSpace-104)/2;
	middle(center,572,"Bulldozer",gold);
	middle(center,600,repair==RepairMode::On ? "F   Auto repair on" :
		repair==RepairMode::Off ? "F   Auto repair off" : "F   Auto repair mixed",paper);
}
