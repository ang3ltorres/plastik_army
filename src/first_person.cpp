#include "armymen.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace simplegl;

// Split triangles once at load time. The local body, arms and integrated
// weapon reuse the exact UVs, skin weights and texture slots of the world unit.
void Uniform::Split(Renderer3D& renderer, const MeshData& source)
{
	enum Part { Torso, Arms, Gear, Head };
	std::vector<Part> labels;
	std::array<Vec3,max_skin_joints> centers{};
	std::array<unsigned,max_skin_joints> counts{};
	labels.reserve(source.vertices.size());
	for (const auto& skin : source.skin)
	{
		const auto slot = std::max_element(skin.weights.begin(),skin.weights.end())-skin.weights.begin();
		const auto joint = skin.joints[unsigned(slot)];
		const auto& name = asset.joints[joint];
		centers[joint] = centers[joint]+source.vertices[labels.size()].position;
		++counts[joint];
		if (bones[joint]==2) labels.push_back(Head);
		else if (bones[joint]!=3) labels.push_back(Torso);
		else if (name.ends_with("_clav") || name.ends_with("_should") ||
			name.ends_with("_elbow") || name.ends_with("_wrist"))
			labels.push_back(Arms);
		else labels.push_back(Gear);
	}
	// Kneeling and prone firing clips place the shoulders high above the
	// weapon. Bring those joints below the lens while preserving both grips.
	for (unsigned i=0;i<asset.joints.size();++i)
	{
		const auto& name = asset.joints[i];
		if (!counts[i] || bones[i]!=3) continue;
		const float side = name.find("_l_")==std::string::npos ? 1.f : -1.f;
		const bool wrist = name.ends_with("_wrist");
		Vec3 target;
		if (wrist) target = {side*.31f,-.21f,-.55f};
		else if (name.ends_with("_elbow")) target = {side*.29f,-.35f,-.16f};
		else if (name.ends_with("_should") || name.ends_with("_clav")) target = {side*.34f,-.56f,.06f};
		else continue;
		anchors.push_back({i,centers[i]*(1.f/float(counts[i])),target,wrist});
	}
	auto portion = [&](bool sleeves, bool equipment) {
		MeshData part;
		std::vector<unsigned> remap(labels.size(),~0u);
		for (const auto& batch : source.draw_ranges)
		{
			const auto start = part.indices.size();
			for (auto i=batch.first_index;i<batch.first_index+batch.index_count;i+=3)
			{
				const auto face = std::span(source.indices).subspan(i,3);
				int arms = 0;
				bool skip = false;
				for (auto j : face)
				{
					if (labels[j]==Head || (labels[j]==Gear && !equipment)) skip = true;
					if (labels[j]==Arms || labels[j]==Gear) ++arms;
				}
				if (skip || sleeves!=(arms>=2) || (sleeves && arms<3)) continue;
				for (auto j : face)
				{
					if (remap[j]==~0u)
					{
						remap[j] = unsigned(part.vertices.size());
						part.vertices.push_back(source.vertices[j]);
						part.normals.push_back(source.normals[j]);
						part.texture_coordinates.push_back(source.texture_coordinates[j]);
						part.skin.push_back(source.skin[j]);
					}
					part.indices.push_back(remap[j]);
				}
			}
			if (part.indices.size()>start)
				part.draw_ranges.push_back({start,part.indices.size()-start,batch.texture,batch.alpha_cutoff});
		}
		return renderer.create_mesh(part,&asset.mesh);
	};
	body = portion(false,false);
	hands = portion(true,true);
	emptyHands = portion(true,false);
}

struct Grip
{
	// Anchor at the weapon hand in the authored firing pose, including
	// prone or kneeling animations. Keep the sight line clear above it.
	Vec3 hand;
	float lift;
	float distance;
	float yaw;
};

static constexpr Grip grips[]{
	{{ .21f,1.46f,-.08f},-.226f,.50f,.14f}, // Grunt
	{{ .29f,1.21f,-.20f},-.17f,.54f,.10f}, // Grenadier
	{{ .27f, .96f, .00f},-.15f,.64f,.18f}, // Sweeper
	{{ .04f,1.10f, .15f},-.254f,.57f,.14f}, // Bazooka
	{{ .25f, .57f, .02f},-.24f,.53f,.17f}, // Machine gunner
	{{ .19f, .95f,-.16f},-.374f,.55f,.165f}, // Sniper
	{{ .14f, .45f,-.22f},-.435f,.99f,.018f}, // Mortar
	{{ .27f,1.57f,-.73f},-.14f,.50f,.19f}, // Sarge
	{{ .21f,1.08f, .36f},-.225f,.54f,.19f}  // Flamethrower
};

void WeaponView::Draw(Renderer& renderer, Renderer3D& scene, const SoldierModel& model,
	const Player& user, float aspect, bool aiming) const
{
	const auto weapon = user.equipped_weapon;
	const bool empty = weapon==Weapon::None && user.rank!=Rank::Sweeper;
	// Alternative loadouts use the matching specialist's arms and gun.
	auto role = user.rank;
	if (weapon==Weapon::Auto) role = Rank::Grunt;
	else if (!empty && weapon!=Spec(role).weapon && weapon!=Weapon::Flame)
		role = Rank(std::ranges::find(infantry,weapon,&InfantrySpec::weapon)-std::begin(infantry));
	const bool flame = weapon==Weapon::Flame;
	const auto& uniform = flame ? model.flame : model.uniforms[unsigned(role)];
	const auto& grip = grips[flame ? std::size(infantry) : unsigned(role)];
	const auto& mesh = uniform.asset;
	std::array<Mat4,max_skin_joints> skin;
	auto joints = std::span(skin).first(mesh.joints.size());
	const auto& fire = mesh.clips[uniform.actions[3]];
	float action = 0;
	if (empty) mesh.clips[uniform.actions[0]].sample(0,joints);
	else if (weapon==Weapon::Frag)
	{
		// Use the toss preparation, before the soldier winds up behind his head.
		const auto windup = std::ranges::find(mesh.clips,"prefire",&AnimationClip::name);
		windup->sample(.5f*windup->duration,joints);
	}
	else
	{
		if (user.shotAge<.36f && weapon!=Weapon::None) action = .055f*std::sin(user.shotAge*std::numbers::pi_v<float>/.36f);
		fire.sample(action*fire.duration,joints);
	}
	const float bob = user.motion==Motion::Running ? .025f : user.motion==Motion::Walking ? .012f : 0;
	const float reload = user.reload>0 ? std::sin(std::numbers::pi_v<float>*user.reload/1.8f) : 0;
	const float kick = user.recoil;
	const Vec3 sway{.004f*std::sin(user.breath)+bob*std::sin(user.stride),
		.005f*std::cos(user.breath)+bob*.6f*std::sin(2*user.stride),0};
	const float x = empty ? 0 : aiming ? .018f : .225f;
	const float y = empty ? -.23f : (aiming ? 1.02f : 1.f)*grip.lift;
	const auto hand = empty ? Vec3{0,1.06f,0} : grip.hand;
	const auto root = translation(sway*(aiming ? .16f : 1.f)+Vec3{x,y-.26f*reload,-grip.distance+.08f*kick})
		* rotation_y((aiming ? .01f : grip.yaw)+.34f*reload)
		* rotation_x(.024f+.065f*kick-.26f*reload)*translation(hand*-1);
	for (auto& matrix : joints) matrix = root*matrix;
	for (const auto& anchor : uniform.anchors)
	{
		if (anchor.wrist && !empty) continue;
		auto& matrix = joints[anchor.joint];
		const auto current = (matrix*translation(anchor.center)).values;
		const Vec3 correction = anchor.target-Vec3{current[12],current[13],current[14]};
		matrix = translation(correction+(empty ? sway : Vec3{}))*matrix;
	}
	const auto projection = perspective(aiming ? .86f : 1.07f,aspect,.04f,4.f);
	constexpr PhongLighting light{.toward_light={-.4f,.9f,.7f},.ambient=.76f,.diffuse=.62f,.specular=.21f,.shininess=13};
	renderer.clear_depth();
	scene.draw_lit(empty ? uniform.emptyHands : uniform.hands,{},projection,{},light,Uniform::Tint(TeamColor(user.team)),false,{},joints);
}
