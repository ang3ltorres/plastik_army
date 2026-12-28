#include "armymen.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

using namespace simplegl;

static Vec3 Position(const Mat4& matrix)
{
	return {matrix.values[12],matrix.values[13],matrix.values[14]};
}

// Some models have physically separate gloves and sleeves. Work from the
// original elbow and wrist pivots, independent of seam vertices or UVs.
void Uniform::FitSleeves(const AnimatedMeshData& source)
{
	for (unsigned i=0;i<source.joints.size();++i)
	{
		const auto& name = source.joints[i];
		auto& arm = sleeves[name.find("_l_")!=std::string::npos];
		if (name.ends_with("_elbow")) arm.elbow = i;
		if (name.ends_with("_wrist")) arm.wrist = i;
	}
	for (auto& arm : sleeves)
	{
		const auto elbow = Position(RelativePose(source.inverse_bind[arm.elbow],{}));
		arm.pivot = Position(RelativePose(source.inverse_bind[arm.wrist],{}));
		const auto d = elbow-arm.pivot;
		arm.length = std::sqrt(dot(d,d));
		if (arm.length<.05f) throw std::runtime_error("Missing infantry forearm");
		arm.local = look_at(arm.pivot,elbow,{1,0,0});
	}
}

void Uniform::PoseSleeves(std::span<Mat4> pose) const
{
	for (unsigned i=0;i<sleeves.size();++i)
	{
		const auto& arm = sleeves[i];
		const auto wrist = Position(pose[arm.wrist]*translation(arm.pivot));
		// Let the elbow trail the hand and stay just below the frustum.
		// Only the forearm length changes. The hand and weapon stay rigid.
		const Vec3 elbow{(i ? -.32f : .32f)+.17f*wrist.x,std::min(-.42f,wrist.y-.2f),.52f*wrist.z};
		const auto d = elbow-wrist;
		const float stretch = std::sqrt(dot(d,d))/arm.length;
		pose[arm.elbow] = RelativePose(look_at(wrist,elbow,{1,0,0}),scaling({1,1,stretch})*arm.local);
	}
}

// Split triangles once at load time. The local body, arms and integrated
// weapon reuse the exact UVs, skin weights and texture slots of the world unit.
void Uniform::Split(Renderer3D& renderer, const MeshData& source, std::span<const std::string> joints,
	std::span<const Mat4> seated, bool captain)
{
	enum Part { Torso, Arms, Gear, Head, Foliage };
	std::vector<Part> labels;
	std::array<Vec3,max_skin_joints> centers{};
	std::array<unsigned,max_skin_joints> counts{};
	labels.reserve(source.vertices.size());
	for (const auto& skin : source.skin)
	{
		const auto slot = std::max_element(skin.weights.begin(),skin.weights.end())-skin.weights.begin();
		const auto joint = skin.joints[unsigned(slot)];
		const auto& name = joints[joint];
		centers[joint] = centers[joint]+source.vertices[labels.size()].position;
		++counts[joint];
		if (name=="leaf") labels.push_back(Foliage);
		else if (bones[joint]==2) labels.push_back(Head);
		else if (bones[joint]!=3) labels.push_back(Torso);
		else if (name.ends_with("_clav") || name.ends_with("_should") ||
			name.ends_with("_elbow") || name.ends_with("_wrist"))
			labels.push_back(Arms);
		else labels.push_back(Gear);
	}
	std::array<Vec3,10> centersByRegion{};
	// Kneeling and prone firing clips place the shoulders high above the
	// weapon. Bring those joints below the lens while preserving both grips.
	for (unsigned i=0;i<joints.size();++i)
	{
		const auto& name = joints[i];
		if (!counts[i]) continue;
		const auto center = centers[i]*(1.f/float(counts[i]));
		// Some compact rigs attach the chest directly to the pelvis.
		if (name.ends_with("_mid") || (waistJoint==max_skin_joints && name.ends_with("_chest")))
		{
			waistJoint = i;
			waistCenter = center;
		}
		if (bones[i]>=4)
		{
			const auto m = Bind()[i]*translation(center);
			centersByRegion[bones[i]] = {m.values[12],m.values[13],m.values[14]};
		}
		if (bones[i]!=3) continue;
		const float side = name.find("_l_")==std::string::npos ? 1.f : -1.f;
		const bool wrist = name.ends_with("_wrist");
		Vec3 target;
		if (wrist) target = {side*.31f,-.21f,-.55f};
		else if (name.ends_with("_should") || name.ends_with("_clav")) target = {side*.34f,-.56f,.06f};
		else continue;
		anchors.push_back({i,center,target,wrist});
	}
	BuildPoses(centersByRegion,captain);
	enum class PartView { Body, Hands, EmptyHands, Unarmed, Gear, Driver };
	auto portion = [&](PartView view) {
		MeshData part;
		std::vector<unsigned> remap(labels.size(),~0u);
		for (const auto& batch : source.draw_ranges)
		{
			const auto start = part.indices.size();
			for (auto i=batch.first_index;i<batch.first_index+batch.index_count;i+=3)
			{
				const auto face = std::span(source.indices).subspan(i,3);
				int arms = 0, equipment = 0;
				bool head = false;
				for (auto j : face)
				{
					head |= labels[j]==Head || labels[j]==Foliage;
					// Stow the sniper's leaf under the jeep canopy.
					equipment += labels[j]==Gear || (view==PartView::Driver && labels[j]==Foliage);
					arms += labels[j]==Arms;
				}
				if (view==PartView::Body && (head || equipment || arms>=2)) continue;
				if (view==PartView::Hands && arms+equipment!=3) continue;
				if (view==PartView::EmptyHands && arms!=3) continue;
				if ((view==PartView::Unarmed || view==PartView::Driver) && equipment) continue;
				if (view==PartView::Gear && equipment!=3) continue;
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
		// Drivers stay fixed relative to their seat. Keep weapon joints
		// animated so the mortar stand unfolds and the spare shell moves.
		if (view==PartView::Driver) bake_pose(part,seated);
		auto piece = renderer.create_mesh(part,&mesh);
		piece.set_tint_mask(TintMask::vertex_alpha);
		return piece;
	};
	body = portion(PartView::Body);
	hands = portion(PartView::Hands);
	driver = portion(PartView::Driver);
	if (captain)
	{
		unarmed = portion(PartView::Unarmed);
		emptyHands = portion(PartView::EmptyHands);
	}
	else if (fire.joint_count) gear = portion(PartView::Gear);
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
	{{ .21f,1.08f, .36f},-.225f,.54f,.19f}, // Scorch
	{{ .27f,1.57f,-.73f},-.14f,.50f,.19f}, // Sarge
	{{-.04f, .84f, .05f},-.19f,.52f,.01f}, // Radio operator
	{{ .27f, .85f,-.15f},-.24f,.53f,.17f}  // Paratrooper
};
static_assert(std::size(grips)==std::size(infantry));

// The same skeletal action is used up close. Frame it around the striking
// hand so the shoulders stay below the lens and long stocks clear the eye.
struct SwingGrip
{
	Vec3 guard, impact;
};
static constexpr SwingGrip meleeGrips[]{
	{{ .32f,-.19f,-.62f},{ .08f,-.11f,-.88f}}, // Rifle
	{{-.29f,-.19f,-.45f},{-.01f,-.04f,-.77f}}, // Free hand of the grenadier
	{{ .39f,-.12f,-.56f},{ .06f,-.08f,-.75f}}, // Detector
	{{ .46f,-.16f,-.84f},{ .19f,-.18f,-1.25f}}, // Shoulder tube
	{{ .59f,-.08f,-1.07f},{ .13f,-.16f,-1.25f}}, // M60
	{{ .39f,-.23f,-.72f},{ .09f,-.09f,-1.03f}}, // Scoped rifle
	{{ .38f,-.07f,-.81f},{ .05f,-.08f,-1.03f}}, // Folded mortar
	{{ .37f,-.23f,-.57f},{ .12f,-.17f,-.82f}}, // Scorch
	{{ .37f,-.09f,-.48f},{ .01f,-.06f,-.73f}}, // Pistol or bare knuckles
	{{ .28f,-.18f,-.48f},{ .02f,-.05f,-.75f}}, // Free hand of the operator
	{{ .32f,-.22f,-.59f},{ .07f,-.13f,-.82f}}  // Compact M60
};
static_assert(std::size(meleeGrips)==std::size(infantry));

static float Ease(float u)
{
	u = std::clamp(u,0.f,1.f);
	return u*u*(3-2*u);
}

void Player::DrawFirstPerson(const SoldierModel& model, Renderer& renderer, Renderer3D& scene,
	float aspect, bool aiming, float interpolation) const
{
	if (!health) return;
	const auto weapon = equipped_weapon;
	const bool empty = weapon==Weapon::None && rank==Rank::Sarge;
	const auto kit = SoldierModel::Equipment(rank,weapon);
	const auto& uniform = model.uniforms[kit];
	const auto& grip = grips[kit];
	std::array<Mat4,max_skin_joints> skin;
	auto joints = std::span(skin).first(uniform.rest.joint_count);
	float action = 0;
	if (empty || !uniform.fire.joint_count) std::ranges::copy(uniform.Bind(),joints.begin());
	else if (weapon==Weapon::Frag)
	{
		// Use the toss preparation, before the soldier winds up behind his head.
		uniform.raise.sample_clamped(.5f*uniform.raise.duration,joints);
	}
	else
	{
		if (shotAge<.36f && weapon!=Weapon::None) action = .055f*std::sin(shotAge*std::numbers::pi_v<float>/.36f);
		uniform.fire.sample_clamped(action*uniform.fire.duration,joints);
	}
	const float bob = motion==Motion::Running ? .025f : motion==Motion::Walking ? .012f : 0;
	const float loading = reload>0 ? std::sin(std::numbers::pi_v<float>*reload/1.8f) : 0;
	const Vec3 sway{.004f*std::sin(breath)+bob*std::sin(stride),
		.005f*std::cos(breath)+bob*.6f*std::sin(2*stride),0};
	const float x = empty || rank==Rank::Radio ? 0 : aiming ? .018f : .225f;
	const float y = empty ? -.23f : (aiming ? 1.02f : 1.f)*grip.lift;
	const auto hand = empty ? Vec3{0,1.06f,0} : grip.hand;
	const auto root = translation(sway*(aiming ? .16f : 1.f)+Vec3{x,y-.26f*loading,-grip.distance+.08f*recoil})
		* rotation_y((aiming ? .01f : grip.yaw)+.34f*loading)
		* rotation_x(rank==Rank::Radio ? .88f : .024f+.065f*recoil-.26f*loading)*translation(hand*-1);
	for (auto& matrix : joints) matrix = root*matrix;
	const float t = swing.Busy() ? swing.Time(interpolation) : 0.f;
	const float weight = swing.Busy() ? Swing::Blend(t) : 0.f;
	if (weight>0)
	{
		std::array<Mat4,max_skin_joints> strike;
		uniform.Strike(weapon,swing.second).sample_clamped(t,std::span(strike).first(joints.size()));
		auto placement = meleeGrips[kit];
		const bool cross = empty && swing.second;
		if (cross) placement.guard.x *= -1;
		if (swing.second) placement.guard.y -= .07f;
		const float start = swing.second ? .12f : .15f;
		const float reach = Ease((t-start)/(.30f-start))*Ease((.65f-t)/.30f);
		const bool left = weapon==Weapon::Frag || cross;
		const float follow = Ease((t-.30f)/.09f)*Ease((.57f-t)/.18f);
		const Vec3 drop{left!=swing.second ? .08f : -.08f,swing.second ? .035f : -.11f,.04f};
		const auto goal = placement.guard+(placement.impact-placement.guard)*reach+drop*follow;
		const auto shift = translation(goal-uniform.Wrist(strike,left));
		const Vec3 freeHand{(left ? 1.f : -1.f)*(.33f+.06f*reach),-.25f-.09f*reach,-.48f+.03f*reach};
		const auto guard = translation(freeHand-uniform.Wrist(strike,!left));
		for (unsigned i=0;i<joints.size();++i)
		{
			const auto pose = (uniform.offhand[i]!=cross ? guard : shift)*strike[i];
			for (unsigned j=0;j<16;++j)
				joints[i].values[j] = std::lerp(joints[i].values[j],pose.values[j],weight);
		}
	}
	for (const auto& anchor : uniform.anchors)
	{
		if (anchor.wrist && !empty) continue;
		auto& matrix = joints[anchor.joint];
		const auto current = (matrix*translation(anchor.center)).values;
		auto correction = anchor.target-Vec3{current[12],current[13],current[14]};
		if (anchor.wrist) correction = correction*(1-weight);
		matrix = translation(correction+(empty ? sway : Vec3{}))*matrix;
	}
	uniform.PoseSleeves(joints);
	const auto projection = perspective(aiming ? .86f : 1.07f,aspect,.04f,4.f);
	constexpr PhongLighting light{.toward_light={-.4f,.9f,.7f},.ambient=.76f,.diffuse=.62f,.specular=.21f,.shininess=13};
	renderer.clear_depth();
	scene.draw_lit(empty ? uniform.emptyHands : uniform.hands,{},projection,{},light,Uniform::Tint(TeamColor(team)),false,{},joints);
}
