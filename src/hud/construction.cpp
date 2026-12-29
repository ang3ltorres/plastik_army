#include "command.hpp"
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

void CommandHud::DrawConstruction()
{
	using RepairMode = Game::RepairMode;
	const auto mode = game.SelectedRepairMode();
	struct Caption
	{
		std::string_view text;
		Vec2 at;
		float span;
		Color color;
	};
	// The menu contains at most one caption per tool and one extra portrait
	// for the selected bulldozer. Keep the layers on the stack each frame.
	std::array<HudSkin::Picture,std::size(buildMenu)+1> pictures;
	std::array<Caption,std::size(buildMenu)> captions;
	std::size_t count = 0;
	for (int i=0;i<int(std::size(buildMenu));++i)
	{
		const auto& card = buildMenu[i];
		const auto [x,y,w,h] = BuildBox(i,width);
		const bool hovered = hoveredTool==i;
		if (!card.type && card.action!=repairButton)
		{
			skin.Plate(scale,{x,y,w,h},hovered);
			Text(x+w/2,y+21,platform::mobile ? "Drive" : card.label,hovered ? ink : lime);
			continue;
		}
		const float center = x+w/2;
		bool active = mode==RepairMode::On, blocked = false;
		std::string_view caption = active ? "F Auto" : mode==RepairMode::Mixed ? "F Mixed" : "F Off";
		int icon = 21;
		const simplegl::Texture* image = nullptr;
		if (card.type)
		{
			const auto type = *card.type;
			const auto price = BlueprintFor(type);
			active = game.placement!=Game::Placement::None && game.PlacementType()==type;
			blocked = army.Requirement(type) || army.plastik<price.plastik || army.energy<price.energy;
			caption = card.label;
			icon = Portrait(type);
			if (const auto& custom = game.constructionIcons[unsigned(type)]) image = &custom.texture();
		}
		pictures[count] = {icon,{center-23,y,46,46},hovered || active,blocked,image};
		if (platform::mobile) caption.remove_prefix(caption.starts_with("Ctrl ") ? 7 : 2);
		const float span = small.Width(caption);
		captions[count++] = {caption,{center-span/2,y+43},span,hovered ? gold : active ? lime : blocked ? amber : paper};
	}
	pictures[count] = {24,{10,567,63,63}};
	skin.Portraits(scale,std::span(pictures).first(count+1));
	const auto labels = std::span(captions).first(count);
	for (const auto& item : labels) Rect(item.at.x-3,item.at.y,item.span+6,18,ink);
	for (const auto& item : labels) small.draw(renderer,item.text,item.at,item.color);

	if (platform::mobile) return;
	const float center = (tray-104)/2;
	Text(center,572,"Bulldozer",gold);
	Text(center,600,mode==RepairMode::On ? "F   Auto repair on" :
		mode==RepairMode::Off ? "F   Auto repair off" : "F   Auto repair mixed",paper);
}
